// Optional, calibrated rider preview. Never changes the menu/save's selected bike.
#include "MFDragRider.h"

#include "Animation/AnimSequence.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "MFTrickSystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MFGarage38RidingGear.inl"
#include "MFGrenoblePilotMount.h"

namespace Garage38Mount
{
	struct FFit
	{
		const TCHAR* Label;
		const TCHAR* BikeBody;
		const TCHAR* Model;
		const TCHAR* PoseFolder;
		const TCHAR* Clip;
		FVector Seat;
		FVector WristL;
		FVector WristR;
		FVector AnkleL;
		FVector AnkleR;
		float Yaw;
	};
	const FFit Vivy = {
		TEXT("Vivy"), TEXT("SM_Scooter38_Body"), TEXT("MH_Vivy_Garage38"),
		TEXT("Vivy"), TEXT("AS_Vivy_Stunt38_Fit"),
		FVector(14, 0, 83), FVector(77.7,-28,103.3), FVector(77.7,28,103.3),
		FVector(51,-13,38.2), FVector(51,13,38.2), -90.f
	};
	const FFit Djeff = {
		TEXT("Djeff Rei"), TEXT("SM_Beta38_Body"), TEXT("MH_DjeffRei_Garage38"),
		TEXT("DjeffRei"), TEXT("AS_DjeffRei_Beta38_Fit"),
		FVector(58,0,98.5), FVector(104,-36,109.5), FVector(104,36,109.5),
		FVector(56,-19,46.5), FVector(56,19,46.5), -90.f
	};
	static const TCHAR* AssetRoot = TEXT("/Game/MotorFighterz/Art/PilotesAssembles");
	static const FName Pelvis(TEXT("pelvis"));
}

void AMFDragRider::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetTaxiMetaPassenger(NAME_None);
	ClearGarage38MetaPilot();
	Super::EndPlay(EndPlayReason);
}

void AMFDragRider::ClearGarage38MetaPilot()
{
	if (IsValid(Garage38MetaPilot))
	{
		Garage38MetaPilot->Destroy();
	}
	Garage38MetaPilot = nullptr;
	StreetPilotId = NAME_None;
	RefreshGarage38PilotVisibility();
}

bool AMFDragRider::SetTaxiMetaPassenger(FName ClientId)
{
	const FName ChassisId = Body && Body->GetStaticMesh() ? Body->GetStaticMesh()->GetFName() : NAME_None;
	if (IsValid(TaxiMetaPassenger) && !ClientId.IsNone() && ClientId == TaxiPassengerId && ChassisId == TaxiPassengerChassis)
		return true;
	if (IsValid(TaxiMetaPassenger)) TaxiMetaPassenger->Destroy();
	TaxiMetaPassenger = nullptr;
	TaxiPassengerId = ClientId;
	TaxiPassengerChassis = ChassisId;
	if (ClientId.IsNone() || ChassisId.IsNone() || !Chassis) return false;
	TaxiMetaPassenger = MFGrenoblePilotMount::Spawn(*this,*Chassis,ChassisId,ClientId,FVector::ZeroVector,false,MFGrenoblePilotMount::ERole::TaxiPassenger);
	if (IsValid(TaxiMetaPassenger)) MFGrenoblePilotMount::SetVisible(TaxiMetaPassenger,!IsHidden() && bRiderShown);
	return IsValid(TaxiMetaPassenger);
}

void AMFDragRider::RefreshGarage38PilotVisibility()
{
	if (IsValid(TaxiMetaPassenger)) MFGrenoblePilotMount::SetVisible(TaxiMetaPassenger,bRiderShown && !IsHidden());
	if (!RiderMesh) return;
	// Keep the native rider in wheelies/tricks, not the legacy static rider.
	const bool bShowMeta = IsValid(Garage38MetaPilot) && bRiderShown && !IsHidden();
	if (IsValid(Garage38MetaPilot)) Garage38MetaPilot->SetActorHiddenInGame(!bShowMeta);
	RiderMesh->SetVisibility(bRiderShown && !bShowMeta);
	RiderMesh->SetHiddenInGame(bShowMeta, true);
}

bool AMFDragRider::TryGarage38MetaPilot(bool bVivy)
{
	using namespace Garage38Mount;
	const FName Requested(bVivy ? TEXT("vivy") : TEXT("djeff-rei"));
	if (StreetPilotId == Requested && IsValid(Garage38MetaPilot)) return true;
	const FFit& Fit = bVivy ? Vivy : Djeff;
	if (!GetWorld() || !Chassis || !Body || !Body->GetStaticMesh()
		|| Body->GetStaticMesh()->GetFName() != FName(Fit.BikeBody))
	{
		UE_LOG(LogTemp, Display, TEXT("Garage38 MetaPilot: %s has no calibrated fit on this bike"), Fit.Label);
		return false;
	}
	const auto TryMount = [&](const TCHAR* Root, bool bNativeGear)
	{
		const FString ClassPath = FString::Printf(TEXT("%s/%s/BP_%s.BP_%s_C"), Root, Fit.Model, Fit.Model, Fit.Model);
		const FString ClipPath = FString::Printf(TEXT("%s/MotoPoses/%s/%s.%s"), Root, Fit.PoseFolder, Fit.Clip, Fit.Clip);
		UClass* PilotClass = LoadClass<AActor>(nullptr, *ClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UAnimSequence* Anim = LoadObject<UAnimSequence>(nullptr, *ClipPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!PilotClass || !Anim || !Anim->GetSkeleton() || Anim->GetPlayLength() < 0.02f)
		{
			if (!bNativeGear)
				UE_LOG(LogTemp, Warning, TEXT("Garage38 MetaPilot: %s calibrated model/clip unavailable"), Fit.Label);
			return false;
		}

		const FTransform ChassisAt = Chassis->GetComponentTransform();
		AActor* Pilot = GetWorld()->SpawnActorDeferred<AActor>(PilotClass, ChassisAt, this, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Pilot) return false;
		Pilot->SetActorHiddenInGame(true);
		Pilot->SetActorEnableCollision(false);
		Pilot->FinishSpawning(ChassisAt);
		if (!IsValid(Pilot) || !Pilot->AttachToComponent(Chassis, FAttachmentTransformRules::SnapToTargetNotIncludingScale))
		{
			if (IsValid(Pilot)) Pilot->Destroy();
			return false;
		}
		Pilot->SetActorHiddenInGame(true);
		Pilot->SetActorEnableCollision(false);
		TInlineComponentArray<UPrimitiveComponent*> Primitives;
		Pilot->GetComponents(Primitives);
		for (UPrimitiveComponent* Mesh : Primitives)
		{
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetGenerateOverlapEvents(false);
			Mesh->SetLightingChannels(true, true, false);
		}

		TInlineComponentArray<USkeletalMeshComponent*> Meshes;
		Pilot->GetComponents(Meshes);
		USkeletalMeshComponent* PilotBody = nullptr;
		bool bHasFace = false;
		bool bFabBoots = false;
		bool bFabGlovesHidden = false;
		for (USkeletalMeshComponent* Mesh : Meshes)
		{
			const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
			if (!Asset) continue;
			if (Asset->GetName().Contains(TEXT("FaceMesh"))) bHasFace = true;
			if (bNativeGear)
			{
				bool bStretchingGloves = false;
				for (const FSkeletalMaterial& Slot : Asset->GetMaterials())
				{
					if (!Slot.MaterialInterface) continue;
					const FString MaterialName = Slot.MaterialInterface->GetName();
					bFabBoots |= MaterialName.Contains(TEXT("WI_OA_Boots"));
					bStretchingGloves |= MaterialName.Contains(TEXT("WI_Custom_Gloves"));
				}
				if (bStretchingGloves)
				{
					// The Fab glove import stretches in the mounted pose. Do not layer it over the
					// verified fallback, but retain the native boots and their body mask.
					Mesh->SetVisibility(false, true);
					Mesh->SetHiddenInGame(true, true);
					bFabGlovesHidden = true;
				}
			}
			if (Asset->GetName().Contains(TEXT("BodyMesh")) && Asset->GetSkeleton() == Anim->GetSkeleton()
				&& Mesh->GetBoneIndex(Pelvis) != INDEX_NONE)
			{
				PilotBody = Mesh;
			}
		}
		if (!PilotBody || !bHasFace || (bNativeGear && (!bFabBoots || !bFabGlovesHidden)))
		{
			UE_LOG(LogTemp, Warning, TEXT("Garage38 MetaPilot: no compatible body and face for %s"), Fit.Label);
			Pilot->Destroy();
			return false;
		}

		PilotBody->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		PilotBody->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		PilotBody->PlayAnimation(Anim, true);
		PilotBody->SetPosition(0.f, false);
		PilotBody->TickAnimation(0.f, false);
		PilotBody->RefreshBoneTransforms();
		const FTransform InChassis = Chassis->GetComponentTransform();
		const FVector LocalHip = InChassis.InverseTransformPosition(PilotBody->GetSocketLocation(Pelvis));
		const FRotator FitRotation(0.f, Fit.Yaw, 0.f);
		const FVector Offset = Fit.Seat - FitRotation.RotateVector(LocalHip);
		if (Offset.ContainsNaN() || Offset.SizeSquared() > FMath::Square(250.f))
		{
			Pilot->Destroy();
			return false;
		}
		Pilot->SetActorRelativeRotation(FitRotation);
		Pilot->SetActorRelativeLocation(Offset);

		const auto Gap = [&](const TCHAR* Bone, const FVector& Target)
		{
			FName Name(Bone);
			if (PilotBody->GetBoneIndex(Name) == INDEX_NONE) return 10000.0;
			const FVector Position = InChassis.InverseTransformPosition(PilotBody->GetSocketLocation(Name));
			return FVector::Dist(Position, Target);
		};
		const double Wrist = FMath::Max(Gap(TEXT("hand_l"), Fit.WristL), Gap(TEXT("hand_r"), Fit.WristR));
		const double Ankle = FMath::Max(Gap(TEXT("foot_l"), Fit.AnkleL), Gap(TEXT("foot_r"), Fit.AnkleR));
		const double Hip = Gap(TEXT("pelvis"), Fit.Seat);
		const bool bFitPass = FMath::IsFinite(Wrist) && FMath::IsFinite(Ankle) && FMath::IsFinite(Hip)
			&& Wrist <= 8.0 && Ankle <= 6.0 && Hip <= 3.0;
		UE_LOG(LogTemp, Display, TEXT("Garage38 MetaPilot: %s %s | pelvis %.2f wrist %.2f ankle %.2f cm"),
			Fit.Label, bFitPass ? TEXT("PASS") : TEXT("fallback"), Hip, Wrist, Ankle);
		if (!bFitPass)
		{
			Pilot->Destroy();
			return false;
		}
		MFGrenoblePilotMount::RefineExistingPose(*PilotBody, *Chassis, Body->GetStaticMesh()->GetFName());
		if (!Garage38RidingGear::Install(Pilot, PilotBody, bVivy, !bNativeGear))
		{
			UE_LOG(LogTemp, Warning, TEXT("Garage38 MetaPilot: %s riding gear fit unavailable"), Fit.Label);
			Pilot->Destroy();
			return false;
		}
		UE_LOG(LogTemp, Display, TEXT("Garage38 pilot gear: %s %s"), Fit.Label,
			bNativeGear ? TEXT("Fab boots fitted, procedural gloves retained") : TEXT("procedural fallback"));
		ClearGarage38MetaPilot();
		Garage38MetaPilot = Pilot;
		StreetPilotId = bVivy ? TEXT("vivy") : TEXT("djeff-rei");
		RefreshGarage38PilotVisibility();
		return true;
	};

	// Only prefer a native dressed assembly paired with its own verified riding clip.
	// Keep the previous clothing and fit as a complete fallback, never layered together.
	if (!FParse::Param(FCommandLine::Get(), TEXT("Garage38LegacyGear"))
		&& TryMount(TEXT("/Game/MotorFighterz/Art/PilotesEquipeFab"), true)) return true;
	return TryMount(Garage38Mount::AssetRoot, false);
}

bool AMFDragRider::TryGaragePilot(FName PilotId)
{
	if (!GetWorld() || !Chassis || !Body || !Body->GetStaticMesh()) return false;
	if (PilotId.IsNone()) PilotId = TEXT("djeff-rei");
	if (PilotId == StreetPilotId && IsValid(Garage38MetaPilot)) return true;
	const FName BodyAsset = Body->GetStaticMesh()->GetFName();
	if (PilotId == TEXT("djeff-rei") && BodyAsset == TEXT("SM_Beta38_Body") && TryGarage38MetaPilot(false)) return true;
	if (PilotId == TEXT("vivy") && BodyAsset == TEXT("SM_Scooter38_Body") && TryGarage38MetaPilot(true)) return true;
	AActor* NewPilot = MFGrenoblePilotMount::Spawn(*this, *Chassis, BodyAsset, PilotId, FVector::ZeroVector, false);
	if (!NewPilot) return false;
	ClearGarage38MetaPilot();
	Garage38MetaPilot = NewPilot;
	StreetPilotId = PilotId;
	RefreshGarage38PilotVisibility();
	return true;
}
