// MotorFighterz — a buyable bike: base stats plus its upgrade tracks.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MFBikeTypes.h"
#include "MFBikeDefinition.generated.h"

UCLASS(BlueprintType)
class MOTORFIGHTERZ_API UMFBikeDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	FName BikeId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	EMFVehicleCategory VehicleCategory = EMFVehicleCategory::Supermotard;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	FText EditionName;

	/** Make, as the brand dealers of Grenoble spell it ("Yamaha", "BMW Motorrad"...). A dealer sells its make's
	 *  paid models; the Garage 38 sells the NOSSEN editions and keeps every bike already owned. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	FName Brand;

	/** Body paint (UMFGarageSubsystem::PaintColor) a brand dealer puts on the bike it sells; 0 keeps the authored materials. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike", meta = (ClampMin = "0"))
	int32 BrandPaint = 0;

	/** Simplified automatic race control for scooters; not a mechanical CVT simulation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	bool bAutomaticTransmission = false;

	/** Collection additions use provisional game balance, not measured vehicle specifications. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	bool bProvisionalTuning = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike", meta = (ClampMin = "0"))
	int32 Price = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	FMFBikeStats BaseStats;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bike")
	FMFBikeLook Look;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Upgrades")
	TArray<FMFPartTrack> PartTracks;

	/** Base stats with every installed stage applied, each scaled by the rarity of its part. */
	UFUNCTION(BlueprintPure, Category = "Bike")
	FMFBikeStats ComputeStats(const FMFBikeLoadout& Loadout) const;

	UFUNCTION(BlueprintPure, Category = "Upgrades")
	int32 GetMaxLevel(EMFPartCategory Category) const;

	/** Price of the next stage, or -1 when the track is maxed out. */
	UFUNCTION(BlueprintPure, Category = "Upgrades")
	int32 GetNextUpgradeCost(EMFPartCategory Category, int32 CurrentLevel) const;

	/** Replaces PartTracks with a generic 5-stage progression for every category. */
	UFUNCTION(CallInEditor, Category = "Upgrades")
	void FillDefaultPartTracks();

	static TArray<FMFPartTrack> MakeDefaultPartTracks();

	static constexpr int32 MaxPartLevel = 5;

	/** Rarity of a part: French name, colour, how much each of its levels gives, what it costs. */
	static FString RarityName(EMFPartRarity Rarity);
	/** "PIÈCE ÉPIQUE": the adjective agreed and in capitals, for notices. */
	static FString RarityTitle(EMFPartRarity Rarity);
	static FLinearColor RarityColor(EMFPartRarity Rarity);
	/** "Échappement", "Transmission"... */
	static FString PartName(EMFPartCategory Category);
	static float RarityStatFactor(EMFPartRarity Rarity);
	static float RarityPriceFactor(EMFPartRarity Rarity);
	/** Generic price of one stage: 250, 450, 810, 1460, 2620. */
	static int32 StageCost(int32 Stage);
	/** Dealer price of a whole part: every stage up to Level, times its rarity. */
	static int32 PartPrice(int32 Level, EMFPartRarity Rarity);
	/** What a part gives in total, to compare two parts: Level x rarity factor. */
	static float PartPower(int32 Level, EMFPartRarity Rarity);
	/** "Lv3 · Épique", or "Série" for a stock part. */
	static FString PartGradeText(int32 Level, EMFPartRarity Rarity);
	/** Grey for stock parts, the rarity colour otherwise. */
	static FLinearColor PartGradeColor(int32 Level, EMFPartRarity Rarity);

	/** Fits the unlocked chain kit (front/rear sprockets) with the best quarter mile, then sets FinalDrive. */
	static void FitBestChainKit(FMFBikeStats& Stats);

	const FMFPartTrack* FindTrack(EMFPartCategory Category) const;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
