// MotorFighterz — deterministic 1D drag race simulation (one bike, straight line).
//
// Race flow, CSR-style:
//   Staging  : the rider holds the throttle to keep the needle in the launch window.
//   Launch() : green light, clutch drops; launch quality comes from the staging rpm.
//   Racing   : full throttle is automatic; the rider only shifts up and fires nitrous.
//   Finished : distance reached, finish time interpolated inside the last step.
//
// Physics runs on a fixed step so a race gives the same time at any frame rate.

#pragma once

#include "CoreMinimal.h"
#include "MFBikeTypes.h"

class MOTORFIGHTERZ_API FMFDragSimulator
{
public:
	enum class EPhase : uint8
	{
		Staging,
		Racing,
		Shifting,
		Finished
	};

	static constexpr float FixedStepS = 1.f / 240.f;
	static constexpr float LaunchClutchS = 0.6f;
	static constexpr float PerfectShiftBonus = 0.06f;
	static constexpr float PerfectShiftBonusS = 0.8f;

	void Reset(const FMFBikeStats& InStats, float InDistanceM);

	/** Staging only: rev up while held, fall back to idle when released. */
	void SetThrottle(bool bHeld);

	/** Staging only: pin the rpm (AI riders, tests). */
	void SetStagingRpm(float InRpm);

	void Launch();

	/** Returns the rating of the change, or None when no shift happened. */
	EMFShiftQuality ShiftUp();

	/** Fires the nitrous once per race. Returns false when unavailable. */
	bool TriggerNitro();

	void Tick(float DeltaS);

	EPhase GetPhase() const { return Phase; }
	bool IsFinished() const { return Phase == EPhase::Finished; }
	float GetRpm() const { return Rpm; }
	float GetRpmFraction() const { return Rpm / Stats.RedlineRpm; }
	int32 GetGear() const { return GearIndex + 1; }
	int32 GetGearCount() const { return Stats.GearRatios.Num(); }
	float GetSpeedMps() const { return SpeedMps; }
	float GetDistanceM() const { return DistanceM; }
	float GetTargetDistanceM() const { return TargetDistanceM; }
	float GetElapsedS() const { return ElapsedS; }
	float GetFinishTimeS() const { return FinishTimeS; }
	float GetLaunchQuality() const { return LaunchQuality; }
	/** |launch rpm - ideal launch rpm| at the green light, as a fraction of the redline. */
	float GetLaunchError() const { return LaunchError; }
	EMFShiftQuality GetLastShiftQuality() const { return LastShiftQuality; }
	bool IsWheelie() const { return bWheelie; }
	bool IsWheelspin() const { return bWheelspin; }
	bool IsNitroActive() const { return NitroRemainingS > 0.f; }
	bool CanUseNitro() const { return Stats.HasNitro() && !bNitroUsed; }
	const FMFBikeStats& GetStats() const { return Stats; }

	/** Centre of the green launch window, as a fraction of the redline. */
	float GetOptimalLaunchRpmFraction() const;

	static EMFShiftQuality RateShift(float RpmFraction);
	static float TorqueCurve(float RpmFraction, float PeakFraction);

	/**
	 * Runs a whole race with a scripted rider. Used by AI opponents, balancing and tests.
	 * Returns the finish time, or -1 if the bike never finishes.
	 */
	static float SimulateRun(const FMFBikeStats& Stats, float DistanceM, float LaunchRpmFraction,
		float ShiftRpmFraction, bool bUseNitro, float FrameDeltaS = 1.f / 60.f);

	/**
	 * Flat-out top speed on a long straight with clean shifts. With bNitroAtTop the nitrous is fired
	 * once the bike stops gaining speed, so its over-rev shows in the result.
	 */
	static float SimulateTopSpeedMps(const FMFBikeStats& Stats, bool bNitroAtTop);

private:
	void Step(float Dt);
	float WheelRpmInGear(int32 InGearIndex) const;

	FMFBikeStats Stats;
	EPhase Phase = EPhase::Staging;

	float TargetDistanceM = 402.336f;
	float Rpm = 0.f;
	float SpeedMps = 0.f;
	float DistanceM = 0.f;
	float ElapsedS = 0.f;
	float AccumulatorS = 0.f;
	float FinishTimeS = -1.f;
	int32 GearIndex = 0;

	bool bThrottleHeld = false;
	bool bPinnedStagingRpm = false;

	float LaunchQuality = 0.f;
	float LaunchError = 1.f;
	float LaunchEfficiency = 1.f;
	float ClutchRemainingS = 0.f;
	float ClutchRpm = 0.f;

	float ShiftRemainingS = 0.f;
	float PerfectBonusRemainingS = 0.f;
	EMFShiftQuality LastShiftQuality = EMFShiftQuality::None;

	float NitroRemainingS = 0.f;
	bool bNitroUsed = false;

	bool bWheelie = false;
	bool bWheelspin = false;
};
