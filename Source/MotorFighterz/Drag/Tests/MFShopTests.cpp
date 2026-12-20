// All transactions operate on transient save objects: never write the player's real save slot.
#include "Misc/AutomationTest.h"
#include "Kismet/GameplayStatics.h"
#include "MFBikeDefinition.h"
#include "MFGarageSave.h"
#include "MFGarageSubsystem.h"
#include "UObject/Package.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace MFShopTests
{
	TArray<FName> PersonalIds(const TArray<TObjectPtr<UMFBikeDefinition>>& Catalog)
	{
		TArray<FName> Ids;
		for (const UMFBikeDefinition* Bike : Catalog) { if (Bike->Price == 0) { Ids.Add(Bike->BikeId); } }
		return Ids;
	}
	const FMFOwnedBike* Owned(const UMFGarageSave& Save, FName Id)
	{
		return Save.Bikes.FindByPredicate([Id](const FMFOwnedBike& Bike) { return Bike.BikeId == Id; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFShopPurchaseTest, "MotorFighterz.Shop.PurchaseAndMigrationDoNotGrantLockedBikes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFShopPurchaseTest::RunTest(const FString& Parameters)
{
	const auto Catalog = UMFGarageSubsystem::MakeCollection(GetTransientPackage());
	const auto Ids = MFShopTests::PersonalIds(Catalog);
	UMFGarageSave* Save = NewObject<UMFGarageSave>();
	Save->Version = 2;
	Save->Money = 4000;
	Save->LadderIndex = 8;
	Save->RacesRun = 27;
	Save->RacesWon = 8;
	Save->CurrentBikeId = TEXT("beta-rr-80");
	Save->EnsureCollection(Ids, TEXT("beta-rr-80"));
	Save->Bikes[0].Loadout.Levels.Add(EMFPartCategory::Engine, 4);
	const FName BuyId(TEXT("nossen-sprint-r"));
	TestEqual(TEXT("Legacy personal vehicles stay owned"), Save->Bikes.Num(), 6);
	TestEqual(TEXT("Migration does not alter money"), Save->Money, 4000);
	TestFalse(TEXT("A catalog-only vehicle cannot be equipped"), Save->SelectOwnedBike(BuyId));
	TestFalse(TEXT("Insufficient money never grants a vehicle"), Save->PurchaseBike(TEXT("nossen-sm-r"), 5800));
	TestEqual(TEXT("Failed transaction leaves money unchanged"), Save->Money, 4000);
	TestFalse(TEXT("Negative prices cannot create currency"), Save->PurchaseBike(BuyId, -3200));
	TestTrue(TEXT("Purchase succeeds at catalog price"), Save->PurchaseBike(BuyId, 3200));
	TestEqual(TEXT("Exact price debited once"), Save->Money, 800);
	TestEqual(TEXT("New purchase becomes selected"), Save->CurrentBikeId, BuyId);
	Save->Money = 4000; // Enough for another purchase: reject ownership itself, not insufficient funds.
	TestFalse(TEXT("Duplicate purchases cannot charge again"), Save->PurchaseBike(BuyId, 3200));
	TestEqual(TEXT("Duplicate rejection retains all currency"), Save->Money, 4000);
	TestEqual(TEXT("No duplicate ownership"), Save->Bikes.Num(), 7);
	TestFalse(TEXT("Subsequent migration is idempotent"), Save->EnsureCollection(Ids, TEXT("beta-rr-80")));
	TestEqual(TEXT("Migration keeps a purchased bike selected"), Save->CurrentBikeId, BuyId);
	TestEqual(TEXT("Drag ladder preserved"), Save->LadderIndex, 8);
	TestEqual(TEXT("Drag race history preserved"), Save->RacesRun, 27);
	const FMFOwnedBike* Beta = MFShopTests::Owned(*Save, TEXT("beta-rr-80"));
	if (TestNotNull(TEXT("Original Beta remains"), Beta)) { TestEqual(TEXT("Original engine remains epic"), Beta->Loadout.GetLevel(EMFPartCategory::Engine), 4); }
	TArray<uint8> Bytes;
	if (TestTrue(TEXT("Serialize a purchased vehicle without writing disk"), UGameplayStatics::SaveGameToMemory(Save, Bytes)))
	{
		UMFGarageSave* Reloaded = Cast<UMFGarageSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
		if (TestNotNull(TEXT("Reload purchased collection"), Reloaded))
		{
			TestTrue(TEXT("Purchased ownership survives reload"), Reloaded->SelectOwnedBike(BuyId));
			TestEqual(TEXT("Purchased selection survives reload"), Reloaded->CurrentBikeId, BuyId);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFShopUpgradePaintTest, "MotorFighterz.Shop.EpicCapAndPaintSurviveReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFShopUpgradePaintTest::RunTest(const FString& Parameters)
{
	const auto Catalog = UMFGarageSubsystem::MakeCollection(GetTransientPackage());
	UMFGarageSave* Save = NewObject<UMFGarageSave>();
	Save->Money = 20000;
	Save->EnsureCollection(MFShopTests::PersonalIds(Catalog), TEXT("beta-rr-80"));
	const UMFBikeDefinition* Bike = Catalog[0];
	Save->Money = 100;
	TestFalse(TEXT("Unaffordable upgrade does not install"), Save->PurchaseUpgrade(EMFPartCategory::Engine,250,5));
	TestEqual(TEXT("Unaffordable upgrade preserves currency"),Save->Money,100);
	Save->Money = 20000;
	for (int32 Stage=1;Stage<=5;++Stage)
	{
		TestTrue(TEXT("Each stage is individually purchasable"), Save->PurchaseUpgrade(EMFPartCategory::Engine,
			Bike->GetNextUpgradeCost(EMFPartCategory::Engine,Stage-1),Bike->GetMaxLevel(EMFPartCategory::Engine)));
	}
	TestTrue(TEXT("Shop upgrades keep a common part common"), Save->GetCurrentLoadout().GetRarity(EMFPartCategory::Engine) == EMFPartRarity::Common);
	TestEqual(TEXT("Rarity 3 is epic"), UMFBikeDefinition::RarityName(EMFPartRarity::Epic), FString(TEXT("Épique")));
	const int32 AfterUpgrades = Save->Money;
	TestFalse(TEXT("Cannot exceed the preserved legendary stage 5"), Save->PurchaseUpgrade(EMFPartCategory::Engine, 250, 5));
	TestFalse(TEXT("Invalid part cannot debit currency"), Save->PurchaseUpgrade(EMFPartCategory::Count, 250, 5));
	TestEqual(TEXT("Failed upgrades do not charge"), Save->Money, AfterUpgrades);
	TestTrue(TEXT("Custom paint accepted"), Save->SetPaint(4, UMFGarageSubsystem::PaintCount));
	TestFalse(TEXT("Invalid paint is rejected"), Save->SetPaint(99, UMFGarageSubsystem::PaintCount));
	TestTrue(TEXT("Change owned bike"), Save->SelectOwnedBike(TEXT("mbk-stunt-38")));
	TestTrue(TEXT("Second bike gets independent paint"), Save->SetPaint(2, UMFGarageSubsystem::PaintCount));
	TestEqual(TEXT("Paint changes are free"), Save->Money, AfterUpgrades);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Serialize transient progress"), UGameplayStatics::SaveGameToMemory(Save, Bytes))) { return false; }
	const UMFGarageSave* Reloaded = Cast<UMFGarageSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Reload save in memory"), Reloaded)) { return false; }
	const FMFOwnedBike* Beta = MFShopTests::Owned(*Reloaded, TEXT("beta-rr-80"));
	const FMFOwnedBike* Stunt = MFShopTests::Owned(*Reloaded, TEXT("mbk-stunt-38"));
	if (TestNotNull(TEXT("Reload original vehicle"), Beta))
	{
		TestEqual(TEXT("Paint persists on original vehicle"), Beta->PaintIndex, 4);
		TestEqual(TEXT("Max upgrade persists"), Beta->Loadout.GetLevel(EMFPartCategory::Engine), 5);
	}
	if (TestNotNull(TEXT("Reload other vehicle"), Stunt)) { TestEqual(TEXT("Other paint persists separately"), Stunt->PaintIndex, 2); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFCityEconomyTest, "MotorFighterz.Shop.CityRewardsAndRecordsStaySeparateFromDrag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFCityEconomyTest::RunTest(const FString& Parameters)
{
	UMFGarageSave* Save = NewObject<UMFGarageSave>();
	Save->LadderIndex = 8; Save->RacesRun = 24; Save->RacesWon = 8; Save->Money = 360;
	const FName Race(TEXT("sprint-port"));
	TestEqual(TEXT("Win earns exactly configured reward"), Save->RecordCityRace(Race,true,65.f,700,100),700);
	TestEqual(TEXT("Finish earns consolation"), Save->RecordCityRace(Race,false,72.f,700,100),100);
	TestEqual(TEXT("Best time keeps faster completed run"), Save->CityBestTimes.FindRef(Race),65.f);
	TestEqual(TEXT("Another finish can improve personal time"), Save->RecordCityRace(Race,false,62.f,700,100),100);
	TestEqual(TEXT("New best recorded"), Save->CityBestTimes.FindRef(Race),62.f);
	TestEqual(TEXT("City race count"), Save->CityRacesRun,3);
	TestEqual(TEXT("City win count"), Save->CityRacesWon,1);
	TestEqual(TEXT("Drag races unchanged"), Save->RacesRun,24);
	TestEqual(TEXT("Drag wins unchanged"), Save->RacesWon,8);
	TestEqual(TEXT("Drag opponent unchanged"), Save->LadderIndex,8);
	const int32 Before = Save->Money;
	TestEqual(TEXT("Invalid time gets no reward"),Save->RecordCityRace(Race,true,-1.f,700,100),0);
	TestEqual(TEXT("Nonfinite time gets no reward"),Save->RecordCityRace(Race,true,std::numeric_limits<float>::infinity(),700,100),0);
	TestEqual(TEXT("Missing event gets no reward"),Save->RecordCityRace(NAME_None,true,10.f,700,100),0);
	TestEqual(TEXT("Negative rewards are rejected"),Save->RecordCityRace(Race,true,10.f,-700,100),0);
	TestEqual(TEXT("Invalid reports change neither currency nor records"),Save->Money,Before);
	TestEqual(TEXT("Invalid reports do not add completions"),Save->CityRacesRun,3);
	return true;
}

#endif
