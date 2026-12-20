#include "MFPoliceChase.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFPoliceMetersTest, "MotorFighterz.OpenWorld.Police.MetersCatchAndEscape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFPoliceMetersTest::RunTest(const FString& Parameters)
{
	constexpr float Dt = 0.1f;
	// Stopped 10 m from the car: CONTRÔLE fills in 2.5 s, and not before.
	{
		FMFChaseMeters Meters;
		int32 CaughtAt = INDEX_NONE;
		for (int32 Step = 1; Step <= 40 && CaughtAt == INDEX_NONE; ++Step)
		{
			if (Meters.Update(Dt, 10.f, 0.f) == EMFChaseOutcome::Caught) CaughtAt = Step;
		}
		TestTrue(TEXT("Stopped next to the car: caught after about 2.5 s"), CaughtAt >= 24 && CaughtAt <= 26);
	}
	// Riding past it at 30 km/h, or stopped 40 m away: never caught.
	{
		FMFChaseMeters Moving;
		FMFChaseMeters Away;
		bool bCaught = false;
		for (int32 Step = 0; Step < 100; ++Step)
		{
			bCaught |= Moving.Update(Dt, 10.f, 30.f) == EMFChaseOutcome::Caught;
			bCaught |= Away.Update(Dt, 40.f, 0.f) == EMFChaseOutcome::Caught;
		}
		TestFalse(TEXT("Moving, or stopped out of reach: no stop"), bCaught);
		TestEqual(TEXT("Nothing on the CONTRÔLE meter"), Moving.Catch + Away.Catch, 0.f);
	}
	// 200 m clear for 5 s: shaken off; it drains twice as fast as it fills when the car comes back.
	{
		FMFChaseMeters Meters;
		int32 ClearAt = INDEX_NONE;
		for (int32 Step = 1; Step <= 80 && ClearAt == INDEX_NONE; ++Step)
		{
			if (Meters.Update(Dt, 200.f, 80.f) == EMFChaseOutcome::ShakenOff) ClearAt = Step;
		}
		TestTrue(TEXT("Clear by 150 m: shaken off after about 5 s"), ClearAt >= 49 && ClearAt <= 51);
		FMFChaseMeters Back;
		for (int32 Step = 0; Step < 20; ++Step) Back.Update(Dt, 200.f, 80.f);
		TestTrue(TEXT("Two seconds clear: 40 % of FUITE"), FMath::IsNearlyEqual(Back.Escape, 0.4f, 0.01f));
		for (int32 Step = 0; Step < 10; ++Step) Back.Update(Dt, 60.f, 80.f);
		TestTrue(TEXT("One second with the car back: FUITE empty again"), Back.Escape < 0.01f);
	}
	return true;
}

namespace MFPoliceTest
{
	/** A street along X, a quarter turn of radius 10 m to the left, a street along Y: points every 25 cm. */
	FMFChaseTrail Corner()
	{
		FMFChaseTrail Trail;
		for (float X = 0.f; X <= 5000.f; X += 25.f) Trail.Record(FVector(X, 0.f, 0.f));
		for (float A = 0.f; A <= HALF_PI; A += 0.025f)
		{
			Trail.Record(FVector(5000.f + 1000.f * FMath::Sin(A), -1000.f + 1000.f * FMath::Cos(A), 0.f));
		}
		for (float Y = -1000.f; Y >= -6000.f; Y -= 25.f) Trail.Record(FVector(6000.f, Y, 0.f));
		return Trail;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFPoliceTrailTest, "MotorFighterz.OpenWorld.Police.TrailSamplesAndBends",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFPoliceTrailTest::RunTest(const FString& Parameters)
{
	FMFChaseTrail Straight;
	for (float X = 0.f; X <= 10000.f; X += 50.f) Straight.Record(FVector(X, 0.f, 0.f));
	TestEqual(TEXT("A point every 2 m over 100 m"), Straight.Points.Num(), 51);
	TestTrue(TEXT("Distances along it are the metres covered"), FMath::IsNearlyEqual(Straight.EndM(), 100.f, 0.01f));
	FVector Direction;
	const FVector At = Straight.Sample(37.f, &Direction);
	TestTrue(TEXT("37 m along: 37 m along X"), At.Equals(FVector(3700.f, 0.f, 0.f), 1.f));
	TestTrue(TEXT("Heading along X"), Direction.Equals(FVector::ForwardVector, 0.001));
	TestTrue(TEXT("Clamped at the ends"), Straight.Sample(-5.f).Equals(FVector::ZeroVector, 0.1) && Straight.Sample(500.f).Equals(FVector(10000.f, 0.f, 0.f), 0.1));
	TestTrue(TEXT("A metre past the last point"), FMath::IsNearlyEqual(Straight.DistanceAt(FVector(10100.f, 0.f, 0.f)), 101.f, 0.01f));
	TestTrue(TEXT("No bend, no limit"), Straight.BendSpeedLimit(0.f, 100.f, 7.f, 9.f) > 1000.f);

	const FMFChaseTrail Corner = MFPoliceTest::Corner();
	// In the corner, no braking room left: the speed that 7 m/s² of grip allows on a 10 m radius, about 8.4 m/s.
	const float AtCorner = Corner.BendSpeedLimit(50.f, 70.f, 7.f, 0.f);
	TestTrue(FString::Printf(TEXT("In the corner, about 8.4 m/s (%.2f)"), AtCorner), AtCorner > 7.5f && AtCorner < 9.5f);
	// 50 m before it, braking at 9 m/s² still gets there in time: sqrt(70 + 2 * 9 * 50), about 31 m/s.
	const float Before = Corner.BendSpeedLimit(0.f, 70.f, 7.f, 9.f);
	TestTrue(FString::Printf(TEXT("50 m before, about 31 m/s (%.1f)"), Before), Before > 29.f && Before < 33.f);
	// Trimming forgets what is behind, keeps the far end, the distances and the sampling.
	FMFChaseTrail Long;
	for (float X = 0.f; X <= 100000.f; X += 100.f) Long.Record(FVector(X, 0.f, 0.f));
	const int32 Kept = Long.Points.Num();
	Long.TrimBefore(400.f);
	TestTrue(TEXT("Points behind the car forgotten"), Long.Points.Num() < Kept && FMath::IsNearlyEqual(Long.StartM(), 400.f, 0.01f));
	TestTrue(TEXT("The end and its distance unchanged"), FMath::IsNearlyEqual(Long.EndM(), 1000.f, 0.01f) && Long.Points.Last().Equals(FVector(100000.f, 0.f, 0.f)));
	TestTrue(TEXT("Sampling still right"), Long.Sample(500.f).Equals(FVector(50000.f, 0.f, 0.f), 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFPoliceDriverTest, "MotorFighterz.OpenWorld.Police.DriverKeepsBackAndLosesAStraightRace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFPoliceDriverTest::RunTest(const FString& Parameters)
{
	constexpr float Dt = 1.f / 30.f;
	// The bike stopped 300 m down a straight street: the car comes flat out, then stops behind it, never into it.
	{
		FMFChaseTrail Street;
		for (float X = 0.f; X <= 30000.f; X += 100.f) Street.Record(FVector(X, 0.f, 0.f));
		FMFChaseDriver Car;
		Car.AlongM = 100.f;
		Car.SpeedMps = 20.f;
		float Fastest = 0.f;
		float Closest = TNumericLimits<float>::Max();
		for (int32 Step = 0; Step < 60 * 30; ++Step)
		{
			Car.Step(Street, 300.f, 0.f, 40.f, Dt);
			Fastest = FMath::Max(Fastest, Car.SpeedMps);
			Closest = FMath::Min(Closest, 300.f - Car.AlongM);
		}
		TestTrue(FString::Printf(TEXT("It hurried (%.0f m/s)"), Fastest), Fastest > 30.f);
		TestTrue(FString::Printf(TEXT("Never into the bike (%.1f m at the closest)"), Closest), Closest >= FMFChaseDriver::KeepBackM * 0.6f - 0.01f);
		TestTrue(FString::Printf(TEXT("Parked behind it (%.1f m)"), 300.f - Car.AlongM), 300.f - Car.AlongM <= FMFChaseDriver::KeepBackM + 1.f);
		TestTrue(TEXT("And stopped"), Car.SpeedMps < 0.5f);
	}
	// Flat out on a long straight at 30 m/s against a car at 88 % of that: the gap grows past the 150 m of FUITE.
	{
		FMFChaseTrail Track;
		FMFChaseDriver Car;
		float BikeM = 20.f;
		for (float M = 0.f; M <= BikeM; M += 1.f) Track.Record(FVector(M * 100.f, 0.f, 0.f));
		Car.AlongM = 0.f;
		Car.SpeedMps = 26.f;
		for (int32 Step = 0; Step < 60 * 30; ++Step)
		{
			BikeM += 30.f * Dt;
			Track.Record(FVector(BikeM * 100.f, 0.f, 0.f));
			Car.Step(Track, Track.DistanceAt(FVector(BikeM * 100.f, 0.f, 0.f)), 30.f, 30.f * FMFChaseDriver::TopShare, Dt);
		}
		const float GapM = BikeM - Car.AlongM;
		TestTrue(FString::Printf(TEXT("A minute flat out leaves it behind (%.0f m)"), GapM), GapM > FMFChaseMeters::EscapeGapM);
	}
	// Through the corner the car slows down to what the grip allows.
	{
		const FMFChaseTrail Corner = MFPoliceTest::Corner();
		FMFChaseDriver Car;
		Car.AlongM = 0.f;
		Car.SpeedMps = 30.f;
		float AtCorner = 0.f;
		for (int32 Step = 0; Step < 30 * 30 && Car.AlongM < 60.f; ++Step)
		{
			Car.Step(Corner, Corner.EndM(), 30.f, 40.f, Dt);
			if (Car.AlongM > 52.f && Car.AlongM < 64.f) AtCorner = FMath::Max(AtCorner, Car.SpeedMps);
		}
		TestTrue(FString::Printf(TEXT("Into the bend at about 8.4 m/s (%.1f)"), AtCorner), AtCorner > 6.f && AtCorner < 11.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFPoliceOddsTest, "MotorFighterz.OpenWorld.Police.OddsFollowTheLoadAndTheHour",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFPoliceOddsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Never on the police's own orders"), AMFPoliceChase::ChanceFor(true, 3, 0, true, 9), 0.f);
	TestEqual(TEXT("Never on the very first delivery"), AMFPoliceChase::ChanceFor(false, 3, 0, true, 0), 0.f);
	TestEqual(TEXT("Sugar at night: 60 %"), AMFPoliceChase::ChanceFor(false, 3, 0, true, 2), 0.6f);
	TestEqual(TEXT("Sugar and tea at night: as sugar"), AMFPoliceChase::ChanceFor(false, 2, 8, true, 2), 0.6f);
	TestEqual(TEXT("Tea at night: 30 %"), AMFPoliceChase::ChanceFor(false, 0, 10, true, 2), 0.3f);
	TestEqual(TEXT("Sugar by day: 20 %"), AMFPoliceChase::ChanceFor(false, 2, 0, false, 4), 0.2f);
	TestEqual(TEXT("Tea by day: 10 %"), AMFPoliceChase::ChanceFor(false, 0, 6, false, 4), 0.1f);
	return true;
}
#endif
