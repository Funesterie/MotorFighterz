// MotorFighterz — arcade free-ride dynamics for the open world (no UObject: unit-testable).
//
// Longitudinal: the same engine model as the drag simulator (torque curve, AM6 box, chain kit,
// upgrades), with an automatic gearbox. Lateral: arcade steering limited by tyre grip, and the lean
// angle a real bike would need for that turn. The owner integrates heading and position and
// handles collisions.

#pragma once

#include "CoreMinimal.h"
#include "MFBikeTypes.h"

struct FMFFreeRideInput
{
	/** 0..1 */
	float Throttle = 0.f;
	/** 0..1; at a standstill with no throttle it backs the bike up. */
	float Brake = 0.f;
	/** Independent brakes never engage reverse. Front with intentional forward weight can lift the rear; rear breaks traction. */
	float FrontBrake = 0.f;
	float RearBrake = 0.f;
	/** -1 (left) .. 1 (right) */
	float Steer = 0.f;
	bool bNitro = false;
	/** Stunt modifier; pitch -1 moves back, +1 forward. Lean -1/+1 shifts left/right. */
	bool bStunt = false;
	float RiderPitch = 0.f;
	float RiderLean = 0.f;
	/** Flying off a jump: no drive, no brakes, little steering, both wheels free. */
	bool bAirborne = false;
	/** A trick pose (knee on the bar, standing on the seat...) keeps the front wheel up; throttle still needed. */
	bool bHoldWheelie = false;
};

class MOTORFIGHTERZ_API FMFFreeRideDynamics
{
public:
	static constexpr float MaxStepS = 1.f / 120.f;
	static constexpr float MinTurnRadiusM = 2.5f;
	static constexpr float BrakeDecel = 8.5f;       // m/s^2 at full brake on a grippy tyre
	static constexpr float ReverseSpeedMps = 3.f;
	static constexpr float ReverseStopDecel = 7.f;  // m/s^2 when the rider opens the throttle while backing up
	static constexpr float UpshiftFraction = 0.95f;
	static constexpr float DownshiftFraction = 0.45f;
	static constexpr float NitroRefillPerS = 0.06f; // share of the tank refilled per second off the button
	static constexpr float HeldWheelieDeg = 36.f;   // front wheel height while a trick pose holds it
	static constexpr float AirSteerShare = 0.3f;    // share of the steering left in the air

	void Reset(const FMFBikeStats& InStats);

	void Step(const FMFFreeRideInput& Input, float DeltaS);

	/** Wall hit: keep this share of the speed. */
	void ScaleSpeed(float Factor) { SpeedMps *= Factor; }
	/** Bailed landing: both wheels down at once and a moment to get back in the saddle. */
	void ForceRecovery(float Seconds) { StuntRecoveryS = FMath::Max(StuntRecoveryS, Seconds); WheelieDeg = 0.f; StoppieDeg = 0.f; }
	void SetSpeed(float InSpeedMps) { SpeedMps = InSpeedMps; }
	/** A part fitted on the move (a reward): new numbers, same speed, gear and lean. */
	void SetStats(const FMFBikeStats& InStats)
	{
		Stats = InStats;
		if (Stats.GearRatios.IsEmpty())
		{
			Stats.GearRatios.Add(1.f);
		}
		GearIndex = FMath::Clamp(GearIndex, 0, Stats.GearRatios.Num() - 1);
		NitroTank = Stats.HasNitro() ? NitroTank : 1.f;
	}

	float GetSpeedMps() const { return SpeedMps; }
	/** Degrees per second, positive = turning right (Unreal yaw). */
	float GetYawRateDegS() const { return YawRateDegS; }
	/** Degrees, positive = leaning right. */
	float GetLeanDeg() const { return LeanDeg; }
	float GetSlipDeg() const { return SlipDeg; }
	float GetStoppieDeg() const { return StoppieDeg; }
	float GetWheelieDeg() const { return WheelieDeg; }
	float GetRiderPitch() const { return RiderPitch; }
	float GetRiderLean() const { return RiderLean; }
	/** Signed lateral imbalance; counter-steer or shift weight the other way to recover. */
	float GetStuntBalance() const { return StuntBalance; }
	bool IsStuntRecovering() const { return StuntRecoveryS > 0.f; }
	bool IsRearLocked() const { return bRearLocked; }
	float GetRpm() const { return Rpm; }
	float GetRpmFraction() const { return Rpm / Stats.RedlineRpm; }
	int32 GetGear() const { return GearIndex + 1; }
	bool IsShifting() const { return ShiftRemainingS > 0.f; }
	bool IsNitroActive() const { return bNitroActive; }
	bool HasNitro() const { return Stats.HasNitro(); }
	/** 0..1 */
	float GetNitroTank() const { return NitroTank; }
	const FMFBikeStats& GetStats() const { return Stats; }

private:
	void SubStep(const FMFFreeRideInput& Input, float Dt);
	float WheelRpm(int32 InGearIndex) const;

	FMFBikeStats Stats;
	float SpeedMps = 0.f;
	float YawRateDegS = 0.f;
	float LeanDeg = 0.f;
	float SlipDeg = 0.f;
	float StoppieDeg = 0.f;
	float WheelieDeg = 0.f;
	float RiderPitch = 0.f;
	float RiderLean = 0.f;
	float StuntBalance = 0.f;
	float StuntRecoveryS = 0.f;
	bool bRearLocked = false;
	float Rpm = 0.f;
	int32 GearIndex = 0;
	float ShiftRemainingS = 0.f;
	float NitroTank = 1.f;
	bool bNitroActive = false;
};
