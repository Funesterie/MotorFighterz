// MotorFighterz — drag simulation sanity tests.
// Run: Session Frontend > Automation, filter "MotorFighterz.Drag", or console
//      "Automation RunTests MotorFighterz.Drag".

#include "Misc/AutomationTest.h"
#include "MFBikeDefinition.h"
#include "MFDragSimulator.h"
#include "MFGarageSave.h"
#include "MFGarageSubsystem.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MFDragTests
{
	constexpr float QuarterMileM = 402.336f;
	constexpr float PerfectShift = 0.96f;

	float BestRun(const FMFBikeStats& Stats, bool bNitro = false)
	{
		FMFDragSimulator Probe;
		Probe.Reset(Stats, QuarterMileM);
		return FMFDragSimulator::SimulateRun(Stats, QuarterMileM, Probe.GetOptimalLaunchRpmFraction(), PerfectShift, bNitro);
	}

	FMFBikeStats MaxedStats()
	{
		UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>();
		Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
		FMFBikeLoadout Loadout;
		for (EMFPartCategory Category : TEnumRange<EMFPartCategory>())
		{
			Loadout.Levels.Add(Category, Bike->GetMaxLevel(Category));
		}
		return Bike->ComputeStats(Loadout);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDragStockBikeTest, "MotorFighterz.Drag.StockBikeIsPlausible",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDragStockBikeTest::RunTest(const FString& Parameters)
{
	const FMFBikeStats Stock;
	FMFDragSimulator Sim;
	Sim.Reset(Stock, MFDragTests::QuarterMileM);
	Sim.SetStagingRpm(Sim.GetOptimalLaunchRpmFraction() * Stock.RedlineRpm);
	Sim.Launch();
	float TopSpeed = 0.f;
	while (!Sim.IsFinished())
	{
		Sim.Tick(1.f / 60.f);
		TopSpeed = FMath::Max(TopSpeed, Sim.GetSpeedMps());
		if (Sim.GetPhase() == FMFDragSimulator::EPhase::Racing && Sim.GetRpmFraction() >= MFDragTests::PerfectShift)
		{
			Sim.ShiftUp();
		}
	}
	const float Time = Sim.GetFinishTimeS();
	AddInfo(FString::Printf(TEXT("Stock 80cc: %.2f s over 402 m, top %.1f km/h"), Time, TopSpeed * 3.6f));
	TestTrue(TEXT("Stock bike finishes a quarter mile in 14-30 s"), Time > 14.f && Time < 30.f);
	TestTrue(TEXT("Stock bike tops out under 120 km/h"), TopSpeed * 3.6f < 120.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDragUpgradesHelpTest, "MotorFighterz.Drag.UpgradesAreFaster",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDragUpgradesHelpTest::RunTest(const FString& Parameters)
{
	UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>();
	Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
	const float StockTime = MFDragTests::BestRun(Bike->BaseStats);

	for (EMFPartCategory Category : TEnumRange<EMFPartCategory>())
	{
		FMFBikeLoadout Loadout;
		Loadout.Levels.Add(Category, 3);
		const FMFBikeStats Stats = Bike->ComputeStats(Loadout);
		const float Time = MFDragTests::BestRun(Stats, Category == EMFPartCategory::Nitrous);
		const FString Name = StaticEnum<EMFPartCategory>()->GetNameStringByValue(static_cast<int64>(Category));
		AddInfo(FString::Printf(TEXT("%s stage 3: %.3f s (stock %.3f s)"), *Name, Time, StockTime));
		// Tires and chassis limits only bite on powerful bikes: never slower, maybe equal.
		TestTrue(FString::Printf(TEXT("%s stage 3 is not slower than stock"), *Name), Time <= StockTime + 0.001f);
	}

	const float MaxedTime = MFDragTests::BestRun(MFDragTests::MaxedStats(), true);
	AddInfo(FString::Printf(TEXT("Fully upgraded: %.2f s"), MaxedTime));
	TestTrue(TEXT("Fully upgraded bike is at least 15% quicker"), MaxedTime < StockTime * 0.85f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDragShiftTimingTest, "MotorFighterz.Drag.ShiftTimingMatters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDragShiftTimingTest::RunTest(const FString& Parameters)
{
	const FMFBikeStats Stock;
	FMFDragSimulator Probe;
	Probe.Reset(Stock, MFDragTests::QuarterMileM);
	const float Launch = Probe.GetOptimalLaunchRpmFraction();

	const float Perfect = FMFDragSimulator::SimulateRun(Stock, MFDragTests::QuarterMileM, Launch, MFDragTests::PerfectShift, false);
	const float Early = FMFDragSimulator::SimulateRun(Stock, MFDragTests::QuarterMileM, Launch, 0.75f, false);
	const float Late = FMFDragSimulator::SimulateRun(Stock, MFDragTests::QuarterMileM, Launch, 1.f, false);
	AddInfo(FString::Printf(TEXT("Perfect %.3f / early %.3f / late %.3f"), Perfect, Early, Late));
	TestTrue(TEXT("Perfect shifts beat early shifts"), Perfect < Early);
	TestTrue(TEXT("Perfect shifts beat bouncing off the limiter"), Perfect < Late);

	TestEqual(TEXT("0.80 rates Early"), FMFDragSimulator::RateShift(0.8f), EMFShiftQuality::Early);
	TestEqual(TEXT("0.90 rates Good"), FMFDragSimulator::RateShift(0.9f), EMFShiftQuality::Good);
	TestEqual(TEXT("0.96 rates Perfect"), FMFDragSimulator::RateShift(0.96f), EMFShiftQuality::Perfect);
	TestEqual(TEXT("1.00 rates Late"), FMFDragSimulator::RateShift(1.f), EMFShiftQuality::Late);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDragLaunchTest, "MotorFighterz.Drag.LaunchWindowMatters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDragLaunchTest::RunTest(const FString& Parameters)
{
	const FMFBikeStats Stock;
	FMFDragSimulator Probe;
	Probe.Reset(Stock, MFDragTests::QuarterMileM);
	const float Optimal = Probe.GetOptimalLaunchRpmFraction();

	const float Good = FMFDragSimulator::SimulateRun(Stock, MFDragTests::QuarterMileM, Optimal, MFDragTests::PerfectShift, false);
	const float Bogged = FMFDragSimulator::SimulateRun(Stock, MFDragTests::QuarterMileM, 0.2f, MFDragTests::PerfectShift, false);
	AddInfo(FString::Printf(TEXT("Launch at %.2f: %.3f s / bogged at 0.20: %.3f s"), Optimal, Good, Bogged));
	TestTrue(TEXT("Launching in the window beats bogging at idle"), Good < Bogged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDragDeterminismTest, "MotorFighterz.Drag.FrameRateIndependent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDragDeterminismTest::RunTest(const FString& Parameters)
{
	const FMFBikeStats Stock;
	FMFDragSimulator Probe;
	Probe.Reset(Stock, MFDragTests::QuarterMileM);
	const float Launch = Probe.GetOptimalLaunchRpmFraction();

	const float At30 = FMFDragSimulator::SimulateRun(Stock, MFDragTests::QuarterMileM, Launch, MFDragTests::PerfectShift, false, 1.f / 30.f);
	const float At144 = FMFDragSimulator::SimulateRun(Stock, MFDragTests::QuarterMileM, Launch, MFDragTests::PerfectShift, false, 1.f / 144.f);
	AddInfo(FString::Printf(TEXT("30 fps %.3f s / 144 fps %.3f s"), At30, At144));
	// Shift requests are frame-quantised, the physics is not.
	TestTrue(TEXT("Frame rate changes the result by less than 0.1 s"), FMath::Abs(At30 - At144) < 0.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDragPartRolesTest, "MotorFighterz.Drag.PartRoles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDragPartRolesTest::RunTest(const FString& Parameters)
{
	UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>();
	Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
	const FMFBikeStats Stock = Bike->BaseStats;
	auto With = [Bike](EMFPartCategory Category, int32 Level)
	{
		FMFBikeLoadout Loadout;
		Loadout.Levels.Add(Category, Level);
		return Bike->ComputeStats(Loadout);
	};
	auto TimeTo = [](const FMFBikeStats& Stats, float DistanceM)
	{
		FMFDragSimulator Probe;
		Probe.Reset(Stats, DistanceM);
		return FMFDragSimulator::SimulateRun(Stats, DistanceM, Probe.GetOptimalLaunchRpmFraction(), MFDragTests::PerfectShift, false);
	};
	auto TopKmh = [](const FMFBikeStats& Stats, bool bNitro) { return FMFDragSimulator::SimulateTopSpeedMps(Stats, bNitro) * 3.6f; };

	// A powered-up engine (engine + exhaust maxed) runs into the gearing ceiling; the gearbox lifts it.
	FMFBikeLoadout Powered;
	Powered.Levels.Add(EMFPartCategory::Engine, 5);
	Powered.Levels.Add(EMFPartCategory::Exhaust, 5);
	FMFBikeLoadout PoweredGearbox = Powered;
	PoweredGearbox.Levels.Add(EMFPartCategory::Gearbox, 5);

	const float StockTop = TopKmh(Stock, false);
	const float GearboxTop = TopKmh(With(EMFPartCategory::Gearbox, 5), false);
	const float PoweredTop = TopKmh(Bike->ComputeStats(Powered), false);
	const float PoweredGearboxTop = TopKmh(Bike->ComputeStats(PoweredGearbox), false);
	const float MaxedTop = TopKmh(MFDragTests::MaxedStats(), false);
	const float MaxedTopNitro = TopKmh(MFDragTests::MaxedStats(), true);
	const FMFBikeStats Nitro3 = With(EMFPartCategory::Nitrous, 3);
	AddInfo(FString::Printf(TEXT("Top speed km/h: stock %.0f, gearbox 5 %.0f, engine+exhaust 5 %.0f (+gearbox 5: %.0f), maxed %.0f, maxed + nitro %.0f"),
		StockTop, GearboxTop, PoweredTop, PoweredGearboxTop, MaxedTop, MaxedTopNitro));
	TestTrue(TEXT("Stock 80cc stays under 120 km/h"), StockTop < 120.f);
	TestTrue(TEXT("Gearbox never lowers top speed"), GearboxTop >= StockTop);
	TestTrue(TEXT("Gearbox lifts the gearing ceiling of a powerful bike"), PoweredGearboxTop > PoweredTop + 8.f);
	TestTrue(TEXT("A maxed bike is no longer capped around 120 km/h"), MaxedTop > StockTop + 30.f);
	TestTrue(TEXT("Nitro raises top speed while it burns"), TopKmh(Nitro3, true) > TopKmh(Nitro3, false) + 3.f);

	const float Stock20 = TimeTo(Stock, 20.f);
	const float Tires20 = TimeTo(With(EMFPartCategory::Tires, 3), 20.f);
	const float Stock100 = TimeTo(Stock, 100.f);
	const float Intake100 = TimeTo(With(EMFPartCategory::Intake, 3), 100.f);
	AddInfo(FString::Printf(TEXT("0-20 m: stock %.3f, tyres 3 %.3f s | 0-100 m: stock %.3f, intake 3 %.3f s"),
		Stock20, Tires20, Stock100, Intake100));
	TestTrue(TEXT("Tyres give a quicker start"), Tires20 < Stock20 - 0.01f);
	TestTrue(TEXT("Intake gives acceleration"), Intake100 < Stock100 - 0.05f);

	const FMFBikeStats Chassis3 = With(EMFPartCategory::Chassis, 3);
	TestTrue(TEXT("Chassis makes the bike lighter"), Chassis3.MassKg < Stock.MassKg);
	TestTrue(TEXT("...at the cost of a little grip"), Chassis3.TireGrip < Stock.TireGrip);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFDragGearingCalibrationTest, "MotorFighterz.Drag.GearingMatchesDjeffsBike",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFDragGearingCalibrationTest::RunTest(const FString& Parameters)
{
	// Djeff: his Beta RR 50 (AM6, 6 speeds) topped ~140 km/h at 14000 rpm on a 13 or 14 front sprocket.
	auto SixthAt14000Kmh = [](int32 Front, int32 Rear)
	{
		FMFBikeStats Stats;
		Stats.FrontSprocket = Front;
		Stats.RearSprocket = Rear;
		Stats.UpdateFinalDrive();
		const float WheelRevPerS = 14000.f / 60.f / (Stats.FinalDrive * Stats.GearRatios.Last());
		return WheelRevPerS * UE_TWO_PI * Stats.WheelRadiusM * 3.6f;
	};
	const float With13 = SixthAt14000Kmh(13, 53);
	const float With14 = SixthAt14000Kmh(14, 53);
	AddInfo(FString::Printf(TEXT("6th at 14000 rpm: 13/53 %.1f km/h, 14/53 %.1f km/h"), With13, With14));
	TestTrue(TEXT("Six speeds, like the AM6"), FMFBikeStats().GearRatios.Num() == 6);
	TestTrue(TEXT("13/53 or 14/53 brackets ~140 km/h at 14000 rpm"), With13 < 140.f && With14 > 140.f);
	TestTrue(TEXT("...within 10 km/h either way"), With13 > 130.f && With14 < 150.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFLadderCompletableTest, "MotorFighterz.Garage.LadderIsCompletable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFLadderCompletableTest::RunTest(const FString& Parameters)
{
	// A clean rider who spends on the best seconds-per-euro part every time they visit the garage.
	UMFBikeDefinition* Bike = UMFGarageSubsystem::MakeStarterBike(GetTransientPackage());
	FMFBikeLoadout Loadout;
	int32 Money = UMFGarageSave::StartingMoney;
	int32 Rung = 0;
	int32 Races = 0;

	auto TimeOf = [Bike](const FMFBikeLoadout& L) { return UMFGarageSubsystem::PredictTime(Bike->ComputeStats(L), true); };

	while (Rung < UMFGarageSubsystem::LadderLength && Races < 300)
	{
		for (;;)
		{
			const float Now = TimeOf(Loadout);
			EMFPartCategory BestPart = EMFPartCategory::Count;
			float BestValue = 0.f;
			int32 BestCost = 0;
			for (EMFPartCategory Category : TEnumRange<EMFPartCategory>())
			{
				const int32 Cost = Bike->GetNextUpgradeCost(Category, Loadout.GetLevel(Category));
				if (Cost < 0 || Cost > Money)
				{
					continue;
				}
				FMFBikeLoadout Next = Loadout;
				Next.Levels.FindOrAdd(Category) += 1;
				const float Gain = Now - TimeOf(Next);
				if (Gain > 0.0005f && Gain / Cost > BestValue)
				{
					BestValue = Gain / Cost;
					BestPart = Category;
					BestCost = Cost;
				}
			}
			if (BestPart == EMFPartCategory::Count)
			{
				break;
			}
			Money -= BestCost;
			Loadout.Levels.FindOrAdd(BestPart) += 1;
		}

		const FMFLadderRung Opponent = UMFGarageSubsystem::MakeLadderRung(Rung, *Bike);
		const float PlayerTime = TimeOf(Loadout);
		const float OpponentTime = UMFGarageSubsystem::PredictTime(Bike->ComputeStats(Opponent.Loadout),
			Opponent.Profile.bUsesNitro, Opponent.Profile.ShiftRpmFraction, Opponent.Profile.LaunchRpmError * 0.5f);
		++Races;
		const bool bWon = PlayerTime < OpponentTime;
		if (Races == 1)
		{
			TestTrue(TEXT("The first opponent is beatable on a stock bike with clean riding"), bWon);
		}
		if (bWon)
		{
			AddInfo(FString::Printf(TEXT("Rung %d beaten on race %d: %.2f s vs %.2f s"), Rung + 1, Races, PlayerTime, OpponentTime));
			Money += Opponent.WinReward;
			++Rung;
		}
		else
		{
			Money += Opponent.LossReward;
		}
	}

	AddInfo(FString::Printf(TEXT("Ladder: %d/%d rungs in %d races, %d EUR left"), Rung, UMFGarageSubsystem::LadderLength, Races, Money));
	TestTrue(TEXT("A clean rider can finish the ladder"), Rung >= UMFGarageSubsystem::LadderLength);
	TestTrue(TEXT("...in at most 60 races"), Races <= 60);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFWheelSpinDirectionTest, "MotorFighterz.Bike.WheelSpinRollsForward",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFWheelSpinDirectionTest::RunTest(const FString& Parameters)
{
	// AMFDragRider spins wheels with FQuat(YAxis, +angle): the top of the wheel must move towards +X (forward).
	const FVector Top = FQuat(FVector::YAxisVector, 0.1f).RotateVector(FVector(0.f, 0.f, 33.f));
	TestTrue(TEXT("Positive spin moves the wheel top forward"), Top.X > 0.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
