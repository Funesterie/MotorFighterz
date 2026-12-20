#include "MFGrenobleMountedAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "BoneContainer.h"

namespace
{
	struct FMFGrenobleMountedProxy final : FAnimInstanceProxy
	{
		explicit FMFGrenobleMountedProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}
		TArray<FTransform> MeshLocal;

		virtual bool Evaluate(FPoseContext& Output) override
		{
			Output.ResetToRefPose();
			const FBoneContainer& BoneContainer = Output.Pose.GetBoneContainer();
			for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				const int32 MeshIndex = BoneContainer.MakeMeshPoseIndex(Bone).GetInt();
				if (MeshLocal.IsValidIndex(MeshIndex)) Output.Pose[Bone] = MeshLocal[MeshIndex];
			}
			return true;
		}
	};
}

FAnimInstanceProxy* UMFGrenobleMountedAnimInstance::CreateAnimInstanceProxy()
{
	return new FMFGrenobleMountedProxy(this);
}

void UMFGrenobleMountedAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FMFGrenobleMountedProxy*>(InProxy);
}

void UMFGrenobleMountedAnimInstance::SetMountedPose(TArray<FTransform>&& InPose)
{
	GetProxyOnGameThread<FMFGrenobleMountedProxy>().MeshLocal = MoveTemp(InPose);
}
