// MotorFighterz — drag racing core types.

#include "MFBikeTypes.h"

void FMFStatModifier::ApplyTo(FMFBikeStats& Stats) const
{
	Stats.PeakTorqueNm = FMath::Max(0.1f, Stats.PeakTorqueNm * TorqueMultiplier);
	Stats.RedlineRpm = FMath::Max(Stats.IdleRpm + 1000.f, Stats.RedlineRpm + RedlineRpmDelta);
	Stats.MassKg = FMath::Max(50.f, Stats.MassKg + MassDeltaKg);
	Stats.TireGrip = FMath::Max(0.3f, Stats.TireGrip + GripDelta);
	Stats.WheelieAccelLimit = FMath::Max(1.f, Stats.WheelieAccelLimit + WheelieLimitDelta);
	Stats.DragCdA = FMath::Max(0.05f, Stats.DragCdA * DragCdAMultiplier);
	Stats.ShiftTimeS = FMath::Max(0.02f, Stats.ShiftTimeS * ShiftTimeMultiplier);
	Stats.NitroBoost = FMath::Max(0.f, Stats.NitroBoost + NitroBoostDelta);
	Stats.NitroDurationS = FMath::Max(0.f, Stats.NitroDurationS + NitroDurationDeltaS);
	Stats.NitroOverRev = FMath::Max(0.f, Stats.NitroOverRev + NitroOverRevDelta);
	Stats.LowEndTorqueBonus = FMath::Max(0.f, Stats.LowEndTorqueBonus + LowEndTorqueDelta);
	Stats.LaunchBoost = FMath::Max(0.f, Stats.LaunchBoost + LaunchBoostDelta);

	Stats.DrivetrainEfficiency = FMath::Clamp(Stats.DrivetrainEfficiency + DrivetrainEfficiencyDelta, 0.1f, 1.f);

	Stats.LongestFrontSprocket = FMath::Max(Stats.FrontSprocket, Stats.LongestFrontSprocket + FrontSprocketUnlock);
	Stats.ShortestRearSprocket = FMath::Min(Stats.RearSprocket, Stats.ShortestRearSprocket - RearSprocketUnlock);
}

FMFStatModifier FMFStatModifier::Scaled(float Factor) const
{
	const float K = FMath::Max(0.f, Factor);
	// A gain grows with the grade; a drawback that comes with the part does not.
	const auto Gain = [K](float Delta, bool bHigherIsBetter)
	{
		return (Delta > 0.f) == bHigherIsBetter ? Delta * K : Delta;
	};
	const auto Ratio = [K](float Multiplier, bool bHigherIsBetter)
	{
		return (Multiplier > 1.f) == bHigherIsBetter ? 1.f + (Multiplier - 1.f) * K : Multiplier;
	};
	FMFStatModifier Out = *this;
	Out.TorqueMultiplier = Ratio(TorqueMultiplier, true);
	Out.RedlineRpmDelta = Gain(RedlineRpmDelta, true);
	Out.MassDeltaKg = Gain(MassDeltaKg, false);
	Out.GripDelta = Gain(GripDelta, true);
	Out.WheelieLimitDelta = Gain(WheelieLimitDelta, true);
	Out.DragCdAMultiplier = Ratio(DragCdAMultiplier, false);
	Out.ShiftTimeMultiplier = Ratio(ShiftTimeMultiplier, false);
	Out.NitroBoostDelta = Gain(NitroBoostDelta, true);
	Out.NitroDurationDeltaS = Gain(NitroDurationDeltaS, true);
	Out.NitroOverRevDelta = Gain(NitroOverRevDelta, true);
	Out.LowEndTorqueDelta = Gain(LowEndTorqueDelta, true);
	Out.LaunchBoostDelta = Gain(LaunchBoostDelta, true);
	Out.DrivetrainEfficiencyDelta = Gain(DrivetrainEfficiencyDelta, true);
	return Out;
}
