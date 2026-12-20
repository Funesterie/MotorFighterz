// MotorFighterz — open-world free-ride dynamics tests.
// Run: console "Automation RunTests MotorFighterz.OpenWorld".

#include "Misc/AutomationTest.h"
#include "MFBikeDefinition.h"
#include "MFDragSimulator.h"
#include "MFFreeRideDynamics.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MFFreeRideTests
{
	constexpr float Dt = 1.f / 60.f;

	FMFBikeStats StockStats()
	{
		UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>();
		Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
		return Bike->ComputeStats(FMFBikeLoadout());
	}

	void Run(FMFFreeRideDynamics& Dyn, const FMFFreeRideInput& Input, float Seconds)
	{
		for (float T = 0.f; T < Seconds; T += Dt)
		{
			Dyn.Step(Input, Dt);
		}
	}

	FMFFreeRideInput FullThrottle(float Steer = 0.f)
	{
		FMFFreeRideInput Input;
		Input.Throttle = 1.f;
		Input.Steer = Steer;
		return Input;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFFreeRideTopSpeedTest, "MotorFighterz.OpenWorld.TopSpeedMatchesDragModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFFreeRideTopSpeedTest::RunTest(const FString& Parameters)
{
	using namespace MFFreeRideTests;
	const FMFBikeStats Stats = StockStats();
	FMFFreeRideDynamics Dyn;
	Dyn.Reset(Stats);
	Run(Dyn, FullThrottle(), 90.f);

	const float Expected = FMFDragSimulator::SimulateTopSpeedMps(Stats, false);
	const float Got = Dyn.GetSpeedMps();
	AddInfo(FString::Printf(TEXT("free ride %.1f km/h, drag model %.1f km/h, gear %d"), Got * 3.6f, Expected * 3.6f, Dyn.GetGear()));
	TestTrue(TEXT("Top speed within 12% of the drag model"), FMath::Abs(Got - Expected) <= Expected * 0.12f);
	TestEqual(TEXT("Top gear reached"), Dyn.GetGear(), Stats.GearRatios.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFFreeRideBrakingTest, "MotorFighterz.OpenWorld.BrakesStopWithoutReversing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFFreeRideBrakingTest::RunTest(const FString& Parameters)
{
	using namespace MFFreeRideTests;
	FMFFreeRideDynamics Dyn;
	Dyn.Reset(StockStats());
	Dyn.SetSpeed(100.f / 3.6f);

	FMFFreeRideInput Brake;
	Brake.Brake = 0.4f; // light enough never to trigger reverse
	float DistanceM = 0.f;
	for (float T = 0.f; T < 20.f && Dyn.GetSpeedMps() > 0.f; T += Dt)
	{
		Dyn.Step(Brake, Dt);
		DistanceM += Dyn.GetSpeedMps() * Dt;
	}
	FMFFreeRideDynamics Hard;
	Hard.Reset(StockStats());
	Hard.SetSpeed(100.f / 3.6f);
	Brake.Brake = 1.f;
	float HardDistanceM = 0.f;
	for (float T = 0.f; T < 20.f && Hard.GetSpeedMps() > 0.f; T += Dt)
	{
		Hard.Step(Brake, Dt);
		HardDistanceM += Hard.GetSpeedMps() * Dt;
	}
	AddInfo(FString::Printf(TEXT("100-0 km/h: %.1f m full brake, %.1f m light brake"), HardDistanceM, DistanceM));
	TestTrue(TEXT("Full brake stops from 100 km/h within 70 m"), HardDistanceM < 70.f);
	TestTrue(TEXT("Light brake stops later than full brake"), DistanceM > HardDistanceM);
	TestEqual(TEXT("Light brake leaves the bike standing"), Dyn.GetSpeedMps(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFFreeRideReverseTest, "MotorFighterz.OpenWorld.ReverseIsSlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFFreeRideReverseTest::RunTest(const FString& Parameters)
{
	using namespace MFFreeRideTests;
	FMFFreeRideDynamics Dyn;
	Dyn.Reset(StockStats());
	FMFFreeRideInput Back;
	Back.Brake = 1.f;
	Run(Dyn, Back, 5.f);
	AddInfo(FString::Printf(TEXT("reverse %.2f m/s"), Dyn.GetSpeedMps()));
	TestTrue(TEXT("Holding the brake at a standstill backs up"), Dyn.GetSpeedMps() < -1.f);
	TestTrue(TEXT("Reverse stays at walking pace"), Dyn.GetSpeedMps() >= -3.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFFreeRideSteeringTest, "MotorFighterz.OpenWorld.TurnsWidenWithSpeedAndLeanInside",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFFreeRideSteeringTest::RunTest(const FString& Parameters)
{
	using namespace MFFreeRideTests;
	auto RadiusAt = [](float SpeedMps, float& OutLeanDeg)
	{
		FMFFreeRideDynamics Dyn;
		Dyn.Reset(StockStats());
		FMFFreeRideInput Input;
		Input.Steer = 1.f;
		for (float T = 0.f; T < 2.f; T += Dt)
		{
			Dyn.SetSpeed(SpeedMps); // hold the speed so only the steering settles
			Dyn.Step(Input, Dt);
		}
		OutLeanDeg = Dyn.GetLeanDeg();
		return SpeedMps / FMath::DegreesToRadians(Dyn.GetYawRateDegS());
	};
	float SlowLean = 0.f;
	float FastLean = 0.f;
	const float Slow = RadiusAt(5.f, SlowLean);
	const float Fast = RadiusAt(25.f, FastLean);
	AddInfo(FString::Printf(TEXT("radius %.1f m at 18 km/h (lean %.0f), %.1f m at 90 km/h (lean %.0f)"), Slow, SlowLean, Fast, FastLean));
	TestTrue(TEXT("Full lock at walking pace is tight"), Slow > 0.f && Slow < 5.f);
	TestTrue(TEXT("Turns widen with speed"), Fast > Slow * 3.f);
	TestTrue(TEXT("Steering right yaws right and leans right"), FastLean > 20.f);
	TestTrue(TEXT("Lean stays within a bike's reach"), FastLean <= 52.f);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFFreeRideReverseToForwardTest, "MotorFighterz.OpenWorld.ThrottleLeavesReverseAtOnce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFFreeRideReverseToForwardTest::RunTest(const FString& Parameters)
{
	using namespace MFFreeRideTests;
	FMFFreeRideDynamics Dyn;
	Dyn.Reset(StockStats());
	FMFFreeRideInput Back;
	Back.Brake = 1.f;
	Run(Dyn, Back, 4.f);
	TestTrue(TEXT("Backing up"), Dyn.GetSpeedMps() < -2.f);

	// Open the throttle while still rolling backwards: forward again within a second.
	Run(Dyn, FullThrottle(), 1.f);
	AddInfo(FString::Printf(TEXT("1 s apres les gaz : %.2f m/s"), Dyn.GetSpeedMps()));
	TestTrue(TEXT("Moving forward within a second"), Dyn.GetSpeedMps() > 0.5f);
	return true;
}

#endif
