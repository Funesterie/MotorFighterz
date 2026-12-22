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

	/** R1 + L2 + R2 (T + F + Z), as AMFOpenWorldBike::ComposeTrickInput reports it. */
	FMFTrickInput ReverseChord()
	{
		FMFTrickInput In;
		In.bModifier = true;
		In.bReverseSeatChord = true;
		return In;
	}

	/** Feeds the same pad state at a constant speed, without the bike. */
	void Hold(FMFTrickSystem& Tricks, FMFTrickInput In, float SpeedMps, float Seconds)
	{
		constexpr float Dt = 1.f / 60.f;
		In.SpeedMps = SpeedMps;
		for (int32 Frame = 0; Frame < FMath::RoundToInt(Seconds / Dt); ++Frame)
		{
			Tricks.Step(In, Dt);
		}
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

// Speeds are written out on purpose: with the FMFTrickSystem constants, raising a threshold again would go unnoticed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFReverseSeatSpeedTest, "MotorFighterz.OpenWorld.Tricks.ReverseSeatStartsSlowAndHolds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFReverseSeatSpeedTest::RunTest(const FString& Parameters)
{
	using namespace MFTrickTests;
	// First defect (3cf56da): the chord was refused under 4 m/s like the other ground tricks.
	FMFTrickSystem Slow;
	Hold(Slow, ReverseChord(), 2.7f, 0.5f);
	TestTrue(TEXT("Chord at 2.7 m/s: sitting backwards"), Slow.GetTrick() == EMFTrick::ReverseSeat);
	TestTrue(TEXT("Rider shows the reverse pose"), Slow.GetPose() == EMFRiderPose::ReverseSeat);
	TestTrue(TEXT("Points accumulate"), Slow.GetTrickPoints() > 0.f);

	// Second defect (47f96d5): still refused at 1.5 m/s, and dropped as soon as the bike slowed down.
	FMFTrickSystem Walking;
	Hold(Walking, ReverseChord(), 1.5f, 0.5f);
	TestTrue(TEXT("Chord at 1.5 m/s: sitting backwards"), Walking.GetTrick() == EMFTrick::ReverseSeat);
	Hold(Walking, ReverseChord(), 1.f, 0.5f);
	TestTrue(TEXT("Slowing to 1 m/s keeps the pose"), Walking.GetTrick() == EMFTrick::ReverseSeat);
	Hold(Walking, ReverseChord(), 0.3f, 0.5f);
	TestTrue(TEXT("Almost stopped: back in the saddle"), Walking.GetPose() == EMFRiderPose::Ride);
	Hold(Walking, ReverseChord(), 1.f, 0.5f);
	TestTrue(TEXT("1 m/s holds the pose but does not start it"), Walking.GetTrick() == EMFTrick::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFReverseSeatRolloutTest, "MotorFighterz.OpenWorld.Tricks.ReverseSeatFromStandstill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFReverseSeatRolloutTest::RunTest(const FString& Parameters)
{
	using namespace MFTrickTests;
	// The pawn turns the chord into a gentle throttle from rest, then coasts. Same two phases here.
	FRig Rig(0.f);
	FMFFreeRideInput Rollout;
	Rollout.Throttle = 0.53f;
	constexpr float Dt = 1.f / 60.f;
	int32 Frames = 0;
	while (Rig.Tricks.GetTrick() != EMFTrick::ReverseSeat && Frames < 180)
	{
		const bool bRolling = Rig.Bike.GetSpeedMps() >= FMFTrickSystem::ReverseSeatMinMps;
		Rig.Run(bRolling ? FMFFreeRideInput() : Rollout, ReverseChord(), Dt);
		++Frames;
	}
	TestTrue(TEXT("From rest, the pose comes within 3 s"), Rig.Tricks.GetTrick() == EMFTrick::ReverseSeat);
	TestTrue(TEXT("Still at walking pace"), Rig.Bike.GetSpeedMps() < 2.f);
	// Coasting falls below the starting speed: the pose must survive it.
	Rig.Run(FMFFreeRideInput(), ReverseChord(), 2.f);
	TestTrue(TEXT("Now slower than the starting speed"), Rig.Bike.GetSpeedMps() < FMFTrickSystem::ReverseSeatMinMps);
	TestTrue(TEXT("Coasting keeps the pose"), Rig.Tricks.GetTrick() == EMFTrick::ReverseSeat);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMFReverseSeatChordTest, "MotorFighterz.OpenWorld.Tricks.ReverseSeatNeedsTheChord",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMFReverseSeatChordTest::RunTest(const FString& Parameters)
{
	using namespace MFTrickTests;
	FMFTrickSystem Tricks;
	Hold(Tricks, ReverseChord(), 12.f, 0.5f);
	TestTrue(TEXT("Chord at speed: sitting backwards"), Tricks.GetTrick() == EMFTrick::ReverseSeat);
	TestFalse(TEXT("Both wheels on the road"), Tricks.HoldsWheelie());
	Hold(Tricks, Pad(true), 12.f, 0.2f);
	TestTrue(TEXT("Letting the triggers go: back in the saddle"), Tricks.GetPose() == EMFRiderPose::Ride);
	TestEqual(TEXT("The trick joins the combo"), Tricks.GetComboEntries().Num(), 1);

	FMFTrickSystem Stopped;
	Hold(Stopped, ReverseChord(), 0.f, 0.5f);
	TestTrue(TEXT("Nothing while stopped"), Stopped.GetTrick() == EMFTrick::None);

	FMFTrickSystem NoModifier;
	FMFTrickInput Triggers = ReverseChord();
	Triggers.bModifier = false;
	Hold(NoModifier, Triggers, 12.f, 0.5f);
	TestTrue(TEXT("Nothing without R1"), NoModifier.GetTrick() == EMFTrick::None);

	FMFTrickSystem Air;
	FMFTrickInput Flying = ReverseChord();
	Flying.bAirborne = true;
	Hold(Air, Flying, 12.f, 0.5f);
	TestTrue(TEXT("Nothing in the air"), Air.GetTrick() == EMFTrick::None);
	return true;
}
#endif
