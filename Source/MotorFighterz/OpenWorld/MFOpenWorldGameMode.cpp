// MotorFighterz — game mode for the open-world city.

#include "MFOpenWorldGameMode.h"

#include "Engine/World.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/HUD.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"
#include "TimerManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MFCityGenerator.h"
#include "MFOpenWorldBike.h"
#include "MFOpenWorldHUD.h"
#include "MFRaceDirector.h"
#include "MFCityGarage.h"
#include "MFCityTraffic.h"

AMFOpenWorldGameMode::AMFOpenWorldGameMode()
{
	DefaultPawnClass = AMFOpenWorldBike::StaticClass();
	HUDClass = AMFOpenWorldHUD::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void AMFOpenWorldGameMode::StartPlay()
{
	// Spawned before Super so the bike finds its start point when it begins play.
	if (!TActorIterator<AMFCityGenerator>(GetWorld()))
	{
		GetWorld()->SpawnActor<AMFCityGenerator>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (TActorIterator<AMFCityGenerator> City(GetWorld()); City)
	{
		City->EnsureExpandedLayout();
	}
	// Meeting points for drag, sprint and circuit races (they read the city, so after it).
	if (!TActorIterator<AMFRaceDirector>(GetWorld()))
	{
		GetWorld()->SpawnActor<AMFRaceDirector>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (!TActorIterator<AMFCityGarage>(GetWorld()))
	{
		GetWorld()->SpawnActor<AMFCityGarage>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	const auto AddShop=[this](EMFCityShopKind Kind,FIntPoint Lot)
	{
		for(TActorIterator<AMFCityGarage> It(GetWorld());It;++It)
		{
			if(It->ShopKind==Kind) return;
		}
		AMFCityGarage* Shop=GetWorld()->SpawnActorDeferred<AMFCityGarage>(AMFCityGarage::StaticClass(),FTransform::Identity,
			this,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if(Shop)
		{
			Shop->ShopKind=Kind;
			Shop->CityLot=Lot;
			Shop->FinishSpawning(FTransform::Identity);
		}
	};
	if (TActorIterator<AMFCityGenerator> City(GetWorld()); City && City->BlocksX>=10 && City->BlocksY>=10)
	{
		AddShop(EMFCityShopKind::PartsShop,FIntPoint(7,1));
		AddShop(EMFCityShopKind::Dealer,FIntPoint(2,2));
	}
	// Colour-part concessions on their own lots in the outskirts: port, stunt park, hills.
	if (TActorIterator<AMFCityGenerator> City(GetWorld()); City)
	{
		TArray<FVector> Sites;
		City->GetDealerSites(Sites);
		for (int32 Index = 0; Index < Sites.Num(); ++Index)
		{
			const int32 Tier = Index + 1;
			bool bExists = false;
			for (TActorIterator<AMFCityGarage> It(GetWorld()); It && !bExists; ++It)
			{
				bExists = It->ShopKind == EMFCityShopKind::Concession && It->ConcessionTier == Tier;
			}
			if (bExists)
			{
				continue;
			}
			AMFCityGarage* Shop = GetWorld()->SpawnActorDeferred<AMFCityGarage>(AMFCityGarage::StaticClass(), FTransform::Identity,
				this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (Shop)
			{
				Shop->ShopKind = EMFCityShopKind::Concession;
				Shop->ConcessionTier = Tier;
				Shop->bUseSite = true;
				Shop->SiteM = Sites[Index];
				Shop->FinishSpawning(FTransform::Identity);
			}
		}
	}
	if (!TActorIterator<AMFCityTraffic>(GetWorld()))
	{
		GetWorld()->SpawnActor<AMFCityTraffic>(FVector::ZeroVector,FRotator::ZeroRotator);
	}
	Super::StartPlay();
	if (UGameplayStatics::ParseOption(OptionsString, TEXT("Look")) == TEXT("1"))
	{
		if (TActorIterator<AMFCityGenerator> City(GetWorld()); City)
		{
			City->ApplyNossenLook();
		}
		if (TActorIterator<AMFCityTraffic> Traffic(GetWorld()); Traffic)
		{
			Traffic->EnableNossenVehicleLights();
		}
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (AMFOpenWorldBike* Bike = Cast<AMFOpenWorldBike>(PC->GetPawn()))
			{
				if (UGameplayStatics::ParseOption(OptionsString, TEXT("Vivy")) == TEXT("1"))
				{
					Bike->EnableVivyRide();
				}
				else
				{
					Bike->EnableNossenVehicleLook();
				}
			}
		}
	}
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("NossenVivyHeroCapture")))
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (AMFOpenWorldBike* Bike = Cast<AMFOpenWorldBike>(PC->GetPawn()); Bike && Bike->IsVivyRide())
			{
				const FTransform Current = Bike->GetActorTransform();
				Bike->PlaceAt(FTransform(Current.Rotator() + FRotator(0.f,180.f,0.f), Current.GetLocation()));
			}
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("NossenVivyMotionQA")))
	{
		FTimerHandle MotionTimer;
		GetWorld()->GetTimerManager().SetTimer(MotionTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
			if (!Bike || !Bike->IsVivyRide()) return;
			const FVector Start = Bike->GetActorLocation();
			const TWeakObjectPtr<AMFOpenWorldBike> WeakBike(Bike);
			Bike->SetDebugInput(0.82f, 0.f, 0.f, false);
			FTimerHandle FinishTimer;
			GetWorld()->GetTimerManager().SetTimer(FinishTimer, FTimerDelegate::CreateWeakLambda(this, [WeakBike, Start]()
			{
				if (AMFOpenWorldBike* Rider = WeakBike.Get())
				{
					const double TravelM = FVector::Dist2D(Start, Rider->GetActorLocation()) / 100.0;
					const float Speed = Rider->GetSpeedKmh();
					Rider->ClearDebugInput();
					UE_LOG(LogTemp, Display, TEXT("NOSSEN Vivy motion QA: %.1f m, %.1f km/h, %s"),
						TravelM, Speed, (TravelM > 3.0 && Speed > 8.f && Rider->IsVivyRide()) ? TEXT("PASS") : TEXT("FAIL"));
				}
			}), 4.0f, false);
		}), 0.6f, false);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("NossenRemoteLightsCapture")))
	{
		// Lighting QA only: move a camera, not the player or any light.
		FTimerHandle RemotePhotoTimer;
		GetWorld()->GetTimerManager().SetTimer(RemotePhotoTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			TActorIterator<AMFCityGenerator> City(GetWorld());
			if (!Pawn || !City) return;
			const float Pitch = City->BlockSizeM + City->RoadWidthM;
			const FTransform Basis = City->GetActorTransform();
			const FVector Eye = Basis.TransformPosition(FVector(Pitch * 100.f, Pitch * 470.f, 315.f));
			const FVector Aim = Basis.TransformPosition(FVector(Pitch * 100.f, Pitch * 520.f, 115.f));
			if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Aim - Eye).Rotation()))
			{
				Camera->GetCameraComponent()->SetFieldOfView(74.f);
				PC->SetViewTarget(Camera);
				if (AHUD* HUD = PC->GetHUD()) HUD->bShowHUD = false;
				UE_LOG(LogTemp, Display, TEXT("NOSSEN remote lighting QA: camera %.0f m from unmoved rider"),
					FVector::Dist2D(Eye, Pawn->GetActorLocation()) / 100.0);
			}
		}), 4.0f, false);
	}
	const bool bRearPhoto = FParse::Param(FCommandLine::Get(), TEXT("NossenRearCapture"));
	if (bRearPhoto || FParse::Param(FCommandLine::Get(), TEXT("NossenFrontCapture")))
	{
		// Isolated rendering check: the normal launcher never takes control of the camera.
		FTimerHandle PhotoTimer;
		GetWorld()->GetTimerManager().SetTimer(PhotoTimer, FTimerDelegate::CreateWeakLambda(this, [this, bRearPhoto]()
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			APawn* Bike = PC ? PC->GetPawn() : nullptr;
			if (!Bike) return;
			const FVector Fwd = Bike->GetActorForwardVector();
			const FVector Side = Bike->GetActorRightVector();
			const FVector Eye = Bike->GetActorLocation() + Fwd * (bRearPhoto ? -410.f : 465.f) + Side * 235.f + FVector(0,0,130);
			const FVector Aim = Bike->GetActorLocation() + FVector(0,0,62);
			ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Aim - Eye).Rotation());
			if (Camera)
			{
				Camera->GetCameraComponent()->SetFieldOfView(57.f);
				PC->SetViewTarget(Camera);
				if (AHUD* HUD = PC->GetHUD()) HUD->bShowHUD = false;
			}
		}), 4.0f, false);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("NossenLookCapture")))
	{
		FTimerHandle CaptureTimer;
		GetWorld()->GetTimerManager().SetTimer(CaptureTimer, FTimerDelegate::CreateLambda([]()
		{
			FScreenshotRequest::RequestScreenshot(false);
		}), 8.0f, false);
	}
#endif
	if (UGameplayStatics::HasOption(OptionsString, TEXT("Echo")))
	{
		if (TActorIterator<AMFCityGenerator> City(GetWorld()); City && City->BlocksY >= 3)
		{
			EchoMission.Start(City->GetActorTransform(), City->BlockSizeM, City->RoadWidthM);
			SetActorTickEnabled(true);
			UE_LOG(LogTemp, Display, TEXT("NOSSEN Echo: prologue commissioned (%d stops)"), FMFEchoMission::StopCount);
		}
	}
}


void AMFOpenWorldGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	if (!Bike || !EchoMission.GetTarget()) return;
	bool bFreeRide = true;
	if (TActorIterator<AMFRaceDirector> Race(GetWorld()); Race)
	{
		bFreeRide = Race->GetPhase() == EMFRacePhase::Idle;
	}
	if (bFreeRide && EchoMission.IsClose(Bike->GetActorLocation()))
	{
		for (TActorIterator<AMFCityGarage> Shop(GetWorld()); Shop; ++Shop)
		{
			if (Shop->IsOpen()) { bFreeRide = false; break; }
		}
	}
	if (EchoMission.Update(Bike->GetActorLocation(), Bike->GetSpeedKmh(), DeltaSeconds, bFreeRide))
	{
		UE_LOG(LogTemp, Display, TEXT("NOSSEN Echo: cleared stop %d/%d"), EchoMission.GetStage(), FMFEchoMission::StopCount);
		if (EchoMission.IsComplete()) SetActorTickEnabled(false);
	}
}
