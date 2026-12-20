// MotorFighterz — NFS-style meeting points in the open world: ride up, press Enter, race.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFBikeTypes.h"
#include "MFRaceEvents.h"
#include "MFRaceDirector.generated.h"

class AMFCityGenerator;
class AMFDragRider;
class AMFGrenobleMap;
class AMFOpenWorldBike;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UTextRenderComponent;

UENUM(BlueprintType)
enum class EMFRacePhase : uint8
{
	Idle,       // riding around; a meeting point may be in reach
	Countdown,  // lined up on the start, controls locked
	Racing,
	Finished,   // results on screen
};

/** What the HUD needs, gathered in one call. */
struct FMFRaceHudInfo
{
	EMFRacePhase Phase = EMFRacePhase::Idle;
	/** Idle: the meeting point in reach, if any. */
	bool bPromptVisible = false;
	FString PromptKind;
	FString PromptName;
	float PromptLengthM = 0.f;
	float PromptBestS = -1.f;
	int32 PromptReward = 0;
	FString Difficulty;
	int32 MoneyEarned = 0;
	/** Countdown / race / results. */
	FString Kind;
	FString Name;
	float CountdownS = 0.f;
	float ElapsedS = 0.f;
	int32 Checkpoint = 0;
	int32 Checkpoints = 0;
	int32 Lap = 1;
	int32 Laps = 1;
	int32 Position = 1;
	/** Along the streets on a real route, as the crow flies on the grid. */
	float DistanceToNextM = 0.f;
	bool bMissedCheckpoint = false;
	bool bCanRecover = false;
	/** Angle from the bike's heading to where to ride (the line ahead on real streets), degrees, positive = right. */
	float BearingDeg = 0.f;
	/** Metres ahead (+) or behind (-) the rival. */
	float GapM = 0.f;
	bool bWon = false;
	float RivalTimeS = -1.f;
	float BestS = -1.f;
	bool bNewBest = false;
	/** Real streets: the street the next checkpoint stands in. */
	FString NextStreet;
	/** A street duel against one of the city's riders. */
	bool bDuel = false;
	bool bCanRestart = false;
	FString RivalName;
};

/**
 * Owns the city's race events. Idle, it shows a light beam, a pad and a banner over each meeting point and
 * offers the one the bike stops at. Started, it lines the bike and a rival up, counts down, drives
 * the checkpoint gate, the rival and the clock, then pays a reward and saves the best time.
 *
 * On the grid city it makes its own events (MFRaceEvents::MakeCityEvents). In Grenoble the game mode calls
 * SetupGrenoble: the races of grenoble_courses.json follow the real streets, and the street duels the city's
 * riders offer (AMFStreetRacers) run through StartDuel.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFRaceDirector : public AActor
{
	GENERATED_BODY()

public:
	AMFRaceDirector();

	virtual void Tick(float DeltaS) override;

	/** Enter / pad A: start the offered event, or leave the results. True when the press was used. */
	UFUNCTION(BlueprintCallable, Category = "Race")
	bool HandleAction();

	/** Starts an event wherever the bike is (tests, remote demos). */
	UFUNCTION(BlueprintCallable, Category = "Race")
	bool StartEvent(int32 Index);

	UFUNCTION(BlueprintCallable, Category = "Race")
	void CancelEvent();

	/** Only an unsettled countdown or race may be forfeited. */
	bool CanAbandonEvent() const;
	bool AbandonEvent();

	/** Restart an organised race still underway, without settling the abandoned run. */
	bool CanRestartEvent() const;
	bool RestartEvent();
	bool CanRecoverBike() const;
	bool RecoverBike();

	UFUNCTION(BlueprintPure, Category = "Race")
	EMFRacePhase GetPhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Race")
	int32 GetEventCount() const { return Events.Num(); }
	UFUNCTION(BlueprintPure, Category = "Race")
	int32 GetLastReward() const { return MoneyEarned; }

	/** Index of the event with this id (Grenoble ids may leave out their "grenoble-" prefix), INDEX_NONE if none. */
	int32 FindEvent(const FString& Id) const;

	/** Grenoble: the races of grenoble_courses.json on the real streets and the loops of the city's riders, in the
	 *  map's frame. Call once the map is loaded. False (logged) without the file: no races then. */
	bool SetupGrenoble(const AMFGrenobleMap& Map);
	bool IsGrenoble() const { return bGrenoble; }
	const TArray<FMFStreetLoop>& GetStreetLoops() const { return Loops; }
	/** A few metres before an event's meeting point, on the right lane, facing it (?Spot=<course id> at launch). */
	bool GetMeetingTransform(const FString& EventId, FTransform& Out) const;
	/** Idle with a meeting point in reach: Enter / Cross belongs to it. */
	bool HasPrompt() const { return Phase == EMFRacePhase::Idle && NearbyIndex != INDEX_NONE; }

	/** A street duel against one of the city's riders, on a route made where it rides (MFRaceEvents::MakeDuel). */
	bool StartDuel(const FMFRaceEventDef& Duel, const FMFBikeLook& RivalLook, const FLinearColor& RivalPaint, FName RacerId, FName BikeId,
		const FString& RacerName, float Pace);
	/** The rider of the duel on now (countdown, race or results), None otherwise. */
	FName GetDuelRacerId() const { return Phase != EMFRacePhase::Idle ? DuelRacerId : NAME_None; }
	/** How far the rival of the last event or duel rode along its route, metres. */
	float GetRivalDistanceM() const { return RivalRunner.GetDistanceM(); }
	const AMFDragRider* GetRivalForQA() const;

	void FillHud(FMFRaceHudInfo& Out) const;

	/** For the minimap: the events, and during a race its route, next checkpoint and rival (city metres). */
	const TArray<FMFRaceEventDef>& GetEvents() const { return Events; }
	bool GetRaceMap(TArray<FVector2D>& OutRoute, FVector2D& OutNext, FVector2D& OutRival) const;
	/** The same in world space, the route a point every ~15 m (Grenoble radar). */
	bool GetRaceMapWorld(TArray<FVector>& OutRoute, FVector& OutNext, FVector& OutRival) const;
	FVector2D ToCityM(const FVector& World) const;
	/** World position of a point in the races' metres (the grid city's, or Grenoble's frame), ZCm above it. */
	FVector ToWorld(const FVector2D& CityM, float ZCm = 0.f) const;

	static const TCHAR* CityMap;
	/** Grenoble events' ids start with it, so their records never mix with the old grid city's. */
	static const TCHAR* GrenoblePrefix;

	/** Relative to the project's Content folder: Tools/Grenoble/build_grenoble_courses.py writes it. */
	UPROPERTY(EditAnywhere, Category = "Race")
	FString CoursesFile = TEXT("NossenData/Grenoble/grenoble_courses.json");

	/** How close (metres) and how slow (km/h) the bike must be at a meeting point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	float MeetRadiusM = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	float MeetMaxSpeedKmh = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	float CheckpointRadiusM = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	float CountdownS = 3.f;

	/** Rival throttle and pace, 0.3..1 (1 = it rides the line perfectly with your bike). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	float RivalPace = 0.94f;

	/** Seconds the results stay up before riding on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race")
	float ResultsS = 8.f;

protected:
	virtual void BeginPlay() override;

private:
	AMFOpenWorldBike* GetBike() const;
	bool CanStart() const;
	/** Lines up the bike and the rival (in rival colours, or painted RivalPaint when its alpha is above 0). */
	bool Begin(const FMFRaceEventDef& Event, const FMFBikeLook& RivalLook, float Pace, bool bRivalLivery,
		const FLinearColor& RivalPaint = FLinearColor::Transparent);
	FMFBikeLook CurrentBikeLook() const;
	void PlaceBikeAtSpot();
	float FrameYaw() const;
	/** Local height (cm) of the ground here: a trace 30 m up and down (grid city). */
	float GroundZ(const FVector2D& CityM) const;
	/** Local height (cm) of the road here, a real route knowing it to within a metre: a short trace around HintCm,
	 *  HintCm itself when the trace finds nothing near (collision not there yet). */
	float RoadZ(const FVector2D& CityM, float HintCm) const;
	void LoadBestTimes();
	void BuildMarkers();
	/** A glowing banner across the road over the meeting point, black letters on both faces (read at dusk). */
	void AddBanner(const FMFRaceEventDef& Event, float ZCm);
	void ShowMarkers(bool bVisible);
	void ShowGate(bool bVisible);
	void PlaceGate();
	void PoseRival(float DeltaS);
	void Finish();
	int32 FindNearbyEvent() const;
	UMaterialInstanceDynamic* Glow(UStaticMeshComponent* Mesh, const FLinearColor& Color);
	void Paint(UStaticMeshComponent* Mesh, const FLinearColor& Color);
	UStaticMeshComponent* AddShape(const TCHAR* Name, const TCHAR* MeshPath);
	UTextRenderComponent* AddText(const FString& Words, float SizeCm, const FVector& World, const FRotator& Rotation);

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> MarkerMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> MarkerLabels;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> GateParts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> GateMaterials;

	UPROPERTY(Transient)
	TObjectPtr<AMFDragRider> Rival;

	UPROPERTY(Transient)
	TObjectPtr<AMFCityGenerator> City;

	/** The races' frame: the grid city's actor, or Grenoble's valley (centimetres, X east, Y south). */
	FTransform Frame = FTransform::Identity;
	bool bHasFrame = false;
	bool bGrenoble = false;

	TArray<FMFRaceEventDef> Events;
	TArray<FMFStreetLoop> Loops;
	TMap<FName, float> BestTimes;
	/** The event or duel on now: a copy, duels being made on the spot. */
	FMFRaceEventDef Active;
	bool bActive = false;
	/** The line the rider follows, laps included, and the distance at each of its points. */
	TArray<FVector2D> ActivePath;
	TArray<float> ActivePathCumM;
	TArray<FVector> RaceMapWorld;
	FName DuelRacerId;
	FString DuelRacerName;
	FMFRaceProgress Progress;
	FMFRivalRunner RivalRunner;
	EMFRacePhase Phase = EMFRacePhase::Idle;
	int32 ActiveIndex = INDEX_NONE;
	int32 NearbyIndex = INDEX_NONE;
	float PhaseTimeS = 0.f;
	float PlayerTimeS = 0.f;
	bool bWon = false;
	bool bNewBest = false;
	int32 MoneyEarned = 0;
	float RivalWheelbaseCm = 138.f;
	/** Back from the drag game on the grid city: the event whose meeting point the bike starts at (Spot=). */
	FName SpotId;
};
