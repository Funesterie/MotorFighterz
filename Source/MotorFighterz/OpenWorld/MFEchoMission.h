// Optional prologue state, independent of garage saves, economy and physics.
#pragma once

#include "CoreMinimal.h"

class FMFEchoMission
{
public:
	static constexpr int32 StopCount = 4;
	static constexpr double RadiusCm = 850.0;
	static constexpr float HoldSeconds = 0.6f;
	static constexpr float MaxSpeedKmh = 12.0f;

	void Start(const FTransform& City, float BlockM, float RoadM)
	{
		const double Pitch = (BlockM + RoadM) * 100.0;
		const double LaneX = Pitch - RoadM * 25.0;
		const FVector Apron(Pitch * 0.78, Pitch * 0.5, 0.0);
		Targets[0] = City.TransformPosition(Apron);
		Targets[1] = City.TransformPosition(FVector(LaneX, Pitch * 1.5, 0.0));
		Targets[2] = City.TransformPosition(FVector(LaneX, Pitch * 2.5, 0.0));
		Targets[3] = Targets[0];
		Stage = 0;
		Dwell = 0.0f;
	}

	bool IsStarted() const { return Stage >= 0; }
	bool IsComplete() const { return Stage == StopCount; }
	int32 GetStage() const { return Stage; }
	float GetProgress() const { return Dwell / HoldSeconds; }

	const FVector* GetTarget() const
	{
		return Stage >= 0 && Stage < StopCount ? &Targets[Stage] : nullptr;
	}

	bool IsClose(const FVector& Position) const
	{
		const FVector* Target = GetTarget();
		return Target && FVector::DistSquared2D(Position, *Target) <= FMath::Square(RadiusCm)
			&& FMath::Abs(Position.Z - Target->Z) <= 400.0;
	}

	bool Update(const FVector& Position, float SpeedKmh, float DeltaSeconds, bool bCanListen)
	{
		if (!GetTarget())
		{
			return false;
		}
		if (!bCanListen || !IsClose(Position) || !FMath::IsFinite(SpeedKmh)
			|| FMath::Abs(SpeedKmh) > MaxSpeedKmh)
		{
			Dwell = 0.f;
			return false;
		}
		Dwell += FMath::Clamp(DeltaSeconds, 0.f, 0.2f);
		if (Dwell + UE_KINDA_SMALL_NUMBER < HoldSeconds)
		{
			return false;
		}
		Dwell = 0.f;
		++Stage;
		return true;
	}

private:
	FVector Targets[StopCount]{};
	int32 Stage = INDEX_NONE;
	float Dwell = 0.f;
};
