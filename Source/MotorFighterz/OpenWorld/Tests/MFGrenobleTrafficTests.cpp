#include "MFGrenobleTraffic.h"
#include "MFRoadContact.h"
#include "Misc/AutomationTest.h"
#include "MFGarageSave.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace MFGrenobleTrafficTest
{
	constexpr float Dt = 1.f / 60.f;
	/** 50 km/h. */
	constexpr float Town = 50.f / 3.6f;

	/** A driver at SpeedMps with something standing GapM ahead (StandM behind it, or the override): how it ends. */
	void StopBehind(float SpeedMps, float GapM, float StandOverrideM, float& OutGapM, float& OutSpeedMps, float& OutLeastGapM, float& OutHardest)
	{
		const FMFTrafficDriver Driver;
		float Speed = SpeedMps;
		float Gap = GapM;
		OutLeastGapM = Gap;
		OutHardest = 0.f;
		for (int32 Step = 0; Step < 60 * 60; ++Step)
		{
			const float Acc = Driver.Accel(Speed, Town, Gap, 0.f, StandOverrideM);
			OutHardest = FMath::Min(OutHardest, Acc);
			Speed = FMath::Max(0.f, Speed + Acc * Dt);
			Gap -= Speed * Dt;
			OutLeastGapM = FMath::Min(OutLeastGapM, Gap);
		}
		OutGapM = Gap;
		OutSpeedMps = Speed;
	}

	/** Three streets meeting at a junction (100, 0) taking turns, and a corner; two parked two-wheelers. */
	FString Streets(const TCHAR* Groups)
	{
		return FString::Printf(TEXT("{\"format\":\"NOSSEN Grenoble circulation 1\",\"lanes\":[")
			TEXT("[50,5,0,40,80,0,[0,0,0,1000,0,0]],")
			TEXT("[30,3,-1,0,60,1,[1000,0,0,1000,1000,0]],")
			TEXT("[50,4,0,40,60,0,[1000,-1000,0,1000,0,0]],")
			TEXT("[50,2,-1,0,60,0,[0,500,0,100,500,0,100,600,0]]],")
			TEXT("\"next\":[[1],[],[1],[]],\"junctions\":[[1000,0,80,%s]],")
			TEXT("\"parking\":[[500,30,0,900,0],[520,30,0,2700,1]]}"), Groups);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTrafficDriverTest, "MotorFighterz.OpenWorld.Traffic.Driver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTrafficDriverTest::RunTest(const FString& Parameters)
{
	using namespace MFGrenobleTrafficTest;
	const FMFTrafficDriver Driver;
	// On an empty street it pulls away up to the limit, and keeps to it.
	float Speed = 0.f;
	for (int32 Step = 0; Step < 60 * 60; ++Step)
	{
		Speed = FMath::Max(0.f, Speed + Driver.Accel(Speed, Town, -1.f, 0.f) * Dt);
	}
	TestTrue(TEXT("On an empty street it drives at the limit"), FMath::Abs(Speed - Town) < 0.1f);
	TestTrue(TEXT("It never pulls away harder than it can"), Driver.Accel(0.f, Town, -1.f, 0.f) <= Driver.AccelMps2 + 1e-4f);

	// Up to a car standing 120 m ahead: it stops behind it, about StandM back, without touching it.
	float Gap = 0.f;
	float Least = 0.f;
	float Hardest = 0.f;
	StopBehind(Town, 120.f, -1.f, Gap, Speed, Least, Hardest);
	TestTrue(FString::Printf(TEXT("It stops behind a standing car (%.2f m/s left)"), Speed), Speed < 0.3f);
	TestTrue(FString::Printf(TEXT("About 2 m behind it (%.2f m)"), Gap), Gap > 1.5f && Gap < 3.5f);
	TestTrue(FString::Printf(TEXT("Without ever touching it (%.2f m at the closest)"), Least), Least > 1.f);
	TestTrue(FString::Printf(TEXT("Never braking harder than anyone can (%.2f m/s2)"), Hardest), Hardest >= -FMFTrafficDriver::MaxBrakeMps2 - 1e-4f);

	// Up to a stop line 80 m ahead: it stands just short of it.
	StopBehind(Town, 80.f, 0.3f, Gap, Speed, Least, Hardest);
	TestTrue(FString::Printf(TEXT("It stops at its stop line (%.2f m/s left)"), Speed), Speed < 0.3f);
	TestTrue(FString::Printf(TEXT("Just short of it (%.2f m)"), Gap), Gap > 0.05f && Gap < 1.5f);
	TestTrue(FString::Printf(TEXT("Not over it (%.2f m at the closest)"), Least), Least > 0.f);

	// Too close behind a car going as fast: it drops back.
	TestTrue(TEXT("Too close behind a car at its speed, it eases off"), Driver.Accel(Town, Town, 5.f, Town) < 0.f);
	// Slowing in time: to stand in 20 m it may go 10 m/s now; to be at 10 m/s on the spot, 10 m/s.
	TestEqual(TEXT("To stand 20 m on, 10 m/s now"), Driver.Approach(0.f, 20.f), 10.f, 1e-3f);
	TestEqual(TEXT("To be at 10 m/s here, 10 m/s"), Driver.Approach(10.f, 0.f), 10.f, 1e-3f);
	TestEqual(TEXT("A bend of 10 m is taken at about 18 km/h"), FMFTrafficDriver::BendMps(10.f), FMath::Sqrt(26.f), 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTrafficSignalTest, "MotorFighterz.OpenWorld.Traffic.Signal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTrafficSignalTest::RunTest(const FString& Parameters)
{
	constexpr float Step = 0.1f;
	// Steps of 0.1 s; each check is made a few steps away from any change, whatever the rounding of the time summed.
	const auto Run = [](FMFTrafficSignal& Signal, int32 Groups, uint32 Demand, bool bInside, float Seconds)
	{
		for (int32 k = 0; k < FMath::RoundToInt32(Seconds / Step); ++k)
		{
			Signal.Update(Groups, Demand, bInside, Step);
		}
	};
	FMFTrafficSignal Signal;
	// Only the main road used: its green stays.
	Run(Signal, 2, 0b01, false, 5.f);
	TestTrue(TEXT("With nobody else waiting, the main road keeps its green"), Signal.IsGreen(0) && !Signal.IsClearing());
	// A car waits on the side street: the main road keeps it to 18 s, then all red, then the side street's turn.
	Run(Signal, 2, 0b11, false, 12.5f);
	TestTrue(TEXT("The main road keeps its green up to 18 s while it is used"), Signal.IsGreen(0));
	Run(Signal, 2, 0b11, false, 0.8f);
	TestTrue(TEXT("Then all red"), Signal.IsClearing() && Signal.Next == 1 && !Signal.IsGreen(0) && !Signal.IsGreen(1));
	Run(Signal, 2, 0b11, false, 0.8f);
	TestTrue(TEXT("All red at least 1.5 s"), Signal.IsClearing());
	Run(Signal, 2, 0b11, false, 1.f);
	TestTrue(TEXT("Then the side street's green"), Signal.IsGreen(1));
	// The side street keeps it 10 s while both wait.
	Run(Signal, 2, 0b11, false, 9.f);
	TestTrue(TEXT("The side street keeps it up to 10 s"), Signal.IsGreen(1));
	Run(Signal, 2, 0b11, false, 1.f);
	TestTrue(TEXT("Then all red again"), Signal.IsClearing() && Signal.Next == 0);
	// A car still crossing: the all red waits for it, up to 6 s.
	Run(Signal, 2, 0b11, true, 3.f);
	TestTrue(TEXT("The all red waits for a car still crossing"), Signal.IsClearing());
	Run(Signal, 2, 0b11, true, 3.f);
	TestTrue(TEXT("But not more than 6 s"), Signal.IsGreen(0));
	// A green nobody uses is given away after 1 s.
	FMFTrafficSignal Unused;
	Run(Unused, 2, 0b10, false, 0.5f);
	TestTrue(TEXT("An unused green is kept a moment"), Unused.IsGreen(0));
	Run(Unused, 2, 0b10, false, 1.f);
	TestTrue(TEXT("Then given away"), Unused.IsClearing() && Unused.Next == 1);
	// Three groups: one nobody comes up to is skipped.
	FMFTrafficSignal Three;
	for (int32 k = 0; k < 20; ++k)
	{
		Three.Update(3, 0b100, false, Step);
	}
	TestTrue(TEXT("A group nobody comes up to is skipped"), Three.IsClearing() && Three.Next == 2);
	// Nobody at all: nothing changes.
	FMFTrafficSignal Quiet;
	for (int32 k = 0; k < 600; ++k)
	{
		Quiet.Update(2, 0, false, Step);
	}
	TestTrue(TEXT("With nobody about, the lights stay as they are"), Quiet.IsGreen(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTrafficCurveTest, "MotorFighterz.OpenWorld.Traffic.Curve",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTrafficCurveTest::RunTest(const FString& Parameters)
{
	// Straight on: the curve is the straight line.
	FMFTrafficCurve Straight;
	Straight.Build(FVector::ZeroVector, FVector(1.0, 0.0, 0.0), FVector(20.0, 0.0, 0.0), FVector(1.0, 0.0, 0.0));
	TestEqual(TEXT("Straight on, it is as long as the gap"), Straight.GetLengthM(), 20.f, 0.05f);
	TestTrue(TEXT("And not a bend"), Straight.RadiusM > 1000.f);
	FVector Direction;
	TestTrue(TEXT("Halfway along it is halfway"), Straight.Sample(10.f, &Direction).Equals(FVector(10.0, 0.0, 0.0), 0.3));
	TestTrue(TEXT("Going straight on"), FVector::DotProduct(Direction, FVector(1.0, 0.0, 0.0)) > 0.999);

	// A right angle (east, then north): from one end to the other, tangent to both lanes.
	FMFTrafficCurve Turn;
	const FVector From(0.0, 0.0, 0.0);
	const FVector To(10.0, 10.0, 0.0);
	Turn.Build(From, FVector(1.0, 0.0, 0.0), To, FVector(0.0, 1.0, 0.0));
	const float Length = Turn.GetLengthM();
	TestTrue(FString::Printf(TEXT("A turn is longer than its chord, not much (%.2f m)"), Length), Length > 14.14f && Length < 17.f);
	TestTrue(TEXT("It starts where it leaves the lane"), Turn.Sample(0.f, &Direction).Equals(From, 1e-3));
	TestTrue(TEXT("Going the lane's way"), FVector::DotProduct(Direction, FVector(1.0, 0.0, 0.0)) > 0.999);
	TestTrue(TEXT("It ends where it joins the next"), Turn.Sample(Length, &Direction).Equals(To, 1e-3));
	TestTrue(TEXT("Going that one's way"), FVector::DotProduct(Direction, FVector(0.0, 1.0, 0.0)) > 0.999);
	TestTrue(FString::Printf(TEXT("A turn of about 10 m (%.2f m)"), Turn.RadiusM), Turn.RadiusM > 8.f && Turn.RadiusM < 12.f);
	TestTrue(TEXT("Past its end it stays at the end"), Turn.Sample(Length + 5.f).Equals(To, 1e-3));

	// A U-turn swings out ahead before coming back.
	FMFTrafficCurve Back;
	Back.Build(FVector::ZeroVector, FVector(1.0, 0.0, 0.0), FVector(0.0, -6.0, 0.0), FVector(-1.0, 0.0, 0.0));
	double Furthest = 0.0;
	for (float At = 0.f; At <= Back.GetLengthM(); At += 0.25f)
	{
		Furthest = FMath::Max(Furthest, Back.Sample(At).X);
	}
	TestTrue(FString::Printf(TEXT("A U-turn swings out (%.2f m ahead)"), Furthest), Furthest > 1.0);
	Back.Sample(Back.GetLengthM(), &Direction);
	TestTrue(TEXT("And comes back the other way"), FVector::DotProduct(Direction, FVector(-1.0, 0.0, 0.0)) > 0.999);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTrafficLookAheadTest, "MotorFighterz.OpenWorld.Traffic.LookAhead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTrafficLookAheadTest::RunTest(const FString& Parameters)
{
	FMFTrafficLookAhead Ahead;
	for (int32 k = 0; k <= FMFTrafficLookAhead::Steps; ++k)
	{
		Ahead.Points[k] = FVector(k * FMFTrafficLookAhead::StepM, 0.0, 0.0);
	}
	Ahead.Count = FMFTrafficLookAhead::Steps + 1;
	TestEqual(TEXT("Something in its way 30 m on is found 30 m on"), Ahead.GapTo(FVector(30.0, 0.5, 0.0), 1.f), 30.f, 0.01f);
	TestTrue(TEXT("Something beside its way is not in it"), Ahead.GapTo(FVector(30.0, 1.5, 0.0), 1.f) < 0.f);
	TestTrue(TEXT("Nor something behind it"), Ahead.GapTo(FVector(-3.0, 0.0, 0.0), 1.f) < 0.f);
	TestTrue(TEXT("Nor something on a bridge over it"), Ahead.GapTo(FVector(30.0, 0.0, 5.0), 1.f) < 0.f);
	Ahead.Count = 5;
	TestTrue(TEXT("Nor past where its way ends"), Ahead.GapTo(FVector(30.0, 0.0, 0.0), 1.f) < 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTrafficYieldTest, "MotorFighterz.OpenWorld.Traffic.Yield",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTrafficYieldTest::RunTest(const FString& Parameters)
{
	using EWay = FMFTrafficYield::EWay;
	const FVector2D East(1.0, 0.0);
	TestTrue(TEXT("A car going the same way is followed"), FMFTrafficYield::Judge(East, East, 10.f, 20.f) == EWay::Follow);
	TestTrue(TEXT("One coming the other way keeps to its side"), FMFTrafficYield::Judge(East, FVector2D(-1.0, 0.0), 10.f, 20.f) == EWay::Ignore);
	TestTrue(TEXT("One coming from the right goes first (priorité à droite)"), FMFTrafficYield::Judge(East, FVector2D(0.0, 1.0), 8.f, 20.f) == EWay::Wait);
	TestTrue(TEXT("One coming from the left gives way"), FMFTrafficYield::Judge(East, FVector2D(0.0, -1.0), 8.f, 20.f) == EWay::Ignore);
	TestTrue(TEXT("But one standing right in the way is waited for"), FMFTrafficYield::Judge(East, FVector2D(0.0, -1.0), 0.f, 5.f) == EWay::Wait);
	TestTrue(TEXT("Nor one from the left already crossing just ahead run into"), FMFTrafficYield::Judge(East, FVector2D(0.0, -1.0), 8.f, 3.f) == EWay::Wait);
	TestTrue(TEXT("At 50 km/h, one crossing 20 m ahead is braked for"), FMFTrafficYield::Judge(East, FVector2D(0.0, -1.0), 8.f, 20.f, 50.f / 3.6f) == EWay::Wait);
	TestTrue(TEXT("At 20 km/h, not"), FMFTrafficYield::Judge(East, FVector2D(0.0, -1.0), 8.f, 20.f, 20.f / 3.6f) == EWay::Ignore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTrafficNetworkTest, "MotorFighterz.OpenWorld.Traffic.Network",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTrafficNetworkTest::RunTest(const FString& Parameters)
{
	using namespace MFGrenobleTrafficTest;
	FMFTrafficNetwork Net;
	FString Error;
	if (!TestTrue(TEXT("The streets are read"), Net.Parse(Streets(TEXT("[[0],[2]]")), Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("Four lanes"), Net.Lanes.Num(), 4);
	const FMFTrafficNetwork::FLane& Main = Net.Lanes[0];
	TestEqual(TEXT("100 m long"), Main.LengthM, 100.f, 1e-3f);
	TestEqual(TEXT("At 50 km/h"), Main.SpeedMps, Town, 1e-3f);
	TestEqual(TEXT("A main street"), static_cast<int32>(Main.Rank), 5);
	TestEqual(TEXT("Its stop line 4 m back"), Main.StopM, 4.f, 1e-3f);
	TestEqual(TEXT("8 m wide"), Main.WidthM, 8.f, 1e-3f);
	TestTrue(TEXT("Two ways"), !Main.bOneWay);
	TestTrue(TEXT("It goes first at its junction"), Main.Junction == 0 && Main.Group == 0);
	TestTrue(TEXT("The side street goes second"), Net.Lanes[2].Junction == 0 && Net.Lanes[2].Group == 1);
	TestTrue(TEXT("A one-way street with no junction to wait at"), Net.Lanes[1].bOneWay && Net.Lanes[1].Junction == INDEX_NONE);
	TestTrue(TEXT("The main street leads into it"), Net.NextOf(0).Num() == 1 && Net.NextOf(0)[0] == 1);
	TestEqual(TEXT("It leads nowhere"), Net.NextOf(1).Num(), 0);
	TestTrue(TEXT("The junction where they meet"), Net.Junctions.Num() == 1 && Net.Junctions[0].CentreM.Equals(FVector2D(100.0, 0.0), 1e-3)
		&& FMath::IsNearlyEqual(Net.Junctions[0].RadiusM, 8.f, 1e-3f) && Net.Junctions[0].GroupCount == 2);
	TestTrue(TEXT("Two parked two-wheelers"), Net.Parked.Num() == 2);
	if (Net.Parked.Num() == 2)
	{
		TestTrue(TEXT("A motorbike facing north"), Net.Parked[0].PositionM.Equals(FVector(50.0, 3.0, 0.0), 1e-3) && Net.Parked[0].Kind == 0
			&& FMath::IsNearlyEqual(Net.Parked[0].YawDeg, 90.f, 1e-3f));
		TestTrue(TEXT("A scooter facing south"), Net.Parked[1].Kind == 1 && FMath::IsNearlyEqual(Net.Parked[1].YawDeg, 270.f, 1e-3f));
	}
	FVector Direction;
	TestTrue(TEXT("Halfway along the main street"), Net.Sample(0, 50.f, &Direction).Equals(FVector(50.0, 0.0, 0.0), 1e-3));
	TestTrue(TEXT("Going east"), Direction.Equals(FVector(1.0, 0.0, 0.0), 1e-4));
	TestTrue(TEXT("Past its end, at its end"), Net.Sample(0, 150.f).Equals(FVector(100.0, 0.0, 0.0), 1e-3));
	// Into the one-way street: the corner cut, by about half the other's width.
	float Leave = 0.f;
	float Join = 0.f;
	Net.Ends(0, 1, Leave, Join);
	TestEqual(TEXT("It leaves the main street 2.7 m before its end"), Leave, 97.3f, 1e-3f);
	TestEqual(TEXT("And joins the other 3.6 m along"), Join, 3.6f, 1e-3f);
	TestEqual(TEXT("It stops at its stop line, 4 m before the end"), Net.StopAt(0, 1), 96.f, 1e-3f);
	const FMFTrafficCurve Corner = Net.Connector(0, 1);
	TestTrue(TEXT("The turn starts where it leaves"), Corner.Sample(0.f).Equals(FVector(97.3, 0.0, 0.0), 1e-2));
	TestTrue(TEXT("And ends where it joins"), Corner.Sample(Corner.GetLengthM()).Equals(FVector(100.0, 3.6, 0.0), 1e-2));
	TestEqual(TEXT("Past halfway, the main street's next point is its last"), Net.PointAfter(0, 50.f), Main.FirstPoint + 1);
	TestEqual(TEXT("Past its end, none"), Net.PointAfter(0, 100.f), Main.FirstPoint + 2);
	// The corner on the fourth lane: driven at the speed its bend allows.
	const FMFTrafficNetwork::FLane& Bend = Net.Lanes[3];
	TestEqual(TEXT("A straight point at the limit"), Net.PointMps[Main.FirstPoint], Town, 1e-3f);
	TestEqual(TEXT("A right-angle corner of 10 m sides at about 15 km/h"), Net.PointMps[Bend.FirstPoint + 1], FMFTrafficDriver::BendMps(7.0711f), 0.02f);

	// A junction with one group: nothing to take turns at.
	FMFTrafficNetwork Single;
	TestTrue(TEXT("Streets with a one-group junction are read"), Single.Parse(Streets(TEXT("[[0,2]]")), Error));
	TestTrue(TEXT("Its lanes have no junction to wait at"), Single.Lanes.Num() == 4 && Single.Lanes[0].Junction == INDEX_NONE && Single.Lanes[2].Junction == INDEX_NONE);
	// Not traffic files.
	FMFTrafficNetwork Bad;
	TestFalse(TEXT("Not a JSON file"), Bad.Parse(TEXT("nonsense"), Error));
	TestFalse(TEXT("Another kind of file"), Bad.Parse(TEXT("{\"format\":\"NOSSEN Grenoble bus 1\",\"lanes\":[],\"next\":[]}"), Error));
	TestFalse(TEXT("A lane with one point"), Bad.Parse(TEXT("{\"format\":\"NOSSEN Grenoble circulation 1\",\"lanes\":[[50,2,-1,0,60,0,[0,0,0]]],\"next\":[[]]}"), Error));
	TestTrue(TEXT("Nothing kept from a bad file"), Bad.Lanes.IsEmpty());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFPatrolFineTest, "MotorFighterz.OpenWorld.Traffic.PatrolFine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFPatrolFineTest::RunTest(const FString& Parameters)
{
	UMFGarageSave* const Save = NewObject<UMFGarageSave>();
	Save->Money = 200;
	TestEqual(TEXT("Invalid charge ignored"), Save->TakeMoney(-50), 0);
	TestEqual(TEXT("Full fine"), Save->TakeMoney(135), 135);
	TestEqual(TEXT("Partial collection"), Save->TakeMoney(375), 65);
	TestEqual(TEXT("No debt"), Save->Money, 0);
	TestEqual(TEXT("Empty garage"), Save->TakeMoney(500), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFEmergencyTrafficTest, "MotorFighterz.OpenWorld.Traffic.Emergency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFEmergencyTrafficTest::RunTest(const FString& Parameters)
{
	const FVector2D East(1., 0.), North(0., 1.), Origin(0., 0.);
	using Way = FMFTrafficYield::EWay;
	TestTrue(TEXT("Yield to siren on left"), FMFTrafficYield::Judge(East, -North, 10.f, 30.f, 8.f, false, true) == Way::Wait);
	TestTrue(TEXT("Priority over right"), FMFTrafficYield::Judge(East, North, 8.f, 30.f, 8.f, true) == Way::Ignore);
	TestTrue(TEXT("Never run through a crossing car"), FMFTrafficYield::Judge(East, North, 8.f, 2.f, 8.f, true) == Way::Wait);
	TestTrue(TEXT("Pull right"), FMFEmergencyWay::MakesWay(Origin, East, -East * 25., East));
	TestTrue(TEXT("Still alongside the truck"), FMFEmergencyWay::MakesWay(Origin, East, East * 4., East, 9.f));
	TestFalse(TEXT("Rear bumper clear"), FMFEmergencyWay::MakesWay(Origin, East, East * 10., East, 9.f));
	TestFalse(TEXT("Parallel street"), FMFEmergencyWay::MakesWay(Origin, East, FVector2D(-25., 10.), East));
	TestTrue(TEXT("Front sight"), FMFPatrolWatch::Sees(Origin, East, East * 40.));
	TestFalse(TEXT("Behind patrol"), FMFPatrolWatch::Sees(Origin, East, -East * 40.));
	TestFalse(TEXT("Tolerance"), FMFPatrolWatch::IsSpeeding(75.f, 50.f));
	TestTrue(TEXT("Speeding"), FMFPatrolWatch::IsSpeeding(76.f, 50.f));
	TestEqual(TEXT("Fine"), FMFPatrolWatch::FineFor(EMFOffence::Speeding, 76.f, 50.f), 135);
	TestEqual(TEXT("Higher fine"), FMFPatrolWatch::FineFor(EMFOffence::Speeding, 96.f, 50.f), 375);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFRoadContactTest, "MotorFighterz.OpenWorld.Traffic.OrientedContact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFRoadContactTest::RunTest(const FString& Parameters)
{
	FVector2D Push;
	const FVector2D East(1.,0.), North(0.,1.);
	const auto Touch = [&](FVector2D A, FVector2D B, FVector2D Axis)
	{
		return FMFRoadContact::Sweep(A,B,Axis,2.,1.,1.,Push);
	};
	TestFalse(TEXT("Parallel, 2 cm clearance"), Touch({0,1.34},{1,1.34},East));
	TestTrue(TEXT("Front tyre into door"), Touch({0,2.1},{0,1.85},North));
	TestTrue(TEXT("Pushed back out"), Push.Y > 0.15 && FMath::Abs(Push.X) < 1.e-6);
	TestFalse(TEXT("Crossing behind bumper"), Touch({-2.4,-3},{-2.4,3},North));
	TestTrue(TEXT("Fast crossing between frames"), Touch({0,-3},{0,3},North));
	TestTrue(TEXT("Resolve to entry side"), Push.Y < -5.);
	TestFalse(TEXT("Leaving a contact"), Touch({0,1.3},{0,1.5},East));
	TestFalse(TEXT("Diagonal corner clearance"), Touch({2.7,1.7},{2.7,1.7},FVector2D(1.,-1.).GetSafeNormal()));
	return true;
}
#endif
