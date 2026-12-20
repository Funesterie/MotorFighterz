// MotorFighterz — the riders of Grenoble: they ride loops of real streets, and ride up to one to race it.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFBikeTypes.h"
#include "MFStreetRacers.generated.h"

class AMFDragRider;
class AMFOpenWorldBike;
class AMFRaceDirector;

/** What the HUD shows of one rider. */
struct FMFStreetRacerView
{
	FString Name;
	FString Brand;
	FString LoopName;
	FVector World = FVector::ZeroVector;
	float DistanceM = 0.f;
	/** Duels the player won against this rider (each makes it a little faster). */
	int32 Wins = 0;
	int32 WinReward = 0;
	bool bDueling = false;
};

/**
 * Six riders, made up, each on a bike of a make sold in Grenoble, ride the loops of grenoble_courses.json round and
 * round (ghosts: no collision). Stop or ride next to one, Enter / Cross, and AMFRaceDirector runs a street duel from
 * where it rides: 1.8 km along its loop, rider against rider, like meeting a racer in a Need for Speed. H / Share
 * turns the challenges off and on (saved); the riders keep riding either way.
 *
 * The game is solo: the other riders are the game's, a duel against another player would need a network mode.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFStreetRacers : public AActor
{
	GENERATED_BODY()

public:
	AMFStreetRacers();

	virtual void Tick(float DeltaS) override;

	/** The loops the director read with the courses; a rider per entry of the cast whose loop exists. */
	void Setup(AMFRaceDirector& InDirector);

	/** Enter / Cross near a rider: the duel. True when the press was used. */
	bool HandleAction();
	/** H / Share: challenges on or off (saved). */
	void ToggleDuels();
	bool AreDuelsOn() const;

	/** The rider offering a duel now, INDEX_NONE when none is in reach (or the duels are off). */
	int32 GetPromptIndex() const { return PromptIndex; }
	int32 GetRacerCount() const { return Racers.Num(); }
	bool GetRacerView(int32 Index, FMFStreetRacerView& Out) const;

	/** QA (-GrenobleDuelQA): the bike follows a rider, 12 m behind it, until a duel starts. */
	void FollowForQA(int32 Index) { QAFollowIndex = Index; }
	/** QA: the duel against a rider, wherever the bike is. */
	bool StartDuelForQA(int32 Index);
	const AMFDragRider* GetPuppetForQA(int32 Index) const;

	/** How close the bike must be to a rider to challenge it, metres. */
	UPROPERTY(EditAnywhere, Category = "Street racers")
	float ChallengeRadiusM = 45.f;

	UPROPERTY(EditAnywhere, Category = "Street racers")
	float DuelLengthM = 1800.f;

	UPROPERTY(EditAnywhere, Category = "Street racers")
	int32 DuelWinReward = 300;

	UPROPERTY(EditAnywhere, Category = "Street racers")
	int32 DuelFinishReward = 60;

	/** No new challenge from a rider for this long after racing it, seconds. */
	UPROPERTY(EditAnywhere, Category = "Street racers")
	float RematchDelayS = 20.f;

private:
	struct FRacer
	{
		FName Id;
		FString Name;
		FName Brand;
		FName BikeId;
		int32 Loop = INDEX_NONE;
		float S = 0.f;
		float SpeedMps = 0.f;
		float CruiseMps = 13.f;
		/** Pace in a duel before any defeat, 0.88..0.99. */
		float BasePace = 0.93f;
		FMFBikeLook Look;
		float HeadingDeg = 0.f;
		float LeanDeg = 0.f;
		bool bDueling = false;
		float DuelStartS = 0.f;
		float RematchS = 0.f;
	};

	AMFOpenWorldBike* GetBike() const;
	bool CanChallenge(const AMFOpenWorldBike& Bike) const;
	bool StartDuel(int32 Index);
	void Ride(FRacer& Racer, AMFDragRider& Puppet, float DeltaS);
	int32 WinReward(const FRacer& Racer) const;
	float DuelPace(const FRacer& Racer) const;
	int32 Wins(const FRacer& Racer) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AMFDragRider>> Puppets;

	TWeakObjectPtr<AMFRaceDirector> Director;
	TArray<FRacer> Racers;
	int32 PromptIndex = INDEX_NONE;
	float PromptGraceS = 0.f;
	int32 QAFollowIndex = INDEX_NONE;
};
