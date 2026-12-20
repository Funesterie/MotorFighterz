// MotorFighterz — colour parts (level + rarity), concessions and rewards.
// Pure functions and transient saves only: never touches the player's save slot.
#include "Misc/AutomationTest.h"
#include "Kismet/GameplayStatics.h"
#include "MFBikeDefinition.h"
#include "MFCityGenerator.h"
#include "MFGarageSave.h"
#include "MFGarageSubsystem.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MFRarityTests
{
	FMFBikeLoadout Part(EMFPartCategory Category, int32 Level, EMFPartRarity Rarity)
	{
		FMFBikeLoadout Loadout;
		Loadout.Levels.Add(Category, Level);
		Loadout.Rarities.Add(Category, Rarity);
		return Loadout;
	}

	UMFGarageSave* MakeSave(const TArray<TObjectPtr<UMFBikeDefinition>>& Catalog)
	{
		TArray<FName> Ids;
		for (const UMFBikeDefinition* Bike : Catalog) { if (Bike->Price == 0) { Ids.Add(Bike->BikeId); } }
		UMFGarageSave* Save = NewObject<UMFGarageSave>();
		Save->EnsureCollection(Ids, TEXT("beta-rr-80"));
		return Save;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFRarityStatsTest, "MotorFighterz.Parts.RarityMultipliesEveryLevel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFRarityStatsTest::RunTest(const FString& Parameters)
{
	using namespace MFRarityTests;
	const auto Catalog = UMFGarageSubsystem::MakeCollection(GetTransientPackage());
	const UMFBikeDefinition* Bike = Catalog[0];
	const float Stock = Bike->ComputeStats(FMFBikeLoadout()).PeakTorqueNm;
	const float Common3 = Bike->ComputeStats(Part(EMFPartCategory::Engine, 3, EMFPartRarity::Common)).PeakTorqueNm;
	const float Rare3 = Bike->ComputeStats(Part(EMFPartCategory::Engine, 3, EMFPartRarity::Rare)).PeakTorqueNm;
	const float Epic3 = Bike->ComputeStats(Part(EMFPartCategory::Engine, 3, EMFPartRarity::Epic)).PeakTorqueNm;
	const float Common4 = Bike->ComputeStats(Part(EMFPartCategory::Engine, 4, EMFPartRarity::Common)).PeakTorqueNm;
	TestTrue(TEXT("A common part still upgrades the stock engine"), Common3 > Stock);
	TestTrue(TEXT("Lv3 rare beats Lv3 common"), Rare3 > Common3);
	TestTrue(TEXT("Lv3 epic beats Lv3 rare"), Epic3 > Rare3);
	TestTrue(TEXT("Lv3 epic even beats Lv4 common"), Epic3 > Common4);
	TestEqual(TEXT("Common parts keep the old numbers"), Common3, Stock * FMath::Pow(1.08f, 3.f), 0.01f);
	TestEqual(TEXT("Epic engine stage: +8 % x 1.4"), Epic3, Stock * FMath::Pow(1.112f, 3.f), 0.01f);

	// A drawback that comes with a part does not grow with its rarity; its gains do.
	FMFStatModifier Chassis;
	Chassis.MassDeltaKg = -3.5f;
	Chassis.GripDelta = -0.012f;
	Chassis.DragCdAMultiplier = 0.985f;
	const FMFStatModifier Legendary = Chassis.Scaled(1.6f);
	TestEqual(TEXT("Lighter by more"), Legendary.MassDeltaKg, -5.6f, 1e-4f);
	TestEqual(TEXT("Grip trade-off unchanged"), Legendary.GripDelta, -0.012f, 1e-6f);
	TestEqual(TEXT("Less drag by more"), Legendary.DragCdAMultiplier, 1.f - 0.015f * 1.6f, 1e-5f);

	const FMFBikeStats EpicExhaust = Bike->ComputeStats(Part(EMFPartCategory::Exhaust, 3, EMFPartRarity::Epic));
	TestEqual(TEXT("Exhaust Lv3 epic revs: 3 x 400 x 1.4 more"), EpicExhaust.RedlineRpm,
		Bike->BaseStats.RedlineRpm + 3.f * 400.f * 1.4f, 0.5f);
	TestTrue(TEXT("Power compares level and rarity together"),
		UMFBikeDefinition::PartPower(3, EMFPartRarity::Epic) > UMFBikeDefinition::PartPower(4, EMFPartRarity::Common));
	TestEqual(TEXT("Grade label"), UMFBikeDefinition::PartGradeText(3, EMFPartRarity::Epic), FString(TEXT("Lv3 · Épique")));
	TestEqual(TEXT("Stock label"), UMFBikeDefinition::PartGradeText(0, EMFPartRarity::Legendary), FString(TEXT("Série")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFRarityPricesTest, "MotorFighterz.Parts.PricesFollowLevelAndRarity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFRarityPricesTest::RunTest(const FString& Parameters)
{
	using namespace MFRarityTests;
	TestEqual(TEXT("Stage costs unchanged"), UMFBikeDefinition::StageCost(1), 250);
	TestEqual(TEXT("Stage 5 cost unchanged"), UMFBikeDefinition::StageCost(5), 2620);
	TestEqual(TEXT("Lv1 common = one stage"), UMFBikeDefinition::PartPrice(1, EMFPartRarity::Common), 250);
	TestEqual(TEXT("Lv3 epic = stages 1-3 x 2.7"), UMFBikeDefinition::PartPrice(3, EMFPartRarity::Epic), 4080);
	TestTrue(TEXT("Rarer costs more at the same level"),
		UMFBikeDefinition::PartPrice(3, EMFPartRarity::Legendary) > UMFBikeDefinition::PartPrice(3, EMFPartRarity::Epic));

	const auto Catalog = UMFGarageSubsystem::MakeCollection(GetTransientPackage());
	const UMFBikeDefinition* Bike = Catalog[0];
	TestEqual(TEXT("Common upgrade at the parts shop: stage price"),
		UMFGarageSubsystem::UpgradeCost(*Bike, Part(EMFPartCategory::Exhaust, 2, EMFPartRarity::Common), EMFPartCategory::Exhaust), 810);
	TestEqual(TEXT("Epic upgrade: stage price x 2.7"),
		UMFGarageSubsystem::UpgradeCost(*Bike, Part(EMFPartCategory::Exhaust, 2, EMFPartRarity::Epic), EMFPartCategory::Exhaust), 2190);
	TestEqual(TEXT("Maxed part has no upgrade"),
		UMFGarageSubsystem::UpgradeCost(*Bike, Part(EMFPartCategory::Exhaust, 5, EMFPartRarity::Rare), EMFPartCategory::Exhaust), -1);
	TestEqual(TEXT("Thousands"), UMFGarageSubsystem::FormatThousands(12345), FString(TEXT("12 345")));
	TestEqual(TEXT("Millions"), UMFGarageSubsystem::FormatThousands(1000000), FString(TEXT("1 000 000")));
	TestEqual(TEXT("Hundreds"), UMFGarageSubsystem::FormatThousands(999), FString(TEXT("999")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFConcessionStockTest, "MotorFighterz.Parts.ConcessionShelvesAndRewards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFConcessionStockTest::RunTest(const FString& Parameters)
{
	for (int32 Tier = 1; Tier <= UMFGarageSubsystem::ConcessionCount; ++Tier)
	{
		const FMFConcessionInfo& Info = UMFGarageSubsystem::GetConcessionInfo(Tier);
		if (Tier > 1)
		{
			// The unlock notices rely on it: a higher concession never opens before a lower one.
			const FMFConcessionInfo& Lower = UMFGarageSubsystem::GetConcessionInfo(Tier - 1);
			TestTrue(TEXT("More wins for higher tiers"), Info.WinsNeeded > Lower.WinsNeeded);
			TestTrue(TEXT("More points for higher tiers"), Info.PointsNeeded > Lower.PointsNeeded);
			TestTrue(TEXT("Better parts for higher tiers"), Info.MaxRarity > Lower.MaxRarity);
		}
		TSet<EMFPartCategory> Families;
		for (int32 Restock = 0; Restock < 6; ++Restock)
		{
			for (int32 Slot = 0; Slot < UMFGarageSubsystem::ConcessionStockSize; ++Slot)
			{
				const FMFPartOffer Offer = UMFGarageSubsystem::MakeConcessionOffer(Tier, Slot, Restock);
				TestTrue(TEXT("Offer is a real part"), Offer.IsValid());
				TestTrue(TEXT("Rarity in the dealer's range"), Offer.Rarity >= Info.MinRarity && Offer.Rarity <= Info.MaxRarity);
				TestTrue(TEXT("Level in the dealer's range"), Offer.Level >= Info.MinLevel && Offer.Level <= Info.MaxLevel);
				TestEqual(TEXT("Dealer price"), Offer.Price, UMFBikeDefinition::PartPrice(Offer.Level, Offer.Rarity));
				if (Slot == UMFGarageSubsystem::ConcessionStockSize - 1)
				{
					TestTrue(TEXT("Last slot holds the best grade"), Offer.Rarity == Info.MaxRarity);
				}
				if (Restock == 0)
				{
					Families.Add(Offer.Category);
				}
				const FMFPartOffer Again = UMFGarageSubsystem::MakeConcessionOffer(Tier, Slot, Restock);
				TestTrue(TEXT("Shelves are deterministic"), Again.Category == Offer.Category && Again.Level == Offer.Level && Again.Rarity == Offer.Rarity);
			}
		}
		TestEqual(TEXT("A fresh shelf shows four different families"), Families.Num(), UMFGarageSubsystem::ConcessionStockSize);

		for (int32 Seed = 0; Seed < 40; ++Seed)
		{
			const FMFPartOffer Reward = UMFGarageSubsystem::RollPart(Tier, Seed);
			TestTrue(TEXT("Reward rarity in tier"), Reward.Rarity >= Info.MinRarity && Reward.Rarity <= Info.MaxRarity);
			TestTrue(TEXT("Reward level in tier"), Reward.Level >= Info.MinLevel && Reward.Level <= Info.MaxLevel);
		}
	}
	TestEqual(TEXT("First wins: tier 1"), UMFGarageSubsystem::RaceRewardTier(1), 1);
	TestEqual(TEXT("Fourth win: tier 1"), UMFGarageSubsystem::RaceRewardTier(4), 1);
	TestEqual(TEXT("Fifth win: tier 2"), UMFGarageSubsystem::RaceRewardTier(5), 2);
	TestEqual(TEXT("Ninth win on: tier 3"), UMFGarageSubsystem::RaceRewardTier(40), 3);
	float Chance = 0.f;
	TestEqual(TEXT("Small combo: nothing"), UMFGarageSubsystem::ComboRewardTier(2999, Chance), 0);
	TestEqual(TEXT("3 000: tier 1"), UMFGarageSubsystem::ComboRewardTier(3000, Chance), 1);
	TestTrue(TEXT("Tier 1 only sometimes"), Chance > 0.f && Chance < 1.f);
	TestEqual(TEXT("6 000: tier 2"), UMFGarageSubsystem::ComboRewardTier(6500, Chance), 2);
	TestEqual(TEXT("12 000: tier 3"), UMFGarageSubsystem::ComboRewardTier(20000, Chance), 3);
	TestEqual(TEXT("Big combos always pay"), Chance, 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFInstallPartTest, "MotorFighterz.Parts.InstallAndSaveRarity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFInstallPartTest::RunTest(const FString& Parameters)
{
	using namespace MFRarityTests;
	const auto Catalog = UMFGarageSubsystem::MakeCollection(GetTransientPackage());
	UMFGarageSave* Save = MakeSave(Catalog);
	Save->Money = 5000;
	FMFPartOffer Exhaust;
	Exhaust.Category = EMFPartCategory::Exhaust;
	Exhaust.Level = 3;
	Exhaust.Rarity = EMFPartRarity::Epic;
	TestFalse(TEXT("Too expensive"), Save->InstallPart(Exhaust, 6000, 5));
	TestFalse(TEXT("Beyond the bike's track"), Save->InstallPart(Exhaust, 100, 2));
	TestEqual(TEXT("Refused installs do not charge"), Save->Money, 5000);
	TestTrue(TEXT("Installed"), Save->InstallPart(Exhaust, 4080, 5));
	TestEqual(TEXT("Paid"), Save->Money, 920);
	TestEqual(TEXT("Level replaced"), Save->GetCurrentLoadout().GetLevel(EMFPartCategory::Exhaust), 3);
	TestTrue(TEXT("Rarity replaced"), Save->GetCurrentLoadout().GetRarity(EMFPartCategory::Exhaust) == EMFPartRarity::Epic);
	TestTrue(TEXT("A shop level-up keeps the rarity"), Save->PurchaseUpgrade(EMFPartCategory::Exhaust, 900, 5));
	TestEqual(TEXT("Lv4 now"), Save->GetCurrentLoadout().GetLevel(EMFPartCategory::Exhaust), 4);
	TestTrue(TEXT("Still epic"), Save->GetCurrentLoadout().GetRarity(EMFPartCategory::Exhaust) == EMFPartRarity::Epic);

	Save->RecordTrickCombo(3899);
	Save->RecordTrickCombo(1200);
	Save->RecordTrickCombo(-5);
	TestEqual(TEXT("Trick total"), Save->TrickPoints, static_cast<int64>(5099));
	TestEqual(TEXT("Best combo"), Save->BestCombo, static_cast<int64>(3899));
	TestEqual(TEXT("Combos counted"), Save->CombosBanked, 2);
	Save->Restock(5);
	Save->Restock(5);
	TestEqual(TEXT("Slot restocks"), Save->GetRestocks(5), 2);
	TestEqual(TEXT("Other slots untouched"), Save->GetRestocks(4), 0);
	Save->Money = MAX_int32 - 10;
	TestEqual(TEXT("Money stops at the int32 limit"), Save->AddMoney(1000), 10);
	TestEqual(TEXT("Money capped"), Save->Money, MAX_int32);

	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Serialize"), UGameplayStatics::SaveGameToMemory(Save, Bytes))) { return false; }
	const UMFGarageSave* Reloaded = Cast<UMFGarageSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Reload"), Reloaded)) { return false; }
	TestTrue(TEXT("Rarity survives a reload"), Reloaded->GetCurrentLoadout().GetRarity(EMFPartCategory::Exhaust) == EMFPartRarity::Epic);
	TestEqual(TEXT("Trick total survives a reload"), Reloaded->TrickPoints, static_cast<int64>(5099));
	TestEqual(TEXT("Restocks survive a reload"), Reloaded->GetRestocks(5), 2);
	TestTrue(TEXT("Save carries the rarity version (4) or later"), Reloaded->Version >= 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDealerSitesTest, "MotorFighterz.Parts.ConcessionLotsAreClear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDealerSitesTest::RunTest(const FString& Parameters)
{
	// Footprint turns with the shop: its open front (+X) faces north at yaw -90.
	const FBox2D North = AMFCityGenerator::DealerFootprintM(FVector(100.f, 200.f, -90.f));
	TestEqual(TEXT("Facing north: front edge"), North.Min.Y, 166.5, 0.01);
	TestEqual(TEXT("Facing north: back edge"), North.Max.Y, 227.5, 0.01);
	TestEqual(TEXT("Facing north: width"), North.Max.X - North.Min.X, 54.0, 0.01);
	const FBox2D West = AMFCityGenerator::DealerFootprintM(FVector(100.f, 200.f, 180.f));
	TestEqual(TEXT("Facing west: front edge"), West.Min.X, 66.5, 0.01);

	const AMFCityGenerator* City = GetDefault<AMFCityGenerator>();
	TArray<FVector> Sites;
	City->GetDealerSites(Sites);
	if (!TestEqual(TEXT("One lot per concession"), Sites.Num(), UMFGarageSubsystem::ConcessionCount)) { return false; }
	TArray<FVector2D> Ring;
	City->GetRingRoadM(Ring);
	const FBox2D World = City->GetWorldBoundsM();
	const FBox2D CityBox(FVector2D(-10.f, -10.f), FVector2D(City->BlocksX * (City->BlockSizeM + City->RoadWidthM) + 10.f,
		City->BlocksY * (City->BlockSizeM + City->RoadWidthM) + 10.f));
	for (int32 Index = 0; Index < Sites.Num(); ++Index)
	{
		const FBox2D Lot = AMFCityGenerator::DealerFootprintM(Sites[Index]);
		TestTrue(TEXT("Lot inside the map"), World.IsInside(Lot.Min) && World.IsInside(Lot.Max));
		TestFalse(TEXT("Lot outside the city wall"), Lot.Intersect(CityBox));
		for (int32 Other = Index + 1; Other < Sites.Num(); ++Other)
		{
			TestFalse(TEXT("Lots do not overlap"), Lot.Intersect(AMFCityGenerator::DealerFootprintM(Sites[Other])));
		}
		for (int32 Point = 0; Point < Ring.Num(); ++Point)
		{
			// Sample the ring road and keep it clear of the building.
			const FVector2D A = Ring[Point];
			const FVector2D B = Ring[(Point + 1) % Ring.Num()];
			for (int32 Step = 0; Step <= 50; ++Step)
			{
				const FVector2D P = FMath::Lerp(A, B, Step / 50.f);
				TestTrue(TEXT("Ring road clear of the lot"), Lot.ComputeSquaredDistanceToPoint(P) > FMath::Square(City->RingRoadWidthM * 0.5f + 2.f));
			}
		}
	}
	return true;
}

#endif
