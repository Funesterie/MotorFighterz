#include "MFGrenobleMountedAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "BoneContainer.h"

namespace
{
	struct FMFGrenobleMountedProxy final : FAnimInstanceProxy
	{
		explicit FMFGrenobleMountedProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}
		TArray<FTransform> MeshLocal, From, To;
		float Progress = 1.f;
		FTransform Sample(int32 Index) const
		{
			if (!To.IsValidIndex(Index)) return MeshLocal[Index];
			if (Progress >= 1.f) return To[Index];
			FTransform Out;
			Out.Blend(From[Index], To[Index], FMath::SmoothStep(0.f, 1.f, Progress));
			return Out;
		}
		virtual void Update(float DeltaSeconds) override { Progress = FMath::Min(1.f, Progress + DeltaSeconds / 0.24f); }

		virtual bool Evaluate(FPoseContext& Output) override
		{
			Output.ResetToRefPose();
			const FBoneContainer& BoneContainer = Output.Pose.GetBoneContainer();
			for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				const int32 MeshIndex = BoneContainer.MakeMeshPoseIndex(Bone).GetInt();
				if (MeshLocal.IsValidIndex(MeshIndex)) Output.Pose[Bone] = Sample(MeshIndex);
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
	auto& Proxy = GetProxyOnGameThread<FMFGrenobleMountedProxy>(); Proxy.MeshLocal = MoveTemp(InPose); Proxy.From.Reset(); Proxy.To.Reset(); Proxy.Progress = 1.f;
}

TArray<FTransform> UMFGrenobleMountedAnimInstance::CopyMountedPose()
{
	return GetProxyOnGameThread<FMFGrenobleMountedProxy>().MeshLocal;
}

void UMFGrenobleMountedAnimInstance::BlendMountedPose(TArray<FTransform>&& Target)
{
	auto& Proxy = GetProxyOnGameThread<FMFGrenobleMountedProxy>();
	if (Target.Num() != Proxy.MeshLocal.Num()) return;
	TArray<FTransform> Current;
	Current.Reserve(Target.Num());
	for (int32 I=0; I<Target.Num(); ++I) Current.Add(Proxy.Sample(I));
	Proxy.From = MoveTemp(Current);
	Proxy.To = MoveTemp(Target);
	Proxy.Progress = 0.f;
}
