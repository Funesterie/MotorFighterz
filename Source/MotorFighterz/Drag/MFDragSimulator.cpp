// MotorFighterz — deterministic 1D drag race simulation.

#include "MFDragSimulator.h"

namespace MFDrag
{
	constexpr float Gravity = 9.81f;
	constexpr float AirDensity = 1.2f;
	constexpr float StagingRevRate = 9000.f;   // rpm/s while the throttle is held
	constexpr float StagingFallRate = 7000.f;  // rpm/s once released
	constexpr float LimiterBounceRpm = 400.f;
	constexpr float LaunchWindowHalfWidth = 0.3f;
	constexpr float OverLimitWaste = 0.35f;    // share of excess thrust lost to wheelie/wheelspin
	constexpr float MaxRaceS = 120.f;
}

void FMFDragSimulator::Reset(const FMFBikeStats& InStats, float InDistanceM)
{
	*this = FMFDragSimulator();
	Stats = InStats;
	if (Stats.GearRatios.IsEmpty())
	{
		Stats.GearRatios.Add(1.f);
	}
	TargetDistanceM = FMath::Max(1.f, InDistanceM);
	Rpm = Stats.IdleRpm;
}

void FMFDragSimulator::SetThrottle(bool bHeld)
{
	bThrottleHeld = bHeld;
	bPinnedStagingRpm = false;
}

void FMFDragSimulator::SetStagingRpm(float InRpm)
{
	if (Phase == EPhase::Staging)
	{
		Rpm = FMath::Clamp(InRpm, Stats.IdleRpm, Stats.RedlineRpm);
		bPinnedStagingRpm = true;
	}
}

float FMFDragSimulator::GetOptimalLaunchRpmFraction() const
{
	// A weak bike wants its torque peak; a bike that would loop out launches lower.
	const float FirstGearAccel = Stats.PeakTorqueNm * Stats.GearRatios[0] * Stats.FinalDrive
		/ Stats.WheelRadiusM * Stats.DrivetrainEfficiency / Stats.MassKg;
	const float Limit = FMath::Min(Stats.TireGrip * MFDrag::Gravity, Stats.WheelieAccelLimit);
	const float Headroom = FMath::Clamp(Limit / FMath::Max(FirstGearAccel, KINDA_SMALL_NUMBER), 0.f, 1.f);
	return FMath::Lerp(0.5f, Stats.PeakTorqueRpmFraction, Headroom);
}

void FMFDragSimulator::Launch()
{
	if (Phase != EPhase::Staging)
	{
		return;
	}
	LaunchError = FMath::Abs(GetRpmFraction() - GetOptimalLaunchRpmFraction());
	LaunchQuality = FMath::Clamp(1.f - LaunchError / MFDrag::LaunchWindowHalfWidth, 0.f, 1.f);
	LaunchEfficiency = FMath::Lerp(0.5f, 1.f, LaunchQuality);
	ClutchRpm = Rpm;
	ClutchRemainingS = LaunchClutchS;
	GearIndex = 0;
	AccumulatorS = 0.f;
	Phase = EPhase::Racing;
}

EMFShiftQuality FMFDragSimulator::RateShift(float RpmFraction)
{
	if (RpmFraction < 0.86f)
	{
		return EMFShiftQuality::Early;
	}
	if (RpmFraction < 0.93f)
	{
		return EMFShiftQuality::Good;
	}
	if (RpmFraction <= 0.985f)
	{
		return EMFShiftQuality::Perfect;
	}
	return EMFShiftQuality::Late;
}

EMFShiftQuality FMFDragSimulator::ShiftUp()
{
	if (Phase != EPhase::Racing || GearIndex >= Stats.GearRatios.Num() - 1)
	{
		return EMFShiftQuality::None;
	}
	LastShiftQuality = RateShift(GetRpmFraction());
	if (LastShiftQuality == EMFShiftQuality::Perfect)
	{
		PerfectBonusRemainingS = PerfectShiftBonusS;
	}
	ClutchRemainingS = 0.f;
	ShiftRemainingS = Stats.ShiftTimeS;
	Phase = EPhase::Shifting;
	return LastShiftQuality;
}

bool FMFDragSimulator::TriggerNitro()
{
	if (!CanUseNitro() || (Phase != EPhase::Racing && Phase != EPhase::Shifting))
	{
		return false;
	}
	bNitroUsed = true;
	NitroRemainingS = Stats.NitroDurationS;
	return true;
}

float FMFDragSimulator::TorqueCurve(float RpmFraction, float PeakFraction)
{
	const float Offset = (RpmFraction - PeakFraction) / PeakFraction;
	return FMath::Clamp(1.f - 1.6f * Offset * Offset, 0.3f, 1.f);
}

float FMFDragSimulator::WheelRpmInGear(int32 InGearIndex) const
{
	const float WheelRevPerS = SpeedMps / (UE_TWO_PI * Stats.WheelRadiusM);
	return WheelRevPerS * 60.f * Stats.GearRatios[InGearIndex] * Stats.FinalDrive;
}

void FMFDragSimulator::Tick(float DeltaS)
{
	if (Phase == EPhase::Finished || DeltaS <= 0.f)
	{
		return;
	}

	if (Phase == EPhase::Staging)
	{
		if (!bPinnedStagingRpm)
		{
			Rpm += (bThrottleHeld ? MFDrag::StagingRevRate : -MFDrag::StagingFallRate) * DeltaS;
			if (Rpm >= Stats.RedlineRpm)
			{
				Rpm = Stats.RedlineRpm - MFDrag::LimiterBounceRpm;
			}
			Rpm = FMath::Max(Rpm, Stats.IdleRpm);
		}
		return;
	}

	AccumulatorS += DeltaS;
	while (AccumulatorS >= FixedStepS && Phase != EPhase::Finished)
	{
		AccumulatorS -= FixedStepS;
		Step(FixedStepS);
	}
}

void FMFDragSimulator::Step(float Dt)
{
	ElapsedS += Dt;

	const bool bShifting = Phase == EPhase::Shifting;
	const float WheelRpm = WheelRpmInGear(GearIndex);

	if (ClutchRemainingS > 0.f)
	{
		// Clutch slipping: engine speed blends from the launch rpm down to the wheel.
		ClutchRemainingS = FMath::Max(0.f, ClutchRemainingS - Dt);
		const float Alpha = ClutchRemainingS / LaunchClutchS;
		Rpm = FMath::Max(WheelRpm, FMath::Lerp(WheelRpm, ClutchRpm, Alpha));
	}
	else
	{
		Rpm = FMath::Max(WheelRpm, Stats.IdleRpm);
	}

	// Nitrous lets the engine over-rev: the limiter moves up while it burns (top speed).
	const float Limiter = Stats.RedlineRpm * (1.f + (NitroRemainingS > 0.f ? Stats.NitroOverRev : 0.f));
	const bool bOnLimiter = Rpm >= Limiter;
	Rpm = FMath::Min(Rpm, Limiter);

	float DriveAccel = 0.f;
	if (!bShifting && !bOnLimiter)
	{
		const float RpmFraction = GetRpmFraction();
		// Intake: extra pull low in the rev range, fading to nothing at the redline.
		const float Curve = TorqueCurve(RpmFraction, Stats.PeakTorqueRpmFraction)
			+ Stats.LowEndTorqueBonus * FMath::Max(0.f, 1.f - RpmFraction);
		float Torque = Stats.PeakTorqueNm * Curve;
		if (NitroRemainingS > 0.f)
		{
			Torque *= 1.f + Stats.NitroBoost;
		}
		if (PerfectBonusRemainingS > 0.f)
		{
			Torque *= 1.f + PerfectShiftBonus;
		}
		float Force = Torque * Stats.GearRatios[GearIndex] * Stats.FinalDrive / Stats.WheelRadiusM
			* Stats.DrivetrainEfficiency;
		if (ClutchRemainingS > 0.f)
		{
			// Tyres: better bite while the clutch engages.
			Force *= LaunchEfficiency + Stats.LaunchBoost;
		}
		DriveAccel = Force / Stats.MassKg;
	}

	const float TractionLimit = Stats.TireGrip * MFDrag::Gravity;
	const float Limit = FMath::Min(TractionLimit, Stats.WheelieAccelLimit);
	bWheelspin = DriveAccel > TractionLimit && TractionLimit <= Stats.WheelieAccelLimit;
	bWheelie = DriveAccel > Stats.WheelieAccelLimit && Stats.WheelieAccelLimit < TractionLimit;
	if (DriveAccel > Limit)
	{
		DriveAccel = FMath::Max(Limit * 0.5f, Limit - (DriveAccel - Limit) * MFDrag::OverLimitWaste);
	}

	const float AeroDrag = 0.5f * MFDrag::AirDensity * Stats.DragCdA * SpeedMps * SpeedMps;
	const float Rolling = SpeedMps > 0.f ? Stats.RollingResistance * Stats.MassKg * MFDrag::Gravity : 0.f;
	const float Accel = DriveAccel - (AeroDrag + Rolling) / Stats.MassKg;

	SpeedMps = FMath::Max(0.f, SpeedMps + Accel * Dt);
	DistanceM += SpeedMps * Dt;

	NitroRemainingS = FMath::Max(0.f, NitroRemainingS - Dt);
	PerfectBonusRemainingS = FMath::Max(0.f, PerfectBonusRemainingS - Dt);

	if (bShifting)
	{
		ShiftRemainingS -= Dt;
		if (ShiftRemainingS <= 0.f)
		{
			++GearIndex;
			// Drop to the new gear's rpm now, or the stale reading could trigger or rate the next shift.
			Rpm = FMath::Max(WheelRpmInGear(GearIndex), Stats.IdleRpm);
			Phase = EPhase::Racing;
		}
	}

	if (DistanceM >= TargetDistanceM)
	{
		const float Overshoot = DistanceM - TargetDistanceM;
		FinishTimeS = ElapsedS - Overshoot / FMath::Max(SpeedMps, KINDA_SMALL_NUMBER);
		Phase = EPhase::Finished;
	}
	else if (ElapsedS >= MFDrag::MaxRaceS)
	{
		Phase = EPhase::Finished;
	}
}

float FMFDragSimulator::SimulateRun(const FMFBikeStats& Stats, float DistanceM, float LaunchRpmFraction,
	float ShiftRpmFraction, bool bUseNitro, float FrameDeltaS)
{
	FMFDragSimulator Sim;
	Sim.Reset(Stats, DistanceM);
	Sim.SetStagingRpm(LaunchRpmFraction * Stats.RedlineRpm);
	Sim.Launch();

	while (!Sim.IsFinished())
	{
		Sim.Tick(FrameDeltaS);
		if (Sim.GetPhase() == EPhase::Racing && Sim.GetRpmFraction() >= ShiftRpmFraction)
		{
			Sim.ShiftUp();
		}
		if (bUseNitro && Sim.ClutchRemainingS <= 0.f)
		{
			Sim.TriggerNitro();
		}
	}
	return Sim.GetFinishTimeS();
}

float FMFDragSimulator::SimulateTopSpeedMps(const FMFBikeStats& Stats, bool bNitroAtTop)
{
	FMFDragSimulator Sim;
	Sim.Reset(Stats, 10000.f);
	Sim.SetStagingRpm(Sim.GetOptimalLaunchRpmFraction() * Stats.RedlineRpm);
	Sim.Launch();

	constexpr float FrameS = 1.f / 60.f;
	float TopMps = 0.f;
	float WindowS = 0.f;
	float SpeedAtWindowStart = 0.f;
	while (!Sim.IsFinished())
	{
		Sim.Tick(FrameS);
		if (Sim.GetPhase() == EPhase::Racing && Sim.GetRpmFraction() >= 0.96f)
		{
			Sim.ShiftUp();
		}
		TopMps = FMath::Max(TopMps, Sim.GetSpeedMps());

		// Once a second: has the bike stopped gaining speed?
		WindowS += FrameS;
		if (WindowS >= 1.f)
		{
			const bool bPlateau = Sim.GetSpeedMps() - SpeedAtWindowStart < 0.1f;
			if (bPlateau && bNitroAtTop && Sim.CanUseNitro())
			{
				Sim.TriggerNitro(); // top speed with the limiter moved up
			}
			else if (bPlateau && !Sim.IsNitroActive())
			{
				break;
			}
			SpeedAtWindowStart = Sim.GetSpeedMps();
			WindowS = 0.f;
		}
	}
	return TopMps;
}
