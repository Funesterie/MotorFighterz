// Trick detection, poses, wheelie hold, air tricks, landings and combo scoring, without a world.
#include "Misc/AutomationTest.h"
#include "MFFreeRideDynamics.h"
#include "MFTrickSystem.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace MFTrickTests
{
	/** The bike and the trick system wired the way AMFOpenWorldBike wires them. */
	struct FRig
	{
		FMFFreeRideDynamics Bike;
		FMFTrickSystem Tricks;

		explicit FRig(float SpeedMps)
		{
			Bike.Reset(FMFBikeStats());
			Bike.SetSpeed(SpeedMps);
		}

		void Run(const FMFFreeRideInput& Ride, const FMFTrickInput& Pad, float Seconds, bool bAir = false)
		{
			constexpr float Dt = 1.f / 60.f;
			for (int32 Frame = 0; Frame < FMath::RoundToInt(Seconds / Dt); ++Frame)
			{
				FMFFreeRideInput In = Ride;
				In.bAirborne = bAir;
				In.bHoldWheelie = Tricks.HoldsWheelie();
				if (Tricks.UsesStick())
				{
					In.RiderPitch = 0.f;
					In.RiderLean = 0.f;
				}
				Bike.Step(In, Dt);
				FMFTrickInput T = Pad;
				T.bAirborne = bAir;
				T.SpeedMps = Bike.GetSpeedMps();
				T.WheelieDeg = Bike.GetWheelieDeg();
				T.StoppieDeg = Bike.GetStoppieDeg();
				Tricks.Step(T, Dt);
			}
		}
	};

	FMFFreeRideInput Throttle(bool bStunt = false, float Pitch = 0.f, float Lean = 0.f)
	{
		FMFFreeRideInput In;
		In.Throttle = 1.f;
		In.bStunt = bStunt;
		In.RiderPitch = Pitch;
		In.RiderLean = Lean;
		return In;
	}

	FMFTrickInput Pad(bool bModifier = false, float X = 0.f, float Y = 0.f, bool bL3 = false, bool bR3 = false)
	{
		FMFTrickInput In;
		In.bModifier = bModifier;
		In.StickX = X;
		In.StickY = Y;
		In.bLeftClick = bL3;
		In.bRightClick = bR3;
		return In;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFKneeBarTest, "MotorFighterz.OpenWorld.Tricks.KneeOnTheBarHoldsTheWheelie",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFKneeBarTest::RunTest(const FString& Parameters)
{
	using namespace MFTrickTests;
	FRig Rig(12.f);
	Rig.Run(Throttle(true, -1.f), Pad(true, 0.f, -1.f), 1.5f);
	TestTrue(TEXT("R1 + stick back is a wheelie"), Rig.Tricks.GetTrick() == EMFTrick::Wheelie);
	// Stick from back to right, R1 still held: knee on the bar, the pose keeps the wheel up.
	Rig.Run(Throttle(true, 0.f, 1.f), Pad(true, 1.f, 0.f), 1.f);
	TestTrue(TEXT("R1 + stick right on one wheel is the knee on the bar"), Rig.Tricks.GetTrick() == EMFTrick::KneeBar);
	TestTrue(TEXT("Rider shows the knee pose"), Rig.Tricks.GetPose() == EMFRiderPose::KneeBar);
	TestTrue(TEXT("Front wheel stays up without the stick"), Rig.Bike.GetWheelieDeg() > 25.f);
	TestTrue(TEXT("Stick does not unbalance the bike during the pose"), FMath::Abs(Rig.Bike.GetStuntBalance()) < 0.05f);
	TestTrue(TEXT("Points accumulate"), Rig.Tricks.GetTrickPoints() > 200.f);
	// Let go: the front comes down, both tricks join the combo with a raised multiplier.
	Rig.Run(Throttle(), Pad(), 1.f);
	TestTrue(TEXT("Released"), Rig.Tricks.GetTrick() == EMFTrick::None);
	TestTrue(TEXT("Wheel back down"), Rig.Bike.GetWheelieDeg() < 5.f);
	TestTrue(TEXT("Combo holds wheelie and knee"), Rig.Tricks.GetComboEntries().Num() >= 2);
	TestTrue(TEXT("Different tricks raise the multiplier"), Rig.Tricks.GetMultiplier() >= 2);
	Rig.Run(Throttle(), Pad(), 3.f);
	TestTrue(TEXT("Combo banked after the pause"), Rig.Tricks.GetTotalScore() > 0 && !Rig.Tricks.HasCombo());
	TestFalse(TEXT("Banking is not a bail"), Rig.Tricks.LastEventWasBail());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFSeatStandTest, "MotorFighterz.OpenWorld.Tricks.StickClicksPoseTheRider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFSeatStandTest::RunTest(const FString& Parameters)
{
	using namespace MFTrickTests;
	FRig Rig(10.f);
	Rig.Run(Throttle(), Pad(false, 0.f, 0.f, true, true), 0.5f);
	TestTrue(TEXT("L3 + R3 rolling: standing on the seat"), Rig.Tricks.GetTrick() == EMFTrick::SeatStand);
	TestTrue(TEXT("Seat stand pose"), Rig.Tricks.GetPose() == EMFRiderPose::SeatStand);
	TestFalse(TEXT("On both wheels, nothing to hold"), Rig.Tricks.HoldsWheelie());
	Rig.Run(Throttle(), Pad(false, 0.f, 0.f, false, true), 0.5f);
	TestTrue(TEXT("R3 alone: no hands"), Rig.Tricks.GetTrick() == EMFTrick::NoHands);
	Rig.Run(Throttle(), Pad(false, 0.f, 0.f, true, false), 0.5f);
	TestTrue(TEXT("L3 alone: no feet"), Rig.Tricks.GetTrick() == EMFTrick::NoFooter);
	TestEqual(TEXT("Two finished tricks: x2"), Rig.Tricks.GetMultiplier(), 2);

	FRig Slow(2.f);
	FMFFreeRideInput Coast;
	Slow.Run(Coast, Pad(false, 0.f, 0.f, true, true), 0.5f);
	TestTrue(TEXT("No pose at walking pace"), Slow.Tricks.GetTrick() == EMFTrick::None);

	FRig Quick(12.f);
	Quick.Run(Throttle(), Pad(false, 0.f, 0.f, true, true), 0.06f);
	TestTrue(TEXT("A tap shorter than the confirmation does nothing"), Quick.Tricks.GetTrick() == EMFTrick::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFAirTrickTest, "MotorFighterz.OpenWorld.Tricks.AirTricksAndLandings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFAirTrickTest::RunTest(const FString& Parameters)
{
	using namespace MFTrickTests;
	FRig Rig(18.f);
	Rig.Tricks.NotifyTakeoff();
	Rig.Run(Throttle(), Pad(true, 0.f, 1.f), 0.6f, true);
	TestTrue(TEXT("R1 + stick up in the air: superman"), Rig.Tricks.GetTrick() == EMFTrick::Superman);
	TestTrue(TEXT("Superman pose"), Rig.Tricks.GetPose() == EMFRiderPose::Superman);
	Rig.Run(Throttle(), Pad(), 0.3f, true);
	TestTrue(TEXT("Let go before landing"), Rig.Tricks.GetTrick() == EMFTrick::None);
	TestTrue(TEXT("Air points wait for the landing"), Rig.Tricks.GetPendingAirPoints() > 0.f && Rig.Tricks.GetComboEntries().Num() == 0);
	TestFalse(TEXT("Clean landing"), Rig.Tricks.NotifyLanding());
	bool bJump = false;
	bool bSuperman = false;
	for (const FMFComboEntry& Entry : Rig.Tricks.GetComboEntries())
	{
		bJump |= Entry.Trick == EMFTrick::Jump;
		bSuperman |= Entry.Trick == EMFTrick::Superman;
	}
	TestTrue(TEXT("The jump and the superman count"), bJump && bSuperman);

	Rig.Tricks.NotifyTakeoff();
	Rig.Run(Throttle(), Pad(false, 0.f, 0.f, true, true), 0.5f, true);
	TestTrue(TEXT("L3 + R3 in the air: rock solid"), Rig.Tricks.GetTrick() == EMFTrick::RockSolid);
	TestTrue(TEXT("Landing in the pose is a bail"), Rig.Tricks.NotifyLanding());
	TestFalse(TEXT("The combo is lost"), Rig.Tricks.HasCombo());
	TestTrue(TEXT("Bail is shown"), Rig.Tricks.LastEventWasBail() && Rig.Tricks.GetLastEventAge() < 0.01f);
	TestEqual(TEXT("Nothing banked"), Rig.Tricks.GetTotalScore(), static_cast<int64>(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFAirDynamicsTest, "MotorFighterz.OpenWorld.Tricks.AirborneBikeAndScoreFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFAirDynamicsTest::RunTest(const FString& Parameters)
{
	FMFFreeRideDynamics Bike;
	Bike.Reset(FMFBikeStats());
	Bike.SetSpeed(15.f);
	FMFFreeRideInput In;
	In.Throttle = 1.f;
	In.bAirborne = true;
	In.bHoldWheelie = true;
	In.FrontBrake = 1.f;
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		Bike.Step(In, 1.f / 60.f);
	}
	TestTrue(TEXT("No drive and no brakes in the air"), Bike.GetSpeedMps() < 15.f && Bike.GetSpeedMps() > 13.f);
	TestEqual(TEXT("No wheelie in the air"), Bike.GetWheelieDeg(), 0.f);
	TestEqual(TEXT("No stoppie in the air"), Bike.GetStoppieDeg(), 0.f);
	TestEqual(TEXT("Thousands grouped"), FMFTrickSystem::FormatPoints(1234567), FString(TEXT("1 234 567")));
	TestEqual(TEXT("Small numbers untouched"), FMFTrickSystem::FormatPoints(999), FString(TEXT("999")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFLandingReleaseTest, "MotorFighterz.OpenWorld.Tricks.LettingGoJustBeforeLandingCounts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFLandingReleaseTest::RunTest(const FString& Parameters)
{
	using namespace MFTrickTests;
	// Stick released two frames before touch-down: shorter than ReleaseS, but the rider did let go.
	FRig Late(18.f);
	Late.Tricks.NotifyTakeoff();
	Late.Run(Throttle(), Pad(true, 0.f, 1.f), 0.6f, true);
	Late.Run(Throttle(), Pad(), 2.f / 60.f, true);
	TestTrue(TEXT("The release is not confirmed yet"), Late.Tricks.GetTrick() == EMFTrick::Superman);
	TestFalse(TEXT("Letting go just before landing is not a bail"), Late.Tricks.NotifyLanding());
	bool bSuperman = false;
	for (const FMFComboEntry& Entry : Late.Tricks.GetComboEntries())
	{
		bSuperman |= Entry.Trick == EMFTrick::Superman && Entry.Points > 0.f;
	}
	TestTrue(TEXT("The superman counts"), bSuperman);
	TestTrue(TEXT("Rider back in the saddle"), Late.Tricks.GetPose() == EMFRiderPose::Ride);
	TestEqual(TEXT("Nothing left pending"), Late.Tricks.GetPendingAirPoints(), 0.f);

	// Swinging into another air pose is not letting go.
	FRig Swap(18.f);
	Swap.Tricks.NotifyTakeoff();
	Swap.Run(Throttle(), Pad(true, 0.f, 1.f), 0.6f, true);
	Swap.Run(Throttle(), Pad(true, -1.f, 0.f), 2.f / 60.f, true);
	TestTrue(TEXT("Landing between two poses is a bail"), Swap.Tricks.NotifyLanding());
	TestFalse(TEXT("The combo is lost"), Swap.Tricks.HasCombo());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFReverseSeatTest, "MotorFighterz.OpenWorld.Tricks.ReverseSeatChord",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFReverseSeatTest::RunTest(const FString& Parameters)
{
	constexpr float Dt = 1.f / 60.f;
	const auto Hold = [](FMFTrickSystem& Tricks, float SpeedMps, bool bChord, bool bAir = false)
	{
		FMFTrickInput In;
		In.bModifier = true;
		In.bReverseSeatChord = bChord;
		In.bAirborne = bAir;
		In.SpeedMps = SpeedMps;
		for (int32 Frame = 0; Frame < 18; ++Frame)
		{
			Tricks.Step(In, Dt);
		}
	};
	FMFTrickSystem Tricks;
	Hold(Tricks, 1.f, true);
	TestTrue(TEXT("Too slow to start"), Tricks.GetTrick() == EMFTrick::None);
	Hold(Tricks, 1.5f, true);
	TestTrue(TEXT("Starts below the pace of the other poses"), Tricks.GetTrick() == EMFTrick::ReverseSeat);
	TestTrue(TEXT("Rider faces back"), Tricks.GetPose() == EMFRiderPose::ReverseSeat);
	TestFalse(TEXT("Both wheels on the ground"), Tricks.HoldsWheelie());
	Hold(Tricks, 1.f, true);
	TestTrue(TEXT("Once on, holds at a slower pace"), Tricks.GetTrick() == EMFTrick::ReverseSeat);
	Hold(Tricks, 0.5f, true);
	TestTrue(TEXT("Ends when the bike nearly stops"), Tricks.GetPose() == EMFRiderPose::Ride);
	Hold(Tricks, 12.f, true);
	Hold(Tricks, 12.f, false);
	TestTrue(TEXT("Ends when the chord is released"), Tricks.GetPose() == EMFRiderPose::Ride);
	TestEqual(TEXT("Repeating it does not raise the multiplier"), Tricks.GetMultiplier(), 1);
	TestTrue(TEXT("It scores"), Tricks.GetComboPoints() > 0.f);

	FMFTrickSystem Air;
	Hold(Air, 12.f, true, true);
	TestTrue(TEXT("Not in the air"), Air.GetTrick() == EMFTrick::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFReverseSeatPointsTest, "MotorFighterz.OpenWorld.Tricks.ReverseSeatPointsFade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFReverseSeatPointsTest::RunTest(const FString& Parameters)
{
	const auto Hold = [](FMFTrickSystem& Tricks, bool bChord, float Seconds)
	{
		constexpr float Dt = 1.f / 60.f;
		FMFTrickInput In;
		In.bModifier = In.bReverseSeatChord = bChord;
		In.SpeedMps = 1.5f;
		for (int32 Frame = 0; Frame < FMath::RoundToInt(Seconds / Dt); ++Frame)
		{
			Tricks.Step(In, Dt);
		}
	};
	FMFTrickSystem Tricks;
	Hold(Tricks, true, 2.f);
	const float Short = Tricks.GetTrickPoints();
	TestTrue(TEXT("Full points at first"), Short > 470.f && Short < 500.f);
	Hold(Tricks, true, 58.f);
	const float Minute = Tricks.GetTrickPoints();
	TestTrue(TEXT("Holding on still pays a little more"), Minute > Short);
	TestTrue(TEXT("But the total is capped"), Minute < 1800.f);
	Hold(Tricks, true, 60.f);
	TestTrue(TEXT("A second minute is worth nothing"), Tricks.GetTrickPoints() - Minute < 1.f);

	// Let go and start again within the same combo: still worn out.
	Hold(Tricks, false, 0.5f);
	const float Before = Tricks.GetComboPoints();
	Hold(Tricks, true, 2.f);
	TestTrue(TEXT("Back on"), Tricks.GetTrick() == EMFTrick::ReverseSeat);
	TestTrue(TEXT("Starting again does not restore the points"), Tricks.GetTrickPoints() < 1.f && Before > 0.f);

	// Once the combo is banked, a new one starts fresh.
	Hold(Tricks, false, 3.f);
	TestFalse(TEXT("Combo banked"), Tricks.HasCombo());
	Hold(Tricks, true, 2.f);
	TestTrue(TEXT("Full points again in a new combo"), FMath::Abs(Tricks.GetTrickPoints() - Short) < 5.f);
	return true;
}
#endif
