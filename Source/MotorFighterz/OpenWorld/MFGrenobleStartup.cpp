#include "MFGrenobleGameMode.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "MFDragRider.h"
#include "Engine/GameInstance.h"
#include "MFGarageSubsystem.h"
#include "MFOpenWorldBike.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

const TCHAR* AMFGrenobleGameMode::EntryProfileName(EEntryProfile Profile)
{
	switch (Profile)
	{
	case EEntryProfile::Libre: return TEXT("libre");
	case EEntryProfile::Histoire: return TEXT("histoire");
	case EEntryProfile::Fluide: return TEXT("fluide");
	default: return TEXT("menu");
	}
}

AMFGrenobleGameMode::EEntryProfile AMFGrenobleGameMode::ResolveEntryProfile() const
{
	const auto FromName = [](const FString& Name, EEntryProfile Fallback)
	{
		if (Name.Equals(TEXT("libre"), ESearchCase::IgnoreCase)) return EEntryProfile::Libre;
		if (Name.Equals(TEXT("histoire"), ESearchCase::IgnoreCase)) return EEntryProfile::Histoire;
		if (Name.Equals(TEXT("fluide"), ESearchCase::IgnoreCase)) return EEntryProfile::Fluide;
		if (Name.Equals(TEXT("menu"), ESearchCase::IgnoreCase)) return EEntryProfile::Menu;
		return Fallback;
	};
	const EEntryProfile Default = FromName(StartupProfile, EEntryProfile::Menu);
	const FString URLChoice = UGameplayStatics::ParseOption(OptionsString, TEXT("Garage38Profile"));
	if (!URLChoice.IsEmpty()) return FromName(URLChoice, Default);

	FString Switch;
	const TCHAR* CLI = FCommandLine::Get();
	if (FParse::Value(CLI, TEXT("Garage38Profile="), Switch)) return FromName(Switch, Default);
	// Old shortcuts and QA calls retain their behavior. A return to a track meeting point is not a new game.
	if (FParse::Param(CLI, TEXT("Garage38Story"))) return EEntryProfile::Histoire;
	if (!UGameplayStatics::ParseOption(OptionsString, TEXT("Spot")).IsEmpty()) return EEntryProfile::Libre;
#if !UE_BUILD_SHIPPING
	if (FParse::Param(CLI, TEXT("GrenobleCapture")))
	{
		FString Value;
		// Native entry QA deliberately uses the real project default instead of skipping the menu.
		if (!FParse::Value(CLI, TEXT("MotorFighterzEntryQA="), Value))
		{
			if (FParse::Value(CLI, TEXT("Garage38StoryQA="), Value)
				|| FParse::Value(CLI, TEXT("Garage38PilotPreview="), Value)
				|| FParse::Value(CLI, TEXT("Garage38MetaPortrait="), Value))
				return EEntryProfile::Histoire;
			return EEntryProfile::Libre;
		}
	}
#endif
	return Default;
}

bool AMFGrenobleGameMode::UsesMetaHumanPilots() const
{
	return !FParse::Param(FCommandLine::Get(), TEXT("Garage38ClassicRiders"))
		&& (bUseMetaHumanPilots || FParse::Param(FCommandLine::Get(), TEXT("Garage38MetaPilots")));
}

void AMFGrenobleGameMode::EnterCity(EEntryProfile Profile, AMFOpenWorldBike& Bike)
{
	if (Story != EGarage38::Boot || Profile == EEntryProfile::Menu) return;
	EntryProfile = Profile;
	if (Profile == EEntryProfile::Fluide)
	{
		if (IConsoleVariable* Screen = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
		{
			// A temporary tagged override vanishes when PIE ends, rather than rewriting the user's settings.
			FluideOverrideTag = FName(*FString::Printf(TEXT("MotorFighterzFluide_%p"), this));
			Screen->Set(FMath::Clamp(FluideScreenPercentage, 50.f, 100.f), ECVF_SetByTemp, FluideOverrideTag);
			UE_LOG(LogTemp, Display, TEXT("MotorFighterz Fluide: screen percentage %.1f"), Screen->GetFloat());
		}
	}

	UE_LOG(LogTemp, Display, TEXT("MotorFighterz native entry selected: %s PIE=%d MetaHumans=%d"),
		EntryProfileName(Profile), GetWorld()->WorldType == EWorldType::PIE, UsesMetaHumanPilots());
	if (Profile != EEntryProfile::Libre)
	{
		BeginGarage38(Bike);
		return;
	}

	Story = EGarage38::FreeRide;
	if (UGameplayStatics::ParseOption(OptionsString, TEXT("Look")) != TEXT("0"))
	{
		Bike.EnableNossenVehicleLook();
		if (UsesMetaHumanPilots())
		{
			const auto* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
			Bike.PreviewGaragePilot(Garage ? Garage->GetCurrentPilotId() : FName(TEXT("djeff-rei")));
		}
	}
	Bike.SetControlsLocked(false);
}

void AMFGrenobleGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (!FluideOverrideTag.IsNone())
	{
		if (IConsoleVariable* Screen = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
		{
			Screen->Unset(ECVF_SetByTemp, FluideOverrideTag);
			UE_LOG(LogTemp, Display, TEXT("MotorFighterz Fluide: released session-only screen percentage; now %.1f"), Screen->GetFloat());
		}
		FluideOverrideTag = NAME_None;
	}
	Super::EndPlay(EndPlayReason);
}

#if !UE_BUILD_SHIPPING
void AMFGrenobleGameMode::TickNativeEntryQA(AMFOpenWorldBike& Bike)
{
	static FString Scenario;
	static const bool bRun = FParse::Value(FCommandLine::Get(), TEXT("MotorFighterzEntryQA="), Scenario);
	const double Now = FPlatformTime::Seconds();
	if (!bRun || NativeEntryQAStep >= 3 || Now < NativeEntryQATime) return;
	if (!FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))) return;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return;
	const auto Press = [&](const FKey& Key)
	{
		for (EInputEvent E : {IE_Pressed, IE_Released})
			PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, E, E == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	if (NativeEntryQAStep == 0)
	{
		const bool bNative = Story == EGarage38::Boot && BootChoice == 1 && Bike.AreRaceControlsLocked()
			&& EntryProfile == EEntryProfile::Menu && GetWorld()->GetMapName().EndsWith(TEXT("Grenoble"));
		UE_LOG(LogTemp, Display, TEXT("MotorFighterz entry QA default menu: %s PIE=%d"), bNative ? TEXT("PASS") : TEXT("FAIL"),
			GetWorld()->WorldType == EWorldType::PIE);
		if (!bNative || Scenario.Equals(TEXT("menu"), ESearchCase::IgnoreCase)) { NativeEntryQAStep = 3; return; }
		if (Scenario.Equals(TEXT("fluide"), ESearchCase::IgnoreCase)) Press(EKeys::D);
		else if (Scenario.Equals(TEXT("libre"), ESearchCase::IgnoreCase)) Press(EKeys::Q);
		NativeEntryQATime = Now + .33;
		NativeEntryQAStep = 1;
		return;
	}
	if (NativeEntryQAStep == 1)
	{
		Press(EKeys::Enter);
		NativeEntryQATime = Now + .33;
		NativeEntryQAStep = 2;
		return;
	}
	if (Scenario.Equals(TEXT("libre"), ESearchCase::IgnoreCase))
	{
		const bool bOk = Story == EGarage38::FreeRide && !Bike.AreRaceControlsLocked() && UsesMetaHumanPilots();
		UE_LOG(LogTemp, Display, TEXT("MotorFighterz entry QA free ride: %s"), bOk ? TEXT("PASS") : TEXT("FAIL"));
	}
	else
	{
		if (Story == EGarage38::Intro) return;
		const bool bFluide = Scenario.Equals(TEXT("fluide"), ESearchCase::IgnoreCase);
		const IConsoleVariable* Screen = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
		const bool bProfile = EntryProfile == (bFluide ? EEntryProfile::Fluide : EEntryProfile::Histoire)
			&& (!bFluide || (Screen && FMath::IsNearlyEqual(Screen->GetFloat(), FluideScreenPercentage, .01f)));
		const bool bModels = Story == EGarage38::Pilot && Garage38Previews.Num() == 2
			&& Garage38Previews[0] && Garage38Previews[1]
			&& IsValid(Garage38Previews[0]->GetGarage38MetaPilot()) && IsValid(Garage38Previews[1]->GetGarage38MetaPilot());
		UE_LOG(LogTemp, Display, TEXT("MotorFighterz entry QA pilot gallery: %s profile=%s r.ScreenPercentage=%.1f models=%d PIE=%d"),
			bProfile && bModels ? TEXT("PASS") : TEXT("FAIL"), EntryProfileName(EntryProfile),
			Screen ? Screen->GetFloat() : 0.f, bModels, GetWorld()->WorldType == EWorldType::PIE);
	}
	NativeEntryQAStep = 3;
}
#endif
