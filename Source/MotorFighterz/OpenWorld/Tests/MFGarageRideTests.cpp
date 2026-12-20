#include "Misc/AutomationTest.h"
#include "MFFreeRideDynamics.h"
#include "MFCityGarage.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace MFGarageRideTests
{
	void Run(FMFFreeRideDynamics& D,const FMFFreeRideInput& Input,float Time,float Dt=1.f/60.f)
	{
		for(int32 I=0;I<FMath::RoundToInt(Time/Dt);++I) D.Step(Input,Dt);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFSeparateBrakeTest,"MotorFighterz.OpenWorld.SeparateBrakesAndStoppie",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFSeparateBrakeTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics Front,Rear,Stunt;
	Front.Reset(FMFBikeStats()); Rear.Reset(FMFBikeStats()); Stunt.Reset(FMFBikeStats());
	Front.SetSpeed(20.f); Rear.SetSpeed(20.f); Stunt.SetSpeed(20.f);
	FMFFreeRideInput F,R; F.FrontBrake=1.f; R.RearBrake=1.f;
	MFGarageRideTests::Run(Front,F,0.75f); MFGarageRideTests::Run(Rear,R,0.75f);
	TestTrue(TEXT("Front brake stops harder than rear"),Front.GetSpeedMps()<Rear.GetSpeedMps()-2.f);
	TestEqual(TEXT("Hard front brake alone leaves both wheels on the road"),Front.GetStoppieDeg(),0.f);
	FMFFreeRideInput Deliberate = F; Deliberate.bStunt = true; Deliberate.RiderPitch = 1.f;
	MFGarageRideTests::Run(Stunt,Deliberate,0.75f);
	TestTrue(TEXT("Front brake with a forward shift lifts the rear"),Stunt.GetStoppieDeg()>20.f);
	TestTrue(TEXT("Rear brake never causes a stoppie"),Rear.GetStoppieDeg()<0.1f);
	MFGarageRideTests::Run(Front,F,8.f); MFGarageRideTests::Run(Rear,R,8.f);
	TestEqual(TEXT("Front remains stopped, never reverses"),Front.GetSpeedMps(),0.f);
	TestEqual(TEXT("Rear remains stopped, never reverses"),Rear.GetSpeedMps(),0.f);
	MFGarageRideTests::Run(Stunt,Deliberate,8.f);
	TestTrue(TEXT("Rear wheel settles at rest"),Stunt.GetStoppieDeg()<0.1f);
	Front.SetSpeed(-2.f); MFGarageRideTests::Run(Front,F,2.f);
	TestEqual(TEXT("Independent front brake also stops reversing"),Front.GetSpeedMps(),0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFRearSlideTest,"MotorFighterz.OpenWorld.RearSlideRecovers",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFRearSlideTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics Slide,Normal;
	Slide.Reset(FMFBikeStats());Normal.Reset(FMFBikeStats());Slide.SetSpeed(20.f);Normal.SetSpeed(20.f);
	FMFFreeRideInput R;R.RearBrake=1.f;R.Steer=0.8f;
	FMFFreeRideInput Turn;Turn.Steer=0.8f;
	MFGarageRideTests::Run(Slide,R,0.8f);MFGarageRideTests::Run(Normal,Turn,0.8f);
	TestTrue(TEXT("Rear locks while turning at speed"),Slide.IsRearLocked());
	TestTrue(TEXT("Velocity trails the chassis through the turn"),Slide.GetSlipDeg()>15.f);
	TestTrue(TEXT("Slide rotates more than normal grip"),Slide.GetYawRateDegS()>Normal.GetYawRateDegS());
	MFGarageRideTests::Run(Slide,FMFFreeRideInput(),2.f);
	TestFalse(TEXT("Releasing rear brake restores rotation"),Slide.IsRearLocked());
	TestTrue(TEXT("Bike regains traction progressively"),FMath::Abs(Slide.GetSlipDeg())<0.2f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFBrakeStepTest,"MotorFighterz.OpenWorld.BrakesFrameRateIndependent",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFBrakeStepTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics Slow,Fast;Slow.Reset(FMFBikeStats());Fast.Reset(FMFBikeStats());Slow.SetSpeed(25.f);Fast.SetSpeed(25.f);
	FMFFreeRideInput I;I.RearBrake=0.9f;I.Steer=-0.7f;
	MFGarageRideTests::Run(Slow,I,1.f,1.f/30.f);MFGarageRideTests::Run(Fast,I,1.f,1.f/120.f);
	TestTrue(TEXT("30 and 120 Hz braking match"),FMath::Abs(Slow.GetSpeedMps()-Fast.GetSpeedMps())<0.05f);
	TestTrue(TEXT("30 and 120 Hz slip match"),FMath::Abs(Slow.GetSlipDeg()-Fast.GetSlipDeg())<0.2f);
	FMFBikeStats Tuned;Tuned.PeakTorqueNm=25.f;Slow.Reset(Tuned);Slow.Reset(Slow.GetStats());
	TestEqual(TEXT("Respawn retains the selected upgrades"),Slow.GetStats().PeakTorqueNm,25.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFGarageEntryTest,"MotorFighterz.OpenWorld.GarageRequiresSlowFreeRide",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMFGarageEntryTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Can enter stopped at the workshop"),AMFCityGarage::CanEnter(3.f,0.f,false));
	TestFalse(TEXT("Cannot enter from the other side of town"),AMFCityGarage::CanEnter(50.f,0.f,false));
	TestFalse(TEXT("Cannot enter while racing"),AMFCityGarage::CanEnter(3.f,0.f,true));
	TestFalse(TEXT("Cannot enter at speed"),AMFCityGarage::CanEnter(3.f,60.f,false));
	TestFalse(TEXT("Reverse also respects the speed limit"),AMFCityGarage::CanEnter(3.f,-12.f,false));
	return true;
}
#endif
