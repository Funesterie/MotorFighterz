// Grenoble's named opponents, not the generic ambient motorcycle traffic.
#include "MFDragRider.h"
#include "MFGrenoblePilotMount.h"

#include "Animation/AnimSequence.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace MFStreetPilot
{
	struct FContacts
	{
		const TCHAR* Body;
		FVector Seat;
		FVector LeftGrip;
		FVector RightGrip;
		FVector LeftPeg;
		FVector RightPeg;
	};
	const FContacts Beta = { TEXT("SM_Beta38_Body"), {58,0,98.5}, {104,-36,109.5}, {104,36,109.5}, {56,-19,46.5}, {56,19,46.5} };
	// Contact points are chassis-local centimeters, ankle targets above the footboard.
	const FContacts Honda = { TEXT("SM_ScooterOrange_Body"), {14,0,78.5}, {76.5,-28.9,102}, {76.5,28.9,102}, {51,-13,38.2}, {51,13,38.2} };

	struct FEntry { const TCHAR* Id; const TCHAR* Name; const FContacts* Contacts; double SeatForwardCm; };
	const FEntry Cast[] = {
		{ TEXT("kenzo"), TEXT("Kenzo"), &Beta, 2 }, { TEXT("mila"), TEXT("Mila"), &Beta, 0 },
		{ TEXT("sacha"), TEXT("Sacha"), &Beta, -2 }, { TEXT("nours"), TEXT("Nours"), &Beta, -3 },
		{ TEXT("lina"), TEXT("Lina"), &Honda, 0 }, { TEXT("tibo"), TEXT("Tibo"), &Beta, 1 },
	};
	const FName Pelvis(TEXT("pelvis"));
}

void AMFDragRider::SetActorHiddenInGame(bool bNewHidden)
{
	Super::SetActorHiddenInGame(bNewHidden);
	RefreshGarage38PilotVisibility();
}

void AMFDragRider::ResetGrenobleStreetPilot()
{
	if (!StreetPilotId.IsNone()) ClearGarage38MetaPilot();
}

bool AMFDragRider::TryGrenobleStreetPilot(FName PilotId)
{
	using namespace MFStreetPilot;
	ResetGrenobleStreetPilot();
	if (!GetWorld() || !Chassis || !Body || !Body->GetStaticMesh()
		|| FParse::Param(FCommandLine::Get(), TEXT("GrenobleClassicRiders"))) return false;

	const FEntry* Entry = nullptr;
	for (const FEntry& Candidate : MFStreetPilot::Cast)
	{
		if (PilotId == FName(Candidate.Id)) { Entry = &Candidate; break; }
	}
	if (!Entry || Body->GetStaticMesh()->GetFName() != FName(Entry->Contacts->Body)) return TryGaragePilot(PilotId);

	const FString Stem = FString::Printf(TEXT("MH_%s_Grenoble"), Entry->Name);
	const FString AssetRoot = TEXT("/Game/MotorFighterz/Art/PilotesGrenoble");
	const FString ClassName = FString::Printf(TEXT("%s/%s/BP_%s.BP_%s_C"), *AssetRoot, *Stem, *Stem, *Stem);
	const FString Clip = FString::Printf(TEXT("AS_%s_Grenoble_Fit"), Entry->Name);
	const FString ClipName = FString::Printf(TEXT("%s/MotoPoses/%s.%s"), *AssetRoot, *Clip, *Clip);
	UClass* PilotClass = LoadClass<AActor>(nullptr, *ClassName, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UAnimSequence* Anim = LoadObject<UAnimSequence>(nullptr, *ClipName, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!PilotClass || !Anim || !Anim->GetSkeleton() || Anim->GetPlayLength() < 0.02f)
	{
		UE_LOG(LogTemp, Display, TEXT("Grenoble street pilot: %s fallback, model=%d clip=%d"), Entry->Name, !!PilotClass, !!Anim);
		return false;
	}
	ClearGarage38MetaPilot();
	const FTransform Frame = Chassis->GetComponentTransform();
	AActor* Pilot = GetWorld()->SpawnActorDeferred<AActor>(PilotClass, Frame, this, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Pilot) return false;
	Pilot->SetActorHiddenInGame(true);
	Pilot->SetActorEnableCollision(false);
	Pilot->FinishSpawning(Frame);
	if (!IsValid(Pilot) || !Pilot->AttachToComponent(Chassis, FAttachmentTransformRules::SnapToTargetNotIncludingScale))
	{
		if (IsValid(Pilot)) Pilot->Destroy();
		return false;
	}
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
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
		if (!Asset) continue;
		bHasFace |= Asset->GetName().Contains(TEXT("FaceMesh"));
		if (Asset->GetName().Contains(TEXT("BodyMesh")) && Asset->GetSkeleton() == Anim->GetSkeleton()
			&& Mesh->GetBoneIndex(Pelvis) != INDEX_NONE)
		{
			PilotBody = Mesh;
		}
	}
	if (!PilotBody || !bHasFace)
	{
		Pilot->Destroy();
		UE_LOG(LogTemp, Warning, TEXT("Grenoble street pilot: %s fallback, incompatible body or face"), Entry->Name);
		return false;
	}
	PilotBody->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	PilotBody->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	PilotBody->PlayAnimation(Anim, true);
	PilotBody->SetPosition(0.f, false);
	PilotBody->TickAnimation(0.f, false);
	PilotBody->RefreshBoneTransforms();

	const FContacts& Fit = *Entry->Contacts;
	const FRotator Rotation(0.f, -90.f, 0.f);
	const FVector LocalHip = Frame.InverseTransformPosition(PilotBody->GetSocketLocation(Pelvis));
	const FVector Seat = Fit.Seat + FVector(Entry->SeatForwardCm, 0, 0);
	const FVector Offset = Seat - Rotation.RotateVector(LocalHip);
	if (Offset.ContainsNaN() || Offset.SizeSquared() > FMath::Square(250.f))
	{
		Pilot->Destroy();
		return false;
	}
	Pilot->SetActorRelativeRotation(Rotation);
	Pilot->SetActorRelativeLocation(Offset);
	const auto Gap = [&](const TCHAR* Bone, const FVector& Target)
	{
		const FName Name(Bone);
		return PilotBody->GetBoneIndex(Name) == INDEX_NONE ? 1e4
			: FVector::Dist(Frame.InverseTransformPosition(PilotBody->GetSocketLocation(Name)), Target);
	};
	const double Wrist = FMath::Max(Gap(TEXT("hand_l"), Fit.LeftGrip), Gap(TEXT("hand_r"), Fit.RightGrip));
	const double Ankle = FMath::Max(Gap(TEXT("foot_l"), Fit.LeftPeg), Gap(TEXT("foot_r"), Fit.RightPeg));
	const double Hip = Gap(TEXT("pelvis"), Seat);
	const bool bFitPass = FMath::IsFinite(Wrist) && FMath::IsFinite(Ankle) && FMath::IsFinite(Hip)
		&& Wrist <= 8.0 && Ankle <= 6.0 && Hip <= 3.0;
	UE_LOG(LogTemp, Display, TEXT("Grenoble street pilot: %s %s | pelvis %.2f wrist %.2f ankle %.2f cm"),
		Entry->Name, bFitPass ? TEXT("PASS") : TEXT("fallback"), Hip, Wrist, Ankle);
	if (!bFitPass)
	{
		Pilot->Destroy();
		return false;
	}
	MFGrenoblePilotMount::RefineExistingPose(*PilotBody, *Chassis, Body->GetStaticMesh()->GetFName());
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		Mesh->bEnableUpdateRateOptimizations = true;
	}
	Garage38MetaPilot = Pilot;
	StreetPilotId = PilotId;
	RefreshGarage38PilotVisibility();
	return true;
}