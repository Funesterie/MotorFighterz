// MotorFighterz — stunt tricks, score and combos for the open world.

#include "MFTrickSystem.h"

void FMFTrickSystem::Reset()
{
	*this = FMFTrickSystem();
}

bool FMFTrickSystem::IsAirTrick(EMFTrick Trick)
{
	return Trick >= EMFTrick::Superman && Trick <= EMFTrick::NoFooterAir;
}

EMFRiderPose FMFTrickSystem::PoseFor(EMFTrick Trick)
{
	switch (Trick)
	{
	case EMFTrick::NoHands: case EMFTrick::NoHander: return EMFRiderPose::NoHands;
	case EMFTrick::NoFooter: case EMFTrick::NoFooterAir: return EMFRiderPose::NoFooter;
	case EMFTrick::SeatStand: return EMFRiderPose::SeatStand;
	case EMFTrick::KneeBar: return EMFRiderPose::KneeBar;
	case EMFTrick::Highchair: return EMFRiderPose::Highchair;
	case EMFTrick::Superman: return EMFRiderPose::Superman;
	case EMFTrick::HeelClicker: return EMFRiderPose::HeelClicker;
	case EMFTrick::CanCan: return EMFRiderPose::CanCan;
	case EMFTrick::NacNac: return EMFRiderPose::NacNac;
	case EMFTrick::RockSolid: return EMFRiderPose::RockSolid;
	case EMFTrick::ReverseSeat: return EMFRiderPose::ReverseSeat;
	default: return EMFRiderPose::Ride;
	}
}

FString FMFTrickSystem::TrickName(EMFTrick Trick, bool bOnWheelie)
{
	switch (Trick)
	{
	case EMFTrick::Wheelie: return TEXT("WHEELING");
	case EMFTrick::Stoppie: return TEXT("STOPPIE");
	case EMFTrick::NoHands: return bOnWheelie ? TEXT("WHEELING SANS LES MAINS") : TEXT("SANS LES MAINS");
	case EMFTrick::NoFooter: return bOnWheelie ? TEXT("WHEELING SANS LES PIEDS") : TEXT("SANS LES PIEDS");
	case EMFTrick::SeatStand: return bOnWheelie ? TEXT("WHEELING DEBOUT SUR LA SELLE") : TEXT("DEBOUT SUR LA SELLE");
	case EMFTrick::KneeBar: return TEXT("GENOU SUR LE GUIDON");
	case EMFTrick::Highchair: return TEXT("HIGHCHAIR");
	case EMFTrick::Superman: return TEXT("SUPERMAN");
	case EMFTrick::HeelClicker: return TEXT("HEEL CLICKER");
	case EMFTrick::CanCan: return TEXT("CAN-CAN");
	case EMFTrick::NacNac: return TEXT("NAC-NAC");
	case EMFTrick::RockSolid: return TEXT("ROCK SOLID");
	case EMFTrick::NoHander: return TEXT("NO HANDER");
	case EMFTrick::NoFooterAir: return TEXT("NO FOOTER");
	case EMFTrick::Jump: return TEXT("SAUT");
	case EMFTrick::ReverseSeat: return TEXT("ASSIS A L'ENVERS");
	default: return FString();
	}
}

float FMFTrickSystem::PointsPerSecond(EMFTrick Trick, bool bOnWheelie)
{
	switch (Trick)
	{
	case EMFTrick::Wheelie: return 60.f;
	case EMFTrick::Stoppie: return 90.f;
	case EMFTrick::NoHands: return bOnWheelie ? 300.f : 120.f;
	case EMFTrick::NoFooter: return bOnWheelie ? 300.f : 120.f;
	case EMFTrick::SeatStand: return bOnWheelie ? 450.f : 200.f;
	case EMFTrick::KneeBar: return 320.f;
	case EMFTrick::Highchair: return 320.f;
	case EMFTrick::Superman: return 450.f;
	case EMFTrick::HeelClicker: return 380.f;
	case EMFTrick::CanCan: return 320.f;
	case EMFTrick::NacNac: return 320.f;
	case EMFTrick::RockSolid: return 600.f;
	case EMFTrick::NoHander: return 260.f;
	case EMFTrick::NoFooterAir: return 260.f;
	case EMFTrick::ReverseSeat: return 240.f;
	default: return 0.f;
	}
}

EMFTrick FMFTrickSystem::Classify(const FMFTrickInput& In) const
{
	const float AX = FMath::Abs(In.StickX);
	const float AY = FMath::Abs(In.StickY);
	const bool bStickSide = In.bModifier && AX >= BigStick && AX > AY;
	const bool bStickUpDown = In.bModifier && AY >= BigStick && AY >= AX;
	if (In.bAirborne)
	{
		if (In.bLeftClick && In.bRightClick) return EMFTrick::RockSolid;
		if (bStickUpDown) return In.StickY > 0.f ? EMFTrick::Superman : EMFTrick::HeelClicker;
		if (bStickSide) return In.StickX < 0.f ? EMFTrick::CanCan : EMFTrick::NacNac;
		if (In.bRightClick) return EMFTrick::NoHander;
		if (In.bLeftClick) return EMFTrick::NoFooterAir;
		return EMFTrick::None;
	}
	if (In.bModifier && In.bReverseSeatChord && In.SpeedMps >= (Active==EMFTrick::ReverseSeat ? ReverseSeatHoldMps : ReverseSeatMinMps)) return EMFTrick::ReverseSeat;
	if (In.SpeedMps < MinRollingMps)
	{
		return EMFTrick::None;
	}
	// Knee on the bar and highchair start on one wheel; once on, the pose itself holds the wheel up.
	const bool bHolding = IsWheelieTrick(Active) || IsWheelieTrick(Candidate);
	const bool bOnWheel = In.WheelieDeg >= WheelieTrickDeg || (bHolding && In.WheelieDeg >= 6.f);
	if (bStickSide && bOnWheel) return In.StickX > 0.f ? EMFTrick::KneeBar : EMFTrick::Highchair;
	if (In.bLeftClick && In.bRightClick) return EMFTrick::SeatStand;
	if (In.bRightClick) return EMFTrick::NoHands;
	if (In.bLeftClick) return EMFTrick::NoFooter;
	if (In.WheelieDeg >= WheelieTrickDeg) return EMFTrick::Wheelie;
	if (In.StoppieDeg >= StoppieTrickDeg) return EMFTrick::Stoppie;
	return EMFTrick::None;
}

bool FMFTrickSystem::HoldsWheelie() const
{
	if (IsWheelieTrick(Active) || IsWheelieTrick(Candidate))
	{
		return true;
	}
	const auto IsPose = [](EMFTrick Trick)
	{
		return Trick == EMFTrick::NoHands || Trick == EMFTrick::NoFooter || Trick == EMFTrick::SeatStand;
	};
	return (IsPose(Active) && bActiveOnWheelie) || (IsPose(Candidate) && bCandidateOnWheelie);
}

bool FMFTrickSystem::UsesStick() const
{
	const auto Stick = [](EMFTrick Trick)
	{
		return IsWheelieTrick(Trick) || (Trick >= EMFTrick::Superman && Trick <= EMFTrick::NacNac);
	};
	return Stick(Active) || Stick(Candidate);
}

FString FMFTrickSystem::FormatPoints(int64 Points)
{
	// 12345 -> "12 345", like a scoreboard.
	FString Digits = FString::Printf(TEXT("%lld"), FMath::Abs(Points));
	for (int32 Index = Digits.Len() - 3; Index > 0; Index -= 3)
	{
		Digits.InsertAt(Index, TEXT(' '));
	}
	return Points < 0 ? TEXT("-") + Digits : Digits;
}

void FMFTrickSystem::Step(const FMFTrickInput& Input, float DeltaS)
{
	DeltaS = FMath::Clamp(DeltaS, 0.f, 0.25f);
	LastEventAgeS += DeltaS;
	if (bAirborne)
	{
		AirTimeS += DeltaS;
	}

	const EMFTrick Wanted = Classify(Input);
	if (Wanted == Active)
	{
		Candidate = Active;
		CandidateS = 0.f;
	}
	else
	{
		if (Wanted != Candidate)
		{
			Candidate = Wanted;
			CandidateS = 0.f;
			bCandidateOnWheelie = Input.WheelieDeg >= WheelieTrickDeg;
		}
		CandidateS += DeltaS;
		if (CandidateS >= (Wanted == EMFTrick::None ? ReleaseS : ConfirmS))
		{
			EndTrick();
			if (Wanted != EMFTrick::None)
			{
				StartTrick(Wanted, Input);
			}
			Candidate = Active;
			CandidateS = 0.f;
		}
	}

	if (Active != EMFTrick::None)
	{
		ActiveS += DeltaS;
		ScoreActive(DeltaS);
	}
	// The combo window only runs on the ground between tricks.
	if (Active == EMFTrick::None && !bAirborne && ComboEntries.Num() > 0)
	{
		ComboTimerS -= DeltaS;
		if (ComboTimerS <= 0.f)
		{
			BankCombo();
		}
	}
}

void FMFTrickSystem::StartTrick(EMFTrick Trick, const FMFTrickInput& Input)
{
	Active = Trick;
	const bool bPose = Trick == EMFTrick::NoHands || Trick == EMFTrick::NoFooter || Trick == EMFTrick::SeatStand;
	bActiveOnWheelie = IsWheelieTrick(Trick) || (bPose && bCandidateOnWheelie);
	// The confirmation time already counts.
	ActiveS = CandidateS;
	TrickPoints = 0.f;
	ScoreActive(CandidateS);
}

void FMFTrickSystem::ScoreActive(float DeltaS)
{
	float Points = PointsPerSecond(Active, bActiveOnWheelie) * DeltaS;
	if (Active == EMFTrick::ReverseSeat)
	{
		ReverseSeatS += DeltaS;
		Points *= FMath::Pow(0.5f, FMath::Max(0.f, ReverseSeatS - ReverseSeatFullS) / ReverseSeatHalfLifeS);
	}
	TrickPoints += Points;
}

void FMFTrickSystem::EndTrick()
{
	if (Active == EMFTrick::None)
	{
		return;
	}
	FMFComboEntry Entry;
	Entry.Trick = Active;
	Entry.bOnWheelie = bActiveOnWheelie;
	Entry.Points = TrickPoints;
	if (IsAirTrick(Active))
	{
		// Only a clean landing validates what was done in the air.
		PendingAir.Add(Entry);
		PendingAirPoints += Entry.Points;
	}
	else
	{
		AddToCombo(Entry, true);
	}
	Active = EMFTrick::None;
	bActiveOnWheelie = false;
	ActiveS = 0.f;
	TrickPoints = 0.f;
}

void FMFTrickSystem::AddToCombo(const FMFComboEntry& Entry, bool bRaiseMultiplier)
{
	ComboEntries.Add(Entry);
	ComboPoints += Entry.Points;
	// Repeating the same trick adds points but not multiplier: variety pays.
	if (Multiplier == 0 || (bRaiseMultiplier && Entry.Trick != LastComboTrick))
	{
		Multiplier = FMath::Min(Multiplier + 1, MaxMultiplier);
	}
	if (bRaiseMultiplier)
	{
		LastComboTrick = Entry.Trick;
	}
	ComboTimerS = ComboWindowS;
}

void FMFTrickSystem::BankCombo()
{
	const int64 Score = FMath::RoundToInt64(static_cast<double>(ComboPoints) * FMath::Max(1, Multiplier));
	if (Score > 0)
	{
		TotalScore += Score;
		BestCombo = FMath::Max(BestCombo, Score);
		LastBankedScore = Score;
		++BankCount;
		ShowEvent(TEXT("+") + FormatPoints(Score), false);
	}
	ResetCombo();
}

void FMFTrickSystem::ResetCombo()
{
	ComboEntries.Reset();
	ComboPoints = 0.f;
	Multiplier = 0;
	LastComboTrick = EMFTrick::None;
	ComboTimerS = 0.f;
	ReverseSeatS = 0.f;
}

void FMFTrickSystem::ShowEvent(const FString& Text, bool bBail)
{
	LastEvent = Text;
	bLastEventBail = bBail;
	LastEventAgeS = 0.f;
}

void FMFTrickSystem::NotifyTakeoff()
{
	bAirborne = true;
	AirTimeS = 0.f;
}

bool FMFTrickSystem::NotifyLanding()
{
	const float Air = AirTimeS;
	bAirborne = false;
	AirTimeS = 0.f;
	if (IsAirTrick(Active) && Candidate == EMFTrick::None)
	{
		EndTrick(); // already letting go: ReleaseS only filters noisy frames, it must not cause a crash
	}
	if (IsAirTrick(Active))
	{
		Bail(TEXT("RÉCEPTION RATÉE !"));
		return true;
	}
	if (IsAirTrick(Candidate))
	{
		Candidate = EMFTrick::None; // pressed too late to count
		CandidateS = 0.f;
	}
	if (Air >= MinJumpS)
	{
		FMFComboEntry Jump;
		Jump.Trick = EMFTrick::Jump;
		Jump.Points = Air * JumpPointsPerS;
		AddToCombo(Jump, false);
	}
	for (const FMFComboEntry& Entry : PendingAir)
	{
		AddToCombo(Entry, true);
	}
	PendingAir.Reset();
	PendingAirPoints = 0.f;
	return false;
}

void FMFTrickSystem::Bail(const FString& Reason)
{
	const bool bAtStake = HasCombo();
	Active = EMFTrick::None;
	bActiveOnWheelie = false;
	ActiveS = 0.f;
	TrickPoints = 0.f;
	Candidate = EMFTrick::None;
	CandidateS = 0.f;
	PendingAir.Reset();
	PendingAirPoints = 0.f;
	ResetCombo();
	if (bAtStake && !Reason.IsEmpty())
	{
		ShowEvent(Reason, true);
	}
}

void FMFTrickSystem::ResetAir()
{
	bAirborne = false;
	AirTimeS = 0.f;
}
