#include "MFOpenWorldHUD.h"

#if !UE_BUILD_SHIPPING
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "InputKeyEventArgs.h"
#include "MFGrenobleMap.h"
#include "MFOpenWorldBike.h"
#include "Misc/Paths.h"

void AMFOpenWorldHUD::CheckDirectionalLiftQA(const AMFOpenWorldBike& ViewBike)
{
	const FString Saved = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	const FString Temp = FPaths::ConvertRelativePathToFull(FPlatformProcess::UserTempDir());
	static const bool bSandbox = FPaths::IsUnderDirectory(Saved, Temp) && Saved.Contains(TEXT("MF-Lift-QA-"))
		&& FPaths::FileExists(Saved / TEXT("GrenobleDirectionalLiftQA.marker"));
	if (!bSandbox || LiftQAPhase >= 99 || GetWorld()->GetRealTimeSeconds() < 7.f) return;
	APlayerController* PC = GetOwningPlayerController();
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	TActorIterator<AMFGrenobleMap> City(GetWorld());
	if (!Bike || Bike != &ViewBike || !City) return;

	enum class ECase { Plain, Wheel, Stop, Knee, Chair, Air, Reverse, Menu, KeyWheel, KeyStop, WheelRelease, StopRelease };
	struct FCase { const TCHAR* Name; float Gas; float Brake; float Y; float X; ECase Kind; };
	static const FCase Cases[] = {
		{TEXT("R2-only"), 1.f, 0.f, 0.f, 0.f, ECase::Plain},
		{TEXT("R2-stick-drift"), 1.f, 0.f, -.25f, 0.f, ECase::Plain},
		{TEXT("R2-stick-side"), 1.f, 0.f, -.45f, .9f, ECase::Plain},
		{TEXT("stick-down-no-gas"), 0.f, 0.f, -1.f, 0.f, ECase::Plain},
		{TEXT("R2-stick-down-without-R1"), 1.f, 0.f, -1.f, 0.f, ECase::Wheel},
		{TEXT("L2-only-hard-braking"), 0.f, 1.f, 0.f, 0.f, ECase::Plain},
		{TEXT("L2-stick-down"), 0.f, 1.f, -1.f, 0.f, ECase::Plain},
		{TEXT("light-L2-stick-up"), 0.f, .42f, 1.f, 0.f, ECase::Plain},
		{TEXT("L2-stick-up-without-R1"), 0.f, 1.f, 1.f, 0.f, ECase::Stop},
		{TEXT("R2-L2-conflict"), 1.f, 1.f, 1.f, 0.f, ECase::Plain},
		{TEXT("R1-knee-bar"), 1.f, 0.f, -1.f, 0.f, ECase::Knee},
		{TEXT("R1-highchair"), 1.f, 0.f, -1.f, 0.f, ECase::Chair},
		{TEXT("airborne-no-shortcut-or-air-trick"), 1.f, 0.f, -1.f, 0.f, ECase::Air},
		{TEXT("reverse-no-shortcut"), 1.f, 0.f, -1.f, 0.f, ECase::Reverse},
		{TEXT("teleport-menu-no-shortcut"), 1.f, 0.f, -1.f, 0.f, ECase::Menu},
		{TEXT("AZERTY-Z-K"), 0.f, 0.f, 0.f, 0.f, ECase::KeyWheel},
		{TEXT("keyboard-F-I"), 0.f, 0.f, 0.f, 0.f, ECase::KeyStop},
		{TEXT("centre-stick-lowers-wheelie"), 1.f, 0.f, -1.f, 0.f, ECase::WheelRelease},
		{TEXT("centre-stick-lowers-stoppie"), 0.f, 1.f, 1.f, 0.f, ECase::StopRelease},
	};
	const auto Key = [&](const FKey& K, bool bDown)
	{
		PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, K, bDown ? IE_Pressed : IE_Released,
			bDown ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	const auto Axis = [&](const FKey& K, float Value)
	{
		PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, K, Value, GetWorld()->GetDeltaSeconds(), 1, FPlatformTime::Cycles64()));
	};
	const auto Axes = [&](float G, float B, float Y, float X)
	{
		Axis(EKeys::Gamepad_RightTriggerAxis, G); Axis(EKeys::Gamepad_LeftTriggerAxis, B);
		Axis(EKeys::Gamepad_RightY, Y); Axis(EKeys::Gamepad_RightX, X);
	};
	constexpr int32 CaseCount = static_cast<int32>(UE_ARRAY_COUNT(Cases));
	if (LiftQACase >= CaseCount)
	{
		UE_LOG(LogTemp, Display, TEXT("Directional Lift QA verdict: %d/%d"), LiftQAPassed, CaseCount);
		LiftQAPhase = 99;
		FPlatformMisc::RequestExit(false);
		return;
	}
	const double Now = FPlatformTime::Seconds();
	const auto& C = Cases[LiftQACase];
	if (LiftQAPhase == 0)
	{
		if (LiftQACase == 0)
		{
			for (const auto& Place : City->GetPlaces())
				if (Place.Id == TEXT("la-verveine") && Bike->FindCityArrival(**City, Place, LiftQARoad)) break;
			if (LiftQARoad.GetLocation().IsNearlyZero())
			{
				if (GetWorld()->GetRealTimeSeconds() < 25.f) return;
				UE_LOG(LogTemp, Error, TEXT("Directional Lift QA no verified road fixture at la-verveine"));
				LiftQAPhase = 99;
				FPlatformMisc::RequestExit(false);
				return;
			}
			UE_LOG(LogTemp, Display, TEXT("Directional Lift QA on verified Grenoble ground, real PlayerController analog axes"));
		}
		FTransform Start = LiftQARoad;
		if (C.Kind == ECase::Reverse)
		{
			// Start within the already proven forward envelope so there is clear road behind us.
			FTransform Forward = LiftQARoad;
			Forward.AddToTranslation(Forward.GetRotation().GetForwardVector() * 250.);
			Bike->ProbeCityArrival(Forward, Start, nullptr, true);
		}
		Bike->PlaceAt(Start);
		Axes(0,0,0,0);
		LiftQAWheel = LiftQAStop = LiftQAMinKmh = 0.f;
		bLiftQAAir = bLiftQAPose = bLiftQAMenu = false;
		LiftQANext = Now + .22;
		LiftQAPhase = 1;
		return;
	}
	if (LiftQAPhase == 1)
	{
		Axes(0,0,0,0);
		if (Now < LiftQANext) return;
		if (C.Kind == ECase::Air)
		{
			FTransform High = LiftQARoad;
			High.AddToTranslation(FVector(0,0,600.));
			Bike->PlaceAt(High);
		}
		if (C.Kind == ECase::Reverse)
		{
			// Establish actual reverse through the stock gamepad binding, not a velocity seed.
			Key(EKeys::Gamepad_LeftShoulder, true);
			LiftQAPhase = 4;
			LiftQANext = Now + .42;
			return;
		}
		Bike->SetLiftTestSpeedForQA(13.f);
		if (C.Kind == ECase::KeyWheel) { Key(EKeys::Z, true); Key(EKeys::K, true); }
		if (C.Kind == ECase::KeyStop) { Key(EKeys::F, true); Key(EKeys::I, true); }
		if (C.Kind == ECase::Menu) { Key(EKeys::Gamepad_FaceButton_Top, true); Key(EKeys::Gamepad_FaceButton_Top, false); }
		// Avoid combining a neutral and real analog sample in the first tick of a case.
		LiftQANext = Now + .54;
		LiftQAPhase = 2;
		return;
	}
	LiftQAMinKmh = FMath::Min(LiftQAMinKmh, Bike->GetSpeedKmh());
	if (LiftQAPhase == 4)
	{
		Axes(0,0,C.Y,0);
		if (Now < LiftQANext) return;
		Key(EKeys::Gamepad_LeftShoulder, false);
		LiftQAPhase = 2;
		LiftQANext = Now + .54;
		return;
	}
	const EMFTrick Trick = Bike->GetTricks().GetTrick();
	const bool bFollow = C.Kind == ECase::Knee || C.Kind == ECase::Chair
		|| C.Kind == ECase::WheelRelease || C.Kind == ECase::StopRelease;
	LiftQAWheel = FMath::Max(LiftQAWheel, Bike->GetWheelieDeg());
	LiftQAStop = FMath::Max(LiftQAStop, Bike->GetStoppieDeg());
	bLiftQAAir |= Bike->IsAirborne();
	bLiftQAMenu |= Bike->IsTeleportMenuOpen();
	bLiftQAPose |= C.Kind == ECase::Knee ? Trick == EMFTrick::KneeBar
		: C.Kind == ECase::Chair ? Trick == EMFTrick::Highchair : FMFTrickSystem::IsAirTrick(Trick);
	if (Now < LiftQANext)
	{
		if (LiftQAPhase == 2) Axes(C.Gas,C.Brake,C.Y,C.X);
		else Axes(C.Gas,C.Brake,0.f,C.Kind == ECase::Knee ? 1.f : C.Kind == ECase::Chair ? -1.f : 0.f);
		return;
	}
	if (bFollow && LiftQAPhase == 2)
	{
		if (C.Kind == ECase::Knee || C.Kind == ECase::Chair) Key(EKeys::Gamepad_RightShoulder, true);
		LiftQAPhase = 3;
		LiftQANext = Now + .48;
		return;
	}
	const bool bWheel = C.Kind == ECase::Wheel || C.Kind == ECase::KeyWheel || C.Kind == ECase::Knee
		|| C.Kind == ECase::Chair || C.Kind == ECase::WheelRelease;
	const bool bStop = C.Kind == ECase::Stop || C.Kind == ECase::KeyStop || C.Kind == ECase::StopRelease;
	bool bPass = (bWheel ? LiftQAWheel > 18.f : LiftQAWheel < .4f) && (bStop ? LiftQAStop > 18.f : LiftQAStop < .4f);
	if (C.Kind == ECase::Knee || C.Kind == ECase::Chair) bPass &= bLiftQAPose;
	if (C.Kind == ECase::Air) bPass &= bLiftQAAir && !bLiftQAPose;
	if (C.Kind == ECase::Menu) bPass &= bLiftQAMenu;
	if (C.Kind == ECase::Reverse) bPass &= LiftQAMinKmh < -1.f;
	if (C.Kind == ECase::WheelRelease) bPass &= Bike->GetWheelieDeg() < 2.f;
	if (C.Kind == ECase::StopRelease) bPass &= Bike->GetStoppieDeg() < 2.f;
	if (C.Kind == ECase::Plain && C.Brake >= 1.f && C.Gas == 0.f) bPass &= Bike->GetSpeedKmh() < 37.f;

	LiftQAPassed += bPass ? 1 : 0;
	UE_LOG(LogTemp, Display, TEXT("Directional Lift QA %s: %s max front=%.2f rear=%.2f last front=%.2f rear=%.2f kmh=%.1f min-kmh=%.1f air=%d menu=%d pose=%d"),
		C.Name, bPass ? TEXT("PASS") : TEXT("FAIL"), LiftQAWheel, LiftQAStop, Bike->GetWheelieDeg(), Bike->GetStoppieDeg(),
		Bike->GetSpeedKmh(), LiftQAMinKmh, bLiftQAAir, bLiftQAMenu, bLiftQAPose);
	Axes(0,0,0,0);
	if (C.Kind == ECase::Knee || C.Kind == ECase::Chair) Key(EKeys::Gamepad_RightShoulder, false);
	if (C.Kind == ECase::KeyWheel) { Key(EKeys::Z, false); Key(EKeys::K, false); }
	if (C.Kind == ECase::KeyStop) { Key(EKeys::F, false); Key(EKeys::I, false); }
	if (C.Kind == ECase::Menu && Bike->IsTeleportMenuOpen())
	{
		Key(EKeys::Gamepad_FaceButton_Top, true); Key(EKeys::Gamepad_FaceButton_Top, false);
	}
	++LiftQACase;
	LiftQAPhase = 0;
}
#endif
