#include "MFOpenWorldHUD.h"

#if !UE_BUILD_SHIPPING
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "InputKeyEventArgs.h"
#include "MFLocalRadioComponent.h"
#include "MFOpenWorldBike.h"
#include "Misc/Paths.h"

void AMFOpenWorldHUD::CheckLocalRadioQA(const AMFOpenWorldBike& Bike, const FString& Mode)
{
	const FString Saved = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	const FString Temp = FPaths::ConvertRelativePathToFull(FPlatformProcess::UserTempDir());
	static const bool bSandbox = FPaths::IsUnderDirectory(Saved, Temp) && Saved.Contains(TEXT("MF-Radio-QA-"))
		&& FPaths::FileExists(Saved / TEXT("GrenobleRadioQA.marker"));
	if (!bSandbox || RadioQAStep >= 99 || GetWorld()->GetRealTimeSeconds() < 7.f) return;
	if (Mode == TEXT("controller")) { CheckControllerRadioQA(Bike); return; }
	APlayerController* PC = GetOwningPlayerController();
	UMFLocalRadioComponent* Radio = Bike.GetRadioForQA();
	if (!PC || !Radio) return;
	const auto Hold = [PC](const FKey& Key, bool bDown)
	{
		PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, bDown ? IE_Pressed : IE_Released,
			bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	const auto Press = [&](const FKey& Key) { Hold(Key, true); Hold(Key, false); };
	const auto Finish = [&](bool bOk)
	{
		UE_LOG(LogTemp, Display, TEXT("Garage38 radio QA %s verdict: %s step=%d track=%d bytes=%lld"),
			*Mode, bOk ? TEXT("PASS") : TEXT("FAIL"), RadioQAStep, Radio->GetTrackForQA(), static_cast<long long>(Radio->GetConsumedForQA()));
		RadioQAStep = 99;
		FPlatformMisc::RequestExit(false);
	};
	const auto Check = [&](bool bOk, const TCHAR* Claim)
	{
		UE_LOG(LogTemp, Display, TEXT("Garage38 radio QA %s: %s %s"), *Mode, bOk ? TEXT("PASS") : TEXT("FAIL"), Claim);
		if (!bOk) Finish(false);
		return bOk;
	};
	const double Now = FPlatformTime::Seconds();
	if (Now < RadioQANext) return;
	if (RadioQADeadline > 0. && Now > RadioQADeadline) { Finish(false); return; }

	switch (RadioQAStep)
	{
	case 0:
		if (!Check(Radio->GetTrackForQA() == 0 && Radio->GetStationForQA() == TEXT("FerrailleEtNeurones")
			&& !Radio->IsPlayingForQA() && Bike.HasEngineAudioForQA(),
			TEXT("radio defaults off on Ferraille, engine audio is a distinct playing component"))) return;
		if (Mode != TEXT("missing") && !Check(Radio->GetStationCountForQA() == 2, TEXT("two local stations discovered"))) return;
		Press(EKeys::Y);
		RadioQADeadline = Now + 26.;
		RadioQAStep = 1;
		return;
	case 1:
		if (Mode == TEXT("missing") && Bike.GetRadioDisplayText().Contains(TEXT("Aucun morceau")))
		{
			if (Check(Radio->GetTrackForQA() == 0 && !Radio->IsPlayingForQA() && Bike.HasEngineAudioForQA(),
				TEXT("a missing album is explicit and never plays fallback music"))) Finish(true);
			return;
		}
		if (Radio->GetTrackForQA() != 1 || !Radio->IsPlayingForQA() || Radio->GetConsumedForQA() < 8192) return;
		Check(true, TEXT("Y starts track 01 and the native sound render path consumes PCM"));
		Press(EKeys::Y);
		RadioQAStep = 2;
		RadioQANext = Now + .22;
		return;
	case 2:
		if (!Check(Radio->IsPausedForQA() && Radio->GetTrackForQA() == 1 && Bike.HasEngineAudioForQA(),
			TEXT("Y pauses only the radio"))) return;
		RadioQABytes = Radio->GetConsumedForQA();
		RadioQAStep = 3;
		RadioQANext = Now + .35;
		return;
	case 3:
		if (!Check(Radio->GetTrackForQA() == 1 && Radio->IsPausedForQA() && RadioQABytes == Radio->GetConsumedForQA(),
			TEXT("paused position stays at the same PCM sample"))) return;
		Press(EKeys::Y);
		RadioQAStep = 4;
		return;
	case 4:
		if (Radio->GetTrackForQA() != 1 || !Radio->IsPlayingForQA() || Radio->GetConsumedForQA() <= RadioQABytes + 8192) return;
		Check(true, TEXT("Y resumes the same track from its paused position"));
		RadioQAStep = 5;
		return;
	case 5:
		if (Mode == TEXT("album"))
		{
			if (Radio->GetTrackForQA() == 1 && Radio->IsPlayingForQA() && Radio->GetConsumedForQA() >= 220500)
			{
				if (!Check(Bike.HasEngineAudioForQA(), TEXT("real Ferraille PCM streams across multiple reads without stopping engine audio"))) return;
				Press(EKeys::F7);
				RadioQAStep = 8;
			}
			return;
		}
		if (Radio->GetTrackForQA() == 2 && Radio->IsPlayingForQA())
		{
			Check(true, TEXT("local track 01 ends and advances to 02"));
			RadioQAStep = 6;
		}
		return;
	case 6:
		if (Radio->GetTrackForQA() == 11 && Radio->IsPlayingForQA())
		{
			Check(true, TEXT("unavailable and malformed tracks skipped, then 11 plays"));
			RadioQAStep = 7;
		}
		return;
	case 7:
		if (Radio->GetTrackForQA() == 1 && Radio->IsPlayingForQA())
		{
			if (!Check(Bike.HasEngineAudioForQA(), TEXT("track 11 wraps to 01 while the engine continues"))) return;
			Press(EKeys::F7);
			RadioQAStep = 8;
		}
		return;
	case 8:
		if (Radio->GetStationForQA() != (Mode == TEXT("album") ? TEXT("NossenV5") : TEXT("NossenFixture"))
			|| Radio->GetTrackForQA() != 1 || !Radio->IsPlayingForQA() || Radio->GetConsumedForQA() < 24576) return;
		if (!Check(Bike.HasEngineAudioForQA(), Mode == TEXT("album")
			? TEXT("F7 switches to real NOSSEN V5 and native audio consumes its distinct PCM")
			: TEXT("F7 retunes to a second station and reads its first local track"))) return;
		Press(EKeys::Y);
		RadioQAStep = 9;
		RadioQANext = Now + .22;
		return;
	case 9:
		if (!Check(Radio->IsPausedForQA(), TEXT("Y also pauses the second station"))) return;
		Press(EKeys::F7);
		RadioQAStep = 10;
		RadioQANext = Now + .22;
		return;
	case 10:
		if (!Check(!Radio->IsPlayingForQA() && Radio->GetTrackForQA() == 0 && Radio->GetStationForQA() == TEXT("FerrailleEtNeurones"),
			TEXT("F7 wraps station selection back to Ferraille without unmuting"))) return;
		Press(EKeys::F7);
		RadioQAStep = 11;
		RadioQANext = Now + .22;
		return;
	case 11:
		if (!Check(!Radio->IsPlayingForQA() && Radio->GetTrackForQA() == 0
			&& Radio->GetStationForQA() == (Mode == TEXT("album") ? TEXT("NossenV5") : TEXT("NossenFixture")),
			TEXT("F7 can tune the second station while silent"))) return;
		Press(EKeys::Y);
		RadioQAStep = 12;
		return;
	case 12:
		if (Radio->GetTrackForQA() == 1 && Radio->IsPlayingForQA() && Radio->GetConsumedForQA() >= 8192)
		{
			if (!Check(Bike.HasEngineAudioForQA(), TEXT("Y starts the newly selected station after retuning while muted"))) return;
			Press(EKeys::F7);
			RadioQAStep = 13;
		}
		return;
	case 13:
		if (Radio->GetStationForQA() != TEXT("FerrailleEtNeurones") || Radio->GetTrackForQA() != 1 || !Radio->IsPlayingForQA()) return;
		Hold(EKeys::Right, true);
		RadioQAStep = 14; RadioQANext = Now + .12;
		return;
	case 14:
		if (!Check(Radio->GetTrackForQA() == 1 && Bike.GetArrowSteerForQA() > .5f,
			TEXT("bare arrow still steers with radio on and does not skip"))) return;
		Hold(EKeys::Right, false);
		Hold(EKeys::LeftAlt, true);
		RadioQAStep = 15; RadioQANext = Now + .12;
		return;
	case 15:
		Press(EKeys::Right);
		RadioQAStep = 16; RadioQANext = Now + .16;
		return;
	case 16:
		if (!Check(Radio->GetTrackForQA() == 2 && FMath::IsNearlyZero(Bike.GetArrowSteerForQA()),
			TEXT("Alt+Right selects track 02 and never steers"))) return;
		Press(EKeys::Right);
		RadioQAStep = 17; RadioQANext = Now + .16;
		return;
	case 17:
		if (!Check(Radio->GetTrackForQA() == (Mode == TEXT("album") ? 3 : 11),
			Mode == TEXT("album") ? TEXT("Alt+Right selects real track 03")
				: TEXT("forward skip ignores malformed 03 and missing 04 through 10"))) return;
		Press(EKeys::Left);
		RadioQAStep = 18; RadioQANext = Now + .16;
		return;
	case 18:
		if (!Check(Radio->GetTrackForQA() == 2 && FMath::IsNearlyZero(Bike.GetArrowSteerForQA()),
			Mode == TEXT("album") ? TEXT("Alt+Left selects track 02 and never steers")
				: TEXT("backward skip ignores missing/malformed tracks without steering"))) return;
		Press(EKeys::Left);
		RadioQAStep = 19; RadioQANext = Now + .16;
		return;
	case 19:
		if (!Check(Radio->GetTrackForQA() == 1, TEXT("previous from 02 selects 01"))) return;
		Press(EKeys::Left);
		RadioQAStep = 20; RadioQANext = Now + .16;
		return;
	case 20:
		if (!Check(Radio->GetTrackForQA() == 11, TEXT("previous wraps from 01 to 11"))) return;
		Press(EKeys::Right);
		RadioQAStep = 21; RadioQANext = Now + .16;
		return;
	case 21:
		if (!Check(Radio->GetTrackForQA() == 1 && Radio->IsPlayingForQA(), TEXT("next wraps from 11 to 01"))) return;
		Press(EKeys::Y);
		RadioQAStep = 22; RadioQANext = Now + .16;
		return;
	case 22:
		if (!Check(Radio->IsPausedForQA(), TEXT("radio is silent before choosing another track"))) return;
		Press(EKeys::Right);
		RadioQAStep = 23; RadioQANext = Now + .16;
		return;
	case 23:
		if (!Check(Radio->GetTrackForQA() == 2 && !Radio->IsPlayingForQA(),
			TEXT("paused Alt+Right selects the track without playing it"))) return;
		Press(EKeys::Gamepad_FaceButton_Top);
		RadioQAStep = 24; RadioQANext = Now + .16;
		return;
	case 24:
		if (!Check(Bike.IsTeleportMenuOpen(), TEXT("real teleport selection menu opened"))) return;
		RadioQABytes = Bike.GetTeleportTab();
		Press(EKeys::Left);
		RadioQAStep = 25; RadioQANext = Now + .16;
		return;
	case 25:
		if (!Check(Bike.IsTeleportMenuOpen() && RadioQABytes != Bike.GetTeleportTab() && Radio->GetTrackForQA() == 2,
			TEXT("with a menu open Alt+Left still navigates the menu and not the song"))) return;
		Press(EKeys::Gamepad_FaceButton_Top);
		Hold(EKeys::LeftAlt, false);
		RadioQAStep = 26; RadioQANext = Now + .16;
		return;
	case 26:
		if (!Check(!Bike.IsTeleportMenuOpen() && !Radio->IsPlayingForQA(), TEXT("leaving the menu keeps the selected track silent"))) return;
		Press(EKeys::Y);
		RadioQAStep = 27;
		return;
	case 27:
		if (Radio->GetTrackForQA() == 2 && Radio->IsPlayingForQA() && Radio->GetConsumedForQA() >= 8192)
		{
			if (Check(Bike.HasEngineAudioForQA(), TEXT("Y plays the newly selected track and motor has remained independent"))) Finish(true);
		}
		return;
	default: Finish(false); return;
	}
}
#endif
