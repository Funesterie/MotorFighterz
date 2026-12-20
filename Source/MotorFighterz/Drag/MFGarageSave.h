// MotorFighterz — persisted garage progress.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "MFBikeTypes.h"
#include "MFGarageSave.generated.h"

USTRUCT(BlueprintType)
struct FMFOwnedBike
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Garage")
	FName BikeId;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Garage")
	FMFBikeLoadout Loadout;

	/** 0 restores original art; other values select a saved body paint. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Garage")
	int32 PaintIndex = 0;

	/** Older pilot-colour setting, migrated to the jacket selection when loading version 5 saves. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Garage")
	int32 RiderPaintIndex = 0;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Garage|Rider")
	FMFRiderWardrobe RiderWardrobe;

	/** Additive save field: pre-pilot saves leave it unset and resolve to the standard pilot. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Garage|Rider")
	FName PilotId = NAME_None;
};

UCLASS()
class MOTORFIGHTERZ_API UMFGarageSave : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 StartingMoney = 1000;

	UPROPERTY(SaveGame)
	int32 Version = 6;

	UPROPERTY(SaveGame)
	int32 Money = StartingMoney;

	UPROPERTY(SaveGame)
	FName CurrentBikeId;

	UPROPERTY(SaveGame)
	TArray<FMFOwnedBike> Bikes;

	/** Next opponent on the ladder. */
	UPROPERTY(SaveGame)
	int32 LadderIndex = 0;

	/** Set once the last rung has been beaten. */
	UPROPERTY(SaveGame)
	bool bLadderComplete = false;

	UPROPERTY(SaveGame)
	int32 RacesRun = 0;

	UPROPERTY(SaveGame)
	int32 RacesWon = 0;

	UPROPERTY(SaveGame)
	TMap<FName, float> CityBestTimes;

	UPROPERTY(SaveGame)
	int32 CityRacesRun = 0;

	UPROPERTY(SaveGame)
	int32 CityRacesWon = 0;

	/** Trick points banked over every ride, and the biggest single combo: they unlock concessions. */
	UPROPERTY(SaveGame)
	int64 TrickPoints = 0;

	UPROPERTY(SaveGame)
	int64 BestCombo = 0;

	UPROPERTY(SaveGame)
	int32 CombosBanked = 0;

	/** How many times each concession restocked its shelves (index = tier). */
	UPROPERTY(SaveGame)
	TArray<int32> ConcessionRestocks;

	/** Reward parts rolled so far: seeds the next roll, so a reload never re-rolls a reward. */
	UPROPERTY(SaveGame)
	int32 RewardRolls = 0;

	UPROPERTY(SaveGame)
	int32 PartsWon = 0;

	// --- Grenoble: street duels, taxi and deliveries ---------------------------------------------

	/** Duels won against each of the city's riders: every defeat makes that rider a little faster. */
	UPROPERTY(SaveGame)
	TMap<FName, int32> StreetDuelWins;

	UPROPERTY(SaveGame)
	int32 StreetDuelsRun = 0;

	/** H / Share turned the duels off: the riders no longer challenge the player. */
	UPROPERTY(SaveGame)
	bool bStreetDuelsOff = false;

	UPROPERTY(SaveGame)
	int32 TaxiRides = 0;

	/** Sugar and herbal tea delivered to the city's (imaginary) shops. */
	UPROPERTY(SaveGame)
	int32 DeliveriesDone = 0;

	UPROPERTY(SaveGame)
	int32 SugarKgDelivered = 0;

	UPROPERTY(SaveGame)
	int32 TeaPacksDelivered = 0;

	/** The 3 kg of sugar at 2 a.m. to the police headquarters: why all that sugar, revealed. */
	UPROPERTY(SaveGame)
	bool bOperationDonutDone = false;

	/** Orders the police placed since. */
	UPROPERTY(SaveGame)
	int32 DonutRuns = 0;

	/** Add newly available personal vehicles without changing money, upgrades or race progress. */
	bool EnsureCollection(const TArray<FName>& BikeIds, FName FallbackBikeId);

	/** Select an owned vehicle; each entry keeps its own installed upgrades. */
	bool SelectOwnedBike(FName BikeId);

	/** In-memory transactions; caller validates catalog identity/prices and persists success. */
	bool PurchaseBike(FName BikeId, int32 Price);
	bool PurchaseUpgrade(EMFPartCategory Category, int32 Price, int32 MaxLevel);
	bool SetPaint(int32 PaintIndex, int32 PaintCount);
	bool SetRiderPaint(int32 PaintIndex, int32 PaintCount);
	bool SetRiderWardrobeStyle(EMFRiderWardrobeItem Item, int32 Style, int32 StyleCount);
	int32 RecordCityRace(FName EventId, bool bWon, float TimeS, int32 WinReward, int32 FinishReward);
	/** A street duel against one of the city's riders: pays, counts a win against that rider. No record time. */
	int32 RecordStreetDuel(FName RacerId, bool bWon, int32 WinReward, int32 FinishReward);
	/** A delivery dropped at a shop (or at the police, bPolice): pays, adds the goods to the totals; the first police
	 *  delivery is the Operation Donut. Returns the money earned. */
	int32 RecordDelivery(int32 Pay, int32 SugarKg, int32 TeaPacks, bool bPolice);

	/** Swaps the whole part of one category on the current bike (level and rarity), paying Price. */
	bool InstallPart(const FMFPartOffer& Part, int32 Price, int32 MaxLevel);
	/** Adds a banked combo to the totals. */
	void RecordTrickCombo(int64 Points);
	/** Money in, never past the int32 range. Returns what was actually added. */
	int32 AddMoney(int32 Amount);
	/** Money out (a fine), never below zero. Returns what was actually taken. */
	int32 TakeMoney(int32 Amount);
	int32 GetRestocks(int32 Tier) const;
	void Restock(int32 Tier);
	/** Installed part of the current bike, or a stock part when there is no bike. */
	FMFBikeLoadout GetCurrentLoadout() const;
};
