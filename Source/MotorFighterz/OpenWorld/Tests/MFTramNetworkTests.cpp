#include "MFTramNetwork.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTramPathTest, "MotorFighterz.OpenWorld.Trams.PathSamplesAndWraps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTramPathTest::RunTest(const FString& Parameters)
{
	// A square loop, 100 m a side.
	FMFTramPath Path;
	Path.Build({ FVector(0, 0, 0), FVector(100, 0, 0), FVector(100, 100, 0), FVector(0, 100, 0), FVector(0, 0, 0) });
	TestEqual(TEXT("Four sides of 100 m"), Path.GetLengthM(), 400.0, 1e-6);
	FVector Direction;
	TestTrue(TEXT("150 m along: halfway up the second side"), Path.Sample(150.0, &Direction).Equals(FVector(100, 50, 0), 1e-6));
	TestTrue(TEXT("Going north there"), Direction.Equals(FVector(0, 1, 0), 1e-6));
	TestTrue(TEXT("-50 m is 350 m: halfway down the last side"), Path.Sample(-50.0, &Direction).Equals(FVector(0, 50, 0), 1e-6));
	TestTrue(TEXT("Going south there"), Direction.Equals(FVector(0, -1, 0), 1e-6));
	TestTrue(TEXT("Once round is back at the start"), Path.Sample(400.0).Equals(FVector::ZeroVector, 1e-6));
	TestEqual(TEXT("Wrap brings 1250 m into the loop"), Path.Wrap(1250.0), 50.0, 1e-6);
	// A climb: the direction stays flat.
	FMFTramPath Ramp;
	Ramp.Build({ FVector(0, 0, 0), FVector(30, 0, 4) });
	Ramp.Sample(10.0, &Direction);
	TestTrue(TEXT("The direction of travel is flat"), Direction.Equals(FVector(1, 0, 0), 1e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTramDriveTest, "MotorFighterz.OpenWorld.Trams.DriveProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTramDriveTest::RunTest(const FString& Parameters)
{
	const FMFTramTimetable Timetable;
	// 1 km: up to 50 km/h, cruise, brake; 50 m: never reaches it.
	TestEqual(TEXT("1 km between two stops takes about 84 s"), Timetable.DriveS(1000.0), 84.05f, 0.02f);
	TestEqual(TEXT("50 m takes about 13.2 s"), Timetable.DriveS(50.0), 13.2f, 0.02f);
	TestEqual(TEXT("No distance, no time"), Timetable.DriveS(0.0), 0.f);
	float Speed = -1.f;
	TestEqual(TEXT("Not gone yet at the start"), Timetable.DrivenM(1000.0, 0.0, &Speed), 0.0, 1e-6);
	TestEqual(TEXT("Standing at the start"), Speed, 0.f);
	TestEqual(TEXT("Cruising mid-way"), Timetable.DrivenM(1000.0, 42.0, &Speed), 0.5 * 1.1 * FMath::Square(13.9 / 1.1) + 13.9 * (42.0 - 13.9 / 1.1), 1e-3);
	TestEqual(TEXT("At 50 km/h"), Speed, 13.9f, 1e-4f);
	TestEqual(TEXT("There at the end"), Timetable.DrivenM(1000.0, Timetable.DriveS(1000.0) + 0.01, &Speed), 1000.0, 1e-6);
	TestEqual(TEXT("Standing at the end"), Speed, 0.f);
	// Braking into the stop: never past it, slowing down.
	float Before = 0.f;
	Timetable.DrivenM(1000.0, Timetable.DriveS(1000.0) - 4.0, &Before);
	Timetable.DrivenM(1000.0, Timetable.DriveS(1000.0) - 1.0, &Speed);
	TestTrue(TEXT("Braking into the stop"), Speed < Before && Speed > 0.f);
	TestEqual(TEXT("As many trams as keep the interval"), FMFTramTimetable::TramsFor(71.0 * 60.0, 300.0), 14);
	TestEqual(TEXT("One tram at least"), FMFTramTimetable::TramsFor(100.0, 1000.0), 1);
	TestEqual(TEXT("One tram without an interval"), FMFTramTimetable::TramsFor(100.0, 0.0), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTramTimetableTest, "MotorFighterz.OpenWorld.Trams.TimetableLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTramTimetableTest::RunTest(const FString& Parameters)
{
	// A 1 km loop: out to a terminus at 600 m, back to the other at 1000 (= 0), a stop each way. At a terminus the
	// tram turns back: its tail, 43 m behind the head, becomes the head.
	const auto Halt = [](double AtM, float WaitS, float JumpM)
	{
		FMFTramHalt H;
		H.AtM = AtM;
		H.WaitS = WaitS;
		H.JumpM = JumpM;
		return H;
	};
	FMFTramTimetable Timetable;
	TestFalse(TEXT("No halt, no timetable"), Timetable.Build(1000.0, {}));
	TestTrue(TEXT("Built"), Timetable.Build(1000.0, { Halt(800.0, 20.f, 0.f), Halt(300.0, 20.f, 0.f), Halt(1000.0, 150.f, 43.f), Halt(600.0, 150.f, 43.f) }));
	TestEqual(TEXT("Four halts"), Timetable.GetHaltCount(), 4);
	TestEqual(TEXT("Sorted along the loop"), Timetable.GetHalt(0).AtM, 300.0);
	const double LoopS = Timetable.GetLoopS();
	const double Expected = Timetable.DriveS(257.0) + Timetable.DriveS(300.0) + Timetable.DriveS(157.0) + Timetable.DriveS(200.0) + 2.0 * (20.0 + 150.0);
	TestEqual(TEXT("Driving and waiting make the loop"), LoopS, Expected, 1e-3);
	float Speed = -1.f;
	int32 Index = INDEX_NONE;
	TestEqual(TEXT("The loop starts as a terminus turns the tram back: head 43 m on"), Timetable.HeadAt(0.0, &Speed, &Index), 43.0, 1e-6);
	TestEqual(TEXT("Driving to the first stop"), Index, 0);
	TestEqual(TEXT("At the stop on arrival"), Timetable.HeadAt(Timetable.ArrivalS(0), &Speed), 300.0, 1e-6);
	TestEqual(TEXT("Standing there"), Speed, 0.f);
	TestEqual(TEXT("Still there 10 s later"), Timetable.HeadAt(Timetable.ArrivalS(0) + 10.0, &Speed), 300.0, 1e-6);
	TestEqual(TEXT("At the terminus"), Timetable.HeadAt(Timetable.ArrivalS(1) + 100.0), 600.0, 1e-6);
	TestEqual(TEXT("Leaving it the other way round, 43 m on"), Timetable.HeadAt(Timetable.ArrivalS(1) + 150.0 + 1e-6), 643.0, 1e-3);
	TestEqual(TEXT("Once round, as at the start"), Timetable.HeadAt(LoopS), Timetable.HeadAt(0.0), 1e-6);
	TestEqual(TEXT("Any time: it wraps"), Timetable.HeadAt(-LoopS + 5.0), Timetable.HeadAt(5.0), 1e-6);
	// Forward only, never faster than 50 km/h; it jumps only at the two termini. A little past once round, so the second
	// turn-back (as the loop starts again) is crossed too.
	double Previous = Timetable.HeadAt(0.0);
	int32 Jumps = 0;
	bool bBackwards = false;
	bool bTooFast = false;
	for (double T = 0.5; T < LoopS + 1.0; T += 0.5)
	{
		const double Head = Timetable.HeadAt(T, &Speed);
		double Moved = Head - Previous;
		if (Moved < -500.0)
		{
			Moved += 1000.0;
		}
		bBackwards |= Moved < -1e-6;
		bTooFast |= Speed > Timetable.TopMps + 1e-3f;
		if (Moved > Timetable.TopMps * 0.5 + 1e-3)
		{
			++Jumps;
		}
		Previous = Head;
	}
	TestFalse(TEXT("Never backwards"), bBackwards);
	TestFalse(TEXT("Never above 50 km/h"), bTooFast);
	TestEqual(TEXT("A jump at each terminus"), Jumps, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFTramHazardTest, "MotorFighterz.OpenWorld.Trams.BellAndBumper",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFTramHazardTest::RunTest(const FString& Parameters)
{
	const FVector Head(0, 0, 0);
	const FVector East(1, 0, 0);
	TestTrue(TEXT("A bike 30 m ahead on the track: the bell"), FMFTramHazard::InBellCorridor(Head, East, FVector(30, 1, 0), 10.f));
	TestFalse(TEXT("Behind the tram: no bell"), FMFTramHazard::InBellCorridor(Head, East, FVector(-5, 0, 0), 10.f));
	TestFalse(TEXT("60 m ahead at 36 km/h: not yet"), FMFTramHazard::InBellCorridor(Head, East, FVector(60, 0, 0), 10.f));
	TestTrue(TEXT("60 m ahead at 50 km/h: the bell"), FMFTramHazard::InBellCorridor(Head, East, FVector(60, 0, 0), 13.9f));
	TestFalse(TEXT("3 m to the side: no bell"), FMFTramHazard::InBellCorridor(Head, East, FVector(20, 3, 0), 10.f));
	TestFalse(TEXT("On a bridge over the track: no bell"), FMFTramHazard::InBellCorridor(Head, East, FVector(20, 0, 6), 10.f));
	TestFalse(TEXT("Standing tram: no bell"), FMFTramHazard::InBellCorridor(Head, East, FVector(20, 0, 0), 0.5f));
	TestTrue(TEXT("Against the side of a body"), FMFTramHazard::Touches(FVector(0, 1.5, 0.65)));
	TestFalse(TEXT("Just clear of its side"), FMFTramHazard::Touches(FVector(0, 1.6, 0.65)));
	TestTrue(TEXT("In the gangway to the next body"), FMFTramHazard::Touches(FVector(4.6, 0, 0.65)));
	TestFalse(TEXT("Past the gangway: the next body's business"), FMFTramHazard::Touches(FVector(5.3, 0, 0.65)));
	TestFalse(TEXT("Above the roof"), FMFTramHazard::Touches(FVector(0, 0, 5)));
	TestFalse(TEXT("Under the track (a road in a tunnel)"), FMFTramHazard::Touches(FVector(0, 0, -2)));
	TestEqual(TEXT("A Citadis is 43 m long"), FMFTramConsist::LengthM, 43.f, 1e-4f);
	TestEqual(TEXT("Its last body ends at its tail"), FMFTramConsist::BackOf(FMFTramConsist::BodyCount - 1), FMFTramConsist::LengthM, 1e-4f);
	TestEqual(TEXT("Two strikes ring 1.34 s"), UMFTramBellWave::LengthS(2), 1.34f, 1e-4f);
	return true;
}
#endif
