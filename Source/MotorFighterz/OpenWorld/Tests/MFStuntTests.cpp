// Rider weight controls and stable arcade stunt handling, independent of input hardware.
#include "Misc/AutomationTest.h"
#include "MFFreeRideDynamics.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace MFStuntTests
{
	void Run(FMFFreeRideDynamics& Dynamics, const FMFFreeRideInput& Input, float Seconds, float Dt=1.f/60.f)
	{
		for (int32 Frame=0; Frame<FMath::RoundToInt(Seconds/Dt); ++Frame) Dynamics.Step(Input, Dt);
	}
	FMFFreeRideInput Wheelie()
	{
		FMFFreeRideInput Input;
		Input.Throttle=1.f;
		Input.bStunt=true;
		Input.RiderPitch=-1.f;
		return Input;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFManualWheelieTest,"MotorFighterz.OpenWorld.Stunts.WheelieWithoutNitro",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFManualWheelieTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics D;
	D.Reset(FMFBikeStats()); D.SetSpeed(12.f);
	const FMFFreeRideInput Input=MFStuntTests::Wheelie();
	MFStuntTests::Run(D,Input,2.f);
	TestFalse(TEXT("Stock bike has no nitrous kit"),D.HasNitro());
	TestFalse(TEXT("Stunt never needs nitrous activation"),D.IsNitroActive());
	TestTrue(TEXT("Weight shift lifts the front wheel"),D.GetWheelieDeg()>40.f);
	TestTrue(TEXT("Pilot leans back"),D.GetRiderPitch()<-0.95f);
	TestTrue(TEXT("Straight wheelie stays balanced"),FMath::Abs(D.GetStuntBalance())<0.01f);
	TestEqual(TEXT("No nitrous consumed"),D.GetNitroTank(),1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFStuntGatesTest,"MotorFighterz.OpenWorld.Stunts.RequiresMotionThrottleAndModifier",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFStuntGatesTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics D;
	D.Reset(FMFBikeStats());
	FMFFreeRideInput Input=MFStuntTests::Wheelie(); Input.Throttle=0.f;
	MFStuntTests::Run(D,Input,1.f);
	TestEqual(TEXT("No wheelie at rest"),D.GetWheelieDeg(),0.f);
	D.SetSpeed(12.f); MFStuntTests::Run(D,Input,1.f);
	TestEqual(TEXT("No pull-up without throttle"),D.GetWheelieDeg(),0.f);
	Input.Throttle=1.f; Input.bStunt=false;
	MFStuntTests::Run(D,Input,1.f);
	TestEqual(TEXT("Right stick ignored without modifier"),D.GetWheelieDeg(),0.f);
	TestEqual(TEXT("Rider recentres without modifier"),D.GetRiderLean(),0.f);
	D.Reset(FMFBikeStats()); D.SetSpeed(-2.f); Input.bStunt=true;
	D.Step(Input,1.f/60.f);
	TestEqual(TEXT("No lift while still reversing"),D.GetWheelieDeg(),0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFStuntBrakeTest,"MotorFighterz.OpenWorld.Stunts.BrakesLandAndForwardWeightRaisesStoppie",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFStuntBrakeTest::RunTest(const FString& Parameters)
{
	for (bool bFront : {true,false})
	{
		FMFFreeRideDynamics D; D.Reset(FMFBikeStats()); D.SetSpeed(15.f);
		FMFFreeRideInput Input=MFStuntTests::Wheelie();
		MFStuntTests::Run(D,Input,1.5f);
		if(bFront) Input.FrontBrake=1.f; else Input.RearBrake=1.f;
		MFStuntTests::Run(D,Input,0.5f);
		TestTrue(bFront?TEXT("Front brake promptly lowers wheelie"):TEXT("Rear brake promptly lowers wheelie"),D.GetWheelieDeg()<1.f);
		TestTrue(TEXT("No simultaneous large wheelie and stoppie"),D.GetStoppieDeg()<0.1f);
	}
	FMFFreeRideDynamics Normal,Forward;
	Normal.Reset(FMFBikeStats()); Forward.Reset(FMFBikeStats());
	Normal.SetSpeed(22.f); Forward.SetSpeed(22.f);
	FMFFreeRideInput Brake; Brake.FrontBrake=1.f;
	MFStuntTests::Run(Normal,Brake,0.75f);
	Brake.bStunt=true; Brake.RiderPitch=1.f;
	MFStuntTests::Run(Forward,Brake,0.75f);
	TestEqual(TEXT("Even full front brake alone never lifts the rear"),Normal.GetStoppieDeg(),0.f);
	TestTrue(TEXT("Braking with forward body shift lifts the rear"),Forward.GetStoppieDeg()>20.f);
	TestTrue(TEXT("Stoppie remains capped"),Forward.GetStoppieDeg()<=46.f);
	MFStuntTests::Run(Forward,Brake,6.f);
	TestEqual(TEXT("No reverse from front brake"),Forward.GetSpeedMps(),0.f);
	TestTrue(TEXT("Both wheels return to ground at rest"),Forward.GetStoppieDeg()<0.1f && Forward.GetWheelieDeg()<0.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFStuntBalanceTest,"MotorFighterz.OpenWorld.Stunts.CounterweightAndRecovery",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFStuntBalanceTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics D; D.Reset(FMFBikeStats()); D.SetSpeed(14.f);
	FMFFreeRideInput Input=MFStuntTests::Wheelie(); Input.Steer=1.f; Input.RiderLean=1.f;
	bool bRecovered=false;
	for (int32 Frame=0; Frame<360; ++Frame)
	{
		D.Step(Input,1.f/60.f);
		if(D.IsStuntRecovering()) { bRecovered=true; break; }
	}
	TestTrue(TEXT("Sustained one-sided imbalance triggers a controlled landing"),bRecovered);
	MFStuntTests::Run(D,FMFFreeRideInput(),0.75f);
	TestTrue(TEXT("Front wheel is lowered during recovery"),D.GetWheelieDeg()<0.5f);
	MFStuntTests::Run(D,FMFFreeRideInput(),1.f);
	TestFalse(TEXT("Recovery clears by itself"),D.IsStuntRecovering());
	TestTrue(TEXT("Balance recentres"),FMath::Abs(D.GetStuntBalance())<0.01f);
	D.Reset(FMFBikeStats()); D.SetSpeed(14.f);
	Input.Steer=0.7f; Input.RiderLean=-0.89f;
	MFStuntTests::Run(D,Input,6.f);
	TestFalse(TEXT("Opposite weight shift prevents excessive imbalance"),D.IsStuntRecovering());
	TestTrue(TEXT("Counterweight holds the wheelie"),D.GetWheelieDeg()>30.f);
	TestTrue(TEXT("Counterweight offsets steering drift"),FMath::Abs(D.GetStuntBalance())<0.04f);
	TestTrue(TEXT("Pilot visibly shifts left"),D.GetRiderLean()<-0.85f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFStuntTimeStepTest,"MotorFighterz.OpenWorld.Stunts.FrameRateBoundsAndReset",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFStuntTimeStepTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics Slow,Fast;
	Slow.Reset(FMFBikeStats());Fast.Reset(FMFBikeStats());Slow.SetSpeed(12.f);Fast.SetSpeed(12.f);
	FMFFreeRideInput Input=MFStuntTests::Wheelie();Input.RiderLean=0.4f;Input.Steer=-0.3f;
	MFStuntTests::Run(Slow,Input,2.f,1.f/30.f); MFStuntTests::Run(Fast,Input,2.f,1.f/120.f);
	TestTrue(TEXT("30/120 Hz speed matches"),FMath::Abs(Slow.GetSpeedMps()-Fast.GetSpeedMps())<0.05f);
	TestTrue(TEXT("30/120 Hz wheelie matches"),FMath::Abs(Slow.GetWheelieDeg()-Fast.GetWheelieDeg())<0.1f);
	TestTrue(TEXT("30/120 Hz balance matches"),FMath::Abs(Slow.GetStuntBalance()-Fast.GetStuntBalance())<0.01f);
	TestTrue(TEXT("30/120 Hz body lean matches"),FMath::Abs(Slow.GetRiderLean()-Fast.GetRiderLean())<0.01f);
	Input.RiderPitch=-50.f;Input.RiderLean=50.f;Input.Steer=-50.f;
	MFStuntTests::Run(Slow,Input,1.f);
	TestTrue(TEXT("Out-of-range controls stay bounded"),Slow.GetWheelieDeg()<=46.f && FMath::Abs(Slow.GetRiderLean())<=1.f
		&& FMath::Abs(Slow.GetRiderPitch())<=1.f && FMath::Abs(Slow.GetStuntBalance())<=1.f);
	Slow.Reset(Slow.GetStats());
	TestEqual(TEXT("Respawn resets pitch"),Slow.GetWheelieDeg(),0.f);
	TestEqual(TEXT("Respawn resets weight shift"),Slow.GetRiderLean(),0.f);
	TestFalse(TEXT("Respawn resets recovery"),Slow.IsStuntRecovering());
	return true;
}
#endif
