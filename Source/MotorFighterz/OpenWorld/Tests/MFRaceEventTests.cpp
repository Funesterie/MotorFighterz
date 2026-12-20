// MotorFighterz — city race events tests (routes, checkpoints, rival).
// Run: console "Automation RunTests MotorFighterz.OpenWorld.Race".

#include "Misc/AutomationTest.h"
#include "MFBikeDefinition.h"
#include "MFRaceEvents.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MFRaceTests
{
	constexpr float Pitch = 86.f; // 72 m blocks + 14 m roads, the prototype city
	constexpr float Dt = 1.f / 60.f;

	FMFBikeStats StockStats()
	{
		UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>();
		Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
		return Bike->ComputeStats(FMFBikeLoadout());
	}

	const FMFRaceEventDef* Find(const TArray<FMFRaceEventDef>& Events, EMFRaceKind Kind)
	{
		return Events.FindByPredicate([Kind](const FMFRaceEventDef& E) { return E.Kind == Kind; });
	}

	bool OnRoad(const FVector2D& P)
	{
		const auto OnLine = [](float V) { return FMath::Abs(V / Pitch - FMath::RoundToFloat(V / Pitch)) * Pitch < 0.01f; };
		return OnLine(P.X) || OnLine(P.Y);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFRaceRoutesTest, "MotorFighterz.OpenWorld.Race.RoutesFollowTheStreets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFRaceRoutesTest::RunTest(const FString& Parameters)
{
	using namespace MFRaceTests;
	const TArray<FMFRaceEventDef> Events = MFRaceEvents::MakeCityEvents(Pitch, 6, 6);
	TestEqual(TEXT("Three events: drag, sprint, circuit"), Events.Num(), 3);

	const FMFRaceEventDef* Drag = Find(Events, EMFRaceKind::Drag);
	const FMFRaceEventDef* Circuit = Find(Events, EMFRaceKind::Circuit);
	if (!TestNotNull(TEXT("Drag"), Drag) || !TestNotNull(TEXT("Circuit"), Circuit))
	{
		return false;
	}
	TestTrue(TEXT("Drag is a quarter mile"), FMath::IsNearlyEqual(Drag->RouteLengthM(), 402.f, 0.1f));
	TestTrue(TEXT("Circuit lap closes on its start"), FMath::IsNearlyEqual(Circuit->RouteLengthM(), 2.f * 8.f * Pitch, 0.1f));
	TestEqual(TEXT("Circuit checkpoints = 4 corners + lap line, twice"), Circuit->FlattenCheckpoints().Num(), 10);

	const float Span = 6.f * Pitch;
	for (const FMFRaceEventDef& Event : Events)
	{
		const TArray<FVector2D> Path = Event.FlattenPath();
		for (int32 i = 0; i < Path.Num(); ++i)
		{
			TestTrue(*FString::Printf(TEXT("%s point %d on a street"), *Event.Name, i), OnRoad(Path[i]));
			TestTrue(*FString::Printf(TEXT("%s point %d inside the city"), *Event.Name, i),
				Path[i].X > 0.f && Path[i].X < Span && Path[i].Y > 0.f && Path[i].Y < Span);
			if (i > 0)
			{
				const FVector2D Step = Path[i] - Path[i - 1];
				TestTrue(*FString::Printf(TEXT("%s leg %d runs along one street"), *Event.Name, i),
					FMath::IsNearlyZero(Step.X, 0.01f) || FMath::IsNearlyZero(Step.Y, 0.01f));
			}
		}
	}
	TestEqual(TEXT("No events in a city too small for them"), MFRaceEvents::MakeCityEvents(Pitch, 3, 3).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFRaceCheckpointsTest, "MotorFighterz.OpenWorld.Race.CheckpointsInOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFRaceCheckpointsTest::RunTest(const FString& Parameters)
{
	using namespace MFRaceTests;
	const TArray<FMFRaceEventDef> Events = MFRaceEvents::MakeCityEvents(Pitch, 6, 6);
	const FMFRaceEventDef& Circuit = *Find(Events, EMFRaceKind::Circuit);

	// Riding straight to the finish line from the start passes nothing: checkpoints go in order.
	FMFRaceProgress Cheat;
	Cheat.Begin(Circuit, 9.f);
	Cheat.Update(Circuit.PointsM[0], 1.f);
	TestFalse(TEXT("Standing on the lap line does not finish"), Cheat.IsFinished());
	TestEqual(TEXT("Nothing passed"), Cheat.GetNextIndex(), 0);

	// Riding the line passes every checkpoint, counts the laps and finishes.
	FMFRaceProgress Ride;
	Ride.Begin(Circuit, 9.f);
	const TArray<FVector2D> Path = Circuit.FlattenPath();
	const float Total = MFRaceEvents::PolylineLengthM(Path);
	int32 Passed = 0;
	bool bSawLapTwo = false;
	for (float S = 0.f; S <= Total + 1.f && !Ride.IsFinished(); S += 2.f)
	{
		FVector2D Pos, Dir;
		MFRaceEvents::SampleAt(Path, S, Pos, Dir);
		Passed += Ride.Update(Pos + FVector2D(-Dir.Y, Dir.X) * 3.5f, 0.1f) ? 1 : 0; // right-hand lane
		bSawLapTwo |= Ride.GetLap() == 2;
	}
	TestTrue(TEXT("Finished"), Ride.IsFinished());
	TestEqual(TEXT("Every checkpoint passed once"), Passed, 10);
	TestTrue(TEXT("Second lap seen"), bSawLapTwo);
	TestTrue(TEXT("Clock ran"), Ride.GetElapsedS() > 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFRaceRivalTest, "MotorFighterz.OpenWorld.Race.RivalRidesTheRoute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFRaceRivalTest::RunTest(const FString& Parameters)
{
	using namespace MFRaceTests;
	const FMFBikeStats Stats = StockStats();
	const TArray<FMFRaceEventDef> Events = MFRaceEvents::MakeCityEvents(Pitch, 6, 6);

	for (const FMFRaceEventDef& Event : Events)
	{
		FMFRivalRunner Rival;
		Rival.Reset(Event.FlattenPath(), Stats, 1.f);
		float MaxCornerSpeed = 0.f;
		const TArray<FVector2D> Path = Event.FlattenPath();
		for (float T = 0.f; T < 400.f && !Rival.IsFinished(); T += Dt)
		{
			Rival.Step(Dt);
			for (int32 i = 1; i + 1 < Path.Num(); ++i)
			{
				// Only real turns: a circuit's lap line sits in the middle of a straight.
				const float Turn = FVector2D::DotProduct((Path[i] - Path[i - 1]).GetSafeNormal(), (Path[i + 1] - Path[i]).GetSafeNormal());
				if (Turn < 0.9f && FVector2D::Distance(Rival.GetPositionM(), Path[i]) < 1.5f)
				{
					MaxCornerSpeed = FMath::Max(MaxCornerSpeed, Rival.GetSpeedMps());
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%s : %.0f m en %.2f s, virage max %.0f km/h"), *Event.Name, Rival.GetTotalM(),
			Rival.GetFinishTimeS(), MaxCornerSpeed * 3.6f));
		TestTrue(*FString::Printf(TEXT("%s finished"), *Event.Name), Rival.IsFinished());
		// Average speed between a crawl and the stock bike's ~106 km/h.
		const float Average = Rival.GetTotalM() / FMath::Max(Rival.GetFinishTimeS(), 0.01f);
		TestTrue(*FString::Printf(TEXT("%s average speed plausible"), *Event.Name), Average > 6.f && Average < 30.f);
		if (Event.Kind != EMFRaceKind::Drag)
		{
			TestTrue(*FString::Printf(TEXT("%s corners taken slowly"), *Event.Name),
				MaxCornerSpeed <= FMFRivalRunner::CornerSpeedMps + 3.f);
		}
	}

	// A slower pace loses the drag to a full-pace rider on the same bike.
	const FMFRaceEventDef& Drag = *Find(Events, EMFRaceKind::Drag);
	FMFRivalRunner Fast, Slow;
	Fast.Reset(Drag.FlattenPath(), Stats, 1.f);
	Slow.Reset(Drag.FlattenPath(), Stats, 0.9f);
	for (float T = 0.f; T < 120.f && !(Fast.IsFinished() && Slow.IsFinished()); T += Dt)
	{
		Fast.Step(Dt);
		Slow.Step(Dt);
	}
	TestTrue(TEXT("Pace below 1 is beatable"), Slow.GetFinishTimeS() > Fast.GetFinishTimeS());
	return true;
}

#endif
