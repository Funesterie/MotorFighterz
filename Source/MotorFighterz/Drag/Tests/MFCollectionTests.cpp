// Collection migration is tested in memory: automation must never overwrite the user's save slot.

#include "Misc/AutomationTest.h"
#include "Kismet/GameplayStatics.h"
#include "MFBikeDefinition.h"
#include "MFDragSimulator.h"
#include "MFGarageSave.h"
#include "MFGarageSubsystem.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFCollectionExistingSaveTest, "MotorFighterz.Collection.ExistingSaveMigrationReadOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFCollectionExistingSaveTest::RunTest(const FString& Parameters)
{
	// The real slot is READ ONLY. Every migration below runs on a serialized in-memory copy.
	UMFGarageSave* Original = Cast<UMFGarageSave>(UGameplayStatics::LoadGameFromSlot(UMFGarageSubsystem::SaveSlot, 0));
	if (!Original)
	{
		AddInfo(TEXT("No existing personal save; legacy fixture coverage remains in LegacySaveAndIndependentUpgrades."));
		return true;
	}
	AddInfo(FString::Printf(TEXT("Existing save baseline: money=%d ladder=%d races=%d wins=%d complete=%d bikes=%d current=%s"),
		Original->Money, Original->LadderIndex, Original->RacesRun, Original->RacesWon,
		Original->bLadderComplete ? 1 : 0, Original->Bikes.Num(), *Original->CurrentBikeId.ToString()));
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Copy real save into memory"), UGameplayStatics::SaveGameToMemory(Original, Bytes))) { return false; }
	UMFGarageSave* Copy = Cast<UMFGarageSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Read in-memory clone"), Copy)) { return false; }
	TArray<FName> Ids;
	for (const UMFBikeDefinition* Bike : UMFGarageSubsystem::MakeCollection(GetTransientPackage())) { if (Bike->Price == 0) { Ids.Add(Bike->BikeId); } }
	Copy->EnsureCollection(Ids, TEXT("beta-rr-80"));
	TestEqual(TEXT("Migration retains money"), Copy->Money, Original->Money);
	TestEqual(TEXT("Migration retains ladder"), Copy->LadderIndex, Original->LadderIndex);
	TestEqual(TEXT("Migration retains race count"), Copy->RacesRun, Original->RacesRun);
	TestEqual(TEXT("Migration retains wins"), Copy->RacesWon, Original->RacesWon);
	TestEqual(TEXT("Migration retains completion"), Copy->bLadderComplete, Original->bLadderComplete);
	if (Ids.Contains(Original->CurrentBikeId))
	{
		TestEqual(TEXT("Migration retains current known vehicle"), Copy->CurrentBikeId, Original->CurrentBikeId);
	}
	for (const FMFOwnedBike& Old : Original->Bikes)
	{
		const FMFOwnedBike* Migrated = Copy->Bikes.FindByPredicate([&Old](const FMFOwnedBike& Bike) { return Bike.BikeId == Old.BikeId; });
		if (!TestNotNull(FString::Printf(TEXT("Retains owned bike %s"), *Old.BikeId.ToString()), Migrated)) { continue; }
		TestEqual(TEXT("Retains the exact number of installed part entries"), Migrated->Loadout.Levels.Num(), Old.Loadout.Levels.Num());
		for (const auto& Pair : Old.Loadout.Levels)
		{
			const int32* Level = Migrated->Loadout.Levels.Find(Pair.Key);
			TestTrue(TEXT("Retains the existing part entry and stage"), Level && *Level == Pair.Value);
		}
	}
	// Serialize the untouched original a second time: no accidental mutation while examining the copy.
	TArray<uint8> OriginalAfter;
	UGameplayStatics::SaveGameToMemory(Original, OriginalAfter);
	TestTrue(TEXT("Original save object remains byte-for-byte unchanged"), Bytes == OriginalAfter);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFCollectionMigrationTest, "MotorFighterz.Collection.LegacySaveAndIndependentUpgrades",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFCollectionMigrationTest::RunTest(const FString& Parameters)
{
	UMFGarageSave* Save = NewObject<UMFGarageSave>();
	Save->Version = 1;
	Save->Money = 680;
	Save->LadderIndex = 7;
	Save->RacesRun = 28;
	Save->RacesWon = 7;
	Save->CurrentBikeId = TEXT("beta-rr-80");
	FMFOwnedBike& Beta = Save->Bikes.AddDefaulted_GetRef();
	Beta.BikeId = Save->CurrentBikeId;
	Beta.Loadout.Levels.Add(EMFPartCategory::Engine, 3);
	Beta.Loadout.Levels.Add(EMFPartCategory::Gearbox, 4);
	const auto Catalog = UMFGarageSubsystem::MakeCollection(GetTransientPackage());
	TArray<FName> Ids;
	for (const UMFBikeDefinition* Bike : Catalog) { if (Bike->Price == 0) { Ids.Add(Bike->BikeId); } }
	TestTrue(TEXT("Version 1 gains the personal collection"), Save->EnsureCollection(Ids, TEXT("beta-rr-80")));
	TestEqual(TEXT("Six owned editions without duplicates"), Save->Bikes.Num(), 6);
	TestEqual(TEXT("Money is preserved"), Save->Money, 680);
	TestEqual(TEXT("Existing ladder position is preserved"), Save->LadderIndex, 7);
	TestEqual(TEXT("Race history is preserved"), Save->RacesRun, 28);
	TestFalse(TEXT("Migration is idempotent"), Save->EnsureCollection(Ids, TEXT("beta-rr-80")));
	TestTrue(TEXT("Select the Stunt"), Save->SelectOwnedBike(TEXT("mbk-stunt-38")));
	FMFOwnedBike* Stunt = Save->Bikes.FindByPredicate([](const FMFOwnedBike& Bike) { return Bike.BikeId == TEXT("mbk-stunt-38"); });
	if (!TestNotNull(TEXT("Stunt is owned"), Stunt)) { return false; }
	TestEqual(TEXT("New vehicle starts with its own stock parts"), Stunt->Loadout.GetLevel(EMFPartCategory::Engine), 0);
	Stunt->Loadout.Levels.Add(EMFPartCategory::Engine, 1);
	TestFalse(TEXT("Unknown selection cannot replace a valid current bike"), Save->SelectOwnedBike(TEXT("not-a-vehicle")));
	TestEqual(TEXT("Selection remains Stunt after invalid request"), Save->CurrentBikeId, FName(TEXT("mbk-stunt-38")));

	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Serialize without touching the real save"), UGameplayStatics::SaveGameToMemory(Save, Bytes))) { return false; }
	UMFGarageSave* Reloaded = Cast<UMFGarageSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Reload collection"), Reloaded)) { return false; }
	TestEqual(TEXT("Selected vehicle survives reload"), Reloaded->CurrentBikeId, FName(TEXT("mbk-stunt-38")));
	TestEqual(TEXT("Money survives reload"), Reloaded->Money, 680);
	TestTrue(TEXT("Return to the original Beta"), Reloaded->SelectOwnedBike(TEXT("beta-rr-80")));
	const FMFOwnedBike* OldBeta = Reloaded->Bikes.FindByPredicate([](const FMFOwnedBike& Bike) { return Bike.BikeId == TEXT("beta-rr-80"); });
	if (!TestNotNull(TEXT("Beta retained"), OldBeta)) { return false; }
	TestEqual(TEXT("Beta engine upgrade survives migration, switching and reload"), OldBeta->Loadout.GetLevel(EMFPartCategory::Engine), 3);
	TestEqual(TEXT("Beta transmission upgrade survives migration, switching and reload"), OldBeta->Loadout.GetLevel(EMFPartCategory::Gearbox), 4);
	Reloaded->CurrentBikeId = TEXT("missing-asset");
	TestTrue(TEXT("Unknown current ID repairs safely"), Reloaded->EnsureCollection(Ids, TEXT("beta-rr-80")));
	TestEqual(TEXT("Repair selects original Beta"), Reloaded->CurrentBikeId, FName(TEXT("beta-rr-80")));
	TestEqual(TEXT("Repair adds no duplicate Beta"), Reloaded->Bikes.Num(), 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFCollectionTuningTest, "MotorFighterz.Collection.AllCategoriesCompleteQuarterMile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFCollectionTuningTest::RunTest(const FString& Parameters)
{
	const auto Catalog = UMFGarageSubsystem::MakeCollection(GetTransientPackage());
	TSet<FName> Ids;
	int32 Counts[3] = { 0, 0, 0 };
	for (const UMFBikeDefinition* Bike : Catalog)
	{
		TestFalse(TEXT("IDs are unique"), Ids.Contains(Bike->BikeId));
		Ids.Add(Bike->BikeId);
		++Counts[static_cast<int32>(Bike->VehicleCategory)];
		const FMFBikeStats Stats = Bike->ComputeStats(FMFBikeLoadout());
		const float Time = UMFGarageSubsystem::PredictTime(Stats, false);
		TestTrue(FString::Printf(TEXT("%s has a finite playable race time"), *Bike->BikeId.ToString()), FMath::IsFinite(Time) && Time > 0.f && Time < 60.f);
		if (Bike->VehicleCategory == EMFVehicleCategory::Scooter)
		{
			TestTrue(TEXT("Scooters use automatic controls"), Bike->bAutomaticTransmission);
			FMFDragSimulator Auto;
			Auto.Reset(Stats, 402.336f);
			Auto.SetStagingRpm(Auto.GetOptimalLaunchRpmFraction() * Stats.RedlineRpm);
			Auto.Launch();
			for (int32 Frame = 0; Frame < 3600 && !Auto.IsFinished(); ++Frame)
			{
				Auto.Tick(1.f / 60.f);
				if (Auto.GetPhase() == FMFDragSimulator::EPhase::Racing && Auto.GetRpmFraction() >= 0.96f) { Auto.ShiftUp(); }
			}
			TestTrue(TEXT("Automatic controller finishes without manual shifting"), Auto.IsFinished());
		}
	}
	// The Beta, the MBK scooters and the RM, the three NOSSEN editions, and 21 models from Grenoble's brand dealers.
	TestEqual(TEXT("Eight supermotards: the Beta, the SM-R and six dealer models"), Counts[0], 8);
	TestEqual(TEXT("Eleven scooters: four MBK, the Sprint-R and six dealer models"), Counts[1], 11);
	TestEqual(TEXT("Eleven cross bikes: the RM, the Trail-R and nine dealer models"), Counts[2], 11);
	TestEqual(TEXT("Thirty vehicles in the catalogue"), Ids.Num(), 30);
	TestTrue(TEXT("Original save ID remains present"), Ids.Contains(TEXT("beta-rr-80")));
	return true;
}

#endif
