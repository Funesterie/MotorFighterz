// MotorFighterz — arcade free-ride dynamics for the open world.

#include "MFFreeRideDynamics.h"

#include "MFDragSimulator.h"

namespace MFFreeRide
{
	constexpr float Gravity = 9.81f;
	constexpr float AirDensity = 1.2f;
	constexpr float MaxLeanDeg = 52.f;
	constexpr float SteerResponse = 7.f; // how fast the yaw rate follows the bars (1/s)
}

void FMFFreeRideDynamics::Reset(const FMFBikeStats& InStats)
{
	const FMFBikeStats Copy = InStats; // InStats may refer to our current stats (respawn).
	*this = FMFFreeRideDynamics();
	Stats = Copy;
	if (Stats.GearRatios.IsEmpty())
	{
		Stats.GearRatios.Add(1.f);
	}
	Rpm = Stats.IdleRpm;
}

float FMFFreeRideDynamics::WheelRpm(int32 InGearIndex) const
{
	const float WheelRevPerS = FMath::Abs(SpeedMps) / (UE_TWO_PI * Stats.WheelRadiusM);
	return WheelRevPerS * 60.f * Stats.GearRatios[InGearIndex] * Stats.FinalDrive;
}

void FMFFreeRideDynamics::Step(const FMFFreeRideInput& Input, float DeltaS)
{
	float Remaining = FMath::Min(DeltaS, 0.25f); // a hitch never teleports the bike
	while (Remaining > 0.f)
	{
		const float Dt = FMath::Min(Remaining, MaxStepS);
		FMFFreeRideInput Safe = Input;
		Safe.Throttle = FMath::Clamp(Safe.Throttle, 0.f, 1.f);
		Safe.Brake = FMath::Clamp(Safe.Brake, 0.f, 1.f);
		Safe.FrontBrake = FMath::Clamp(Safe.FrontBrake, 0.f, 1.f);
		Safe.RearBrake = FMath::Clamp(Safe.RearBrake, 0.f, 1.f);
		Safe.Steer = FMath::Clamp(Safe.Steer, -1.f, 1.f);
		Safe.RiderPitch = FMath::Clamp(Safe.RiderPitch, -1.f, 1.f);
		Safe.RiderLean = FMath::Clamp(Safe.RiderLean, -1.f, 1.f);
		if (Safe.bAirborne)
		{
			// Nothing to brake or push against in the air.
			Safe.Brake = Safe.FrontBrake = Safe.RearBrake = 0.f;
			Safe.bNitro = false;
		}
		SubStep(Safe, Dt);
		Remaining -= Dt;
	}
}

void FMFFreeRideDynamics::SubStep(const FMFFreeRideInput& Input, float Dt)
{
	using namespace MFFreeRide;
	const int32 TopGear = Stats.GearRatios.Num() - 1;
	StuntRecoveryS = FMath::Max(0.f, StuntRecoveryS - Dt);
	const bool bStunt = Input.bStunt && StuntRecoveryS <= 0.f;
	RiderPitch = FMath::FInterpTo(RiderPitch, bStunt ? Input.RiderPitch : 0.f, Dt, 8.f);
	RiderLean = FMath::FInterpTo(RiderLean, bStunt ? Input.RiderLean : 0.f, Dt, 8.f);

	// Nitrous: a tank that drains while held and refills slowly, NFS style.
	bNitroActive = Input.bNitro && Stats.HasNitro() && NitroTank > 0.f && SpeedMps > 1.f
		&& FMath::Max3(Input.Brake, Input.FrontBrake, Input.RearBrake) < 0.1f;
	if (bNitroActive)
	{
		NitroTank = FMath::Max(0.f, NitroTank - Dt / Stats.NitroDurationS);
	}
	else
	{
		NitroTank = FMath::Min(1.f, NitroTank + NitroRefillPerS * Dt);
	}

	// Automatic gearbox.
	ShiftRemainingS = FMath::Max(0.f, ShiftRemainingS - Dt);
	if (ShiftRemainingS <= 0.f && SpeedMps > 0.f)
	{
		if (GetRpmFraction() >= UpshiftFraction && GearIndex < TopGear && Input.Throttle > 0.f)
		{
			++GearIndex;
			ShiftRemainingS = Stats.ShiftTimeS;
		}
		else if (GearIndex > 0 && WheelRpm(GearIndex) < DownshiftFraction * Stats.RedlineRpm)
		{
			--GearIndex; // blip down, no drive cut worth modelling
		}
	}
	if (SpeedMps <= 0.5f)
	{
		GearIndex = 0;
	}

	// Engine speed: the clutch slips at walking pace, so the engine can rev above the wheel.
	const float Limiter = Stats.RedlineRpm * (1.f + (bNitroActive ? Stats.NitroOverRev : 0.f));
	const float ClutchRpm = Stats.IdleRpm + Input.Throttle * (0.6f * Stats.RedlineRpm - Stats.IdleRpm);
	Rpm = FMath::Clamp(FMath::Max(WheelRpm(GearIndex), ClutchRpm), Stats.IdleRpm, Limiter);
	const bool bOnLimiter = WheelRpm(GearIndex) >= Limiter;

	float DriveAccel = 0.f;
	if (Input.Throttle > 0.f && ShiftRemainingS <= 0.f && !bOnLimiter && SpeedMps >= 0.f && !Input.bAirborne)
	{
		const float RpmFraction = GetRpmFraction();
		float Torque = Stats.PeakTorqueNm * Input.Throttle
			* (FMFDragSimulator::TorqueCurve(RpmFraction, Stats.PeakTorqueRpmFraction)
				+ Stats.LowEndTorqueBonus * FMath::Max(0.f, 1.f - RpmFraction));
		if (bNitroActive)
		{
			Torque *= 1.f + Stats.NitroBoost;
		}
		const float Force = Torque * Stats.GearRatios[GearIndex] * Stats.FinalDrive / Stats.WheelRadiusM
			* Stats.DrivetrainEfficiency;
		DriveAccel = FMath::Min(Force / Stats.MassKg, Stats.TireGrip * Gravity);
	}

	const float Drag = 0.5f * AirDensity * Stats.DragCdA * SpeedMps * FMath::Abs(SpeedMps) / Stats.MassKg;
	const float Rolling = FMath::Sign(SpeedMps) * Stats.RollingResistance * Gravity;
	float Accel = DriveAccel - Drag - Rolling;

	const float Grip = FMath::Clamp(Stats.TireGrip, 0.3f, 1.2f);
	const float SeparateBrake = (Input.FrontBrake * 8.f + Input.RearBrake * 3.8f) * Grip;
	const bool bReversing = Input.Brake > 0.5f && Input.Throttle <= 0.f && SpeedMps <= 0.3f
		&& Input.FrontBrake < 0.1f && Input.RearBrake < 0.1f;
	if (bReversing)
	{
		// Paddling backwards: gently towards a small reverse speed.
		Accel = (-ReverseSpeedMps - SpeedMps) * 2.f;
	}
	else if ((Input.Brake > 0.f || SeparateBrake > 0.f) && !FMath::IsNearlyZero(SpeedMps))
	{
		Accel -= FMath::Sign(SpeedMps) * FMath::Max(Input.Brake * BrakeDecel * Grip, SeparateBrake);
	}
	else if (Input.Throttle > 0.f && SpeedMps < 0.f)
	{
		// Throttle while rolling backwards: stop the reverse at once (clutch in, first gear), then
		// the drive takes over. Only drag and rolling were slowing it before, so the rider had to
		// wait for a standstill (Djeff, 30/09/2026).
		Accel = FMath::Max(Accel, Input.Throttle * ReverseStopDecel);
	}

	const float PreviousSpeed = SpeedMps;
	SpeedMps += Accel * Dt;
	if (!bReversing && PreviousSpeed > 0.f && SpeedMps < 0.f)
	{
		SpeedMps = 0.f; // brakes and drag stop the bike, they don't reverse it
	}
	if (!bReversing && PreviousSpeed < 0.f && SpeedMps > 0.f && Input.Throttle <= 0.f)
	{
		SpeedMps = 0.f;
	}
	if (FMath::IsNearlyZero(PreviousSpeed) && SeparateBrake > 0.f)
	{
		SpeedMps = 0.f;
	}

	// Steering: the tighter of the bars' reach and what the tyres can hold at this speed.
	const float Speed = FMath::Abs(SpeedMps);
	const float GripRadius = Speed * Speed / (Stats.TireGrip * 0.9f * Gravity);
	const float Radius = FMath::Max(MinTurnRadiusM, GripRadius);
	// Arcade rear lock: the chassis turns into the slide while velocity trails behind its heading.
	bRearLocked = Input.RearBrake > 0.65f && SpeedMps > 3.f;
	const float SlideAmount = bRearLocked ? FMath::Clamp((Speed - 3.f) / 7.f, 0.f, 1.f) : 0.f;
	const float TargetSlip = Input.Steer * SlideAmount * 32.f / FMath::Max(Stats.TireGrip, 0.7f);
	SlipDeg = FMath::FInterpTo(SlipDeg, TargetSlip, Dt, bRearLocked ? 4.f : 3.f);
	// Body weight initiates an arcade wheelie without requiring nitrous. Braking or releasing
	// the modifier lowers it; the speed gate prevents lifting at rest or while reversing.
	const bool bWheelieGate = !Input.bAirborne && Input.Throttle > 0.2f && SpeedMps > 2.f
		&& FMath::Max3(Input.Brake, Input.FrontBrake, Input.RearBrake) < 0.1f;
	const bool bCanWheelie = bStunt && bWheelieGate && Input.RiderPitch < 0.f;
	float TargetWheelie = bCanWheelie
		? 46.f * FMath::Max(0.f, -RiderPitch) * FMath::Clamp((SpeedMps - 2.f) / 5.f, 0.f, 1.f)
			* (1.f - FMath::Abs(Input.Steer) * 0.25f) : 0.f;
	if (Input.bHoldWheelie && bWheelieGate && StuntRecoveryS <= 0.f)
	{
		// The trick pose carries the wheelie: the stick is busy with the trick.
		TargetWheelie = FMath::Max(TargetWheelie, HeldWheelieDeg * FMath::Clamp((SpeedMps - 2.f) / 5.f, 0.f, 1.f));
	}
	WheelieDeg = FMath::FInterpTo(WheelieDeg, TargetWheelie, Dt, TargetWheelie > WheelieDeg ? 4.f : 10.f);
	const float MaxStoppie = 34.f + 12.f * FMath::Max(0.f, RiderPitch);
	// A hard front brake remains a normal brake unless the player deliberately shifts forward.
	// Use requested pitch, not its filtered animation value, so release/centre ends lift immediately.
	const float TargetStoppie = bStunt && Input.RiderPitch > .24f && !Input.bAirborne
		&& Input.FrontBrake >= .64f && Input.RearBrake < .1f && Input.Brake < .1f
		&& Input.Throttle < .16f && SpeedMps > 0.f && WheelieDeg < 3.f
		? MaxStoppie * Input.FrontBrake * FMath::Clamp((SpeedMps - 2.f) / 6.f, 0.f, 1.f)
			* (1.f - FMath::Abs(Input.Steer) * 0.75f) : 0.f;
	StoppieDeg = FMath::FInterpTo(StoppieDeg, TargetStoppie, Dt, TargetStoppie > StoppieDeg ? 6.f : 9.f);
	const float LiftFraction = FMath::Clamp(FMath::Max(WheelieDeg, StoppieDeg) / 46.f, 0.f, 1.f);
	if (LiftFraction > 0.2f && StuntRecoveryS <= 0.f)
	{
		// Deliberate counter-steering / counterweight arrests the drift. Large sustained inputs
		// together force a controlled landing, rather than an unbounded flip or a stuck pose.
		StuntBalance += ((Input.Steer * 0.7f + RiderLean * 0.55f) * LiftFraction
			- StuntBalance * 0.65f) * Dt;
		if (FMath::Abs(StuntBalance) >= 0.9f)
		{
			StuntRecoveryS = 1.1f;
			SpeedMps *= 0.82f;
		}
	}
	else
	{
		StuntBalance = FMath::FInterpTo(StuntBalance, 0.f, Dt, 5.f);
	}
	StuntBalance = FMath::Clamp(StuntBalance, -1.f, 1.f);
	const float BodySteer = FMath::Clamp(Input.Steer + RiderLean * 0.22f, -1.f, 1.f);
	const float TargetYawRate = (FMath::RadiansToDegrees(BodySteer * SpeedMps / Radius)
		+ Input.Steer * SlideAmount * 40.f) * FMath::Lerp(1.f, 0.42f, LiftFraction)
		* (Input.bAirborne ? AirSteerShare : 1.f);
	YawRateDegS = FMath::FInterpTo(YawRateDegS, TargetYawRate, Dt, SteerResponse);

	// Lean a real bike would need for that turn (tan(lean) = v * yaw rate / g).
	const float Lateral = SpeedMps * FMath::DegreesToRadians(YawRateDegS);
	const float TargetLean = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan(Lateral / Gravity))
		+ StuntBalance * 10.f, -MaxLeanDeg, MaxLeanDeg);
	LeanDeg = FMath::FInterpTo(LeanDeg, TargetLean, Dt, 8.f);
}
