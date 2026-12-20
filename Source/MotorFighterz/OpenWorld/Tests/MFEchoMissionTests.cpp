#include "MFEchoMission.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFEchoMissionTest, "MotorFighterz.OpenWorld.EchoPrologue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMFEchoMissionTest::RunTest(const FString& Parameters)
{
	FMFEchoMission Mission;
	TestFalse(TEXT("Inactive by default"), Mission.IsStarted());
	TestFalse(TEXT("Inactive update is ignored"), Mission.Update(FVector::ZeroVector, 0.f, 0.2f, true));
	FTransform City(FRotator(0.f, 90.f, 0.f), FVector(6000.f, 5000.f, 200.f));
	Mission.Start(City, 72.f, 14.f);
	TestEqual(TEXT("First stop at the transformed garage apron"), *Mission.GetTarget(),
		City.TransformPosition(FVector(6708.f, 4300.f, 0.f)));
	const FVector Garage = *Mission.GetTarget();
	const auto Hold = [&Mission](const FVector& Pos, float Speed, bool bCanListen)
	{
		bool bChanged = false;
		for (int32 I = 0; I < 4; ++I)
		{
			bChanged |= Mission.Update(Pos, Speed, 0.16f, bCanListen);
		}
		return bChanged;
	};
	TestFalse(TEXT("Full speed never advances"), Hold(Garage, 45.f, true));
	TestFalse(TEXT("Above the beacon never advances"), Hold(Garage + FVector(0, 0, 800), 0.f, true));
	TestFalse(TEXT("Mission pauses during race or garage menu"), Hold(Garage, 0.f, false));
	TestFalse(TEXT("One frame cannot advance"), Mission.Update(Garage, 0.f, 6.f, true));
	Mission.Update(Garage + FVector(2000.f, 0.f, 0.f), 0.f, 0.1f, true);
	TestEqual(TEXT("Leaving resets dwell"), Mission.GetProgress(), 0.f);
	TestFalse(TEXT("Cannot skip first stop"), Hold(City.TransformPosition(FVector(8250.f, 12900.f, 0.f)), 0.f, true));
	for (int32 Stage = 0; Stage < FMFEchoMission::StopCount; ++Stage)
	{
		TestEqual(TEXT("Stage before the stop"), Mission.GetStage(), Stage);
		const FVector Stop = *Mission.GetTarget();
		if (Stage == 3)
		{
			TestEqual(TEXT("Final stop returns to the garage"), Stop, Garage);
		}
		TestTrue(TEXT("Listening to the whole signal advances one stop"), Hold(Stop, 0.f, true));
	}
	TestTrue(TEXT("Full loop completes"), Mission.IsComplete());
	TestNull(TEXT("No target left after completion"), Mission.GetTarget());
	TestFalse(TEXT("Completion does not retrigger"), Hold(Garage, 0.f, true));
	return true;
}
#endif
