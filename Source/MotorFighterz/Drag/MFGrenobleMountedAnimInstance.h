#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "MFGrenobleMountedAnimInstance.generated.h"

/** Persistent local transforms rendered by the native MetaHuman body and its original post-process. */
UCLASS(Transient)
class MOTORFIGHTERZ_API UMFGrenobleMountedAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	void SetMountedPose(TArray<FTransform>&& InPose);
	TArray<FTransform> CopyMountedPose();
	void BlendMountedPose(TArray<FTransform>&& Target);

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
};
