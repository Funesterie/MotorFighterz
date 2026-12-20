#include "MFCityTraffic.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFCityTrafficLoopTest, "MotorFighterz.OpenWorld.Traffic.ClosedLoopsRemainOnLanes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFCityTrafficLoopTest::RunTest(const FString& Parameters)
{
	// A right-hand lane around two by three blocks, including negative/repeated laps.
	FMFCityTrafficRoute Route;
	Route.Min = FVector2D(3.5f, 3.5f);
	Route.Max = FVector2D(168.5f, 254.5f);
	for (bool bReverse : { false, true })
	{
		Route.bReverse = bReverse;
		for (float Distance = -1000.f; Distance <= 2000.f; Distance += 3.7f)
		{
			FVector2D Position, Wrapped;
			float Heading, WrappedHeading;
			Route.Sample(Distance, Position, Heading);
			Route.Sample(Distance + Route.Length() * 2.f, Wrapped, WrappedHeading);
			if (!TestTrue(TEXT("Always inside the route bounds"), Position.X >= Route.Min.X - 0.01f && Position.X <= Route.Max.X + 0.01f
				&& Position.Y >= Route.Min.Y - 0.01f && Position.Y <= Route.Max.Y + 0.01f)) return false;
			if (!TestTrue(TEXT("Always on a street edge, never through a city block"),
				FMath::IsNearlyEqual(Position.X, Route.Min.X, 0.01) || FMath::IsNearlyEqual(Position.X, Route.Max.X, 0.01)
				|| FMath::IsNearlyEqual(Position.Y, Route.Min.Y, 0.01) || FMath::IsNearlyEqual(Position.Y, Route.Max.Y, 0.01))) return false;
			if (!TestTrue(TEXT("Lap wrapping is continuous"), Position.Equals(Wrapped, 0.002))) return false;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFCityTrafficHeadingTest, "MotorFighterz.OpenWorld.Traffic.HeadingFollowsMotionInBothDirections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFCityTrafficHeadingTest::RunTest(const FString& Parameters)
{
	FMFCityTrafficRoute Route;
	Route.Max = FVector2D(20.f, 30.f);
	for (bool bReverse : { false, true })
	{
		Route.bReverse = bReverse;
		for (float Distance : { 0.f, 10.f, 20.f, 30.f, 50.f, 70.f, 80.f, 99.f, 100.f })
		{
			FVector2D Position, Next;
			float Heading, NextHeading;
			Route.Sample(Distance, Position, Heading);
			Route.Sample(Distance + 0.01f, Next, NextHeading);
			const FVector2D Direction = (Next - Position).GetSafeNormal();
			const float Radians = FMath::DegreesToRadians(Heading);
			TestTrue(TEXT("Heading agrees with forward motion even exactly at corners"),
				FVector2D::DotProduct(Direction, FVector2D(FMath::Cos(Radians), FMath::Sin(Radians))) > 0.999f);
		}
	}
	return true;
}
#endif
