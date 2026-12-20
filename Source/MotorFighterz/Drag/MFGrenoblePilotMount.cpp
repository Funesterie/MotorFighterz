#include "MFGrenoblePilotMount.h"
#include "MFGrenobleMountedAnimInstance.h"
#include "MFTrickSystem.h"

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
			bool bNaturalWrist = false;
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
			const FQuat WristRotation = Guide.bNaturalWrist
				? QB * RestLower.Inverse() * ReferenceComponent(Ref, IC).GetRotation()
				: Guide.EndRotation;
			Local[IC].SetRotation((QB.Inverse() * WristRotation).GetNormalized());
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
		const FVector& RearOrigin, bool bCompact, ERole Role)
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
			FContact Fit = ContactFor(BodyAsset);
			const FRotator Yaw(0.f, -90.f, 0.f);
			if (Role == ERole::TaxiWaiting)
			{
				const FReferenceSkeleton& Ref=Original->GetSkeletalMeshAsset()->GetRefSkeleton();
				const int32 Foot=Ref.FindBoneIndex(TEXT("foot_l")), Toe=Ref.FindBoneIndex(TEXT("ball_l"));
				if (Foot==INDEX_NONE || Toe==INDEX_NONE) { Pilot->Destroy(); return nullptr; }
				TArray<FTransform> Local=Ref.GetRefBonePose();
				TArray<FTransform> Basis;
				Basis.SetNumUninitialized(Local.Num());
				for (int32 I=0; I<Local.Num(); ++I)
				{
					const int32 P=Ref.GetParentIndex(I);
					Basis[I]=P==INDEX_NONE?Local[I]:Local[I]*Basis[P];
				}
				const FVector Forward=(Basis[Toe].GetLocation()-Basis[Foot].GetLocation()).GetSafeNormal2D();
				for (const bool bLeft : {true,false})
				{
					const TCHAR* A=bLeft?TEXT("upperarm_l"):TEXT("upperarm_r");
					const TCHAR* B=bLeft?TEXT("lowerarm_l"):TEXT("lowerarm_r");
					const TCHAR* C=bLeft?TEXT("hand_l"):TEXT("hand_r");
					const int32 IA=Ref.FindBoneIndex(A), IC=Ref.FindBoneIndex(C);
					if (IA==INDEX_NONE || IC==INDEX_NONE) { Pilot->Destroy(); return nullptr; }
					const FVector Shoulder=Basis[IA].GetLocation();
					const FVector Side=(Basis[IC].GetLocation()-Shoulder).GetSafeNormal2D();
					const FVector Hand=Shoulder+Side*(bLeft?10:29)+Forward*(bLeft?5:21)+FVector(0,0,bLeft?-51:20);
					const FVector Elbow=Shoulder+Side*24-Forward*12+FVector(0,0,-15);
					const FQuat Wrist=FQuat::FindBetweenNormals(Side,(Hand-Shoulder).GetSafeNormal())*Basis[IC].GetRotation();
					if (!Solve(Local,Ref,Basis,A,B,C,Hand,{Elbow,Wrist},&Forward)) { Pilot->Destroy(); return nullptr; }
				}
				Pilot->SetActorRelativeRotation(Yaw);
				const FTransform BodyFrame=Original->GetComponentTransform();
				const FVector Ball=Frame.InverseTransformPosition(BodyFrame.TransformPosition(Basis[Toe].GetLocation()));
				Pilot->SetActorRelativeLocation(FVector(0,0,4-Ball.Z));
				if (!InstallPose(*Original,MoveTemp(Local))) { Pilot->Destroy(); return nullptr; }
				Pilot->SetActorHiddenInGame(false);
				UE_LOG(LogTemp,Display,TEXT("Taxi MetaHuman: waiting pilot=%s face=1"),*PilotId.ToString());
				return Pilot;
			}
			if (Role == ERole::TaxiPassenger)
			{
				// Rear cushion uses chassis coordinates; feet and hands shift with the pillion, never with the driver mesh.
				Fit.Seat += FVector(Fit.bFloorboard ? -28 : -32,0,6);
				Fit.LeftHand = Fit.Seat + FVector(16,-23,10);
				Fit.LeftFoot = Fit.Seat + FVector(15,Fit.bFloorboard?-20:-25,Fit.bFloorboard?-42:-52);
				Fit.LeftKnee = Fit.Seat + FVector(24,-23,-13);
			}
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
			if (!bCompact && Role == ERole::Pilot)
				Garage38RidingGear::Install(Pilot, Original, PilotId == TEXT("vivy"), !bHasBoots);
			if (Role == ERole::TaxiPassenger)
				UE_LOG(LogTemp,Display,TEXT("Taxi MetaHuman: aboard pilot=%s chassis=%s face=1"),*PilotId.ToString(),*BodyAsset.ToString());
			if (bCompact)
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

	bool ApplyTrickPose(AActor& Pilot, const USceneComponent& Chassis, FName BodyAsset, EMFRiderPose Pose)
	{
		TInlineComponentArray<USkeletalMeshComponent*> Meshes(&Pilot);
		for (USkeletalMeshComponent* Body : Meshes)
		{
			auto* Mounted = ::Cast<UMFGrenobleMountedAnimInstance>(Body->GetAnimInstance());
			if (!Mounted || !Body->GetSkeletalMeshAsset()) continue;
			TArray<FTransform> Local = Mounted->CopyMountedPose();
			const FReferenceSkeleton& Ref = Body->GetSkeletalMeshAsset()->GetRefSkeleton();
			if (Local.Num() != Ref.GetNum()) continue;
			if (Pose == EMFRiderPose::Ride)
			{
				Mounted->BlendMountedPose(MoveTemp(Local));
				return true;
			}
			const int32 Hip = Ref.FindBoneIndex(TEXT("pelvis"));
			if (Hip <= 0) continue;
			TArray<FTransform> Basis;
			Basis.SetNumUninitialized(Local.Num());
			const auto Gather = [&]()
			{
				for (int32 I = 0; I < Local.Num(); ++I)
				{
					const int32 Parent = Ref.GetParentIndex(I);
					Basis[I] = Parent == INDEX_NONE ? Local[I] : Local[I] * Basis[Parent];
				}
			};
			Gather();
			const FContact Fit = ContactFor(BodyAsset);
			const FTransform Frame = Chassis.GetComponentTransform(), Mesh = Body->GetComponentTransform();
			const FQuat ToMesh = Mesh.GetRotation().Inverse() * Frame.GetRotation();
			const auto Point = [&](FVector P) { return Mesh.InverseTransformPosition(Frame.TransformPosition(P)); };
			const auto OnBike = [&](FVector P) { return Frame.InverseTransformPosition(Mesh.TransformPosition(P)); };
			const auto Pos = [&](const TCHAR* Name, FVector Fallback)
			{
				const int32 I = Ref.FindBoneIndex(Name);
				return Basis.IsValidIndex(I) ? OnBike(Basis[I].GetLocation()) : Fallback;
			};
			const FVector HipAt = OnBike(Basis[Hip].GetLocation());
			const FVector WristL = Pos(TEXT("hand_l"), Fit.LeftHand), WristR = Pos(TEXT("hand_r"), Mirror(Fit.LeftHand));
			const FVector FootL = Pos(TEXT("foot_l"), Fit.LeftFoot), FootR = Pos(TEXT("foot_r"), Mirror(Fit.LeftFoot));
			const FVector ShoulderL = Pos(TEXT("upperarm_l"), HipAt + FVector(0,-18,45));
			const FVector ShoulderR = Pos(TEXT("upperarm_r"), HipAt + FVector(0,18,45));
			const auto Limb = [&](const TCHAR* A, const TCHAR* B, const TCHAR* C)
			{
				return FVector::Dist(Pos(A,HipAt), Pos(B,HipAt)) + FVector::Dist(Pos(B,HipAt), Pos(C,HipAt));
			};
			const double Leg = FMath::Clamp(Limb(TEXT("thigh_l"),TEXT("calf_l"),TEXT("foot_l")), 66.0, 112.0);
			FVector NewHip = HipAt, HandL = WristL, HandR = WristR, AnkleL = FootL, AnkleR = FootR;
			FVector FootHintL = Fit.LeftKnee, FootHintR = Mirror(Fit.LeftKnee);
			FRotator Tip = FRotator::ZeroRotator;
			bool bHands = false, bFeet = false, bStraightTorso = false;
			double SolePitch = 0;
			switch (Pose)
			{
			case EMFRiderPose::ReverseSeat:
				bHands = bFeet = bStraightTorso = true;
				Tip.Yaw = 180;
				NewHip = Fit.Seat + FVector(-8,0,3);
				HandL = NewHip + FVector(-25,18,0); HandR = Mirror(HandL);
				AnkleL = NewHip + FVector(-17,25,-49); AnkleR = Mirror(AnkleL);
				FootHintL = NewHip + FVector(-36,22,-18); FootHintR = Mirror(FootHintL);
				break;
			case EMFRiderPose::NoHands:
				bHands = true;
				HandL = ShoulderL + FVector(3,-46,-22);
				HandR = ShoulderR + FVector(3,46,-22);
				break;
			case EMFRiderPose::NoFooter:
				bFeet = true;
				AnkleL = FootL + FVector(-8,-32,23);
				AnkleR = FootR + FVector(-8,32,23);
				FootHintL = HipAt + FVector(33,-26,-13);
				FootHintR = HipAt + FVector(33,26,-13);
				SolePitch = -14;
				break;
			case EMFRiderPose::SeatStand:
				bHands = bFeet = bStraightTorso = true;
				AnkleL = Fit.Seat + FVector(-9,-7,7);
				AnkleR = Fit.Seat + FVector(8,7,9);
				NewHip = Fit.Seat + FVector(-5,0,Leg*.92);
				HandL = ShoulderL + (NewHip - HipAt) + FVector(12,-36,-13);
				HandR = ShoulderR + (NewHip - HipAt) + FVector(12,36,-13);
				FootHintL = NewHip + FVector(25,-12,-30);
				FootHintR = NewHip + FVector(25,12,-30);
				break;
			case EMFRiderPose::KneeBar:
			{
				bHands = bFeet = bStraightTorso = true;
				const FVector Crown(Fit.LeftHand.X - 10, 0, Fit.LeftHand.Z + 8);
				NewHip = Crown + FVector(-Leg*.39,0,Leg*.36);
				// Ankles tuck behind the handlebar; the knees use its underside as guides.
				FootHintL = Crown + FVector(0,-11,0); FootHintR = Mirror(FootHintL);
				AnkleL = Crown + FVector(-35,-12,-25); AnkleR = Mirror(AnkleL);
				SolePitch = -25;
				Tip.Pitch = -10;
				break;
			}
			case EMFRiderPose::Highchair:
				bHands = bFeet = true;
				AnkleL = Fit.LeftHand + FVector(23,12,16); AnkleR = Mirror(AnkleL);
				FootHintL = Fit.LeftHand + FVector(-19,16,19); FootHintR = Mirror(FootHintL);
				Tip.Pitch = 12;
				SolePitch = 16;
				break;
			case EMFRiderPose::HeelClicker:
				bHands = bFeet = true;
				AnkleL = Fit.LeftHand + FVector(4,23,52); AnkleR = Mirror(AnkleL);
				FootHintL = Fit.LeftHand + FVector(-19,-8,32); FootHintR = Mirror(FootHintL);
				SolePitch = 15;
				break;
			case EMFRiderPose::CanCan:
			case EMFRiderPose::NacNac:
				bFeet = true;
				if (Pose == EMFRiderPose::CanCan) { AnkleR = FootL + FVector(23,-36,38); FootHintR = HipAt + FVector(30,-15,5); }
				else { AnkleL = FootR + FVector(-41,24,49); FootHintL = HipAt + FVector(-17,42,-8); }
				break;
			case EMFRiderPose::Superman:
			case EMFRiderPose::RockSolid:
				bHands = bFeet = bStraightTorso = true;
				NewHip = HipAt + FVector(-37,0,29);
				Tip.Pitch = -58;
				AnkleL = NewHip + FVector(-Leg*.92,-18,-15); AnkleR = Mirror(AnkleL);
				FootHintL = NewHip + FVector(-40,-20,-22); FootHintR = Mirror(FootHintL);
				SolePitch = -55;
				if (Pose == EMFRiderPose::RockSolid)
				{
					HandL = WristL + FVector(-22,-29,22); HandR = WristR + FVector(-22,29,22);
				}
				break;
			default: continue;
			}
			if (bStraightTorso)
			{
				const auto& Reference = Ref.GetRefBonePose();
				for (const TCHAR* Bone : {TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05")})
				{
					const int32 I = Ref.FindBoneIndex(Bone);
					if (Local.IsValidIndex(I)) Local[I].SetRotation(FQuat::Slerp(Local[I].GetRotation(), Reference[I].GetRotation(), .85));
				}
			}
			const FTransform HipParent = Basis[Ref.GetParentIndex(Hip)];
			FTransform HipGoal = Basis[Hip];
			HipGoal.SetLocation(Point(NewHip));
			HipGoal.SetRotation((ToMesh * Tip.Quaternion() * ToMesh.Inverse() * HipGoal.GetRotation()).GetNormalized());
			Local[Hip] = HipGoal.GetRelativeTransform(HipParent);
			Gather();
			const int32 RefFoot = Ref.FindBoneIndex(TEXT("foot_l")), RefToe = Ref.FindBoneIndex(TEXT("ball_l"));
			if (RefFoot == INDEX_NONE || RefToe == INDEX_NONE) continue;
			const FVector ToeAxis = ReferenceComponent(Ref, RefToe).GetLocation() - ReferenceComponent(Ref, RefFoot).GetLocation();
			const FVector RefForward = FVector(ToeAxis.X,ToeAxis.Y,0).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
			const auto Arm = [&](bool bLeft)
			{
				const TCHAR* A=bLeft?TEXT("upperarm_l"):TEXT("upperarm_r");
				const TCHAR* B=bLeft?TEXT("lowerarm_l"):TEXT("lowerarm_r");
				const TCHAR* C=bLeft?TEXT("hand_l"):TEXT("hand_r");
				const int32 Upper=Ref.FindBoneIndex(A), End=Ref.FindBoneIndex(C);
				if (!Basis.IsValidIndex(Upper) || !Basis.IsValidIndex(End)) return false;
				const bool bReverse=Pose==EMFRiderPose::ReverseSeat;
				// Turn the elbow guide with the rider, not the bike. Otherwise the reverse arms fold inwards.
				const FVector LocalBend=bReverse ? FVector(.40,bLeft?.42:-.42,-1) : FVector(-.13,bLeft?-.45:.45,-1);
				const FVector Hint=Basis[Upper].GetLocation()+ToMesh.RotateVector(LocalBend);
				const FQuat Hand=Basis[End].GetRotation();
				return Solve(Local,Ref,Basis,A,B,C,Point(bLeft?HandL:HandR),{Hint,Hand,bReverse},&RefForward);
			};
			const auto Foot = [&](bool bLeft)
			{
				const TCHAR* A=bLeft?TEXT("thigh_l"):TEXT("thigh_r");
				const TCHAR* B=bLeft?TEXT("calf_l"):TEXT("calf_r");
				const TCHAR* C=bLeft?TEXT("foot_l"):TEXT("foot_r");
				const FQuat Sole=ToMesh*FRotator(SolePitch,Tip.Yaw+(bLeft?-6:6),0).Quaternion()*ReferenceSole(Ref,bLeft);
				return Solve(Local,Ref,Basis,A,B,C,Point(bLeft?AnkleL:AnkleR),
					{Point(bLeft?FootHintL:FootHintR),Sole});
			};
			if ((bHands && (!Arm(true) || !Arm(false))) || (bFeet && (!Foot(true) || !Foot(false)))) continue;
			if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleStuntPoseQA")))
			{
				Gather();
				const FVector HL=Pos(TEXT("hand_l"),WristL), HR=Pos(TEXT("hand_r"),WristR);
				const FVector FL=Pos(TEXT("foot_l"),FootL), FR=Pos(TEXT("foot_r"),FootR);
				const FVector KL=Pos(TEXT("calf_l"),Fit.LeftKnee), KR=Pos(TEXT("calf_r"),Mirror(Fit.LeftKnee));
				const double Hands=FMath::Min(FVector::Dist(HL,WristL),FVector::Dist(HR,WristR));
				const double Feet=FMath::Min(FVector::Dist(FL,FootL),FVector::Dist(FR,FootR));
				const double Seat=FMath::Max(FVector::Dist(FL,AnkleL),FVector::Dist(FR,AnkleR));
				const double Knees=FMath::Max(FVector::Dist(KL,FootHintL),FVector::Dist(KR,FootHintR));
				const bool bPass=!HL.ContainsNaN()&&!HR.ContainsNaN()&&!FL.ContainsNaN()&&!FR.ContainsNaN()
					&& (Pose!=EMFRiderPose::NoHands || Hands>23)
					&& (Pose!=EMFRiderPose::NoFooter || Feet>21)
					&& (Pose!=EMFRiderPose::SeatStand || Seat<5)
					&& (Pose!=EMFRiderPose::KneeBar || Knees<24)
					&& (Pose!=EMFRiderPose::ReverseSeat || (FL.Y>14 && FR.Y<-14 && HL.Y>13 && HR.Y<-13
						&& Pos(TEXT("lowerarm_l"),HipAt).Y>7 && Pos(TEXT("lowerarm_r"),HipAt).Y<-7));
				UE_LOG(LogTemp,Display,TEXT("Grenoble stunt pose %d %s %s hands=%.1f feet=%.1f target=%.1f knees=%.1f"),
					int32(Pose),*BodyAsset.ToString(),bPass?TEXT("PASS"):TEXT("FAIL"),Hands,Feet,Seat,Knees);
			}
			Mounted->BlendMountedPose(MoveTemp(Local));
			return true;
		}
		return false;
	}

}
