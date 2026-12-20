#pragma once

#include "CoreMinimal.h"

class AActor;
class USceneComponent;
class USkeletalMeshComponent;
enum class EMFRiderPose : uint8;

/** Local assembled MetaHumans, seated once per mount, independent of the vehicle physics. */
namespace MFGrenoblePilotMount
{
	enum class ERole : uint8 { Pilot, TaxiWaiting, TaxiPassenger };
	AActor* Spawn(AActor& Owner, USceneComponent& Parent, FName BodyAsset, FName PilotId,
		const FVector& RearOrigin, bool bCompact, ERole Role = ERole::Pilot);
	void ApplyCompactLOD(AActor* Pilot, bool bNear);
	void SetVisible(AActor* Pilot, bool bVisible);
	FName AmbientPilot(int32 RosterIndex);
	bool ApplyTrickPose(AActor& Pilot, const USceneComponent& Chassis, FName BodyAsset, EMFRiderPose Pose);
	/** Keep the existing torso and grip; align the arm and leg hinges to the chassis. */
	bool RefineExistingPose(USkeletalMeshComponent& Body, const USceneComponent& Parent, FName BodyAsset);
}
