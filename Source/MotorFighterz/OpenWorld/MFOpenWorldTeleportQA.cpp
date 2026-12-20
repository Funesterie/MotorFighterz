#include "MFOpenWorldHUD.h"

#if !UE_BUILD_SHIPPING
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "MFGarageSubsystem.h"
#include "MFGrenobleGameMode.h"
#include "MFGrenobleMap.h"
#include "MFOpenWorldBike.h"
#include "MFRaceDirector.h"
#include "MFTaxiService.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

void AMFOpenWorldHUD::CheckTeleportArrivalQA(const FString& Mode)
{
	UWorld* World = GetWorld();
	const double Now = FPlatformTime::Seconds();
	if (World->GetRealTimeSeconds() < 9.f || Now < TeleportQANext || TeleportQAStep >= 98) return;
	APlayerController* PC = GetOwningPlayerController();
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	TActorIterator<AMFGrenobleMap> City(World);
	TActorIterator<AMFRaceDirector> Director(World);
	TActorIterator<AMFTaxiService> Taxi(World);
	const UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	const auto* Story = World->GetAuthGameMode<AMFGrenobleGameMode>();
	if (!Bike || !City || !Director || !Taxi || !Garage || !Story) return;
	const auto Press = [&](const FKey& Key)
	{
		for (EInputEvent Event : {IE_Pressed, IE_Released})
			PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, Event,
				Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	const bool bStory = Mode != TEXT("all");
	const bool bVivy = Mode == TEXT("vivy");
	const auto CorrectPilot = [&]() { return Bike->IsVivyRide() == bVivy && (!bStory || Story->Garage38HasVivy() == bVivy); };
	const TArray<FMFGrenoblePlace>& Places = City->GetPlaces();
	const bool bPad = bStory || (TeleportQAPosition % 2 == 1);
	const FKey Open = bPad ? EKeys::Gamepad_FaceButton_Top : EKeys::R;
	const FKey Confirm = bPad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter;
	const auto SelectPlace = [&](int32 Id)
	{
		return Places.IsValidIndex(Id) && Bike->SelectTeleportPlaceForQA(Id, Places[Id].Kind == EMFGrenoblePlaceKind::Station);
	};

	switch (TeleportQAStep)
	{
	case 0:
		if (bStory)
		{
			if (!Story->Garage38Racing() || Director->GetPhase() != EMFRacePhase::Racing) return;
			Press(EKeys::Gamepad_Special_Right);
			TeleportQAStep = 1;
			TeleportQANext = Now + .22;
		}
		else TeleportQAStep = 4;
		return;
	case 1:
	case 2:
		if (!Bike->IsCityPlanOpen()) { TeleportQAStep = 97; return; }
		Press(EKeys::Gamepad_FaceButton_Right);
		++TeleportQAStep;
		TeleportQANext = Now + .22;
		return;
	case 3:
		if (Story->Garage38Racing() || Story->Garage38Modal() || !CorrectPilot() || Director->GetPhase() != EMFRacePhase::Idle)
		{
			UE_LOG(LogTemp, Error, TEXT("Grenoble arrival QA %s: failed to enter actual story free ride"), *Mode);
			TeleportQAStep = 97;
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble arrival QA %s: actual story free ride, correct pilot and bike"), *Mode);
		TeleportQAStep = 4;
		return;
	case 4:
	{
		for (int32 I = 0; I < Places.Num(); ++I)
		{
			const FMFGrenoblePlace& Place = Places[I];
			if (Place.Kind != EMFGrenoblePlaceKind::Dealer && Place.Kind != EMFGrenoblePlaceKind::Garage
				&& Place.Kind != EMFGrenoblePlaceKind::Parts && Place.Kind != EMFGrenoblePlaceKind::Station) continue;
			if (bStory && Place.Id != TEXT("garage-38") && Place.Id != TEXT("kawasaki-altitudek") && Place.Id != TEXT("esso-vercors")) continue;
			TeleportQAPlaces.Add(I);
		}
		if (TeleportQAPlaces.IsEmpty()) { TeleportQAStep = 97; return; }
		// In the all-destinations run, hit a live per-instance street pole to prove the world query sees it.
		if (!bStory)
		{
			TArray<UInstancedStaticMeshComponent*> Instances;
			City->GetComponents(Instances);
			FTransform Approx;
			const FTransform Centre = City->GetSpawnTransform();
			for (const UInstancedStaticMeshComponent* Component : Instances)
			{
				if (!Component || Component->GetFName() != TEXT("GrenobleLampPoles")) continue;
				for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
				{
					if (!Component->GetInstanceTransform(I, Approx, true) || FVector::Dist2D(Centre.GetLocation(), Approx.GetLocation()) > 15000.) continue;
					const FVector PoleBase = Approx.TransformPosition(FVector(0, 0, Component->GetStaticMesh()->GetBoundingBox().Min.Z));
					const FVector PoleBody = PoleBase + FVector(0., 0., 65.);
					FHitResult Live;
					FCollisionQueryParams Query(SCENE_QUERY_STAT(MFTeleportQAPole), false, Bike);
					const FCollisionShape Hull = FCollisionShape::MakeBox(FVector(Bike->CollisionLengthM() * 100., 32., 50.));
					if (!World->SweepSingleByProfile(Live, PoleBody - FVector(400., 0, 0), PoleBody + FVector(400., 0, 0),
						FQuat::Identity, TEXT("Pawn"), Hull, Query) || Live.GetComponent() != Component) continue;
					FTransform Regardless;
					FString Why;
					for (const FVector& Direction : {FVector::ForwardVector, -FVector::ForwardVector, FVector::RightVector, -FVector::RightVector})
					{
						for (double Distance : {0., 250., 450.})
						{
							const FTransform IntoPole(Direction.Rotation(), PoleBase - Direction * Distance);
							if (Bike->ProbeCityArrival(IntoPole, Regardless, &Why) || !Why.Contains(TEXT("GrenobleLampPoles"))) continue;
							bTeleportQARealPole = true;
							UE_LOG(LogTemp, Display, TEXT("Grenoble arrival QA real pole body/exit: PASS instance=%d detail=%s"), I, *Why);
							break;
						}
						if (bTeleportQARealPole) break;
					}
					if (bTeleportQARealPole) break;
				}
			}
			if (!bTeleportQARealPole) UE_LOG(LogTemp, Error, TEXT("Grenoble arrival QA real pole body/exit: FAIL"));
		}
		TeleportQAStep = 10;
		return;
	}
	case 10:
		if (!TeleportQAPlaces.IsValidIndex(TeleportQAPosition))
		{
			TeleportQAStep = bStory ? 97 : 20;
			return;
		}
		Bike->ClearDebugInput();
		Press(Open);
		TeleportQAStep = 11;
		TeleportQANext = Now + .11;
		return;
	case 11:
	{
		const int32 Id = TeleportQAPlaces[TeleportQAPosition];
		const FMFGrenoblePlace& Place = Places[Id];
		const FTransform Nominal = City->GetRoadTransform(Place);
		FTransform Raw;
		FString Failure;
		const bool bRaw = Bike->ProbeCityArrival(Nominal, Raw, &Failure, true);
		bTeleportQAArrival = SelectPlace(Id) && Bike->FindCityArrival(**City, Place, TeleportQAExpected);
		if (bTeleportQAArrival && (!bRaw || FVector::Dist2D(Nominal.GetLocation(), TeleportQAExpected.GetLocation()) > 1.))
			++TeleportQAAdjusted;
		UE_LOG(LogTemp, Display, TEXT("Grenoble arrival QA probe %s bike=%.2fm raw=%s resolved=%d shift=%.2fm"),
			*Place.Id, Bike->CollisionLengthM() * 2.f, bRaw ? TEXT("clear") : *Failure, bTeleportQAArrival,
			bTeleportQAArrival ? FVector::Dist2D(Nominal.GetLocation(), TeleportQAExpected.GetLocation()) * .01 : 0.);
		Press(Confirm);
		TeleportQAStep = 12;
		TeleportQANext = Now + .12;
		return;
	}
	case 12:
	{
		TeleportQAStart = Bike->GetActorLocation();
		TeleportQAPeakKmh = 0.f;
		bTeleportQAArrival &= !Bike->IsTeleportMenuOpen() && !Bike->IsTeleportDestinationBlocked() && CorrectPilot()
			&& FVector::Dist2D(TeleportQAStart, TeleportQAExpected.GetLocation()) < 50. && FMath::Abs(Bike->GetSpeedKmh()) < .3f;
		if (bTeleportQAArrival) Bike->SetDebugInput(.34f, 0.f, 0.f, false);
		TeleportQAStep = 13;
		TeleportQATimeout = Now + 3.4;
		if (!bTeleportQAArrival && Bike->IsTeleportMenuOpen()) Press(Open);
		return;
	}
	case 13:
	{
		const float Speed = FMath::Abs(Bike->GetSpeedKmh());
		TeleportQAPeakKmh = FMath::Max(TeleportQAPeakKmh, Speed);
		const FVector Travel = Bike->GetActorLocation() - TeleportQAStart;
		const float ForwardM = Travel.Dot(TeleportQAExpected.GetRotation().GetForwardVector()) * .01f;
		const float LateralM = FMath::Abs(Travel.Dot(TeleportQAExpected.GetRotation().GetRightVector())) * .01f;
		const bool bClear = bTeleportQAArrival && ForwardM >= 4.f && LateralM < .55f && TeleportQAPeakKmh <= 19.f;
		if (bTeleportQAArrival && !bClear && Now < TeleportQATimeout)
		{
			Bike->SetDebugInput(Speed < 13.5f ? .34f : 0.f, 0.f, 0.f, false);
			return;
		}
		Bike->ClearDebugInput();
		TeleportQAPassed += bClear ? 1 : 0;
		const FMFGrenoblePlace& Place = Places[TeleportQAPlaces[TeleportQAPosition]];
		UE_LOG(LogTemp, Display, TEXT("Grenoble arrival QA drive %s %s: %s %.2fm ahead %.2fm lateral peak %.1fkm/h air=%d locked=%d fall=%d"),
			*Mode, *Place.Id, bClear ? TEXT("PASS") : TEXT("FAIL"), ForwardM, LateralM, TeleportQAPeakKmh,
			Bike->IsAirborne(), Bike->AreRaceControlsLocked(), Bike->IsKnockedDown());
		++TeleportQAPosition;
		TeleportQAStep = 10;
		TeleportQANext = Now + .06;
		return;
	}
	case 20:
	{
		// Block every permitted candidate at a destination, with a passenger aboard the bike elsewhere.
		Taxi->StartQAClient(true, TEXT("victor-hugo"));
		if (Taxi->GetPhase() != EMFTaxiPhase::Riding || !Bike->HasPassenger())
		{
			UE_LOG(LogTemp, Error, TEXT("Grenoble arrival QA blocked fare: no test passenger available"));
			TeleportQAStep = 97;
			return;
		}
		TeleportQACash = Garage->GetMoney();
		TeleportQAStart = Bike->GetActorLocation();
		const FVector At = City->GetRoadTransform(Places[TeleportQAPlaces[0]]).GetLocation();
		AActor* Block = World->SpawnActor<AActor>();
		UBoxComponent* Box = Block ? NewObject<UBoxComponent>(Block) : nullptr;
		if (!Box) { TeleportQAStep = 97; return; }
		Block->SetRootComponent(Box);
		Box->SetBoxExtent(FVector(3400., 3400., 350.));
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		Box->SetGenerateOverlapEvents(false);
		Box->RegisterComponent();
		Block->SetActorLocation(At + FVector(0., 0., 88.));
		TeleportQABlocker = Block;
		Press(Open);
		TeleportQAStep = 21;
		TeleportQANext = Now + .15;
		return;
	}
	case 21:
		if (!SelectPlace(TeleportQAPlaces[0])) { TeleportQAStep = 97; return; }
		Press(Confirm);
		TeleportQAStep = 22;
		TeleportQANext = Now + .20;
		return;
	case 22:
		bTeleportQABlocked = Bike->IsTeleportMenuOpen() && Bike->IsTeleportDestinationBlocked() && Bike->HasPassenger()
			&& Taxi->GetPhase() == EMFTaxiPhase::Riding && Garage->GetMoney() == TeleportQACash
			&& FVector::Dist2D(Bike->GetActorLocation(), TeleportQAStart) < 70.;
		UE_LOG(LogTemp, Display, TEXT("Grenoble arrival QA blocked fare: %s picker=%d message=%d aboard=%d"),
			bTeleportQABlocked ? TEXT("PASS") : TEXT("FAIL"), Bike->IsTeleportMenuOpen(), Bike->IsTeleportDestinationBlocked(), Bike->HasPassenger());
		if (TeleportQABlocker.IsValid()) TeleportQABlocker->Destroy();
		Press(Open);
		TeleportQAStep = 97;
		return;
	case 97:
	{
		const int32 Total = bStory ? 3 : 22;
		const bool bPass = TeleportQAPassed == Total && TeleportQAPlaces.Num() == Total
			&& (bStory ? CorrectPilot() : bTeleportQARealPole && bTeleportQABlocked);
		UE_LOG(LogTemp, Display, TEXT("Grenoble arrival QA summary %s: %s %d/%d adjusted=%d pole=%d blocked-fare=%d"),
			*Mode, bPass ? TEXT("PASS") : TEXT("FAIL"), TeleportQAPassed, Total,
			TeleportQAAdjusted, bTeleportQARealPole, bTeleportQABlocked);
		if (TeleportQABlocker.IsValid()) TeleportQABlocker->Destroy();
		FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir() / TEXT("Grenoble-Safe-Teleport.png"), false, false);
		FTimerHandle ExitTimer;
		World->GetTimerManager().SetTimer(ExitTimer, FTimerDelegate::CreateLambda([]() { FPlatformMisc::RequestExit(false); }), 1.0f, false);
		TeleportQAStep = 98;
		return;
	}
	default: return;
	}
}
#endif
