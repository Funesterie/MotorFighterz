#include "MFOpenWorldHUD.h"

#if !UE_BUILD_SHIPPING
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "MFLocalRadioComponent.h"
#include "MFOpenWorldBike.h"
#include "MFRaceDirector.h"
#include "MFStreetRacers.h"

void AMFOpenWorldHUD::CheckControllerRadioQA(const AMFOpenWorldBike& Bike)
{
	APlayerController* PC = GetOwningPlayerController();
	UMFLocalRadioComponent* Radio = Bike.GetRadioForQA();
	if (!PC || !Radio) return;
	const double Now = FPlatformTime::Seconds();
	if (Now < RadioQANext) return;
	const auto Hold = [PC](const FKey& Key, bool bDown)
	{
		PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, bDown ? IE_Pressed : IE_Released,
			bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	const auto Press = [&](const FKey& Key) { Hold(Key, true); Hold(Key, false); };
	const auto Up = [&](bool bDown) { Hold(EKeys::Gamepad_DPad_Up, bDown); };
	const auto After = [&](double Wait = .15) { ++RadioQAStep; RadioQANext = Now + Wait; };
	const auto Finish = [&](bool bOk)
	{
		UE_LOG(LogTemp, Display, TEXT("Garage38 radio QA controller verdict: %s step=%d track=%d station=%s"),
			bOk ? TEXT("PASS") : TEXT("FAIL"), RadioQAStep, Radio->GetTrackForQA(), *Radio->GetStationForQA());
		RadioQAStep = 99;
		FPlatformMisc::RequestExit(false);
	};
	const auto Require = [&](bool bOk, const TCHAR* Claim)
	{
		UE_LOG(LogTemp, Display, TEXT("Garage38 radio QA controller: %s %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), Claim);
		if (!bOk) Finish(false);
		return bOk;
	};
	const auto Private = [&]() { return Radio->GetStationForQA() == TEXT("FerrailleEtNeurones") && !Radio->IsBuiltInStationForQA(); };
	const auto Public = [&]() { return Radio->GetStationForQA() == TEXT("PublicFixture") && Radio->IsBuiltInStationForQA(); };
	if (RadioQADeadline > 0. && Now >= RadioQADeadline) { Finish(false); return; }

	switch (RadioQAStep)
	{
	case 0:
		RadioQADeadline = Now + 30.;
		Radio->UseBuiltInFixtureForQA();
		if (!Require(Private() && Radio->GetStationCountForQA() == 2 && !Radio->IsPlayingForQA() && Bike.HasEngineAudioForQA(),
			TEXT("private default takes precedence, staged-only station is discovered, engine starts independently"))) return;
		Press(EKeys::Y);
		After(); return;
	case 1:
		if (!Radio->IsPlayingForQA() || Radio->GetConsumedForQA() < 8192) return;
		if (!Require(!Bike.IsTeleportMenuOpen() && Radio->GetTrackForQA() == 1, TEXT("keyboard Y plays radio and never opens teleport"))) return;
		Press(EKeys::Gamepad_FaceButton_Top);
		After(); return;
	case 2:
		if (!Require(Bike.IsTeleportMenuOpen() && Radio->IsPlayingForQA() && Radio->GetTrackForQA() == 1,
			TEXT("Xbox Y / PS Triangle opens teleport instead of toggling playback"))) return;
		RadioQABytes = Bike.GetTeleportTab();
		Press(EKeys::Gamepad_DPad_Left);
		Up(true); After(.75); return;
	case 3:
		if (!Require(Bike.GetTeleportTab() != RadioQABytes && Radio->GetTrackForQA() == 1 && Private(),
			TEXT("teleport D-pad navigation has priority over track/long-hold controls"))) return;
		Up(false); After(); return;
	case 4:
		if (!Require(Bike.IsTeleportMenuOpen() && Radio->IsPlayingForQA() && Private(), TEXT("release in a menu does not retune"))) return;
		Press(EKeys::Gamepad_FaceButton_Top);
		After(); return;
	case 5:
		if (!Require(!Bike.IsTeleportMenuOpen(), TEXT("Xbox Y / PS Triangle closes teleport normally"))) return;
		Up(true); After(.11); return;
	case 6:
		Up(false); After(.22); return;
	case 7:
		if (!Require(Radio->IsPausedForQA() && Radio->GetTrackForQA() == 1 && Bike.HasEngineAudioForQA(),
			TEXT("D-pad Up short tap pauses only the radio"))) return;
		Up(true); After(.73); return;
	case 8:
		if (!Require(Private() && Radio->IsPausedForQA(), TEXT("holding Up does not run the short-tap action"))) return;
		Up(false); After(); return;
	case 9:
		if (!Require(Public() && !Radio->IsPlayingForQA() && Radio->GetTrackForQA() == 0,
			TEXT("long D-pad Up changes to staged-only station, without unmuting"))) return;
		Press(EKeys::Gamepad_DPad_Right); After(); return;
	case 10:
		if (!Require(Radio->GetTrackForQA() == 1 && !Radio->IsPlayingForQA(), TEXT("right selects a staged track silently"))) return;
		Up(true); After(.11); return;
	case 11:
		Up(false); After(); return;
	case 12:
		if (!Radio->IsPlayingForQA() || Radio->GetConsumedForQA() < 8192) return;
		if (!Require(Public() && Radio->GetTrackForQA() == 1 && !Bike.IsTeleportMenuOpen(),
			TEXT("short Up plays real mixer PCM from the staged-directory fixture, no TP"))) return;
		Press(EKeys::Gamepad_DPad_Right); After(); return;
	case 13:
		if (!Require(Radio->GetTrackForQA() == 2 && Radio->IsPlayingForQA(), TEXT("D-pad right advances the active track"))) return;
		Press(EKeys::Gamepad_DPad_Left); After(); return;
	case 14:
		if (!Require(Radio->GetTrackForQA() == 1 && Radio->IsPlayingForQA(), TEXT("D-pad left returns to the previous track"))) return;
		Hold(EKeys::Gamepad_RightShoulder,true); After(.12); return;
	case 15:
		Press(EKeys::Gamepad_DPad_Right); Press(EKeys::Gamepad_DPad_Up); After(); return;
	case 16:
		if (!Require(Radio->GetTrackForQA() == 1 && Radio->IsPlayingForQA() && Bike.GetWheelieDeg() < .4f
			&& Bike.GetTricks().GetTrick() == EMFTrick::None, TEXT("R1 remains stunt-only, no radio action or unintended manoeuvre"))) return;
		Hold(EKeys::Gamepad_RightShoulder,false);
		Press(EKeys::Gamepad_Special_Right); After(); return;
	case 17:
		if (!Require(Bike.IsCityPlanOpen() && GetWorld()->IsPaused(), TEXT("Start opens the actual paused city plan"))) return;
		RadioQABytes = Bike.PlanLayer();
		Press(EKeys::Gamepad_DPad_Right); After(); return;
	case 18:
		if (!Require(Bike.PlanLayer() != RadioQABytes && Radio->GetTrackForQA() == 1, TEXT("D-pad right navigates the plan rather than the station"))) return;
		Press(EKeys::Gamepad_Special_Right); After(); return;
	case 19:
		if (!Require(!GetWorld()->IsPaused() && !Bike.IsCityPlanOpen(), TEXT("Start closes the plan normally"))) return;
		Up(true); After(.11); return;
	case 20:
		Up(false); After(.22); return;
	case 21:
		if (!Require(Public() && Radio->IsPausedForQA(), TEXT("the staged station can be paused independently"))) return;
		Up(true); After(.73); return;
	case 22:
		Up(false); After(); return;
	case 23:
		if (!Require(Private() && !Radio->IsPlayingForQA(), TEXT("long Up wraps station selection back to private"))) return;
		Press(EKeys::Gamepad_DPad_Right); After(); return;
	case 24:
		if (!Require(Radio->GetTrackForQA() == 1 && !Radio->IsPlayingForQA(), TEXT("private first track selected silently"))) return;
		Press(EKeys::Gamepad_DPad_Right); After(); return;
	case 25:
		if (!Require(Radio->GetTrackForQA() == 2 && !Radio->IsPlayingForQA(), TEXT("private second track selected silently"))) return;
		Press(EKeys::Gamepad_DPad_Right); After(); return;
	case 26:
		if (!Require(Radio->GetTrackForQA() == 1 && !Radio->IsPlayingForQA(),
			TEXT("local override wraps 02 to 01 rather than mixing in staged 03 of the same station"))) return;
		if (TActorIterator<AMFStreetRacers> Street(GetWorld()); Street && Street->StartDuelForQA(0)) { After(); return; }
		Finish(false); return;
	case 27:
	{
		TActorIterator<AMFRaceDirector> Director(GetWorld());
		if (!Require(Director && Director->GetPhase() == EMFRacePhase::Countdown, TEXT("real street duel countdown started"))) return;
		Press(EKeys::Gamepad_DPad_Right); Up(true); After(.11); return;
	}
	case 28:
		Up(false); After(); return;
	case 29:
	{
		if (Radio->GetTrackForQA() != 1 || Radio->IsPlayingForQA())
		{
			Require(false, TEXT("countdown ignores D-pad radio controls"));
			return;
		}
		TActorIterator<AMFRaceDirector> Director(GetWorld());
		if (Director && Director->GetPhase() == EMFRacePhase::Racing)
		{
			Require(true, TEXT("countdown ignored D-pad radio controls; real duel is racing"));
			Press(EKeys::Gamepad_DPad_Right); Up(true); After(.73);
		}
		return;
	}
	case 30:
		Up(false); After(); return;
	case 31:
	{
		TActorIterator<AMFRaceDirector> Director(GetWorld());
		if (Require(Director && Director->GetPhase() == EMFRacePhase::Racing && Radio->GetTrackForQA() == 1
			&& Private() && !Radio->IsPlayingForQA() && !Bike.IsTeleportMenuOpen() && Bike.HasEngineAudioForQA(),
			TEXT("active duel neither skips, retunes or teleports, engine still plays"))) Finish(true);
		return;
	}
	default: Finish(false); return;
	}
}
#endif
