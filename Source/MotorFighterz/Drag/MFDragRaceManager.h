// MotorFighterz — runs one drag race: strip, lights, player + AI simulations, result.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFBikeTypes.h"
#include "MFDragSimulator.h"
#include "MFDragRaceManager.generated.h"

class AMFDragRider;
class UMFBikeDefinition;
class UAudioComponent;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EMFRaceState : uint8
{
	Idle,
	Countdown,
	Racing,
	Finished
};

/** How an AI rider launches and shifts. */
USTRUCT(BlueprintType)
struct FMFDragAIProfile
{
	GENERATED_BODY()

	/** Max distance (fraction of redline) between the AI launch rpm and the ideal one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI", meta = (ClampMin = "0", ClampMax = "0.5"))
	float LaunchRpmError = 0.08f;

	/** Rpm fraction the AI aims to shift at (0.93-0.985 is a perfect shift). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI", meta = (ClampMin = "0.5", ClampMax = "1"))
	float ShiftRpmFraction = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI", meta = (ClampMin = "0", ClampMax = "0.2"))
	float ShiftJitter = 0.02f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI")
	bool bUsesNitro = true;

	/** Share of the strip covered before the AI fires its nitrous. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI", meta = (ClampMin = "0", ClampMax = "1"))
	float NitroAtDistanceFraction = 0.4f;
};

USTRUCT(BlueprintType)
struct FMFRaceResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Result")
	float PlayerTimeS = -1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Result")
	float OpponentTimeS = -1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Result")
	bool bPlayerWon = false;

	UPROPERTY(BlueprintReadOnly, Category = "Result")
	float LaunchQuality = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Result")
	int32 PerfectShifts = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Result")
	int32 TotalShifts = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Result")
	float PlayerTopSpeedKmh = 0.f;

	/** Paid by the garage (0 when the race runs without one). */
	UPROPERTY(BlueprintReadOnly, Category = "Result")
	int32 MoneyEarned = 0;

	/** Ladder position this race was run at. */
	UPROPERTY(BlueprintReadOnly, Category = "Result")
	int32 RungIndex = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMFOnLightsChanged, int32, RedLightsLit);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMFOnGreenLight);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMFOnPlayerShift, EMFShiftQuality, Quality);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMFOnRaceFinished, const FMFRaceResult&, Result);

/**
 * Drop one in a level (or let AMFDragGameMode spawn it). The strip runs along the actor's
 * forward axis, start line at the actor location. Riders are spawned at BeginPlay.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFDragRaceManager : public AActor
{
	GENERATED_BODY()

public:
	AMFDragRaceManager();

	virtual void Tick(float DeltaS) override;

	/** Idle/Finished -> countdown. */
	UFUNCTION(BlueprintCallable, Category = "Race")
	void StartCountdown();

	/** Back to the start line, waiting for StartCountdown. */
	UFUNCTION(BlueprintCallable, Category = "Race")
	void ResetRace();

	UFUNCTION(BlueprintCallable, Category = "Race|Player")
	void SetPlayerThrottle(bool bHeld);

	UFUNCTION(BlueprintCallable, Category = "Race|Player")
	EMFShiftQuality PlayerShiftUp();

	UFUNCTION(BlueprintCallable, Category = "Race|Player")
	bool PlayerNitro();

	/** Pins the player's rpm before the green light (fraction of redline). For tests, demos and remote driving. */
	UFUNCTION(BlueprintCallable, Category = "Race|Player")
	void SetPlayerStagingRpmFraction(float RpmFraction);

	/** Garage screen: hides the opponent, whose lane the orbiting garage camera sweeps through. */
	UFUNCTION(BlueprintCallable, Category = "Race")
	void SetGarageView(bool bInGarage);

	/** The needle was inside the green zone when the light went green. */
	UFUNCTION(BlueprintPure, Category = "Race|Player")
	bool IsPlayerLaunchInGreen() const;

	UFUNCTION(BlueprintPure, Category = "Race")
	EMFRaceState GetRaceState() const { return State; }

	/** 0-3 red lights during the countdown. */
	UFUNCTION(BlueprintPure, Category = "Race")
	int32 GetRedLightsLit() const { return RedLightsLit; }

	UFUNCTION(BlueprintPure, Category = "Race")
	bool IsGreenLight() const { return State == EMFRaceState::Racing || State == EMFRaceState::Finished; }

	UFUNCTION(BlueprintPure, Category = "Race")
	float GetRaceDistanceM() const { return RaceDistanceM; }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	float GetPlayerRpmFraction() const { return PlayerSim.GetRpmFraction(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	int32 GetPlayerGear() const { return PlayerSim.GetGear(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	int32 GetPlayerGearCount() const { return PlayerSim.GetGearCount(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	float GetPlayerSpeedKmh() const { return PlayerSim.GetSpeedMps() * 3.6f; }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	float GetPlayerDistanceM() const { return PlayerSim.GetDistanceM(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	float GetPlayerElapsedS() const { return PlayerSim.GetElapsedS(); }

	UFUNCTION(BlueprintPure, Category = "Race")
	float GetOpponentDistanceM() const { return OpponentSim.GetDistanceM(); }

	/** Centre of the green launch zone (fraction of redline); the zone is +/- LaunchZoneHalfWidth. */
	UFUNCTION(BlueprintPure, Category = "Race|Player")
	float GetLaunchZoneCenter() const { return PlayerSim.GetOptimalLaunchRpmFraction(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	float GetLaunchZoneHalfWidth() const { return LaunchZoneHalfWidth; }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	EMFShiftQuality GetLastShiftQuality() const { return LastShiftQuality; }

	/** Seconds since the player's last gear change (large when none yet). */
	UFUNCTION(BlueprintPure, Category = "Race|Player")
	float GetTimeSinceLastShift() const;

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	bool IsPlayerNitroAvailable() const { return PlayerSim.CanUseNitro(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	bool IsPlayerNitroActive() const { return PlayerSim.IsNitroActive(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	bool IsPlayerWheelie() const { return PlayerSim.IsWheelie(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	bool IsPlayerWheelspin() const { return PlayerSim.IsWheelspin(); }

	UFUNCTION(BlueprintPure, Category = "Race|Player")
	bool IsPlayerFinished() const { return PlayerSim.IsFinished(); }

	UFUNCTION(BlueprintPure, Category = "Race")
	FMFRaceResult GetResult() const { return Result; }

	UFUNCTION(BlueprintPure, Category = "Race")
	AMFDragRider* GetPlayerRider() const { return PlayerRider; }

	UFUNCTION(BlueprintPure, Category = "Opponent")
	FText GetOpponentName() const { return OpponentName; }

	UPROPERTY(BlueprintAssignable, Category = "Race")
	FMFOnLightsChanged OnLightsChanged;

	UPROPERTY(BlueprintAssignable, Category = "Race")
	FMFOnGreenLight OnGreenLight;

	UPROPERTY(BlueprintAssignable, Category = "Race")
	FMFOnPlayerShift OnPlayerShift;

	UPROPERTY(BlueprintAssignable, Category = "Race")
	FMFOnRaceFinished OnRaceFinished;

	/** Quarter mile by default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race", meta = (ClampMin = "50"))
	float RaceDistanceM = 402.336f;

	/** Seconds per red light; green comes after the third. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race", meta = (ClampMin = "0.2"))
	float CountdownStepS = 1.f;

	/** Launch rpm inside centre +/- this counts as a good launch (drawn as the green zone). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race", meta = (ClampMin = "0.02", ClampMax = "0.3"))
	float LaunchZoneHalfWidth = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race", meta = (ClampMin = "1"))
	float LaneSpacingM = 4.f;

	/** Run-off after the finish line where the bikes brake to a stop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race", meta = (ClampMin = "20"))
	float RunOffM = 250.f;

	/** Null = default stock stats. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player")
	TObjectPtr<UMFBikeDefinition> PlayerBike;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player")
	FMFBikeLoadout PlayerLoadout;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player")
	FLinearColor PlayerColor = FLinearColor(0.95f, 0.4f, 0.05f);

	/** Null = default stock stats. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent")
	TObjectPtr<UMFBikeDefinition> OpponentBike;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent")
	FMFBikeLoadout OpponentLoadout;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent")
	FMFDragAIProfile OpponentProfile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent")
	FLinearColor OpponentColor = FLinearColor(0.1f, 0.35f, 0.95f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	TSubclassOf<AMFDragRider> RiderClass;

	/** 0 = new random seed each race. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent")
	int32 RandomSeed = 0;

	/**
	 * Take the player bike/loadout and the opponent from the garage save, and pay out results.
	 * Off = the bikes, loadouts and AI profile set on this actor are used as-is.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	bool bUseGarage = true;

protected:
	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> Root;

	/**
	 * Fixed exposure for the whole level. Auto exposure brightened the dark strip to mid-grey and
	 * washed out every dark colour (black bike, jeans), so the manager locks it.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<class UPostProcessComponent> Exposure;

	/** Manual exposure bias (0 looks right in the sun of DragStrip; +2 is already washed out). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	float ExposureBias = 0.f;

	/** Dark apron around the strip so the scene is not a white void. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Ground;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Strip;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> StartLine;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> FinishLine;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> LaneDivider;

	UPROPERTY(VisibleAnywhere, Category = "Audio")
	TObjectPtr<UAudioComponent> EngineIdleAudio;
	UPROPERTY(VisibleAnywhere, Category = "Audio")
	TObjectPtr<UAudioComponent> EngineMidAudio;
	UPROPERTY(VisibleAnywhere, Category = "Audio")
	TObjectPtr<UAudioComponent> EngineHighAudio;
	UPROPERTY(VisibleAnywhere, Category = "Audio")
	TObjectPtr<UAudioComponent> MusicAudio;
	UPROPERTY(VisibleAnywhere, Category = "Audio")
	TObjectPtr<UAudioComponent> NitroAudio;

private:
	struct FRiderVisual
	{
		float DistanceM = 0.f;
		float SpeedMps = 0.f;
	};

	FMFBikeStats ResolveStats(const UMFBikeDefinition* Bike, const FMFBikeLoadout& Loadout) const;
	class UMFGarageSubsystem* GetGarage() const;
	void PullFromGarage();
	FVector GetLaneStart(float LaneSign) const;
	void LayoutStrip();
	void SpawnRiders();
	void TickOpponentAI();
	void UpdateRaceAudio(float DeltaS);
	void UpdateRider(AMFDragRider* Rider, const FMFDragSimulator& Sim, FRiderVisual& Visual, float LaneSign, float DeltaS);
	void FinishRace();

	FMFDragSimulator PlayerSim;
	FMFDragSimulator OpponentSim;

	UPROPERTY(Transient)
	TObjectPtr<AMFDragRider> PlayerRider;

	UPROPERTY(Transient)
	TObjectPtr<AMFDragRider> OpponentRider;

	FRiderVisual PlayerVisual;
	FRiderVisual OpponentVisual;

	EMFRaceState State = EMFRaceState::Idle;
	float StateTimeS = 0.f;
	int32 RedLightsLit = 0;
	bool bPlayerThrottle = false;

	FRandomStream Rng;
	float OpponentShiftAt = 1.f;

	EMFShiftQuality LastShiftQuality = EMFShiftQuality::None;
	double LastShiftWorldTime = -1000.0;
	FMFRaceResult Result;
	FText OpponentName;
	int32 RungIndex = 0;
	bool bAudioNitroWasActive = false;
	float EngineStartupBlend = 0.f;
};
