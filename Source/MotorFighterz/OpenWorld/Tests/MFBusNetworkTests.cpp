#include "MFBusNetwork.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFBusLayoutTest, "MotorFighterz.OpenWorld.Buses.Layout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFBusLayoutTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("A Proximo bus is 12 m long"), FMFBusLayout::LengthM(false), 12.f);
	TestEqual(TEXT("A Chrono bus 18 m"), FMFBusLayout::LengthM(true), 18.f);
	TestEqual(TEXT("One body"), FMFBusLayout::BodyCount(false), 1);
	TestEqual(TEXT("Two bodies on a bellows"), FMFBusLayout::BodyCount(true), 2);
	TestEqual(TEXT("The rigid body from the head..."), FMFBusLayout::FrontOf(false, 0), 0.f);
	TestEqual(TEXT("...to its back"), FMFBusLayout::BackOf(false, 0), 12.f);
	TestEqual(TEXT("The front body ends at 10.5 m"), FMFBusLayout::BackOf(true, 0), 10.5f);
	TestEqual(TEXT("The rear one starts past the bellows"), FMFBusLayout::FrontOf(true, 1), 11.f);
	TestEqual(TEXT("...and ends at the tail"), FMFBusLayout::BackOf(true, 1), 18.f);
	TestEqual(TEXT("Two blasts of the horn last 0.65 s"), UMFBusHornWave::LengthS(2), 0.65f, 1e-5f);
	return true;
}

namespace MFBusTest
{
	constexpr float Dt = 1.f / 60.f;
	/** 45 km/h. */
	constexpr float Cruise = 12.5f;

	/** A bus at Cruise, on time, with something standing StartGapM ahead of its front: how it ends (its speed). */
	float RunAt(double StartGapM, float& OutFinalGapM, float& OutSpeedAtBike, float& OutHardest, bool& bOutReached)
	{
		float Pace = 1.f;
		double Head = 0.0;
		float Previous = Cruise;
		OutHardest = 0.f;
		bOutReached = false;
		OutSpeedAtBike = 0.f;
		for (int32 Step = 0; Step < 60 * 40; ++Step)
		{
			const float Gap = static_cast<float>(StartGapM - Head);
			if (Gap <= 0.f)
			{
				bOutReached = true;
				OutSpeedAtBike = Previous;
				break;
			}
			Pace = FMFBusPace::Next(Pace, Cruise, Gap <= FMFBusLookAhead::RangeM ? Gap : -1.f, 0.0, Dt);
			const float Speed = Pace * Cruise;
			OutHardest = FMath::Max(OutHardest, (Previous - Speed) / Dt);
			Previous = Speed;
			Head += Speed * Dt;
		}
		OutFinalGapM = static_cast<float>(StartGapM - Head);
		return Previous;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFBusPaceTest, "MotorFighterz.OpenWorld.Buses.PaceStopsShort",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFBusPaceTest::RunTest(const FString& Parameters)
{
	using MFBusTest::Dt;
	using MFBusTest::Cruise;
	// Nothing in the way, on time: the timetable's pace.
	float Pace = 1.f;
	for (int32 Step = 0; Step < 120; ++Step)
	{
		Pace = FMFBusPace::Next(Pace, Cruise, -1.f, 0.0, Dt);
	}
	TestEqual(TEXT("On time, nothing ahead: on the timetable"), Pace, 1.f, 1e-6f);
	// Late: a little faster, picked up at a bus's pace.
	Pace = FMFBusPace::Next(1.f, Cruise, -1.f, 30.0, 1.f);
	TestEqual(TEXT("Late: speeds up at 1 m/s2"), Pace, 1.f + FMFBusPace::PullMps2 / Cruise, 1e-5f);
	for (int32 Step = 0; Step < 300; ++Step)
	{
		Pace = FMFBusPace::Next(Pace, Cruise, -1.f, 30.0, Dt);
	}
	TestEqual(TEXT("...up to 10 % faster"), Pace, FMFBusPace::CatchUp, 1e-6f);
	Pace = FMFBusPace::Next(0.f, Cruise, -1.f, 0.0, 1.f);
	TestEqual(TEXT("Pulling away after a stop: 1 m/s2"), Pace, FMFBusPace::PullMps2 / Cruise, 1e-5f);

	// The bike 45 m ahead of a bus at 45 km/h: it brakes in time, never too hard, and stands 4 m short.
	float FinalGap = 0.f, AtBike = 0.f, Hardest = 0.f;
	bool bReached = false;
	const float EndSpeed = MFBusTest::RunAt(45.0, FinalGap, AtBike, Hardest, bReached);
	TestFalse(TEXT("Seen 45 m ahead: never reached"), bReached);
	TestTrue(TEXT("Standing still"), EndSpeed < 0.05f);
	TestTrue(TEXT("About 4 m short of it"), FinalGap > 3.5f && FinalGap < 4.5f);
	TestTrue(TEXT("Never braking harder than 3.5 m/s2"), Hardest <= FMFBusPace::BrakeMps2 + 0.05f);
	// The bike cuts in 8 m ahead: too late to stop, it is run into at speed.
	MFBusTest::RunAt(8.0, FinalGap, AtBike, Hardest, bReached);
	TestTrue(TEXT("Cut in 8 m ahead: reached"), bReached);
	TestTrue(TEXT("...fast enough to knock it over"), AtBike > FMFBusHazard::KnockMps);
	TestTrue(TEXT("...braking as hard as it can"), Hardest > FMFBusPace::BrakeMps2 - 0.05f && Hardest <= FMFBusPace::BrakeMps2 + 0.05f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFBusLookAheadTest, "MotorFighterz.OpenWorld.Buses.LookAhead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFBusLookAheadTest::RunTest(const FString& Parameters)
{
	FMFTramPath Straight;
	Straight.Build({ FVector(0, 0, 0), FVector(1000, 0, 0) });
	FMFBusLookAhead Ahead;
	Ahead.Build(Straight, 100.0);
	const float Bike = FMFBusHazard::BikeHalfWidthM;
	TestEqual(TEXT("30 m ahead, 1 m off the path: in the way, 30 m on"), Ahead.GapTo(FVector(130, 1, 0), Bike), 30.f, 1e-3f);
	TestEqual(TEXT("On the path between two of its points"), Ahead.GapTo(FVector(129.5, 0, 0), Bike), 29.5f, 1e-3f);
	TestEqual(TEXT("Right at its front"), Ahead.GapTo(FVector(100.5, 0, 0), Bike), 0.5f, 1e-3f);
	TestTrue(TEXT("2.5 m off the path: out of the way"), Ahead.GapTo(FVector(130, 2.5, 0), Bike) < 0.f);
	TestTrue(TEXT("Behind its front: not ahead"), Ahead.GapTo(FVector(95, 0, 0), Bike) < 0.f);
	TestTrue(TEXT("On a bridge over the street: not in the way"), Ahead.GapTo(FVector(130, 0, 5), Bike) < 0.f);
	TestTrue(TEXT("Beyond 46 m: not looked at"), Ahead.GapTo(FVector(160, 0, 0), Bike) < 0.f);
	// Round a corner, along the path.
	FMFTramPath Corner;
	Corner.Build({ FVector(0, 0, 0), FVector(100, 0, 0), FVector(100, 100, 0) });
	Ahead.Build(Corner, 90.0);
	TestEqual(TEXT("Round the corner: 10 m to it, 20 m after"), Ahead.GapTo(FVector(100, 20, 0), Bike), 30.f, 1e-3f);
	TestTrue(TEXT("Straight on past the corner: not on its way"), Ahead.GapTo(FVector(120, 0, 0), Bike) < 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFBusBumperTest, "MotorFighterz.OpenWorld.Buses.Bumper",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFBusBumperTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Just ahead of a 12 m bus's front: touched"), FMFBusHazard::Touches(FVector(6.5, 0, 1), 12.f));
	TestTrue(TEXT("...by the front"), FMFBusHazard::IsFrontHit(FVector(6.5, 0, 1), 12.f));
	TestFalse(TEXT("A metre past its front: clear"), FMFBusHazard::Touches(FVector(7.0, 0, 1), 12.f));
	TestTrue(TEXT("Against its side"), FMFBusHazard::Touches(FVector(0, 1.5, 1), 12.f));
	TestFalse(TEXT("...not its front"), FMFBusHazard::IsFrontHit(FVector(0, 1.5, 1), 12.f));
	TestFalse(TEXT("Half a metre from its side: clear"), FMFBusHazard::Touches(FVector(0, 2.1, 1), 12.f));
	TestFalse(TEXT("Under a bridge it runs over"), FMFBusHazard::Touches(FVector(0, 0, -4), 12.f));
	TestTrue(TEXT("Against the back of an articulated bus's rear body"), FMFBusHazard::Touches(FVector(-3.9, 0, 1), FMFBusLayout::RearM));
	return true;
}
#endif
