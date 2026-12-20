// MotorFighterz — Grenoble tests: races on the real streets, street duels, the courier's save, taxi fares and lines.
// Run: console "Automation RunTests MotorFighterz.OpenWorld.Grenoble".

#include "Misc/AutomationTest.h"
#include "MFBikeDefinition.h"
#include "MFGarageSave.h"
#include "MFGarageSubsystem.h"
#include "MFRaceEvents.h"
#include "MFTaxiService.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MFGrenobleTests
{
	constexpr float Dt = 1.f / 60.f;

	FMFBikeStats StockStats()
	{
		UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>();
		Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
		return Bike->ComputeStats(FMFBikeLoadout());
	}

	/** Points every StepM from A to B, [east, north, up] in metres; A is skipped when Out already ends there. */
	void AddLeg(TArray<FVector>& Out, const FVector& A, const FVector& B, float StepM)
	{
		const int32 Steps = FMath::Max(1, FMath::RoundToInt(FVector::Dist2D(A, B) / StepM));
		for (int32 i = Out.Num() ? 1 : 0; i <= Steps; ++i)
		{
			Out.Add(FMath::Lerp(A, B, static_cast<double>(i) / Steps));
		}
	}

	FString Route(const TArray<FVector>& Points)
	{
		TArray<FString> Items;
		for (const FVector& P : Points)
		{
			Items.Add(FString::Printf(TEXT("[%.3f,%.3f,%.3f]"), P.X, P.Y, P.Z));
		}
		return TEXT("[") + FString::Join(Items, TEXT(",")) + TEXT("]");
	}

	/** A courses file like build_grenoble_courses.py writes: an L-shaped sprint going up a little, a square circuit
	 *  of two laps, and a 400 x 250 m loop. */
	FString CoursesJson()
	{
		TArray<FVector> Sprint;
		AddLeg(Sprint, FVector(0.0, 0.0, 200.0), FVector(300.0, 0.0, 203.0), 5.f);
		AddLeg(Sprint, FVector(300.0, 0.0, 203.0), FVector(300.0, 300.0, 206.0), 5.f);
		TArray<FVector> Square;
		AddLeg(Square, FVector(0.0, 0.0, 210.0), FVector(200.0, 0.0, 210.0), 5.f);
		AddLeg(Square, FVector(200.0, 0.0, 210.0), FVector(200.0, 200.0, 210.0), 5.f);
		AddLeg(Square, FVector(200.0, 200.0, 210.0), FVector(0.0, 200.0, 210.0), 5.f);
		AddLeg(Square, FVector(0.0, 200.0, 210.0), FVector(0.0, 0.0, 210.0), 5.f);
		TArray<FVector> Loop;
		AddLeg(Loop, FVector(1000.0, 1000.0, 215.0), FVector(1400.0, 1000.0, 215.0), 5.f);
		AddLeg(Loop, FVector(1400.0, 1000.0, 215.0), FVector(1400.0, 1250.0, 215.0), 5.f);
		AddLeg(Loop, FVector(1400.0, 1250.0, 215.0), FVector(1000.0, 1250.0, 215.0), 5.f);
		AddLeg(Loop, FVector(1000.0, 1250.0, 215.0), FVector(1000.0, 1000.0, 215.0), 5.f);
		return FString::Printf(TEXT("{\"format\":\"NOSSEN Grenoble courses 1\",\"courses\":[")
			TEXT("{\"id\":\"sprint-test\",\"name\":\"Sprint test\",\"kind\":\"sprint\",\"laps\":1,\"reward\":700,\"finishReward\":120,")
			TEXT("\"pace\":0.95,\"startWidth\":12,\"route\":%s,\"checkpoints\":[150,450,600],\"streets\":[\"rue A\",\"rue B\",\"rue B\"]},")
			TEXT("{\"id\":\"circuit-test\",\"name\":\"Circuit test\",\"kind\":\"circuit\",\"laps\":2,\"route\":%s,\"checkpoints\":[200,400,600,800]}],")
			TEXT("\"loops\":[{\"id\":\"loop-test\",\"name\":\"Boucle test\",\"route\":%s}]}"), *Route(Sprint), *Route(Square), *Route(Loop));
	}

	bool Parse(FAutomationTestBase& Test, TArray<FMFRaceEventDef>& Events, TArray<FMFStreetLoop>& Loops)
	{
		FString Error;
		const bool bOk = MFRaceEvents::ParseGrenobleCourses(CoursesJson(), Events, Loops, Error);
		Test.TestTrue(*FString::Printf(TEXT("Courses parsed (%s)"), *Error), bOk);
		return bOk && Events.Num() == 2 && Loops.Num() == 1;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFGrenobleCoursesParseTest, "MotorFighterz.OpenWorld.Grenoble.CoursesFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFGrenobleCoursesParseTest::RunTest(const FString& Parameters)
{
	using namespace MFGrenobleTests;
	TArray<FMFRaceEventDef> Events;
	TArray<FMFStreetLoop> Loops;
	if (!Parse(*this, Events, Loops))
	{
		AddError(FString::Printf(TEXT("%d courses and %d loops instead of 2 and 1"), Events.Num(), Loops.Num()));
		return false;
	}
	const FMFRaceEventDef& Sprint = Events[0];
	TestEqual(TEXT("Sprint id"), Sprint.Id, FName(TEXT("sprint-test")));
	TestTrue(TEXT("Sprint kind"), Sprint.Kind == EMFRaceKind::Sprint);
	TestTrue(TEXT("North becomes -Y in the map frame"), Sprint.RouteM.Last().Equals(FVector2D(300.0, -300.0), 0.01));
	TestTrue(TEXT("Heights become centimetres"), FMath::IsNearlyEqual(Sprint.RouteZCm[0], 20000.f, 1.f)
		&& FMath::IsNearlyEqual(Sprint.RouteZCm.Last(), 20600.f, 1.f));
	TestTrue(TEXT("Height along the route"), FMath::IsNearlyEqual(Sprint.RouteZAt(300.f), 20300.f, 5.f));
	TestTrue(TEXT("Lap length"), FMath::IsNearlyEqual(Sprint.LapLengthM(), 600.f, 0.5f));
	TestEqual(TEXT("Sprint checkpoints, the finish included"), Sprint.CheckpointS.Num(), 3);
	TestEqual(TEXT("Start plus the checkpoints"), Sprint.PointsM.Num(), 4);
	TestTrue(TEXT("Second checkpoint in the second street"), Sprint.PointsM[2].Equals(FVector2D(300.0, -150.0), 0.5));
	TestEqual(TEXT("Street of the second checkpoint"), Sprint.CheckpointStreets[1], FString(TEXT("rue B")));
	TestTrue(TEXT("Lane from the street width"), FMath::IsNearlyEqual(Sprint.LaneOffsetM, 3.f, 0.01f));
	TestEqual(TEXT("Win reward"), Sprint.WinReward, 700);
	TestEqual(TEXT("Finish reward"), Sprint.FinishReward, 120);
	TestTrue(TEXT("Pace"), FMath::IsNearlyEqual(Sprint.PaceMultiplier, 0.95f, 0.001f));

	const FMFRaceEventDef& Circuit = Events[1];
	TestTrue(TEXT("Circuit kind"), Circuit.Kind == EMFRaceKind::Circuit);
	TestEqual(TEXT("Two laps"), Circuit.Laps, 2);
	TestTrue(TEXT("Lap line at the end of the lap"), FMath::IsNearlyEqual(Circuit.CheckpointS.Last(), Circuit.LapLengthM(), 0.01f));
	TestEqual(TEXT("Checkpoints of both laps"), Circuit.FlattenCheckpoints().Num(), Circuit.CheckpointS.Num() * 2);

	const FMFStreetLoop& Loop = Loops[0];
	TestTrue(TEXT("Loop closed"), Loop.RouteM[0].Equals(Loop.RouteM.Last(), 0.01));
	TestTrue(TEXT("Loop length"), FMath::IsNearlyEqual(Loop.LengthM(), 1300.f, 0.5f));
	TestEqual(TEXT("A speed for every point"), Loop.SpeedLimitMps.Num(), Loop.RouteM.Num());
	TestEqual(TEXT("Loop name"), Loop.Name, FString(TEXT("Boucle test")));

	TArray<FMFRaceEventDef> None;
	TArray<FMFStreetLoop> NoLoops;
	FString Error;
	TestFalse(TEXT("Another file is refused"), MFRaceEvents::ParseGrenobleCourses(TEXT("{\"format\":\"autre chose\"}"), None, NoLoops, Error));
	TestFalse(TEXT("The reason is given"), Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFGrenobleRealRouteTest, "MotorFighterz.OpenWorld.Grenoble.CheckpointsAlongTheStreets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFGrenobleRealRouteTest::RunTest(const FString& Parameters)
{
	using namespace MFGrenobleTests;
	TArray<FMFRaceEventDef> Events;
	TArray<FMFStreetLoop> Loops;
	if (!Parse(*this, Events, Loops))
	{
		return false;
	}
	const FMFRaceEventDef& Sprint = Events[0];

	// Straight to the finish from the start: nothing passed.
	FMFRaceProgress Cheat;
	Cheat.Begin(Sprint, 9.f);
	Cheat.Update(Sprint.RouteM.Last(), 1.f);
	TestFalse(TEXT("The finish alone does not finish"), Cheat.IsFinished());
	TestEqual(TEXT("Nothing passed"), Cheat.GetNextIndex(), 0);

	// Riding the right-hand lane of the street passes every checkpoint, and the distance done follows the street.
	FMFRaceProgress Ride;
	Ride.Begin(Sprint, 9.f);
	TestEqual(TEXT("The first checkpoint's street"), Ride.GetNextStreet(), FString(TEXT("rue A")));
	const float Total = Sprint.LapLengthM();
	int32 Passed = 0;
	float LastDone = 0.f;
	float WorstGap = 0.f;
	bool bForward = true;
	for (float S = 0.f; S <= Total + 2.f && !Ride.IsFinished(); S += 2.f)
	{
		FVector2D Pos, Dir;
		MFRaceEvents::SampleDense(Sprint.RouteM, Sprint.RouteCumulativeM, FMath::Min(S, Total), Pos, Dir);
		const FVector2D Lane = Pos + FVector2D(-Dir.Y, Dir.X) * Sprint.LaneOffsetM;
		Passed += Ride.Update(Lane, 0.1f) ? 1 : 0;
		if (!Ride.IsFinished())
		{
			const float Done = Ride.GetDistanceDoneM(Lane);
			bForward &= Done >= LastDone - 0.5f;
			WorstGap = FMath::Max(WorstGap, FMath::Abs(Done - FMath::Min(S, Total)));
			LastDone = Done;
		}
	}
	TestTrue(TEXT("Finished"), Ride.IsFinished());
	TestEqual(TEXT("Every checkpoint passed once"), Passed, 3);
	TestTrue(TEXT("The distance done never goes back"), bForward);
	TestTrue(*FString::Printf(TEXT("The distance done follows the street (worst gap %.1f m)"), WorstGap), WorstGap < 12.f);

	// A parallel line can project beyond the gate without passing within the 9 m radius.
	FMFRaceProgress Miss;
	Miss.Begin(Sprint, 9.f);
	const FVector2D BesideGate(155.0, 15.0);
	TestFalse(TEXT("No false pass on a parallel street"), Miss.Update(BesideGate, 1.f));
	TestTrue(TEXT("Missed gate is reported"), Miss.IsPastMissedCheckpoint(BesideGate));
	TestEqual(TEXT("Ranking still clamps to gate"), Miss.GetDistanceDoneM(BesideGate), 150.f);
	TestEqual(TEXT("Recovery starts at the last cleared gate"), Miss.GetPreviousDistanceM(), 0.f);
	TestTrue(TEXT("The actual gate can still be passed"), Miss.Update(FVector2D(150.0, 0.0), 1.f));
	TestEqual(TEXT("Recovery anchor advanced"), Miss.GetPreviousDistanceM(), 150.f);

	// Two laps of the circuit.
	const FMFRaceEventDef& Circuit = Events[1];
	FMFRaceProgress Laps;
	Laps.Begin(Circuit, 9.f);
	const float LapM = Circuit.LapLengthM();
	int32 LapPasses = 0;
	bool bSawLapTwo = false;
	for (float S = 0.f; S <= 2.f * LapM + 2.f && !Laps.IsFinished(); S += 2.f)
	{
		FVector2D Pos, Dir;
		MFRaceEvents::SampleDense(Circuit.RouteM, Circuit.RouteCumulativeM, FMath::Fmod(FMath::Min(S, 2.f * LapM - 0.01f), LapM), Pos, Dir);
		LapPasses += Laps.Update(Pos + FVector2D(-Dir.Y, Dir.X) * Circuit.LaneOffsetM, 0.1f) ? 1 : 0;
		bSawLapTwo |= Laps.GetLap() == 2;
	}
	TestTrue(TEXT("Circuit finished"), Laps.IsFinished());
	TestEqual(TEXT("Every checkpoint of both laps"), LapPasses, Circuit.CheckpointS.Num() * 2);
	TestTrue(TEXT("Second lap seen"), bSawLapTwo);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFGrenobleCornerSpeedsTest, "MotorFighterz.OpenWorld.Grenoble.CornerSpeeds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFGrenobleCornerSpeedsTest::RunTest(const FString& Parameters)
{
	constexpr float Max = 30.f;
	constexpr float Brake = 6.f;
	TArray<FVector2D> Straight;
	for (int32 i = 0; i <= 100; ++i)
	{
		Straight.Add(FVector2D(i * 4.0, 0.0));
	}
	const TArray<float> StraightS = MFRaceEvents::Cumulative(Straight);
	bool bFull = true;
	for (const float V : MFRaceEvents::CornerSpeeds(Straight, StraightS, false, Max, Brake))
	{
		bFull &= FMath::IsNearlyEqual(V, Max);
	}
	TestTrue(TEXT("Full speed on a straight"), bFull);

	// A right angle after 200 m: about sqrt(grip / (pi/2 over 12 m)) at the apex, and braking before it.
	TArray<FVector2D> Corner;
	for (int32 i = 0; i <= 50; ++i) Corner.Add(FVector2D(i * 4.0, 0.0));
	for (int32 i = 1; i <= 50; ++i) Corner.Add(FVector2D(200.0, i * 4.0));
	const TArray<float> CornerS = MFRaceEvents::Cumulative(Corner);
	const TArray<float> V = MFRaceEvents::CornerSpeeds(Corner, CornerS, false, Max, Brake);
	const float Expected = FMath::Sqrt(MFRaceEvents::CornerGripMps2 / (UE_HALF_PI / 12.f));
	TestTrue(*FString::Printf(TEXT("Apex speed %.2f m/s, about %.2f"), V[50], Expected), FMath::IsNearlyEqual(V[50], Expected, 0.5f));
	TestTrue(TEXT("Full speed long before the corner"), FMath::IsNearlyEqual(V[0], Max));
	bool bBrakes = true;
	bool bSlowing = true;
	for (int32 i = 0; i < 50; ++i)
	{
		bBrakes &= FMath::Square(V[i]) <= FMath::Square(V[i + 1]) + 2.f * Brake * (CornerS[i + 1] - CornerS[i]) + 0.01f;
		bSlowing &= V[i + 1] <= V[i] + 0.01f;
	}
	TestTrue(TEXT("Braking at 6 m/s2 reaches the corner in time"), bBrakes);
	TestTrue(TEXT("Slower and slower into the corner"), bSlowing);

	// A closed square: the brake before the first corner reaches the end of the lap.
	TArray<FVector2D> Square;
	for (int32 i = 0; i < 50; ++i) Square.Add(FVector2D(i * 4.0, 0.0));
	for (int32 i = 0; i < 50; ++i) Square.Add(FVector2D(200.0, i * 4.0));
	for (int32 i = 0; i < 50; ++i) Square.Add(FVector2D(200.0 - i * 4.0, 200.0));
	for (int32 i = 0; i <= 50; ++i) Square.Add(FVector2D(0.0, 200.0 - i * 4.0));
	const TArray<float> SquareS = MFRaceEvents::Cumulative(Square);
	const TArray<float> Lap = MFRaceEvents::CornerSpeeds(Square, SquareS, true, Max, Brake);
	TestTrue(TEXT("The start is a corner"), Lap[0] < 12.f);
	TestTrue(TEXT("The loop closes on the same speed"), FMath::IsNearlyEqual(Lap.Last(), Lap[0], 0.01f));
	const int32 N = Lap.Num();
	TestTrue(TEXT("Braking before the end of the lap"), Lap[N - 3] < Max - 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFGrenobleDuelTest, "MotorFighterz.OpenWorld.Grenoble.DuelWrapsTheLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFGrenobleDuelTest::RunTest(const FString& Parameters)
{
	using namespace MFGrenobleTests;
	TArray<FMFRaceEventDef> Events;
	TArray<FMFStreetLoop> Loops;
	if (!Parse(*this, Events, Loops))
	{
		return false;
	}
	const FMFStreetLoop& Loop = Loops[0];
	const float L = Loop.LengthM();
	// 100 m before the end of the loop, 800 m long: on past the loop's end.
	const FMFRaceEventDef Duel = MFRaceEvents::MakeDuel(Loop, L - 100.f, 800.f, FName(TEXT("duel-test")), TEXT("Duel test"));
	TestTrue(TEXT("A route on the streets"), Duel.HasRoute());
	TestTrue(*FString::Printf(TEXT("800 m long (%.1f)"), Duel.LapLengthM()), FMath::IsNearlyEqual(Duel.LapLengthM(), 800.f, 1.f));
	FVector2D From, To, Dir;
	float Z = 0.f;
	Loop.Sample(L - 100.f, From, Dir, Z);
	Loop.Sample(700.f, To, Dir, Z);
	TestTrue(TEXT("Starts at the rider"), Duel.RouteM[0].Equals(From, 0.05));
	TestTrue(TEXT("Ends past the loop's end"), Duel.RouteM.Last().Equals(To, 0.05));
	TestEqual(TEXT("A height for every point"), Duel.RouteZCm.Num(), Duel.RouteM.Num());
	TestEqual(TEXT("Start plus the checkpoints"), Duel.PointsM.Num(), Duel.CheckpointS.Num() + 1);
	TestTrue(TEXT("The finish at the end"), FMath::IsNearlyEqual(Duel.CheckpointS.Last(), Duel.LapLengthM(), 0.01f));
	bool bInOrder = true;
	float Previous = 0.f;
	for (const float S : Duel.CheckpointS)
	{
		bInOrder &= S > Previous && S - Previous <= 400.f;
		Previous = S;
	}
	TestTrue(TEXT("Checkpoints in order, every 400 m at most"), bInOrder);
	bool bSmooth = true;
	for (int32 i = 1; i < Duel.RouteM.Num(); ++i)
	{
		bSmooth &= FVector2D::Distance(Duel.RouteM[i - 1], Duel.RouteM[i]) <= 6.f;
	}
	TestTrue(TEXT("No jump across the loop"), bSmooth);
	// Longer than the loop: kept under it.
	const FMFRaceEventDef Long = MFRaceEvents::MakeDuel(Loop, 0.f, 5000.f, FName(TEXT("duel-long")), TEXT("Long"));
	TestTrue(TEXT("Never longer than the loop"), Long.LapLengthM() < L);

	// A rider of the city on the duel line: finishes, and slows down for the corners.
	FMFRivalRunner Rival;
	Rival.ResetOnStreets(Duel.FlattenPath(), StockStats(), 1.f);
	float FastestAtCorner = 0.f;
	const float Expected = FMath::Sqrt(MFRaceEvents::CornerGripMps2 / (UE_HALF_PI / 12.f));
	// The loop's corners, in the map frame (north becomes -Y).
	const FVector2D Corners[] = { FVector2D(1000.0, -1000.0), FVector2D(1400.0, -1000.0), FVector2D(1400.0, -1250.0), FVector2D(1000.0, -1250.0) };
	for (float T = 0.f; T < 400.f && !Rival.IsFinished(); T += Dt)
	{
		Rival.Step(Dt);
		for (const FVector2D& C : Corners)
		{
			if (FVector2D::Distance(Rival.GetPositionM(), C) < 2.f)
			{
				FastestAtCorner = FMath::Max(FastestAtCorner, Rival.GetSpeedMps());
			}
		}
	}
	AddInfo(FString::Printf(TEXT("Duel : %.0f m en %.1f s, %.0f km/h au plus vite dans les virages"), Rival.GetTotalM(), Rival.GetFinishTimeS(), FastestAtCorner * 3.6f));
	TestTrue(TEXT("The rider finishes"), Rival.IsFinished());
	TestTrue(TEXT("Corners taken slowly"), FastestAtCorner <= Expected + 3.f);
	const float Average = Rival.GetTotalM() / FMath::Max(Rival.GetFinishTimeS(), 0.01f);
	TestTrue(TEXT("Average speed plausible"), Average > 5.f && Average < 35.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFGrenobleSaveTest, "MotorFighterz.OpenWorld.Grenoble.DuelsAndDeliveriesSaved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFGrenobleSaveTest::RunTest(const FString& Parameters)
{
	UMFGarageSave* Save = NewObject<UMFGarageSave>();
	const int32 Start = Save->Money;
	const FName Kenzo(TEXT("kenzo"));
	TestEqual(TEXT("A won duel pays the win"), Save->RecordStreetDuel(Kenzo, true, 300, 60), 300);
	TestEqual(TEXT("A lost duel pays the finish"), Save->RecordStreetDuel(Kenzo, false, 300, 60), 60);
	TestEqual(TEXT("Money"), Save->Money, Start + 360);
	TestEqual(TEXT("One win against Kenzo"), Save->StreetDuelWins.FindRef(Kenzo), 1);
	TestEqual(TEXT("Two duels run"), Save->StreetDuelsRun, 2);
	TestEqual(TEXT("No rider, no duel"), Save->RecordStreetDuel(NAME_None, true, 300, 60), 0);

	TestEqual(TEXT("A delivery pays"), Save->RecordDelivery(165, 3, 0, false), 165);
	TestEqual(TEXT("Tea counted"), Save->RecordDelivery(120, 0, 12, false), 120);
	TestFalse(TEXT("No donuts yet"), Save->bOperationDonutDone);
	Save->RecordDelivery(600, 3, 0, true);
	TestTrue(TEXT("Opération Donut done"), Save->bOperationDonutDone);
	TestEqual(TEXT("Opération Donut is not a police run"), Save->DonutRuns, 0);
	Save->RecordDelivery(200, 4, 8, true);
	TestEqual(TEXT("A police run after it"), Save->DonutRuns, 1);
	TestEqual(TEXT("Deliveries"), Save->DeliveriesDone, 4);
	TestEqual(TEXT("Sugar"), Save->SugarKgDelivered, 10);
	TestEqual(TEXT("Tea"), Save->TeaPacksDelivered, 20);
	TestEqual(TEXT("A negative pay is refused"), Save->RecordDelivery(-5, 1, 1, false), 0);
	TestEqual(TEXT("Nothing counted then"), Save->DeliveriesDone, 4);

	TestEqual(TEXT("Unknown at first"), UMFGarageSubsystem::CourierTitle(0), FString(TEXT("Inconnu au bataillon")));
	TestEqual(TEXT("3 deliveries"), UMFGarageSubsystem::CourierTitle(3), FString(TEXT("Coursier du coin")));
	TestEqual(TEXT("6 deliveries"), UMFGarageSubsystem::CourierTitle(6), FString(TEXT("Coursier de confiance")));
	TestEqual(TEXT("12 deliveries"), UMFGarageSubsystem::CourierTitle(12), FString(TEXT("Livreur de nuit")));
	TestEqual(TEXT("20 deliveries"), UMFGarageSubsystem::CourierTitle(20), FString(TEXT("Légende du sucre")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFGrenobleTaxiLinesTest, "MotorFighterz.OpenWorld.Grenoble.FaresAndLines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFGrenobleTaxiLinesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Taxi fare for 1 km"), AMFTaxiService::FareFor(1000.f), 110);
	TestEqual(TEXT("Delivery fare for 1 km"), AMFTaxiService::DeliveryFareFor(1000.f), 130);
	TestTrue(TEXT("23 h is night"), AMFTaxiService::IsNightHour(23));
	TestTrue(TEXT("2 h is night"), AMFTaxiService::IsNightHour(2));
	TestFalse(TEXT("6 h is day"), AMFTaxiService::IsNightHour(6));
	TestFalse(TEXT("21 h is still day"), AMFTaxiService::IsNightHour(21));
	TestEqual(TEXT("Night premium +50 %"), AMFTaxiService::NightBonusFor(130), 65);

	TestEqual(TEXT("Sugar"), AMFTaxiService::CargoText(3, 0), FString(TEXT("3 kg de sucre")));
	TestEqual(TEXT("One box of tea"), AMFTaxiService::CargoText(0, 1), FString(TEXT("1 boîte de tisane")));
	TestEqual(TEXT("Both"), AMFTaxiService::CargoText(2, 10), FString(TEXT("2 kg de sucre et 10 boîtes de tisane")));

	// The mystery: one new line per delivery, then a question until Opération Donut answers it.
	TSet<FString> Seen;
	for (int32 Before = 0; Before < AMFTaxiService::DonutAfterDeliveries; ++Before)
	{
		Seen.Add(AMFTaxiService::DeliveryLine(Before, false, 0));
	}
	TestEqual(TEXT("A new line for each of the first deliveries"), Seen.Num(), AMFTaxiService::DonutAfterDeliveries);
	TestTrue(TEXT("Still a mystery after them"), AMFTaxiService::DeliveryLine(9, false, 0).Contains(TEXT("Mais où")));
	bool bDonutJokes = true;
	for (int32 Pick = 0; Pick < 10; ++Pick)
	{
		const FString Line = AMFTaxiService::DeliveryLine(9, true, Pick);
		bDonutJokes &= !Line.IsEmpty() && !Seen.Contains(Line);
	}
	TestTrue(TEXT("After the donuts, other lines"), bDonutJokes);

	// A client going to the station has a train to catch two times out of three, otherwise missed a bus.
	TestTrue(TEXT("Train"), AMFTaxiService::PassengerStory(TEXT("gare"), 1).Contains(TEXT("train")));
	TestFalse(TEXT("Or not"), AMFTaxiService::PassengerStory(TEXT("gare"), 3).Contains(TEXT("train")));
	TestFalse(TEXT("A story for a stop without its own"), AMFTaxiService::PassengerStory(TEXT("grenette"), 1).IsEmpty());
	return true;
}

#endif
