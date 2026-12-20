// MotorFighterz — garage: money, part purchases, opponent ladder, save/load.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "MFBikeTypes.h"
#include "MFDragRaceManager.h"
#include "MFGarageSubsystem.generated.h"

class UMFBikeDefinition;
class UMFGarageSave;
struct FMFOwnedBike;

/** One opponent on the ladder. */
USTRUCT(BlueprintType)
struct FMFLadderRung
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Ladder")
	int32 Index = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Ladder")
	FText OpponentName;

	UPROPERTY(BlueprintReadOnly, Category = "Ladder")
	FMFBikeLoadout Loadout;

	UPROPERTY(BlueprintReadOnly, Category = "Ladder")
	FMFDragAIProfile Profile;

	UPROPERTY(BlueprintReadOnly, Category = "Ladder")
	int32 WinReward = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Ladder")
	int32 LossReward = 0;
};

/** Outcome of a concession purchase, for the shop's message line. */
enum class EMFPartPurchase : uint8
{
	Bought,
	Locked,
	NoSuchPart,
	NotBetter,
	TooExpensive,
	NoBike
};

/**
 * A dealer of colour parts, unlocked by progression: race wins or trick points banked, whichever
 * comes first. Tiers 1..UMFGarageSubsystem::ConcessionCount; the rewards use the same tiers.
 */
struct FMFConcessionInfo
{
	int32 Tier = 1;
	const TCHAR* Name = TEXT("");
	/** Where it stands, for the unlock notice. */
	const TCHAR* Place = TEXT("");
	EMFPartRarity MinRarity = EMFPartRarity::Uncommon;
	EMFPartRarity MaxRarity = EMFPartRarity::Rare;
	int32 MinLevel = 1;
	int32 MaxLevel = 3;
	int32 WinsNeeded = 0;
	int64 PointsNeeded = 0;
};

/** A line popped on the HUD for a few seconds: a part won, a concession unlocked. */
struct FMFGarageNotice
{
	FString Title;
	FString Detail;
	FLinearColor Color = FLinearColor::White;
	/** FPlatformTime::Seconds() when it was posted. */
	double TimeS = 0.0;
};

UCLASS()
class MOTORFIGHTERZ_API UMFGarageSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 LadderLength = 10;
	/** Body paints, 0 = authored materials; 7 (yellow) and 8 (orange) came with the brand dealers. */
	static constexpr int32 PaintCount = 9;
	static constexpr int32 RiderWardrobeStyleCount = 5;
	static const TCHAR* SaveSlot;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintPure, Category = "Garage")
	int32 GetMoney() const;

	UFUNCTION(BlueprintPure, Category = "Garage")
	UMFBikeDefinition* GetCurrentBike() const;

	UFUNCTION(BlueprintPure, Category = "Garage|Collection")
	UMFBikeDefinition* GetBikeDefinition(FName BikeId) const;

	UFUNCTION(BlueprintPure, Category = "Garage|Collection")
	bool OwnsBike(FName BikeId) const;

	/** Purchases from the catalog and selects the new vehicle, without replacing other entries. */
	UFUNCTION(BlueprintCallable, Category = "Garage|Collection")
	bool BuyBike(FName BikeId);

	UFUNCTION(BlueprintPure, Category = "Garage|Collection")
	FMFBikeLoadout GetBikeLoadout(FName BikeId) const;

	UFUNCTION(BlueprintPure, Category = "Garage|Paint")
	int32 GetPaintIndex(FName BikeId) const;

	UFUNCTION(BlueprintPure, Category = "Garage|Paint")
	int32 GetCurrentPaintIndex() const;

	UFUNCTION(BlueprintPure, Category = "Garage|Paint")
	FLinearColor GetCurrentPaintColor() const;

	/** Body paint is cosmetic and free; 0 restores the original materials. */
	UFUNCTION(BlueprintCallable, Category = "Garage|Paint")
	bool SetCurrentPaint(int32 PaintIndex);

	UFUNCTION(BlueprintPure, Category = "Garage|Rider")
	int32 GetCurrentRiderPaintIndex() const;

	UFUNCTION(BlueprintCallable, Category = "Garage|Rider")
	bool SetCurrentRiderPaint(int32 PaintIndex);

	UFUNCTION(BlueprintPure, Category = "Garage|Rider")
	FLinearColor GetCurrentRiderPaintColor() const;

	UFUNCTION(BlueprintPure, Category = "Garage|Rider")
	FMFRiderWardrobe GetCurrentRiderWardrobe() const;

	/** All selectable MetaHuman pilots, in a stable order shared by the garage and the mounted actors. */
	static TConstArrayView<FName> GetGaragePilotIds();
	static FString GetGaragePilotName(FName PilotId);
	/** A pilot follows the owned bike, not the account or the currently browsed shelf. */
	FName GetBikePilotId(FName BikeId) const;
	FName GetCurrentPilotId() const;
	bool SetBikePilot(FName BikeId, FName PilotId);

	UFUNCTION(BlueprintCallable, Category = "Garage|Rider")
	bool SetCurrentRiderWardrobeStyle(EMFRiderWardrobeItem Item, int32 Style);

	/** First unowned paid model in a shelf, shown by the garage dealer card. */
	UFUNCTION(BlueprintPure, Category = "Garage|Collection")
	UMFBikeDefinition* GetNextUnownedBike(EMFVehicleCategory Category) const;

	static FLinearColor PaintColor(int32 PaintIndex);
	static FString PaintName(int32 PaintIndex);
	static FLinearColor RiderPaintColor(int32 PaintIndex);
	static FString RiderPaintName(int32 PaintIndex);
	static FString WardrobeItemName(EMFRiderWardrobeItem Item);
	static FString RiderStyleName(EMFRiderWardrobeItem Item, int32 Style);
	static FLinearColor RiderStyleColor(EMFRiderWardrobeItem Item, int32 Style);

	UFUNCTION(BlueprintPure, Category = "Garage|Collection")
	TArray<UMFBikeDefinition*> GetBikesInCategory(EMFVehicleCategory Category) const;

	/** What a brand dealer sells: the paid models of that make, scooters first, then supermotards and cross. */
	TArray<UMFBikeDefinition*> GetBrandBikes(FName Brand) const;

	/** A delivered taxi client: fare plus tip into the save, a notice, saved. Returns what was earned. NightBonus: the
	 *  part of Fare that is the night premium, shown in the notice. */
	int32 ReportTaxiFare(int32 Fare, int32 Tip, const FString& From, const FString& To, int32 NightBonus = 0);

	/** A line on the HUD for a few seconds (the same as parts won and concessions unlocked). */
	void PostNotice(const FString& Title, const FString& Detail, const FLinearColor& Color) { PushNotice(Title, Detail, Color); }

	// --- Grenoble: street duels and deliveries ----------------------------------------------------

	/** A street duel finished: money, the win against that rider, a notice, saved. Returns what was earned. */
	int32 ReportStreetDuel(FName RacerId, const FString& RacerName, bool bWon, int32 WinReward, int32 FinishReward);
	int32 GetStreetDuelWins(FName RacerId) const;
	int32 GetStreetDuelWinsTotal() const;
	/** H / Share: whether the city's riders offer duels. Saved. */
	bool AreStreetDuelsOn() const;
	void SetStreetDuelsOn(bool bOn);
	/** "Inconnu", "Coursier du coin"... from the deliveries done. */
	static FString CourierTitle(int32 Deliveries);
	/** Sugar or tea dropped at a shop (bPolice: at the police headquarters): money, totals, a notice, saved. */
	int32 ReportDelivery(int32 Fare, int32 Tip, int32 SugarKg, int32 TeaPacks, bool bPolice, const FString& Title, const FString& Detail);
	/** A patrol's fine: taken from the money (never below zero), a notice, saved. Returns what was paid. */
	int32 PayFine(int32 Euros, const FString& Title, const FString& Detail);
	int32 GetDeliveriesDone() const;
	int32 GetSugarKgDelivered() const;
	int32 GetTeaPacksDelivered() const;
	bool IsOperationDonutDone() const;
	int32 GetTaxiRides() const;

	UFUNCTION(BlueprintCallable, Category = "Garage|Collection")
	bool SelectBike(FName BikeId);

	UFUNCTION(BlueprintCallable, Category = "Garage|Collection")
	bool SelectCategory(EMFVehicleCategory Category);

	UFUNCTION(BlueprintCallable, Category = "Garage|Collection")
	bool CycleBike(int32 Direction);

	UFUNCTION(BlueprintCallable, Category = "Garage|Collection")
	bool CycleCategory(int32 Direction);

	UFUNCTION(BlueprintPure, Category = "Garage")
	FMFBikeLoadout GetCurrentLoadout() const;

	UFUNCTION(BlueprintPure, Category = "Garage")
	FMFBikeStats GetCurrentStats() const;

	UFUNCTION(BlueprintPure, Category = "Garage")
	int32 GetPartLevel(EMFPartCategory Category) const;

	/** Price of the next stage, -1 when maxed out. */
	UFUNCTION(BlueprintPure, Category = "Garage")
	int32 GetNextUpgradeCost(EMFPartCategory Category) const;

	/** Buys and installs the next stage if affordable. Saves on success. */
	UFUNCTION(BlueprintCallable, Category = "Garage")
	bool BuyUpgrade(EMFPartCategory Category);

	UFUNCTION(BlueprintPure, Category = "Garage")
	FMFLadderRung GetCurrentRung() const;

	UFUNCTION(BlueprintPure, Category = "Garage")
	bool IsLadderComplete() const;

	UFUNCTION(BlueprintPure, Category = "Garage")
	int32 GetRacesWon() const;

	UFUNCTION(BlueprintPure, Category = "Garage")
	int32 GetRacesRun() const;

	/** Pays out, advances the ladder on a win, saves. Returns the money earned. */
	UFUNCTION(BlueprintCallable, Category = "Garage")
	int32 ReportRace(const FMFRaceResult& Result);

	/** City events have their own records and never advance the drag ladder. Caller reports once per finish. */
	UFUNCTION(BlueprintCallable, Category = "Garage|City")
	int32 ReportCityRace(FName EventId, bool bWon, float TimeS, int32 WinReward, int32 FinishReward);

	UFUNCTION(BlueprintPure, Category = "Garage|City")
	float GetCityBestTime(FName EventId) const;

	// --- Colour parts, concessions and rewards -------------------------------------------------

	static constexpr int32 ConcessionCount = 3;
	static constexpr int32 ConcessionStockSize = 4;
	/** Share of its dealer price a won part brings when the installed one is already better. */
	static constexpr float ResaleShare = 0.3f;

	static const FMFConcessionInfo& GetConcessionInfo(int32 Tier);
	/** "2 victoires ou 5 000 pts de figures". */
	static FString ConcessionRequirement(int32 Tier);
	/** One shelf slot; each slot restocks on its own once bought. */
	static FMFPartOffer MakeConcessionOffer(int32 Tier, int32 Slot, int32 Restock);
	/** A reward part of the given tier (same rarities and levels as that tier's concession). */
	static FMFPartOffer RollPart(int32 Tier, int32 Seed);
	/** Next stage at the parts shop: the stage price times the rarity of the installed part, -1 at max. */
	static int32 UpgradeCost(const UMFBikeDefinition& Bike, const FMFBikeLoadout& Loadout, EMFPartCategory Category);
	/** Reward tier of a race won with this many wins in total: 1-4 tier 1, 5-8 tier 2, then tier 3. */
	static int32 RaceRewardTier(int32 TotalWins);
	/** Tier a banked combo may win (0 for none) and the chance it does. */
	static int32 ComboRewardTier(int64 Points, float& OutChance);
	static int64 ComboRewardThreshold(int32 Tier);
	/** 12345 -> "12 345". */
	static FString FormatThousands(int64 Value);

	bool IsConcessionUnlocked(int32 Tier) const;
	/** "Victoires 1/2  ·  Figures 3 200/5 000 pts". */
	FString GetConcessionProgress(int32 Tier) const;
	TArray<FMFPartOffer> GetConcessionStock(int32 Tier) const;
	/** Buys and fits an offer on the current bike; refused when the installed part is as good. Saves. */
	EMFPartPurchase BuyConcessionPart(int32 Tier, int32 Slot);
	EMFPartRarity GetPartRarity(EMFPartCategory Category) const;
	bool IsBetterThanInstalled(const FMFPartOffer& Part) const;
	/** City races plus drag ladder races won. */
	int32 GetTotalWins() const;
	int64 GetTrickPoints() const;
	int64 GetBestCombo() const;
	int32 GetPartsWon() const;
	/** Banks a trick combo into the save: totals, unlocks, maybe a reward part. Saves. */
	void ReportTrickCombo(int64 Points);
	const TArray<FMFGarageNotice>& GetNotices() const { return Notices; }
	/** Changes whenever a part of the current bike changes, so a bike on the move can refresh its stats. */
	int32 GetLoadoutSerial() const { return LoadoutSerial; }

	/** Wipes the save back to a stock bike. */
	UFUNCTION(BlueprintCallable, Category = "Garage")
	void ResetProgress();

	/** Opponent for ladder position Index, built against the given bike. */
	static FMFLadderRung MakeLadderRung(int32 Index, const UMFBikeDefinition& Bike);

	/** Quarter-mile time of a clean run: launch in the window (plus an offset), shifts at ShiftRpmFraction. */
	static float PredictTime(const FMFBikeStats& Stats, bool bUseNitro, float ShiftRpmFraction = 0.96f,
		float LaunchOffset = 0.f, float DistanceM = 402.336f);

	/** Default bike built in code until bikes live in data assets. */
	static UMFBikeDefinition* MakeStarterBike(UObject* Outer);

	/** Six personal vehicles (Price=0), purchasable fictional NOSSEN editions, and the models the brand dealers of
	 *  Grenoble sell (real names, provisional arcade tuning, drawn with the supermotard, scooter and cross meshes). */
	static TArray<TObjectPtr<UMFBikeDefinition>> MakeCollection(UObject* Outer);

private:
	FMFOwnedBike* FindCurrentBike() const;
	void EnsureCollection();
	bool Save();
	/** Rolls a part: fitted when it beats the installed one, sold otherwise. */
	FMFPartOffer GrantRewardPart(int32 Tier, const FString& Reason);
	void PushNotice(const FString& Title, const FString& Detail, const FLinearColor& Color);
	int32 CountUnlockedConcessions() const;
	void AnnounceUnlocks(int32 UnlockedBefore);

	TArray<FMFGarageNotice> Notices;
	int32 LoadoutSerial = 0;

	UPROPERTY(Transient)
	TObjectPtr<UMFGarageSave> SaveData;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMFBikeDefinition>> Catalog;
};
