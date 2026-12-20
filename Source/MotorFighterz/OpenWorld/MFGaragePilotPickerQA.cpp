#include "MFOpenWorldHUD.h"

#if !UE_BUILD_SHIPPING
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "InputKeyEventArgs.h"
#include "MFBikeDefinition.h"
#include "MFCityGarage.h"
#include "MFGarageSubsystem.h"
#include "MFOpenWorldBike.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "UnrealClient.h"

void AMFOpenWorldHUD::CheckGaragePilotQA(const FString& Mode)
{
	const FString Saved = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	const FString Temp = FPaths::ConvertRelativePathToFull(FPlatformProcess::UserTempDir());
	// It is intentional that this test can write and reload a real save, but nothing runs in the normal profile.
	static const bool bSandbox = FPaths::IsUnderDirectory(Saved, Temp) && Saved.Contains(TEXT("MF-Pilot-Persist-QA-"))
		&& FPaths::FileExists(Saved / TEXT("Garage38PilotQA.marker")) && !FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"));
	if (!bSandbox || PilotQAStage >= 99 || GetWorld()->GetRealTimeSeconds() < 7.f || FPlatformTime::Seconds() < PilotQANext)
		return;
	APlayerController* PC = GetOwningPlayerController();
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	AMFCityGarage* Shop = nullptr;
	for (TActorIterator<AMFCityGarage> It(GetWorld()); It; ++It)
		if (It->PlaceId == TEXT("garage-38")) { Shop = *It; break; }
	if (!PC || !Bike || !Garage || !Shop) return;
	const auto Press = [&](const FKey& Key)
	{
		for (EInputEvent E : {IE_Pressed, IE_Released})
			PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, E, E == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	const FName Beta(TEXT("beta-rr-80")), Scooter(TEXT("booster-pre04-mint"));
	const FName Djeff(TEXT("djeff-rei")), Vivy(TEXT("vivy")), Kenzo(TEXT("kenzo"));
	const bool bRead = Mode == TEXT("read");
	const UMFBikeDefinition* Current = Garage->GetCurrentBike();
	const FName CurrentId = Current ? Current->BikeId : NAME_None;
	const auto Validate = [&](bool bOk, const TCHAR* Message)
	{
		UE_LOG(LogTemp, Display, TEXT("Garage38 Pilot QA %s stage %d: %s %s"), *Mode, PilotQAStage,
			bOk ? TEXT("PASS") : TEXT("FAIL"), Message);
		if (!bOk) PilotQAStage = 98;
		return bOk;
	};
	const auto NoCost = [&]()
	{
		return Garage->GetMoney() == PilotQACash && Garage->GetPartLevel(EMFPartCategory::Engine) == PilotQALevel;
	};
	const auto Mounted = [&](FName Pilot) { return Bike->GetGarage38MetaPilotForQA() != nullptr && Bike->GetMountedMetaHumanPilotIdForQA() == Pilot; };
	PilotQANext = FPlatformTime::Seconds() + .26;
	switch (PilotQAStage)
	{
	case 0:
		PilotQACash = Garage->GetMoney();
		PilotQALevel = Garage->GetPartLevel(EMFPartCategory::Engine);
		if (!Validate(bRead ? CurrentId == Scooter && Garage->GetBikePilotId(Beta) == Vivy && Garage->GetCurrentPilotId() == Kenzo && Mounted(Kenzo)
			: CurrentId == Beta && Garage->GetBikePilotId(Beta) == Djeff && Garage->GetBikePilotId(Scooter) == Djeff && Mounted(Djeff),
			bRead ? TEXT("real profile reload retained two distinct pilot choices") : TEXT("fresh bike defaults and mounted pilot"))) return;
		Bike->WarpTo(Shop->GetEntranceTransform(), false);
		PilotQAStage = 1;
		PilotQANext += .35;
		return;
	case 1:
		Press(EKeys::G);
		PilotQAStage = 2;
		return;
	case 2:
		if (!Validate(Shop->IsOpen() && Shop->CanPickPilot(), TEXT("opened real Garage 38 using G"))) return;
		if (bRead)
		{
			Press(EKeys::Gamepad_LeftShoulder);
			PilotQAStage = 14;
		}
		else
		{
			Press(EKeys::V);
			PilotQAStage = 3;
		}
		return;
	case 3:
		if (!Validate(Shop->IsPilotPickerOpen() && Shop->GetPilotSelection() == 0 && Garage->GetCurrentPilotId() == Djeff,
			TEXT("V opens the picker and keeps the original pilot"))) return;
		Press(EKeys::C); Press(EKeys::P); Press(EKeys::Tab);
		PilotQAStage = 4;
		return;
	case 4:
	{
		const auto Ids = UMFGarageSubsystem::GetGaragePilotIds();
		const FMFRiderWardrobe Wardrobe = Garage->GetCurrentRiderWardrobe();
		const bool bReady = Shop->IsPilotPickerOpen() && Shop->GetPilotSelection() == PilotQARosterIndex
			&& Garage->GetCurrentPilotId() == Djeff && Garage->GetCurrentPaintIndex() == 0
			&& Wardrobe.HelmetStyle == 0 && Wardrobe.JacketStyle == 0 && CurrentId == Beta && NoCost()
			&& Shop->IsPilotPreviewReady() && Ids.IsValidIndex(PilotQARosterIndex) && Mounted(Ids[PilotQARosterIndex]);
		const FString What = Ids.IsValidIndex(PilotQARosterIndex) ? Ids[PilotQARosterIndex].ToString() : TEXT("unknown index");
		if (!Validate(bReady, *(TEXT("real preview without purchase/paint/wardrobe/equip: ") + What))) return;
		++PilotQARosterIndex;
		++PilotQARosterPassed;
		if (PilotQARosterIndex == 2)
		{
			// Don't capture until the preview has had time to stream and the camera is fully presented.
			PilotQAStage = 40;
			PilotQANext = FPlatformTime::Seconds() + 2.4;
			return;
		}
		if (PilotQARosterIndex < Ids.Num()) Press(EKeys::Gamepad_DPad_Right);
		else { Press(EKeys::Gamepad_FaceButton_Right); PilotQAStage = 5; }
		return;
	}
	case 40:
		if (!Validate(Shop->IsPilotPickerOpen() && Shop->GetPilotSelection() == 1 && Mounted(Vivy),
			TEXT("settled Vivy preview remains mounted in modal"))) return;
		FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir()/TEXT("Garage38-PilotPicker.png"), true, false);
		PilotQANext = FPlatformTime::Seconds() + .48;
		PilotQAStage = 41;
		return;
	case 41:
		Press(EKeys::Gamepad_DPad_Right);
		PilotQAStage = 4;
		return;
	case 5:
		if (!Validate(Shop->IsOpen() && !Shop->IsPilotPickerOpen() && CurrentId == Beta
			&& Garage->GetCurrentPilotId() == Djeff && NoCost() && Mounted(Djeff), TEXT("Rond cancels preview and restores the original mount"))) return;
		Press(EKeys::Gamepad_FaceButton_Left);
		PilotQAStage = 6;
		return;
	case 6:
		if (!Validate(Shop->IsPilotPickerOpen(), TEXT("Carré opens picker"))) return;
		Press(EKeys::D);
		PilotQAStage = 7;
		return;
	case 7:
		if (!Validate(Shop->GetPilotSelection() == 1 && Shop->IsPilotPreviewReady(), TEXT("previewing Vivy on Beta"))) return;
		Press(EKeys::Gamepad_FaceButton_Bottom);
		PilotQAStage = 8;
		return;
	case 8:
		if (!Validate(!Shop->IsPilotPickerOpen() && Garage->GetBikePilotId(Beta) == Vivy && NoCost() && Mounted(Vivy),
			TEXT("Croix equipped Vivy on Beta, no part transaction"))) return;
		Press(EKeys::Tab);
		PilotQAStage = 9;
		return;
	case 9:
		if (!Validate(CurrentId == Scooter && Garage->GetCurrentPilotId() == Djeff && Mounted(Djeff),
			TEXT("Tab switches to distinct scooter with its own default"))) return;
		Press(EKeys::V);
		PilotQAStage = 10;
		return;
	case 10:
		if (!Validate(Shop->IsPilotPickerOpen() && Shop->GetPilotSelection() == 0, TEXT("scooter opens its own pilot selection"))) return;
		Press(EKeys::D);
		PilotQAStage = 11;
		return;
	case 11:
		Press(EKeys::D);
		PilotQAStage = 12;
		return;
	case 12:
		if (!Validate(Shop->GetPilotSelection() == 2 && Shop->IsPilotPreviewReady() && Mounted(Kenzo), TEXT("previewing Kenzo on scooter"))) return;
		Press(EKeys::Enter);
		PilotQAStage = 13;
		return;
	case 13:
		if (!Validate(!Shop->IsPilotPickerOpen() && CurrentId == Scooter && Garage->GetBikePilotId(Beta) == Vivy
			&& Garage->GetCurrentPilotId() == Kenzo && NoCost() && Mounted(Kenzo),
			TEXT("Enter equips Kenzo only on scooter; both saved, no cost"))) return;
		Press(EKeys::G);
		PilotQAStage = 17;
		return;
	case 14:
		if (!Validate(CurrentId == Beta && Garage->GetCurrentPilotId() == Vivy && Mounted(Vivy),
			TEXT("swapped back to Beta after real reload, mounted saved Vivy"))) return;
		PilotQALevel = Garage->GetPartLevel(Shop->GetSelectedPart());
		if (!Validate(Garage->GetNextUpgradeCost(Shop->GetSelectedPart()) <= Garage->GetMoney()
			&& Garage->GetNextUpgradeCost(Shop->GetSelectedPart()) > 0, TEXT("scratch profile can buy tested part"))) return;
		Press(EKeys::Enter);
		PilotQAStage = 15;
		return;
	case 15:
		if (!Validate(Garage->GetPartLevel(Shop->GetSelectedPart()) > PilotQALevel
			&& Garage->GetMoney() < PilotQACash && Garage->GetCurrentPilotId() == Vivy && Mounted(Vivy),
			TEXT("normal upgrade still keeps saved mounted pilot"))) return;
		Press(EKeys::G);
		PilotQAStage = 17;
		return;
	case 17:
		if (!Validate(!Shop->IsOpen() && Mounted(bRead ? Vivy : Kenzo),
			TEXT("garage close retains the equipped MetaHuman"))) return;
		UE_LOG(LogTemp, Display, TEXT("Garage38 Pilot QA summary %s: PASS roster=%d"), *Mode, PilotQARosterPassed);
		[[fallthrough]];
	case 98:
	{
		FTimerHandle ExitTimer;
		GetWorld()->GetTimerManager().SetTimer(ExitTimer, FTimerDelegate::CreateLambda([]() { FPlatformMisc::RequestExit(false); }), 1.f, false);
		PilotQAStage = 99;
		return;
	}
	default: return;
	}
}
#endif
