#include "MFGrenoblePilotMount.h"
#include "MFGrenobleMountedAnimInstance.h"

#include "Animation/AnimSequence.h"
#include "Components/LODSyncComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MFGarage38RidingGear.inl"

namespace MFGrenoblePilotMount
{
	namespace
	{
		struct FRiderSpec
		{
			const TCHAR* Id;
			const TCHAR* Stem;
			const TCHAR* Clip;
			const TCHAR* ClipFolder;
			bool bPersonal;
		};
		const FRiderSpec Cast[] = {
			{TEXT("djeff-rei"), TEXT("MH_DjeffRei_Garage38"), TEXT("AS_DjeffRei_Beta38_Fit"), TEXT("MotoPoses/DjeffRei"), true},
			{TEXT("vivy"), TEXT("MH_Vivy_Garage38"), TEXT("AS_Vivy_Stunt38_Fit"), TEXT("MotoPoses/Vivy"), true},
			{TEXT("kenzo"), TEXT("MH_Kenzo_Grenoble"), TEXT("AS_Kenzo_Grenoble_Fit"), TEXT("MotoPoses"), false},
			{TEXT("mila"), TEXT("MH_Mila_Grenoble"), TEXT("AS_Mila_Grenoble_Fit"), TEXT("MotoPoses"), false},
			{TEXT("sacha"), TEXT("MH_Sacha_Grenoble"), TEXT("AS_Sacha_Grenoble_Fit"), TEXT("MotoPoses"), false},
			{TEXT("nours"), TEXT("MH_Nours_Grenoble"), TEXT("AS_Nours_Grenoble_Fit"), TEXT("MotoPoses"), false},
			{TEXT("lina"), TEXT("MH_Lina_Grenoble"), TEXT("AS_Lina_Grenoble_Fit"), TEXT("MotoPoses"), false},
			{TEXT("tibo"), TEXT("MH_Tibo_Grenoble"), TEXT("AS_Tibo_Grenoble_Fit"), TEXT("MotoPoses"), false},
		};
		struct FContact
		{
			FVector Seat;
			FVector LeftHand;
			FVector LeftFoot;
			FVector LeftKnee;
			bool bFloorboard;
		};

		FContact ContactFor(FName Body)
		{
			// Centimetres from rear contact patch; knee guides and shoe planes come from the original DCC rider.
			// Scooters: SourceArt/Scooters/build_scooters.py, both boot soles run X along the flat floorboard.
			// Beta and RM: SourceArt/Bike/make_supermoto.py + Cross/build_rm91.py, knees point forward by the tank.
			if (Body == TEXT("SM_Scooter38_Body")) return {{14,0,83},{77.7,-28,103.3},{51,-13,38.2},{49,-17.3,62.5},true};
			if (Body == TEXT("SM_ScooterOrange_Body")) return {{14,0,78.5},{76.5,-28.9,102},{51,-13,38.2},{49,-17.3,62.5},true};
			if (Body == TEXT("SM_ScooterMint_Body") || Body == TEXT("SM_ScooterPearl_Body")) return {{16,0,85},{77.7,-28,103.3},{53,-13.5,38.2},{49,-17.3,62.5},true};
			if (Body == TEXT("SM_RM91_Body")) return {{57,0,105},{103,-36,119},{57,-19,44},{85.5,-21,87.8},false};
			if (Body == TEXT("SM_MF_BikeBody") || Body == TEXT("SM_MF_SMBody")) return {{58,0,102},{104,-36,113},{56,-19,46.5},{84,-21,82},false};
			return {{58,0,98.5},{104,-36,109.5},{56,-19,46.5},{84,-21,78.5},false}; // Beta38 and its dealer editions.
		}

		struct FLimbGuide
		{
			FVector Joint;
			FQuat EndRotation;
		};
		FVector Mirror(const FVector& V) { return FVector(V.X, -V.Y, V.Z); }

		FTransform ReferenceComponent(const FReferenceSkeleton& Ref, int32 Bone);

		/** A single rigid two-bone retarget. Nothing per frame, no body scaling. */
		bool Solve(TArray<FTransform>& Local, const FReferenceSkeleton& Ref, const TArray<FTransform>& Basis,
			const TCHAR* AName, const TCHAR* BName, const TCHAR* CName, const FVector& Goal, const FLimbGuide& Guide, const FVector* ReferenceForward = nullptr)
		{
			const int32 IA = Ref.FindBoneIndex(FName(AName));
			const int32 IB = Ref.FindBoneIndex(FName(BName));
			const int32 IC = Ref.FindBoneIndex(FName(CName));
			if (!Basis.IsValidIndex(IA) || !Basis.IsValidIndex(IB) || !Basis.IsValidIndex(IC)
				|| Ref.GetParentIndex(IB) != IA || Ref.GetParentIndex(IC) != IB) return false;
			const int32 IP = Ref.GetParentIndex(IA);
			if (!Basis.IsValidIndex(IP) || !Local.IsValidIndex(IC)) return false;
			const FVector A = Basis[IA].GetLocation(), B = Basis[IB].GetLocation(), C = Basis[IC].GetLocation();
			const double Upper = FVector::Dist(A, B), Lower = FVector::Dist(B, C);
			if (Upper < 2.0 || Lower < 2.0) return false;
			const FVector To = Goal - A;
			const FVector Direction = To.GetSafeNormal();
			if (Direction.IsNearlyZero()) return false;
			const double Reach = FMath::Clamp(To.Size(), FMath::Abs(Upper - Lower) + 0.1, Upper + Lower - 0.1);
			const double Along = (Upper * Upper - Lower * Lower + Reach * Reach) / (2.0 * Reach);
			const double Side = FMath::Sqrt(FMath::Max(0.0, Upper * Upper - Along * Along));
			const FVector OldFlex = Guide.Joint - A;
			FVector Plane = (OldFlex - Direction * FVector::DotProduct(OldFlex, Direction)).GetSafeNormal();
			if (Plane.IsNearlyZero())
			{
				const FVector Hint = B - A;
				Plane = (Hint - Direction * FVector::DotProduct(Hint, Direction)).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			}
			const FVector Joint = A + Direction * Along + Plane * Side;
			const FVector End = A + Direction * Reach;
			FQuat QA = FQuat::FindBetweenVectors(B - A, Joint - A) * Basis[IA].GetRotation();
			FQuat QB = FQuat::FindBetweenVectors(C - B, End - Joint) * Basis[IB].GetRotation();
			// Align the hinge as a unit, not just the two bone axes. For elbows use
			// the neutral skeleton: the donor's posed sleeve/forearm may already be rolled.
			FQuat RestUpper = Basis[IA].GetRotation(), RestLower = Basis[IB].GetRotation();
			FVector RestUpperAxis = B - A, RestLowerAxis = C - B;
			FVector OldNormal = FVector::CrossProduct(RestUpperAxis, RestLowerAxis).GetSafeNormal();
			if (ReferenceForward)
			{
				const FTransform RA = ReferenceComponent(Ref, IA), RB = ReferenceComponent(Ref, IB);
				RestUpperAxis = RB.GetLocation() - RA.GetLocation();
				RestLowerAxis = ReferenceComponent(Ref, IC).GetLocation() - RB.GetLocation();
				RestUpper = RA.GetRotation();
				RestLower = RB.GetRotation();
				// With the arm outstretched, flexion brings the hand toward the front.
				OldNormal = FVector::CrossProduct(RestUpperAxis, *ReferenceForward).GetSafeNormal();
			}
			const FVector NewNormal = FVector::CrossProduct(Joint - A, End - Joint).GetSafeNormal();
			if (!OldNormal.IsNearlyZero() && !NewNormal.IsNearlyZero())
			{
				const auto Align = [&](const FVector& OldAxis, const FVector& NewAxis)
				{
					return FRotationMatrix::MakeFromXY(NewAxis, NewNormal).ToQuat()
						* FRotationMatrix::MakeFromXY(OldAxis, OldNormal).ToQuat().Inverse();
				};
				QA = Align(RestUpperAxis, Joint - A) * RestUpper;
				QB = Align(RestLowerAxis, End - Joint) * RestLower;
			}
			Local[IA].SetRotation((Basis[IP].GetRotation().Inverse() * QA).GetNormalized());
			Local[IB].SetRotation((QA.Inverse() * QB).GetNormalized());
			Local[IC].SetRotation((QB.Inverse() * Guide.EndRotation).GetNormalized());
			return true;
		}
	}

	namespace
	{
		FTransform ReferenceComponent(const FReferenceSkeleton& Ref, int32 Bone)
		{
			const auto& Reference = Ref.GetRefBonePose();
			FTransform At = Reference[Bone];
			for (int32 P = Ref.GetParentIndex(Bone); P != INDEX_NONE; P = Ref.GetParentIndex(P))
				At = At * Reference[P];
			return At;
		}

		FQuat ReferenceSole(const FReferenceSkeleton& Ref, bool bLeft)
		{
			const int32 FootIdx = Ref.FindBoneIndex(bLeft ? FName(TEXT("foot_l")) : FName(TEXT("foot_r")));
			const int32 BallIdx = Ref.FindBoneIndex(bLeft ? FName(TEXT("ball_l")) : FName(TEXT("ball_r")));
			if (FootIdx == INDEX_NONE || BallIdx == INDEX_NONE) return FQuat::Identity;
			const FTransform Foot = ReferenceComponent(Ref, FootIdx);
			const FVector Toe = ReferenceComponent(Ref, BallIdx).GetLocation() - Foot.GetLocation();
			const FVector Flat = FVector(Toe.X, Toe.Y, 0).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
			const FQuat Sole = FRotationMatrix::MakeFromXZ(Flat, FVector::UpVector).ToQuat();
			return Sole.Inverse() * Foot.GetRotation();
		}

		bool FitLegs(TArray<FTransform>& Local, const FReferenceSkeleton& Ref, const TArray<FTransform>& Basis,
			const FContact& Fit, const FTransform& Frame, const FTransform& MeshToWorld, const FVector& RearOrigin)
		{
			const auto Point = [&](const FVector& Chassis)
			{
				return MeshToWorld.InverseTransformPosition(Frame.TransformPosition(RearOrigin + Chassis));
			};
			const FQuat ParentToMesh = MeshToWorld.GetRotation().Inverse() * Frame.GetRotation();
			const auto Guide = [&](bool bLeft)
			{
				const double OutwardYaw = Fit.bFloorboard ? 0.0 : (bLeft ? -3.0 : 3.0);
				const double Pitch = Fit.bFloorboard ? 0.0 : -5.0;
				const FQuat Sole = ParentToMesh * FRotator(Pitch, OutwardYaw, 0).Quaternion();
				return FLimbGuide{ Point(bLeft ? Fit.LeftKnee : Mirror(Fit.LeftKnee)), Sole * ReferenceSole(Ref, bLeft) };
			};
			const FLimbGuide Left = Guide(true), Right = Guide(false);
			return Solve(Local, Ref, Basis, TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), Point(Fit.LeftFoot), Left)
				&& Solve(Local, Ref, Basis, TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), Point(Mirror(Fit.LeftFoot)), Right);
		}

		bool FitArms(TArray<FTransform>& Local, const FReferenceSkeleton& Ref, const TArray<FTransform>& Basis,
			const FContact& Fit, const FTransform& Frame, const FTransform& MeshToWorld, const FVector& RearOrigin,
			bool bKeepWristPositions)
		{
			// Recover the reference body's forward axis from its toes.
			const int32 Foot = Ref.FindBoneIndex(TEXT("foot_l")), Toe = Ref.FindBoneIndex(TEXT("ball_l"));
			if (Foot == INDEX_NONE || Toe == INDEX_NONE) return false;
			const FVector Front = ReferenceComponent(Ref, Toe).GetLocation() - ReferenceComponent(Ref, Foot).GetLocation();
			const FVector RefForward = FVector(Front.X, Front.Y, 0).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
			const auto FitArm = [&](bool bLeft)
			{
				const TCHAR* Hand = bLeft ? TEXT("hand_l") : TEXT("hand_r");
				const TCHAR* Upper = bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r");
				const int32 HandIndex = Ref.FindBoneIndex(Hand), UpperIndex = Ref.FindBoneIndex(Upper);
				if (!Basis.IsValidIndex(HandIndex) || !Basis.IsValidIndex(UpperIndex)) return false;
				const FVector Grip = bLeft ? Fit.LeftHand : Mirror(Fit.LeftHand);
				const FVector Target = bKeepWristPositions ? Basis[HandIndex].GetLocation()
					: MeshToWorld.InverseTransformPosition(Frame.TransformPosition(RearOrigin + Grip));
				// Elbows hang down and a little out, less flared on upright scooters.
				const double Out = (bLeft ? -1.0 : 1.0) * (Fit.bFloorboard ? 0.32 : 0.62);
				const FVector Bend = MeshToWorld.InverseTransformVectorNoScale(
					Frame.TransformVectorNoScale(FVector(0, Out, -1)));
				const FLimbGuide Guide{Basis[UpperIndex].GetLocation() + Bend, Basis[HandIndex].GetRotation()};
				return Solve(Local, Ref, Basis, Upper, bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"), Hand,
					Target, Guide, &RefForward);
			};
			return FitArm(true) && FitArm(false);
		}

		bool InstallPose(USkeletalMeshComponent& Body, TArray<FTransform>&& Local)
		{
			Body.SetAnimInstanceClass(UMFGrenobleMountedAnimInstance::StaticClass());
			auto* Mounted = ::Cast<UMFGrenobleMountedAnimInstance>(Body.GetAnimInstance());
			if (!Mounted) return false;
			Mounted->SetMountedPose(MoveTemp(Local));
			Body.TickAnimation(0.f, false);
			Body.RefreshBoneTransforms();
			return true;
		}

		void LogArms(USkeletalMeshComponent& Body, const FTransform& Frame)
		{
			if (!FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))) return;
			for (bool bLeft : {true, false})
			{
				const FVector A = Frame.InverseTransformPosition(Body.GetSocketLocation(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r")));
				const FVector B = Frame.InverseTransformPosition(Body.GetSocketLocation(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r")));
				const FVector C = Frame.InverseTransformPosition(Body.GetSocketLocation(bLeft ? TEXT("hand_l") : TEXT("hand_r")));
				const FVector Line = (C - A).GetSafeNormal();
				const FVector Bend = (B - A) - Line * FVector::DotProduct(B - A, Line);
				const double Flex = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
					FVector::DotProduct((B - A).GetSafeNormal(), (C - B).GetSafeNormal()), -1.0, 1.0)));
				UE_LOG(LogTemp, Display, TEXT("PilotArmPosture: %s %s drop=%.1fcm flex=%.1fdeg"),
					*Body.GetOwner()->GetClass()->GetName(), bLeft ? TEXT("left") : TEXT("right"), -Bend.Z, Flex);
			}
		}

		void LogLegs(USkeletalMeshComponent& Body, const FTransform& Frame, FName Chassis, bool bFloorboard)
		{
			const FVector Left = Frame.InverseTransformPosition(Body.GetSocketLocation(TEXT("calf_l")));
			const FVector Right = Frame.InverseTransformPosition(Body.GetSocketLocation(TEXT("calf_r")));
			const FReferenceSkeleton& Ref = Body.GetSkeletalMeshAsset()->GetRefSkeleton();
			const auto Angles = [&](bool bLeft)
			{
				const FQuat Ankle = Body.GetSocketTransform(bLeft ? FName(TEXT("foot_l")) : FName(TEXT("foot_r"))).GetRotation();
				const FQuat Sole = Frame.GetRotation().Inverse() * Ankle * ReferenceSole(Ref, bLeft).Inverse();
				return Sole.Rotator();
			};
			const FRotator L = Angles(true), R = Angles(false);
			UE_LOG(LogTemp, Display, TEXT("PilotLegPosture: %s %s knees-width=%.1fcm sole-yaw=%.1f/%.1f pitch=%.1f/%.1f roll=%.1f/%.1f"),
				*Chassis.ToString(), bFloorboard ? TEXT("floorboard") : TEXT("pegs"), FMath::Abs(Right.Y - Left.Y), L.Yaw, R.Yaw, L.Pitch, R.Pitch, L.Roll, R.Roll);
		}
	}

	bool RefineExistingPose(USkeletalMeshComponent& Body, const USceneComponent& Parent, FName BodyAsset)
	{
		if (!Body.GetSkeletalMeshAsset()) return false;
		const FContact Fit = ContactFor(BodyAsset);
		TArray<FTransform> Local = Body.GetBoneSpaceTransforms();
		const TArray<FTransform>& Basis = Body.GetComponentSpaceTransforms();
		const FReferenceSkeleton& Ref = Body.GetSkeletalMeshAsset()->GetRefSkeleton();
		if (!FitLegs(Local, Ref, Basis, Fit, Parent.GetComponentTransform(), Body.GetComponentTransform(), FVector::ZeroVector)
			|| !FitArms(Local, Ref, Basis, Fit, Parent.GetComponentTransform(), Body.GetComponentTransform(), FVector::ZeroVector, true))
			return false;
		if (!InstallPose(Body, MoveTemp(Local))) return false;
		LogArms(Body, Parent.GetComponentTransform());
		LogLegs(Body, Parent.GetComponentTransform(), BodyAsset, Fit.bFloorboard);
		return true;
	}
	FName AmbientPilot(int32 RosterIndex)
	{
		return FName(Cast[2 + FMath::Max(RosterIndex, 0) % 6].Id);
	}

	void ApplyCompactLOD(AActor* Pilot, bool bNear)
	{
		if (!IsValid(Pilot)) return;
		const int32 Level = bNear ? 1 : 3;
		if (ULODSyncComponent* Sync = Pilot->FindComponentByClass<ULODSyncComponent>()) Sync->ForcedLOD = Level;
	}

	void SetVisible(AActor* Pilot, bool bVisible)
	{
		if (!IsValid(Pilot)) return;
		Pilot->SetActorHiddenInGame(!bVisible);
		if (!bVisible) return;
		// Pooled parents change visibility recursively; keep the discarded Fab glove hidden.
		TInlineComponentArray<USkeletalMeshComponent*> Meshes(Pilot);
		for (USkeletalMeshComponent* Mesh : Meshes)
		{
			const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
			if (!Asset) continue;
			for (const FSkeletalMaterial& Slot : Asset->GetMaterials())
			{
				if (Slot.MaterialInterface && Slot.MaterialInterface->GetName().Contains(TEXT("WI_Custom_Gloves")))
					Mesh->SetVisibility(false, false);
			}
		}
	}

	AActor* Spawn(AActor& Owner, USceneComponent& Parent, FName BodyAsset, FName PilotId,
		const FVector& RearOrigin, bool bCompact)
	{
		const FRiderSpec* Spec = nullptr;
		for (const FRiderSpec& R : Cast)
			if (PilotId == R.Id) { Spec = &R; break; }
		UWorld* World = Owner.GetWorld();
		if (!Spec || !World) return nullptr;

		const auto Try = [&](const TCHAR* Root, bool bDressed) -> AActor*
		{
			const FString ClassPath = FString::Printf(TEXT("%s/%s/BP_%s.BP_%s_C"), Root, Spec->Stem, Spec->Stem, Spec->Stem);
			const FString ClipPath = FString::Printf(TEXT("%s/%s/%s.%s"), Root, Spec->ClipFolder, Spec->Clip, Spec->Clip);
			UClass* Cls = LoadClass<AActor>(nullptr, *ClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			UAnimSequence* Anim = LoadObject<UAnimSequence>(nullptr, *ClipPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Cls || !Anim || !Anim->GetSkeleton()) return nullptr;
			const FTransform Frame = Parent.GetComponentTransform();
			AActor* Pilot = World->SpawnActorDeferred<AActor>(Cls, Frame, &Owner, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Pilot) return nullptr;
			Pilot->SetActorEnableCollision(false);
			Pilot->SetActorHiddenInGame(true);
			Pilot->FinishSpawning(Frame);
			if (!Pilot->AttachToComponent(&Parent, FAttachmentTransformRules::SnapToTargetNotIncludingScale))
			{
				Pilot->Destroy();
				return nullptr;
			}
			Pilot->SetActorEnableCollision(false);
			TInlineComponentArray<UPrimitiveComponent*> Primitives(Pilot);
			for (UPrimitiveComponent* Mesh : Primitives)
			{
				Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Mesh->SetGenerateOverlapEvents(false);
				Mesh->SetLightingChannels(true, true, false);
				if (bCompact)
				{
					Mesh->SetCastShadow(false);
					Mesh->bAffectDistanceFieldLighting = false;
					Mesh->bAffectDynamicIndirectLighting = false;
				}
			}
			TInlineComponentArray<USkeletalMeshComponent*> Meshes(Pilot);
			USkeletalMeshComponent* Original = nullptr;
			bool bFace = false;
			bool bHasBoots = !Spec->bPersonal || bDressed;
			for (USkeletalMeshComponent* Mesh : Meshes)
			{
				const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
				if (!Asset) continue;
				bFace |= Asset->GetName().Contains(TEXT("FaceMesh"));
				if (Asset->GetName().Contains(TEXT("BodyMesh")) && Asset->GetSkeleton() == Anim->GetSkeleton())
					Original = Mesh;
				for (const FSkeletalMaterial& Slot : Asset->GetMaterials())
				{
					if (!Slot.MaterialInterface) continue;
					const FString Material = Slot.MaterialInterface->GetName();
					if (Material.Contains(TEXT("WI_Custom_Gloves")))
					{
						Mesh->SetVisibility(false, true);
						Mesh->SetHiddenInGame(true, true);
					}
				}
			}
			const FName Pelvis(TEXT("pelvis"));
			if (!Original || !bFace || Original->GetBoneIndex(Pelvis) == INDEX_NONE)
			{
				Pilot->Destroy();
				return nullptr;
			}
			Original->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			Original->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Original->PlayAnimation(Anim, false);
			Original->SetPosition(0.f, false);
			Original->TickAnimation(0.f, false);
			Original->RefreshBoneTransforms();
			Original->SetPlayRate(0.f);
			const FContact Fit = ContactFor(BodyAsset);
			const FRotator Yaw(0.f, -90.f, 0.f);
			const FVector HipBasis = Frame.InverseTransformPosition(Original->GetSocketLocation(Pelvis));
			const FVector Offset = RearOrigin + Fit.Seat - Yaw.RotateVector(HipBasis);
			if (Offset.ContainsNaN() || (Offset - RearOrigin).SizeSquared() > FMath::Square(250.f))
			{
				Pilot->Destroy();
				return nullptr;
			}
			Pilot->SetActorRelativeRotation(Yaw);
			Pilot->SetActorRelativeLocation(Offset);
			TArray<FTransform> Local = Original->GetBoneSpaceTransforms();
			const TArray<FTransform> Basis = Original->GetComponentSpaceTransforms();
			const FReferenceSkeleton& Ref = Original->GetSkeletalMeshAsset()->GetRefSkeleton();
			const bool bSolved = FitArms(Local, Ref, Basis, Fit, Frame, Original->GetComponentTransform(), RearOrigin, false)
				&& FitLegs(Local, Ref, Basis, Fit, Frame, Original->GetComponentTransform(), RearOrigin);
			if (!bSolved || !InstallPose(*Original, MoveTemp(Local)))
			{
				Pilot->Destroy();
				return nullptr;
			}
			LogArms(*Original, Frame);
			LogLegs(*Original, Frame, BodyAsset, Fit.bFloorboard);
			const auto Gap = [&](const TCHAR* Bone, const FVector& Target)
			{
				return FVector::Dist(Original->GetSocketLocation(FName(Bone)), Frame.TransformPosition(RearOrigin + Target));
			};
			UE_LOG(LogTemp, Display, TEXT("PilotMount: %s %s native fit wrist=%.1f/%.1f ankle=%.1f/%.1f compact=%d"),
				*PilotId.ToString(), *BodyAsset.ToString(), Gap(TEXT("hand_l"), Fit.LeftHand), Gap(TEXT("hand_r"), Mirror(Fit.LeftHand)),
				Gap(TEXT("foot_l"), Fit.LeftFoot), Gap(TEXT("foot_r"), Mirror(Fit.LeftFoot)), bCompact);
			for (USkeletalMeshComponent* Mesh : Meshes)
			{
				Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
				Mesh->bEnableUpdateRateOptimizations = true;
			}
			if (!bCompact)
				Garage38RidingGear::Install(Pilot, Original, PilotId == TEXT("vivy"), !bHasBoots);
			else
			{
				Pilot->SetActorTickEnabled(false);
				ApplyCompactLOD(Pilot, false);
			}
			Pilot->SetActorHiddenInGame(false);
			return Pilot;
		};
		if (Spec->bPersonal)
		{
			if (AActor* Dressed = Try(TEXT("/Game/MotorFighterz/Art/PilotesEquipeFab"), true)) return Dressed;
			return Try(TEXT("/Game/MotorFighterz/Art/PilotesAssembles"), false);
		}
		return Try(TEXT("/Game/MotorFighterz/Art/PilotesGrenoble"), false);
	}
}
