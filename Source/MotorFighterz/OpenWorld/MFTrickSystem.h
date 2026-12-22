// MotorFighterz — stunt tricks, score and combos for the open world (no UObject: unit-testable).
//
// The pawn feeds the pad state and the bike state every frame; this decides which trick is on,
// which rider pose the puppet shows, whether the pose keeps the front wheel up, and the score.
//
// Ground (rolling):  wheelie and stoppie as before; R3 no hands, L3 no feet, L3 + R3 standing on the
//                    seat; on one wheel, R1 + right stick right = knee on the bar, left = highchair.
// Air (after a jump): R1 + right stick up superman, down heel clicker, left can-can, right nac-nac;
//                    L3 + R3 rock solid, R3 no hander, L3 no footer. Let go before touching down.
// Every trick held adds points; chaining different tricks raises the multiplier; the combo is
// banked after a short pause and lost on a crash.
#pragma once

#include "CoreMinimal.h"

/** Rider meshes the puppet can show (one static mesh per pose and rider). */
enum class EMFRiderPose : uint8
{
	Ride, SeatStand, KneeBar, Highchair, NoHands, NoFooter, Superman, HeelClicker, CanCan, NacNac, RockSolid, ReverseSeat
};

enum class EMFTrick : uint8
{
	None,
	Wheelie, Stoppie,
	NoHands, NoFooter, SeatStand, KneeBar, Highchair,
	Superman, HeelClicker, CanCan, NacNac, RockSolid, NoHander, NoFooterAir,
	Jump, ReverseSeat
};

struct FMFTrickInput
{
	/** R1 (pad) or T (keyboard). */
	bool bModifier = false;
	/** Right stick: X -1 left .. +1 right, Y -1 back .. +1 forward. */
	float StickX = 0.f;
	float StickY = 0.f;
	/** L3 / R3 stick clicks (U / O on the keyboard). */
	bool bLeftClick = false;
	bool bRightClick = false;
	bool bReverseSeatChord = false;
	bool bAirborne = false;
	float SpeedMps = 0.f;
	float WheelieDeg = 0.f;
	float StoppieDeg = 0.f;
};

/** One finished trick in the running combo. */
struct FMFComboEntry
{
	EMFTrick Trick = EMFTrick::None;
	bool bOnWheelie = false;
	float Points = 0.f;
};

class MOTORFIGHTERZ_API FMFTrickSystem
{
public:
	/** A trick must be held this long before it shows and counts (stick sweeps don't trigger). */
	static constexpr float ConfirmS = 0.12f;
	/** Letting go this long ends a trick (one noisy frame doesn't). */
	static constexpr float ReleaseS = 0.08f;
	static constexpr float ComboWindowS = 2.5f;
	static constexpr int32 MaxMultiplier = 10;
	static constexpr float MinRollingMps = 4.f;
	static constexpr float ReverseSeatMinMps = 1.3f;
	static constexpr float ReverseSeatHoldMps = .7f;
	/** Reverse seat can be held almost at a standstill: full points this long per combo, then they halve again and again. */
	static constexpr float ReverseSeatFullS = 3.f;
	static constexpr float ReverseSeatHalfLifeS = 3.f;
	static constexpr float WheelieTrickDeg = 15.f;
	static constexpr float StoppieTrickDeg = 12.f;
	static constexpr float MinJumpS = 0.5f;
	static constexpr float JumpPointsPerS = 80.f;
	static constexpr float BigStick = 0.7f;
	static constexpr float EventShowS = 2.2f;

	void Reset();
	void Step(const FMFTrickInput& Input, float DeltaS);
	/** The bike left the ground. */
	void NotifyTakeoff();
	/** Touch-down after a jump. Returns true when the rider bailed (an air pose still held). */
	bool NotifyLanding();
	/** Crash, wall, water or respawn: the running combo is lost. Silent when nothing was at stake. */
	void Bail(const FString& Reason);
	/** Placed back on the road (respawn): forget the jump in progress without scoring it. */
	void ResetAir();

	EMFTrick GetTrick() const { return Active; }
	bool IsOnWheelie() const { return bActiveOnWheelie; }
	EMFRiderPose GetPose() const { return PoseFor(Active); }
	/** The pose keeps the front wheel up on its own (throttle still needed). */
	bool HoldsWheelie() const;
	/** The right stick drives the trick instead of the rider's weight. */
	bool UsesStick() const;
	float GetTrickPoints() const { return TrickPoints; }
	float GetComboPoints() const { return ComboPoints; }
	/** Air tricks done in the current jump, validated on landing. */
	float GetPendingAirPoints() const { return PendingAirPoints; }
	int32 GetMultiplier() const { return Multiplier; }
	bool HasCombo() const { return ComboEntries.Num() > 0 || PendingAir.Num() > 0 || Active != EMFTrick::None; }
	float GetComboTimeLeft() const { return ComboTimerS; }
	const TArray<FMFComboEntry>& GetComboEntries() const { return ComboEntries; }
	int64 GetTotalScore() const { return TotalScore; }
	int64 GetBestCombo() const { return BestCombo; }
	/** Counts banked combos: when it moves, GetLastBankedScore is a new combo to report. */
	int32 GetBankCount() const { return BankCount; }
	int64 GetLastBankedScore() const { return LastBankedScore; }
	float GetAirTime() const { return AirTimeS; }
	const FString& GetLastEvent() const { return LastEvent; }
	bool LastEventWasBail() const { return bLastEventBail; }
	/** Seconds since the last event; large when there is none. */
	float GetLastEventAge() const { return LastEventAgeS; }

	static FString TrickName(EMFTrick Trick, bool bOnWheelie);
	/** 12345 -> "12 345". */
	static FString FormatPoints(int64 Points);
	static float PointsPerSecond(EMFTrick Trick, bool bOnWheelie);
	static EMFRiderPose PoseFor(EMFTrick Trick);
	static bool IsAirTrick(EMFTrick Trick);
	/** Tricks done standing on the rear wheel keep it up without the stick. */
	static bool IsWheelieTrick(EMFTrick Trick) { return Trick == EMFTrick::KneeBar || Trick == EMFTrick::Highchair; }

private:
	EMFTrick Classify(const FMFTrickInput& Input) const;
	void StartTrick(EMFTrick Trick, const FMFTrickInput& Input);
	void EndTrick();
	/** Points for holding the current trick DeltaS longer. */
	void ScoreActive(float DeltaS);
	void AddToCombo(const FMFComboEntry& Entry, bool bRaiseMultiplier);
	void BankCombo();
	void ResetCombo();
	void ShowEvent(const FString& Text, bool bBail);

	EMFTrick Active = EMFTrick::None;
	bool bActiveOnWheelie = false;
	float ActiveS = 0.f;
	float TrickPoints = 0.f;
	EMFTrick Candidate = EMFTrick::None;
	bool bCandidateOnWheelie = false;
	float CandidateS = 0.f;

	TArray<FMFComboEntry> ComboEntries;
	TArray<FMFComboEntry> PendingAir;
	float ComboPoints = 0.f;
	float PendingAirPoints = 0.f;
	int32 Multiplier = 0;
	EMFTrick LastComboTrick = EMFTrick::None;
	float ComboTimerS = 0.f;
	/** Reverse seat time in this combo: letting go and starting again does not restore full points. */
	float ReverseSeatS = 0.f;
	bool bAirborne = false;
	float AirTimeS = 0.f;

	int64 TotalScore = 0;
	int64 BestCombo = 0;
	int32 BankCount = 0;
	int64 LastBankedScore = 0;
	FString LastEvent;
	bool bLastEventBail = false;
	float LastEventAgeS = 1000.f;
};
