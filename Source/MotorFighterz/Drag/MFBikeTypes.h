// MotorFighterz — drag racing core types (stats, part upgrades, shift ratings).

#pragma once

#include "CoreMinimal.h"
#include "Misc/EnumRange.h"
#include "Engine/StaticMesh.h"
#include "UObject/SoftObjectPtr.h"
#include "MFBikeTypes.generated.h"

/** The three shelves of the owner's collection. */
UENUM(BlueprintType)
enum class EMFVehicleCategory : uint8
{
	Supermotard,
	Scooter,
	Cross,
	Count UMETA(Hidden)
};
ENUM_RANGE_BY_COUNT(EMFVehicleCategory, EMFVehicleCategory::Count);

/**
 * What a bike looks like in the race: meshes from SourceArt/Bike (make_bike.py, make_supermoto.py)
 * and the few measurements the puppet needs. Defaults = the generic enduro ridden by opponents.
 */
USTRUCT(BlueprintType)
struct FMFBikeLook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TSoftObjectPtr<UStaticMesh> BodyMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Bike/SM_MF_BikeBody.SM_MF_BikeBody")));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TSoftObjectPtr<UStaticMesh> FrontWheelMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Bike/SM_MF_Wheel.SM_MF_Wheel")));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TSoftObjectPtr<UStaticMesh> RearWheelMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Bike/SM_MF_Wheel.SM_MF_Wheel")));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float RearWheelRadiusCm = 33.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float FrontWheelRadiusCm = 34.5f;

	/** Scale of the front wheel mesh (the enduro reuses its rear wheel for the bigger 21" front). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float FrontWheelScale = 34.5f / 33.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	float WheelbaseCm = 138.f;

	/** End of the silencer in body space (Blender -Y is Unreal +Y). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FVector ExhaustTip = FVector(-12.f, 14.f, 78.f);

	/** Flames leave backwards (yaw 180) and up along the silencer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FRotator ExhaustDirection = FRotator(25.f, 180.f, 0.f);

	/** Who rides it (the generic motocross rider by default). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	TSoftObjectPtr<UStaticMesh> RiderMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Bike/SM_MF_Rider.SM_MF_Rider")));

	/** The rider meshes are modelled on the enduro seat; lower bikes move them down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FVector RiderOffset = FVector::ZeroVector;

	/** Centre of a delivery crate on the back seat, just behind the rider, in the rider's frame (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FVector CargoOffset = FVector(25.f, 0.f, 111.f);
};

/** Upgrade families, one track of stages each (CSR-style garage). */
UENUM(BlueprintType)
enum class EMFPartCategory : uint8
{
	Engine,
	Exhaust,
	Intake,
	Nitrous,
	Chassis,
	Tires,
	Gearbox,
	Count UMETA(Hidden)
};
ENUM_RANGE_BY_COUNT(EMFPartCategory, EMFPartCategory::Count);

/**
 * Colour grade of a part, on top of its level: every level of an epic exhaust gives more than the
 * same level in common (UMFBikeDefinition::RarityStatFactor). Lv3 epic beats Lv3 rare.
 */
UENUM(BlueprintType)
enum class EMFPartRarity : uint8
{
	Common,
	Uncommon,
	Rare,
	Epic,
	Legendary,
	Count UMETA(Hidden)
};
ENUM_RANGE_BY_COUNT(EMFPartRarity, EMFPartRarity::Count);

/** Independently selectable pilot clothing and equipment in the city garage dressing room. */
UENUM(BlueprintType)
enum class EMFRiderWardrobeItem : uint8
{
	Helmet,
	Jacket,
	Pants,
	Boots,
	Count UMETA(Hidden)
};
ENUM_RANGE_BY_COUNT(EMFRiderWardrobeItem, EMFRiderWardrobeItem::Count);

USTRUCT(BlueprintType)
struct FMFRiderWardrobe
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Rider|Wardrobe") int32 HelmetStyle = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Rider|Wardrobe") int32 JacketStyle = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Rider|Wardrobe") int32 PantsStyle = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Rider|Wardrobe") int32 BootsStyle = 0;

	int32 GetStyle(EMFRiderWardrobeItem Item) const
	{
		switch (Item)
		{
		case EMFRiderWardrobeItem::Helmet: return HelmetStyle;
		case EMFRiderWardrobeItem::Jacket: return JacketStyle;
		case EMFRiderWardrobeItem::Pants: return PantsStyle;
		case EMFRiderWardrobeItem::Boots: return BootsStyle;
		default: return 0;
		}
	}

	void SetStyle(EMFRiderWardrobeItem Item, int32 Style)
	{
		switch (Item)
		{
		case EMFRiderWardrobeItem::Helmet: HelmetStyle = Style; break;
		case EMFRiderWardrobeItem::Jacket: JacketStyle = Style; break;
		case EMFRiderWardrobeItem::Pants: PantsStyle = Style; break;
		case EMFRiderWardrobeItem::Boots: BootsStyle = Style; break;
		default: break;
		}
	}
};

/** How well a gear change was timed. */
UENUM(BlueprintType)
enum class EMFShiftQuality : uint8
{
	None,
	Early,
	Good,
	Perfect,
	Late
};

/** Everything the drag simulation needs to know about a bike + rider. */
USTRUCT(BlueprintType)
struct FMFBikeStats
{
	GENERATED_BODY()

	/**
	 * Defaults: Djeff's Beta RR 50 supermoto, Minarelli AM6 kitted to 80 cc, stock 12/53 chain kit.
	 * Real AM6 numbers: 6-speed box 36/12, 33/16, 29/19, 28/21, 25/24, 24/25; primary ~3.09 (22/68);
	 * 130/70-17 rear tyre. Djeff's check: ~140 km/h at 14000 rpm in 6th on a 13-14 front sprocket.
	 */
	/** Peak engine torque at the crank. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = "0.1"))
	float PeakTorqueNm = 9.f;

	/** Where the torque peak sits, as a fraction of the redline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = "0.3", ClampMax = "1.0"))
	float PeakTorqueRpmFraction = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = "1000"))
	float RedlineRpm = 12000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = "500"))
	float IdleRpm = 1800.f;

	/** Extra torque at low rpm (intake): adds LowEndTorqueBonus * (1 - rpm fraction) to the torque curve. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = "0.0"))
	float LowEndTorqueBonus = 0.f;

	/** Bike + rider. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chassis", meta = (ClampMin = "50"))
	float MassKg = 160.f;

	/** Rear tyre friction coefficient. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chassis", meta = (ClampMin = "0.3"))
	float TireGrip = 1.f;

	/** Extra drive fraction while the clutch bites at the start (tyres: speed off the line). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chassis", meta = (ClampMin = "0.0"))
	float LaunchBoost = 0.f;

	/** Acceleration (m/s^2) above which the front wheel lifts and power is wasted. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chassis", meta = (ClampMin = "1.0"))
	float WheelieAccelLimit = 8.4f;

	/** 130/70-17 supermoto rear tyre. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chassis", meta = (ClampMin = "0.1"))
	float WheelRadiusM = 0.307f;

	/** Frontal area x drag coefficient (m^2), rider tucked. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chassis", meta = (ClampMin = "0.05"))
	float DragCdA = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chassis", meta = (ClampMin = "0.0"))
	float RollingResistance = 0.015f;

	/** Gear ratios, first gear first (Minarelli AM6 stock box). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission")
	TArray<float> GearRatios = { 36.f / 12.f, 33.f / 16.f, 29.f / 19.f, 28.f / 21.f, 25.f / 24.f, 24.f / 25.f };

	/** Crank to gearbox reduction (AM6 22/68). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission", meta = (ClampMin = "1.0"))
	float PrimaryRatio = 68.f / 22.f;

	/** Chain kit: front sprocket (pignon) and rear sprocket (couronne) teeth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission", meta = (ClampMin = "8"))
	int32 FrontSprocket = 12;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission", meta = (ClampMin = "30"))
	int32 RearSprocket = 53;

	/** Largest front / smallest rear sprocket the garage may fit (gearbox upgrades unlock longer kits). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission")
	int32 LongestFrontSprocket = 12;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission")
	int32 ShortestRearSprocket = 53;

	/** Primary x chain reduction; derived from the fields above by UpdateFinalDrive(). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission", meta = (ClampMin = "1.0"))
	float FinalDrive = (68.f / 22.f) * 53.f / 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float DrivetrainEfficiency = 0.9f;

	/** Seconds without drive while the gear changes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transmission", meta = (ClampMin = "0.02"))
	float ShiftTimeS = 0.12f;

	/** Extra torque fraction while nitrous burns (0 = no kit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Nitrous", meta = (ClampMin = "0.0"))
	float NitroBoost = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Nitrous", meta = (ClampMin = "0.0"))
	float NitroDurationS = 0.f;

	/** While nitrous burns the limiter moves up by this fraction of the redline: more top speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Nitrous", meta = (ClampMin = "0.0"))
	float NitroOverRev = 0.f;

	bool HasNitro() const { return NitroBoost > 0.f && NitroDurationS > 0.f; }

	void UpdateFinalDrive() { FinalDrive = PrimaryRatio * static_cast<float>(RearSprocket) / static_cast<float>(FrontSprocket); }
};

/** Incremental effect of one upgrade stage. Multipliers stack multiplicatively, deltas add. */
USTRUCT(BlueprintType)
struct FMFStatModifier
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float TorqueMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float RedlineRpmDelta = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float MassDeltaKg = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float GripDelta = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float WheelieLimitDelta = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float DragCdAMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float ShiftTimeMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float NitroBoostDelta = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float NitroDurationDeltaS = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float NitroOverRevDelta = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float LowEndTorqueDelta = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float LaunchBoostDelta = 0.f;

	/** Unlocks front sprockets this many teeth larger (longer gearing: top speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	int32 FrontSprocketUnlock = 0;

	/** Unlocks rear sprockets this many teeth smaller (longer gearing: top speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	int32 RearSprocketUnlock = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Modifier")
	float DrivetrainEfficiencyDelta = 0.f;

	void ApplyTo(FMFBikeStats& Stats) const;

	/**
	 * The same stage made by a better brand: every gain times Factor (multipliers 1 + (m - 1) * Factor).
	 * Trade-offs (a lighter chassis losing a little grip) and the chain kits it unlocks stay as they are.
	 */
	FMFStatModifier Scaled(float Factor) const;
};

USTRUCT(BlueprintType)
struct FMFPartStage
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part", meta = (ClampMin = "0"))
	int32 Cost = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	FMFStatModifier Modifier;
};

/** Stage list for one category. Level 0 is stock; level N applies stages [0, N). */
USTRUCT(BlueprintType)
struct FMFPartTrack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	EMFPartCategory Category = EMFPartCategory::Engine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	TArray<FMFPartStage> Stages;
};

/** Installed upgrade level per category (missing = stock). */
USTRUCT(BlueprintType)
struct FMFBikeLoadout
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Loadout")
	TMap<EMFPartCategory, int32> Levels;

	/** Colour grade of each installed part (missing = common, like every part before rarities). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Loadout")
	TMap<EMFPartCategory, EMFPartRarity> Rarities;

	int32 GetLevel(EMFPartCategory Category) const
	{
		const int32* Level = Levels.Find(Category);
		return Level ? *Level : 0;
	}

	EMFPartRarity GetRarity(EMFPartCategory Category) const
	{
		const EMFPartRarity* Rarity = Rarities.Find(Category);
		return Rarity ? *Rarity : EMFPartRarity::Common;
	}
};

/** One part on a dealer's shelf or won as a reward. It replaces the whole part of its category. */
USTRUCT(BlueprintType)
struct FMFPartOffer
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	EMFPartCategory Category = EMFPartCategory::Engine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part", meta = (ClampMin = "1", ClampMax = "5"))
	int32 Level = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part")
	EMFPartRarity Rarity = EMFPartRarity::Common;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part", meta = (ClampMin = "0"))
	int32 Price = 0;

	bool IsValid() const { return Level > 0 && Category != EMFPartCategory::Count && Rarity != EMFPartRarity::Count; }
};
