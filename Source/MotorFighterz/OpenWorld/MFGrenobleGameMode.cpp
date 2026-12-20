// MotorFighterz — free ride through the real Grenoble.

#include "MFGrenobleGameMode.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DynamicRHI.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "MFBusNetwork.h"
#include "MFCityGarage.h"
#include "MFDragRider.h"
#include "MFTrickSystem.h"
#include "MFGarageSubsystem.h"
#include "MFBikeDefinition.h"
#include "MFGrenobleMap.h"
#include "MFGrenobleTraffic.h"
#include "MFOpenWorldBike.h"
#include "MFOpenWorldHUD.h"
#include "MFPoliceChase.h"
#include "MFRaceDirector.h"
#include "MFStreetRacers.h"
#include "MFTaxiService.h"
#include "MFTramNetwork.h"

AMFGrenobleGameMode::AMFGrenobleGameMode()
{
	DefaultPawnClass = AMFOpenWorldBike::StaticClass();
	HUDClass = AMFOpenWorldHUD::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void AMFGrenobleGameMode::StartPlay()
{
	// Built before Super: the bike looks for its start point when it begins play.
	AMFGrenobleMap* Map = nullptr;
	if (TActorIterator<AMFGrenobleMap> It(GetWorld()); It)
	{
		Map = *It;
	}
	if (!Map)
	{
		Map = GetWorld()->SpawnActor<AMFGrenobleMap>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	const bool bReady = Map && Map->LoadMap();
	if (Map)
	{
		Map->ApplyGrenobleLook();
	}
	if (bReady && Map->LoadPlaces())
	{
		SpawnPlaces(*Map);
	}

	Super::StartPlay();
	if (!bReady)
	{
		return;
	}
	SpawnRaces(*Map);
	// The trams, lines A to E on their tracks, all the time. Without their file the city is ridden without them.
	if (AMFTramNetwork* Trams = GetWorld()->SpawnActor<AMFTramNetwork>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		if (!Trams->Setup(*Map))
		{
			Trams->Destroy();
		}
	}
	// The buses, the Chrono and Proximo lines on their routes with their stops. Without their file, no buses.
	if (AMFBusNetwork* Buses = GetWorld()->SpawnActor<AMFBusNetwork>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		if (!Buses->Setup(*Map))
		{
			Buses->Destroy();
		}
	}
	// The traffic: cars and motorbikes on the real streets round the rider, the two-wheelers parked along the pavements.
	// Without its file, empty streets.
	if (AMFGrenobleTraffic* Traffic = GetWorld()->SpawnActor<AMFGrenobleTraffic>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		if (!Traffic->Setup(*Map))
		{
			Traffic->Destroy();
		}
	}
	// ?Spot=<course id> after the map name (e.g. Spot=drag-rhin-et-danube): the ride starts at that meeting point.
	StartTransform = Map->GetSpawnTransform();
	const FString Spot = UGameplayStatics::ParseOption(OptionsString, TEXT("Spot"));
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && !Spot.IsEmpty())
	{
		if (Director->GetMeetingTransform(Spot, StartTransform))
		{
			UE_LOG(LogTemp, Display, TEXT("Grenoble: start at the meeting point %s"), *Spot);
		}
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (AMFOpenWorldBike* Bike = Cast<AMFOpenWorldBike>(PC->GetPawn()))
		{
			Bike->PlaceAt(StartTransform);
			// Wait for the road tiles before entering a profile or releasing the native startup menu.
			EntryProfile = ResolveEntryProfile();
			Story = EGarage38::Boot;
			Bike->SetControlsLocked(true);
			UE_LOG(LogTemp, Display, TEXT("MotorFighterz native entry: map=%s PIE=%d initial=%s MetaHumans=%d"),
				*GetWorld()->GetMapName(), GetWorld()->WorldType == EWorldType::PIE, EntryProfileName(EntryProfile), UsesMetaHumanPilots());
		}
	}
	SetActorTickEnabled(true);

#if !UE_BUILD_SHIPPING
	// Use a disposable save profile prepared by the QA launcher, never the main garage.
	if (FParse::Param(FCommandLine::Get(), TEXT("Garage38UpgradeQA"))
		&& FPaths::FileExists(FPaths::ProjectSavedDir() / TEXT("Garage38UpgradeQA.marker")))
	{
		auto UpgradeTimer = MakeShared<FTimerHandle>();
		GetWorld()->GetTimerManager().SetTimer(*UpgradeTimer, FTimerDelegate::CreateWeakLambda(this, [this, UpgradeTimer]()
		{
			if (Garage38Modal() || Garage38Racing() || Garage38HasVivy()) return;
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
			AActor* OldPilot = Bike ? Bike->GetGarage38MetaPilotForQA() : nullptr;
			if (!IsValid(OldPilot)) return;
			GetWorld()->GetTimerManager().ClearTimer(*UpgradeTimer);
			auto* Garage = GetGameInstance()->GetSubsystem<UMFGarageSubsystem>();
			for (TActorIterator<AMFCityGarage> Shop(GetWorld()); Shop; ++Shop)
			{
				if (Shop->PlaceId != TEXT("garage-38")) continue;
				Bike->WarpTo(Shop->GetEntranceTransform());
				const bool bPaint = Garage && Garage->SetCurrentPaint(1);
				if (bPaint) Bike->RefreshFromGarage();
				if (!Shop->TryOpen() || !Garage)
				{
					UE_LOG(LogTemp, Error, TEXT("Garage38 Upgrade QA: FAIL opening garage"));
					return;
				}
				const auto Part = Shop->GetSelectedPart();
				const int32 OldLevel = Garage->GetCurrentLoadout().GetLevel(Part);
				const int32 OldMoney = Garage->GetMoney();
				const int32 Paint = Garage->GetCurrentPaintIndex();
				Shop->ConfirmUpgrade();
				const int32 NewLevel = Garage->GetCurrentLoadout().GetLevel(Part);
				const bool bSameAfterBuy = OldPilot == Bike->GetGarage38MetaPilotForQA() && IsValid(OldPilot) && !OldPilot->IsHidden();
				const bool bPaid = Garage->GetMoney() < OldMoney;
				Shop->CloseGarage();
				const bool bSameAfterClose = OldPilot == Bike->GetGarage38MetaPilotForQA() && IsValid(OldPilot) && !OldPilot->IsHidden();
				const bool bPaintHeld = bPaint && Garage->GetCurrentPaintIndex() == Paint;
				const UMFBikeDefinition* Stunt = Garage->GetBikeDefinition(TEXT("mbk-stunt-38"));
				bool bFallback = false, bRemount = false;
				if (Stunt)
				{
					Bike->PreviewBike(*Stunt);
					bFallback = !IsValid(Bike->GetGarage38MetaPilotForQA());
					Bike->RefreshFromGarage();
					bRemount = IsValid(Bike->GetGarage38MetaPilotForQA()) && !Bike->GetGarage38MetaPilotForQA()->IsHidden();
				}
				const bool bPass = NewLevel == OldLevel + 1 && bPaid && bSameAfterBuy && bSameAfterClose
					&& bPaintHeld && bFallback && bRemount;
				UE_LOG(LogTemp, Display, TEXT("Garage38 Upgrade QA: %s level=%d->%d paid=%d same-pilot-on-buy=%d same-pilot-on-exit=%d paint=%d other-bike-fallback=%d original-bike-remount=%d"),
					bPass ? TEXT("PASS") : TEXT("FAIL"), OldLevel, NewLevel, bPaid, bSameAfterBuy, bSameAfterClose,
					bPaintHeld, bFallback, bRemount);
				return;
			}
			UE_LOG(LogTemp, Error, TEXT("Garage38 Upgrade QA: FAIL garage-38 not found"));
		}), 0.4f, true);
	}
	// Rendering checks, never used by the launcher. -GrenobleAerial moves a camera (not the rider) above the
	// city, looking at the Bastille; -GrenobleCapture saves a screenshot once the tiles have settled, then quits.
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleAerial")))
	{
		const TWeakObjectPtr<AMFGrenobleMap> WeakMap(Map);
		FTimerHandle AerialTimer;
		GetWorld()->GetTimerManager().SetTimer(AerialTimer, FTimerDelegate::CreateWeakLambda(this, [this, WeakMap]()
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			const AMFGrenobleMap* City = WeakMap.Get();
			if (!PC || !City) return;
			const FVector Eye = City->ToWorld(-650.0, -1250.0, 190.0);
			const FVector Aim = City->ToWorld(80.0, 1060.0, 215.0);
			if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Aim - Eye).Rotation()))
			{
				Camera->GetCameraComponent()->SetFieldOfView(70.f);
				PC->SetViewTarget(Camera);
				if (AHUD* HUD = PC->GetHUD()) HUD->bShowHUD = false;
			}
		}), 1.0f, false);
	}
	if (FParse::Param(FCommandLine::Get(),TEXT("GrenobleCapture"))
		&& FParse::Param(FCommandLine::Get(),TEXT("GrenobleTaxiMetaQA"))
		&& FPaths::ProjectSavedDir().Contains(TEXT("MF-Taxi-QA-"))
		&& FPaths::FileExists(FPaths::ProjectSavedDir()/TEXT("TaxiMetaQA.marker")))
	{
		FTimerHandle Test;
		GetWorld()->GetTimerManager().SetTimer(Test,FTimerDelegate::CreateWeakLambda(this,[this]()
		{
			if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Taxi) Taxi->RunMetaPassengerQA();
		}),7.f,false);
	}
	// -GrenobleShot=<place id>: the bike jumps to that place and a fixed camera looks at its stand from across the
	// street. -GrenobleShop=<place id>: the bike jumps there and opens the shop. -GrenobleTeleportMenu: the R / Triangle
	// menu, open. -GrenobleTaxiQA: a client at the stop nearest to the bike (=aboard: already on the back seat).
	// -GrenobleDeliveryQA: an order at the warehouse nearest to the bike (=aboard: loaded; =deliver: loaded, then taken
	// to the shop 12 s later; =donut, =donut-aboard, =donut-deliver: the same with Opération Donut).
	{
		const TWeakObjectPtr<AMFGrenobleMap> WeakMap(Map);
		FString ShotPlace, ShopPlace, TaxiMode, DeliveryMode;
		const bool bShot = FParse::Value(FCommandLine::Get(), TEXT("GrenobleShot="), ShotPlace);
		const bool bShop = FParse::Value(FCommandLine::Get(), TEXT("GrenobleShop="), ShopPlace);
		const bool bTaxi = FParse::Param(FCommandLine::Get(), TEXT("GrenobleTaxiQA")) || FParse::Value(FCommandLine::Get(), TEXT("GrenobleTaxiQA="), TaxiMode);
		const bool bDelivery = FParse::Param(FCommandLine::Get(), TEXT("GrenobleDeliveryQA"))
			|| FParse::Value(FCommandLine::Get(), TEXT("GrenobleDeliveryQA="), DeliveryMode);
		const bool bMenu = FParse::Param(FCommandLine::Get(), TEXT("GrenobleTeleportMenu"));
		const auto JumpTo = [this, WeakMap](const FString& Id) -> const FMFGrenoblePlace*
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			AMFOpenWorldBike* Rider = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
			const AMFGrenobleMap* City = WeakMap.Get();
			const FMFGrenoblePlace* Place = City ? City->FindPlace(Id) : nullptr;
			if (!Rider || !Place)
			{
				UE_LOG(LogTemp, Warning, TEXT("Grenoble QA: no place called %s"), *Id);
				return nullptr;
			}
			Rider->WarpTo(City->GetRoadTransform(*Place));
			return Place;
		};
		if (bShot || bShop || bTaxi || bDelivery || bMenu)
		{
			FTimerHandle QATimer;
			GetWorld()->GetTimerManager().SetTimer(QATimer, FTimerDelegate::CreateWeakLambda(this,
				[this, WeakMap, JumpTo, bShot, ShotPlace, bShop, ShopPlace, bTaxi, TaxiMode, bDelivery, DeliveryMode, bMenu]()
			{
				APlayerController* PC = GetWorld()->GetFirstPlayerController();
				AMFOpenWorldBike* Rider = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
				const AMFGrenobleMap* City = WeakMap.Get();
				if (!PC || !Rider || !City) return;
				if (bShot)
				{
					// A taxi stop or a warehouse is filmed without moving the bike: a client or an order waiting there would
					// be picked up at once.
					const FMFGrenoblePlace* Place = City->FindPlace(ShotPlace);
					Place = Place && (Place->Kind == EMFGrenoblePlaceKind::Taxi || Place->Kind == EMFGrenoblePlaceKind::Supplier) ? Place : JumpTo(ShotPlace);
					if (Place)
					{
						const FTransform Road = City->GetRoadTransform(*Place);
						FVector Eye = Road.GetLocation() - Road.GetRotation().GetForwardVector() * 1100.0
							- Road.GetRotation().GetRightVector() * 350.0 + FVector(0.0, 0.0, 320.0);
						const FVector Aim = City->GetStandTransform(*Place).GetLocation() + FVector(0.0, 0.0, 260.0);
						// Keep the camera out of the buildings: in front of the first wall between it and the stand.
						FHitResult Wall;
						if (GetWorld()->LineTraceSingleByChannel(Wall, Aim, Eye, ECC_Visibility, FCollisionQueryParams(TEXT("GrenobleShot"), false, Rider)))
						{
							Eye = Wall.Location + (Aim - Eye).GetSafeNormal() * 60.0;
						}
						if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Aim - Eye).Rotation()))
						{
							Camera->GetCameraComponent()->SetFieldOfView(60.f);
							PC->SetViewTarget(Camera);
						}
					}
				}
				if (bShop && JumpTo(ShopPlace))
				{
					FTimerHandle OpenTimer;
					GetWorld()->GetTimerManager().SetTimer(OpenTimer, FTimerDelegate::CreateWeakLambda(this, [this, ShopPlace]()
					{
						for (TActorIterator<AMFCityGarage> Shop(GetWorld()); Shop; ++Shop)
						{
							if (Shop->PlaceId == ShopPlace)
							{
								const bool bOpen = Shop->TryOpen();
								UE_LOG(LogTemp, Display, TEXT("Grenoble QA: %s %s"), *Shop->GetShopName(), bOpen ? TEXT("open") : TEXT("did not open"));
								FString Preview;
								if (bOpen && FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
									&& FParse::Value(FCommandLine::Get(), TEXT("GrenobleDealerPreview="), Preview))
								{
									const auto* Garage = GetGameInstance()->GetSubsystem<UMFGarageSubsystem>();
									const UMFBikeDefinition* Current = Garage ? Garage->GetCurrentBike() : nullptr;
									const int32 Money = Garage ? Garage->GetMoney() : -1;
									for (int32 I = 0; I < 12 && Shop->GetBrowsedBike()
										&& Shop->GetBrowsedBike()->BikeId != FName(*Preview); ++I)
									{
										Shop->NavigateBike(1);
									}
									const bool bViewed = Shop->GetBrowsedBike() && Shop->GetBrowsedBike()->BikeId == FName(*Preview);
									const bool bNoPurchase = Garage && Current == Garage->GetCurrentBike() && Money == Garage->GetMoney();
									UE_LOG(LogTemp, Display, TEXT("Grenoble dealer visual QA: %s %s no-purchase=%d"),
										bViewed && bNoPurchase ? TEXT("PASS") : TEXT("FAIL"), *Preview, bNoPurchase);
								}
							}
						}
					}), 2.0f, false);
				}
				if (bTaxi)
				{
					if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Taxi)
					{
						Taxi->StartQAClient(TaxiMode == TEXT("aboard"), TaxiMode == TEXT("aboard") ? FString() : TaxiMode);
					}
				}
				if (bDelivery)
				{
					if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Taxi)
					{
						const bool bDeliver = DeliveryMode.EndsWith(TEXT("deliver"));
						Taxi->StartQAOrder(DeliveryMode.StartsWith(TEXT("donut")) ? EMFTaxiJob::Police : EMFTaxiJob::Delivery,
							bDeliver || DeliveryMode.EndsWith(TEXT("aboard")));
						if (bDeliver)
						{
							FTimerHandle DeliverTimer;
							GetWorld()->GetTimerManager().SetTimer(DeliverTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
							{
								if (TActorIterator<AMFTaxiService> Service(GetWorld()); Service)
								{
									Service->DeliverForQA();
								}
							}), 12.0f, false);
						}
					}
				}
				if (bMenu)
				{
					Rider->ShowTeleportMenu();
				}
			}), 3.0f, false);
		}
	}
	// An in-memory garage transaction in the disposable capture profile.
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Param(FCommandLine::Get(), TEXT("GrenobleDealerUpgradeQA")))
	{
		FTimerHandle UpgradeKitTimer;
		GetWorld()->GetTimerManager().SetTimer(UpgradeKitTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
			UMFGarageSubsystem* Garage = GetGameInstance()->GetSubsystem<UMFGarageSubsystem>();
			if (!Bike || !Garage) return;
			const FName Model(TEXT("ducati-hypermotard-698"));
			Garage->ReportTaxiFare(25000, 0, TEXT("QA"), TEXT("QA"));
			const bool bBought = Garage->OwnsBike(Model) || Garage->BuyBike(Model);
			const bool bSelected = bBought && Garage->SelectBike(Model) && Garage->SetCurrentPaint(1);
			if (!bSelected)
			{
				UE_LOG(LogTemp, Error, TEXT("Grenoble dealer upgrade QA: FAIL test fixture"));
				return;
			}
			Bike->RefreshFromGarage();
			const bool bBefore = Bike->GetBikeVisualIdentityForQA() == Model;
			for (TActorIterator<AMFCityGarage> Shop(GetWorld()); Shop; ++Shop)
			{
				if (Shop->PlaceId != TEXT("garage-38")) continue;
				Bike->WarpTo(Shop->GetEntranceTransform());
				if (!Shop->TryOpen()) break;
				const auto Part = Shop->GetSelectedPart();
				const int32 Level = Garage->GetCurrentLoadout().GetLevel(Part);
				const float Torque = Garage->GetCurrentStats().PeakTorqueNm;
				Shop->ConfirmUpgrade();
				const bool bDifferentStats = Garage->GetCurrentLoadout().GetLevel(Part) == Level + 1
					&& Garage->GetCurrentStats().PeakTorqueNm > Torque;
				const bool bAfter = Bike->GetBikeVisualIdentityForQA() == Model;
				Shop->CloseGarage();
				const bool bAfterClose = Bike->GetBikeVisualIdentityForQA() == Model;
				const bool bReopened = Shop->TryOpen();
				if (bReopened) Shop->CloseGarage();
				const bool bAfterReopen = bReopened && Bike->GetBikeVisualIdentityForQA() == Model;
				const bool bPaint = Garage->GetCurrentPaintIndex() == 1;
				UE_LOG(LogTemp, Display, TEXT("Grenoble dealer upgrade QA: %s same-kit=%d/%d/%d/%d new-stats=%d paint=%d"),
					bBefore && bAfter && bAfterClose && bAfterReopen && bDifferentStats && bPaint ? TEXT("PASS") : TEXT("FAIL"),
					bBefore, bAfter, bAfterClose, bAfterReopen, bDifferentStats, bPaint);
				return;
			}
			UE_LOG(LogTemp, Error, TEXT("Grenoble dealer upgrade QA: FAIL garage not open"));
		}), 4.0f, false);
	}
	// Exercise all stock definitions, including the third model not parked outside the shop.
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Param(FCommandLine::Get(), TEXT("GrenobleDealerKitsQA")))
	{
		const UGameInstance* GI = GetGameInstance();
		const UMFGarageSubsystem* Garage = GI ? GI->GetSubsystem<UMFGarageSubsystem>() : nullptr;
		AMFDragRider* Probe = Garage ? GetWorld()->SpawnActor<AMFDragRider>() : nullptr;
		if (Probe)
		{
			Probe->SetActorHiddenInGame(true);
			Probe->SetActorEnableCollision(false);
			const FName Brands[] = { TEXT("Yamaha"), TEXT("Suzuki"), TEXT("Honda"), TEXT("Kawasaki"),
				TEXT("KTM"), TEXT("Ducati"), TEXT("Triumph"), TEXT("BMW Motorrad") };
			int32 Models = 0, Passed = 0;
			for (FName Brand : Brands)
			{
				for (const UMFBikeDefinition* Bike : Garage->GetBrandBikes(Brand))
				{
					if (!Bike || Bike->Price <= 0) continue;
					++Models;
					Probe->ApplyLook(Bike->Look);
					Probe->SetBodyPaintColor(Bike->BrandPaint > 0, UMFGarageSubsystem::PaintColor(Bike->BrandPaint));
					Probe->SetBikeVisualIdentity(Bike->BikeId);
					const bool bMade = Probe->GetBikeVisualIdentity() == Bike->BikeId;
					Passed += bMade ? 1 : 0;
					UE_LOG(LogTemp, Display, TEXT("Grenoble dealer kits QA %s: %s"), *Bike->BikeId.ToString(),
						bMade ? TEXT("PASS") : TEXT("FAIL"));
				}
			}
			Probe->Destroy();
			UE_LOG(LogTemp, Display, TEXT("Grenoble dealer kits QA: %d/%d"), Passed, Models);
		}
	}
	// Pair every selectable pilot with each authored garage chassis in the real running world.
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Param(FCommandLine::Get(), TEXT("GrenoblePilotMatrixQA")))
	{
		const UGameInstance* GI = GetGameInstance();
		const UMFGarageSubsystem* Garage = GI ? GI->GetSubsystem<UMFGarageSubsystem>() : nullptr;
		AMFDragRider* Probe = Garage ? GetWorld()->SpawnActor<AMFDragRider>() : nullptr;
		const FName Chassis[] = { TEXT("beta-rr-80"), TEXT("mbk-stunt-38"), TEXT("booster-pre04-mint"),
			TEXT("booster-pre04-pearl"), TEXT("booster-post04-orange"), TEXT("suzuki-rm-1991") };
		int32 Passed = 0;
		if (Probe)
		{
			Probe->SetActorHiddenInGame(true);
			Probe->SetActorEnableCollision(false);
			for (FName BikeId : Chassis)
			{
				if (const UMFBikeDefinition* Bike = Garage->GetBikeDefinition(BikeId))
				{
					Probe->ApplyLook(Bike->Look);
					for (FName PilotId : UMFGarageSubsystem::GetGaragePilotIds())
					{
						const bool bMounted = Probe->TryGaragePilot(PilotId)
							&& IsValid(Probe->GetGarage38MetaPilot()) && Probe->GetStreetPilotId() == PilotId;
						Passed += bMounted ? 1 : 0;
						if (bMounted && FParse::Param(FCommandLine::Get(), TEXT("GrenobleStuntPoseQA")))
						{
							for (int32 P=1; P<=int32(EMFRiderPose::ReverseSeat); ++P)
								Probe->SetTrickPose(static_cast<EMFRiderPose>(P));
							Probe->SetTrickPose(EMFRiderPose::Ride);
						}
						UE_LOG(LogTemp, Display, TEXT("Grenoble pilot matrix QA: %s %s %s"),
							*BikeId.ToString(), *PilotId.ToString(), bMounted ? TEXT("PASS") : TEXT("FAIL"));
					}
				}
			}
			Probe->Destroy();
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble pilot matrix QA summary: %d/48"), Passed);
		FMFTrickSystem Reverse;
		FMFTrickInput Chord;
		Chord.SpeedMps = 12.f;
		Chord.bModifier = true;
		Chord.bReverseSeatChord = true;
		Chord.StickY = 1.f;
		Reverse.Step(Chord, .15f);
		const bool bReverse = Reverse.GetPose() == EMFRiderPose::ReverseSeat && !Reverse.HoldsWheelie();
		Chord.bReverseSeatChord = false;
		Reverse.Step(Chord, .15f);
		const bool bRelease = Reverse.GetPose() == EMFRiderPose::Ride;
		Chord.bReverseSeatChord = true;
		Chord.SpeedMps = 0.f;
		Reverse.Step(Chord, .15f);
		const bool bStopped = Reverse.GetPose() == EMFRiderPose::Ride;
		Chord.StickY = 0.f;
		Chord.SpeedMps = 12.f;
		Chord.bAirborne = true;
		Reverse.Step(Chord, .15f);
		const bool bAir = Reverse.GetPose() == EMFRiderPose::Ride;
		UE_LOG(LogTemp, Display, TEXT("Grenoble reverse seat chord: %s"), bReverse && bRelease && bStopped && bAir ? TEXT("PASS") : TEXT("FAIL"));

	}

	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Param(FCommandLine::Get(), TEXT("GrenobleReverseInputQA")))
	{
		const FString Saved=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
		if (Saved.Contains(TEXT("MF-Reverse-QA-")) && FPaths::FileExists(Saved / TEXT("ReverseInputQA.marker")))
		{
			struct FCheck { int32 Case=0; int32 Frame=0; int32 Passed=0; bool bSeen=false; bool bTrick=false; float MaxKmh=0; FTransform Road; };
			const auto State=MakeShared<FCheck>();
			const auto Run=MakeShared<FTimerHandle>();
			GetWorld()->GetTimerManager().SetTimer(*Run, FTimerDelegate::CreateWeakLambda(this,[this,State,Run]()
			{
				APlayerController* PC=GetWorld()->GetFirstPlayerController();
				AMFOpenWorldBike* Bike=PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
				TActorIterator<AMFGrenobleMap> City(GetWorld());
				if (!Bike || !City) return;
				const auto Key=[&](const FKey& K,bool bDown)
				{
					PC->InputKey(FInputKeyEventArgs(nullptr,INPUTDEVICEID_NONE,K,bDown?IE_Pressed:IE_Released,bDown?1.f:0.f,false,FPlatformTime::Cycles64()));
				};
				const auto Axis=[&](const FKey& K,float V)
				{
					PC->InputKey(FInputKeyEventArgs(nullptr,INPUTDEVICEID_NONE,K,V,GetWorld()->GetDeltaSeconds(),1,FPlatformTime::Cycles64()));
				};
				const auto FacingBack=[&]() {
					if (AActor* Pilot=Bike->GetGarage38MetaPilotForQA())
					{
						TInlineComponentArray<USkeletalMeshComponent*> Meshes(Pilot);
						for (const USkeletalMeshComponent* M : Meshes)
						{
							if (M->GetBoneIndex(TEXT("upperarm_l")) == INDEX_NONE || M->GetBoneIndex(TEXT("upperarm_r")) == INDEX_NONE) continue;
							const FVector Shoulder=M->GetSocketLocation(TEXT("upperarm_l"))-M->GetSocketLocation(TEXT("upperarm_r"));
							return FVector::DotProduct(Shoulder.GetSafeNormal(),Bike->GetActorRightVector())>.55;
						}
					}
					return false;
				};
				const int32 N=State->Case;
				const bool bAnalog=N==0 || N==1 || N==2 || N==3;
				const bool bDigital=N==4;
				const bool bKeyboard=N==5;
				const bool bExpect=N!=3;
				if (State->Frame==0)
				{
					if (N==0) for (const auto& Place : City->GetPlaces())
						if (Place.Id==TEXT("la-verveine") && Bike->FindCityArrival(**City, Place, State->Road)) break;
					if (State->Road.GetLocation().IsNearlyZero()){UE_LOG(LogTemp,Error,TEXT("Reverse Input QA road absent")); GetWorld()->GetTimerManager().ClearTimer(*Run); return;}
					if (N<=1)
					{
						const UMFGarageSubsystem* Garage=GetGameInstance()->GetSubsystem<UMFGarageSubsystem>();
						const UMFBikeDefinition* Booster=Garage ? Garage->GetBikeDefinition(N==1?TEXT("booster-pre04-mint"):TEXT("suzuki-rm-1991")) : nullptr;
						if (!Booster){UE_LOG(LogTemp, Error, TEXT("Reverse Input QA Booster missing"));GetWorld()->GetTimerManager().ClearTimer(*Run);return;}
						Bike->PreviewBike(*Booster);
						if(!Bike->PreviewGaragePilot(TEXT("djeff-rei"))){UE_LOG(LogTemp, Error, TEXT("Reverse Input QA Booster rider missing"));GetWorld()->GetTimerManager().ClearTimer(*Run);return;}
					}
					if (N==2 && (!Bike->EnableVivyRide() || !Bike->TryGarage38MetaPilot(true)))
					{
						UE_LOG(LogTemp, Error, TEXT("Reverse Input QA Vivy story mount failed"));
						GetWorld()->GetTimerManager().ClearTimer(*Run); return;
					}
					Bike->PlaceAt(State->Road);
					// Seed only the initial speed; all control events below use the real input path.
					if (N!=1) Bike->SetLiftTestSpeedForQA(N==2?2.7f:8.0f); // case 1 really starts at rest
					State->bSeen=false; State->bTrick=false; State->MaxKmh=0;
				}
				if (State->Frame==1)
				{
					if (N!=3 && !bKeyboard) Key(EKeys::Gamepad_RightShoulder,true);
					if (bDigital) { Key(EKeys::Gamepad_LeftTrigger,true); Key(EKeys::Gamepad_RightTrigger,true); }
					if (bKeyboard) { Key(EKeys::T,true); Key(EKeys::Z,true); Key(EKeys::F,true); }
				}
				const int32 ReleaseFrame=N==1?115:52;
				if (State->Frame>=2 && State->Frame<ReleaseFrame)
				{
					if (bAnalog) { Axis(EKeys::Gamepad_RightTriggerAxis,N==1?(State->Frame<7?0.f:.65f):.50f); Axis(EKeys::Gamepad_LeftTriggerAxis,.50f); }
					State->bTrick |= Bike->GetTricks().GetTrick()==EMFTrick::ReverseSeat;
					State->MaxKmh=FMath::Max(State->MaxKmh,Bike->GetSpeedKmh());
					if (Bike->GetTricks().GetTrick()==EMFTrick::ReverseSeat && FacingBack()) State->bSeen=true;
				}
				if (State->Frame==ReleaseFrame)
				{
					Key(EKeys::Gamepad_RightShoulder,false);
					if (bDigital) { Key(EKeys::Gamepad_LeftTrigger,false); Key(EKeys::Gamepad_RightTrigger,false); }
					if (bKeyboard) { Key(EKeys::T,false); Key(EKeys::Z,false); Key(EKeys::F,false); }
					Axis(EKeys::Gamepad_RightTriggerAxis,0); Axis(EKeys::Gamepad_LeftTriggerAxis,0);
				}
				if (++State->Frame < ReleaseFrame+17) return;
				const bool bReturned=Bike->GetTricks().GetTrick()!=EMFTrick::ReverseSeat && !FacingBack();
				const bool bPass=State->bSeen==bExpect && bReturned;
				State->Passed+=bPass;
				UE_LOG(LogTemp,Display,TEXT("Reverse Input QA case %d: %s command=%d visual=%d release=%d vivy=%d peak=%.1f"),N,bPass?TEXT("PASS"):TEXT("FAIL"),State->bTrick,State->bSeen,bReturned,Bike->IsVivyRide(),State->MaxKmh);
				State->Frame=0;
				if (++State->Case==6)
				{
					UE_LOG(LogTemp,Display,TEXT("Reverse Input QA verdict: %d/6"),State->Passed);
					GetWorld()->GetTimerManager().ClearTimer(*Run);
					FPlatformMisc::RequestExit(false);
				}
			}), .025f, true, 6.f);
		}
	}
	// Verify the live named riders and their duel copies. Only in capture mode (never writes a save).
	FString CastShot;
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Value(FCommandLine::Get(), TEXT("GrenobleCastQA="), CastShot))
	{
		FTimerHandle CastTimer;
		GetWorld()->GetTimerManager().SetTimer(CastTimer, FTimerDelegate::CreateWeakLambda(this, [this, CastShot]()
		{
			TActorIterator<AMFStreetRacers> Street(GetWorld());
			TActorIterator<AMFRaceDirector> Director(GetWorld());
			APlayerController* PC = GetWorld()->GetFirstPlayerController();
			if (!Street || !Director || !PC) return;
			const FName Names[] = { TEXT("kenzo"), TEXT("mila"), TEXT("sacha"), TEXT("nours"), TEXT("lina"), TEXT("tibo") };
			const bool bExpectMeta = !FParse::Param(FCommandLine::Get(), TEXT("GrenobleClassicRiders"));
			int32 CorrectPairs = 0;
			for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
			{
				const AMFDragRider* Puppet = Street->GetPuppetForQA(I);
				if (!Puppet) continue;
				const AActor* RoamMeta = Puppet->GetGarage38MetaPilot();
				const bool bRoaming = bExpectMeta ? IsValid(RoamMeta) && !RoamMeta->IsHidden() && Puppet->GetStreetPilotId() == Names[I]
					: !IsValid(RoamMeta);
				const bool bStarted = Street->StartDuelForQA(I);
				const AMFDragRider* Rival = Director->GetRivalForQA();
				const AActor* DuelMeta = Rival ? Rival->GetGarage38MetaPilot() : nullptr;
				const bool bDuel = bExpectMeta ? IsValid(DuelMeta) && !DuelMeta->IsHidden() && Rival->GetStreetPilotId() == Names[I]
					: !IsValid(DuelMeta);
				const bool bSameBike = Rival && !Rival->GetBikeVisualIdentity().IsNone()
					&& Rival->GetBikeVisualIdentity() == Puppet->GetBikeVisualIdentity();
				const bool bHiddenDuplicate = Puppet->IsHidden() && (!IsValid(RoamMeta) || RoamMeta->IsHidden());
				Director->CancelEvent();
				const bool bCleanRival = Rival && Rival->IsHidden() && !IsValid(Rival->GetGarage38MetaPilot());
				const bool bPair = bRoaming && bStarted && bDuel && bSameBike && bHiddenDuplicate && bCleanRival;
				CorrectPairs += bPair ? 1 : 0;
				UE_LOG(LogTemp, Display, TEXT("Grenoble cast QA %s: %s roam=%d start=%d duel=%d same-bike=%d hidden=%d clean=%d"),
					*Names[I].ToString(), bPair ? TEXT("PASS") : TEXT("FAIL"), bRoaming, bStarted, bDuel, bSameBike, bHiddenDuplicate, bCleanRival);
			}
			UE_LOG(LogTemp, Display, TEXT("Grenoble cast QA: %d/%d mode=%s"), CorrectPairs, static_cast<int32>(UE_ARRAY_COUNT(Names)),
				bExpectMeta ? TEXT("MetaHuman") : TEXT("classic"));
			for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
			{
				if (FName(*CastShot) != Names[I]) continue;
				AMFDragRider* OnCamera = const_cast<AMFDragRider*>(Street->GetPuppetForQA(I));
				if (!OnCamera) return;
				Street->FollowForQA(I);
				const FVector Eye(338, -325, 182);
				const FVector Aim(64, 0, 100);
				if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>())
				{
					Camera->AttachToActor(OnCamera, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
					Camera->SetActorRelativeLocation(Eye);
					Camera->SetActorRelativeRotation((Aim - Eye).Rotation());
					Camera->GetCameraComponent()->SetFieldOfView(45.f);
					PC->SetViewTarget(Camera);
					if (AHUD* HUD = PC->GetHUD()) HUD->bShowHUD = false;
				}
				break;
			}
		}), 4.0f, false);
	}
	// -GrenobleRaceQA=<course id>: the bike jumps to that meeting point (-GrenobleRaceStart: and the race starts once the
	// ground there has its collision). -GrenobleDuelQA: the bike follows Kenzo, then challenges him; =prompt: it only
	// follows, his challenge on screen.
	{
		FString RaceId, DuelMode;
		const bool bRace = FParse::Value(FCommandLine::Get(), TEXT("GrenobleRaceQA="), RaceId);
		const bool bRaceStart = FParse::Param(FCommandLine::Get(), TEXT("GrenobleRaceStart"));
		const bool bDuel = FParse::Param(FCommandLine::Get(), TEXT("GrenobleDuelQA")) || FParse::Value(FCommandLine::Get(), TEXT("GrenobleDuelQA="), DuelMode);
		if (bRace || bDuel)
		{
			FTimerHandle RaceTimer;
			GetWorld()->GetTimerManager().SetTimer(RaceTimer, FTimerDelegate::CreateWeakLambda(this, [this, bRace, RaceId, bRaceStart, bDuel, DuelMode]()
			{
				APlayerController* PC = GetWorld()->GetFirstPlayerController();
				AMFOpenWorldBike* Rider = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
				TActorIterator<AMFRaceDirector> Director(GetWorld());
				if (!Rider || !Director) return;
				if (bRace)
				{
					FTransform Meeting;
					if (!Director->GetMeetingTransform(RaceId, Meeting))
					{
						UE_LOG(LogTemp, Warning, TEXT("Grenoble QA: no race called %s"), *RaceId);
						return;
					}
					Rider->WarpTo(Meeting);
					if (bRaceStart)
					{
						const int32 Index = Director->FindEvent(RaceId);
						FTimerHandle StartTimer;
						GetWorld()->GetTimerManager().SetTimer(StartTimer, FTimerDelegate::CreateWeakLambda(this, [this, Index]()
						{
							if (TActorIterator<AMFRaceDirector> Race(GetWorld()); Race)
							{
								const bool bStarted = Race->StartEvent(Index);
								UE_LOG(LogTemp, Display, TEXT("Grenoble QA: race %d %s"), Index, bStarted ? TEXT("started") : TEXT("did not start"));
								FString RestartMode;
								if (bStarted && FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
									&& FParse::Value(FCommandLine::Get(), TEXT("GrenobleRaceRestartQA="), RestartMode))
								{
									const bool bGamepad = RestartMode.Equals(TEXT("pad"), ESearchCase::IgnoreCase);
									FTimerHandle PressTimer;
									GetWorld()->GetTimerManager().SetTimer(PressTimer, FTimerDelegate::CreateWeakLambda(this, [this, bGamepad]()
									{
										TActorIterator<AMFRaceDirector> ActiveRace(GetWorld());
										APlayerController* RacePC = GetWorld()->GetFirstPlayerController();
										if (!ActiveRace || !RacePC) return;
										FMFRaceHudInfo Before;
										ActiveRace->FillHud(Before);
										const FKey Key = bGamepad ? EKeys::Gamepad_DPad_Down : EKeys::F5;
										RacePC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, IE_Pressed, 1.f, false, 0));
										RacePC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, IE_Released, 0.f, false, 0));
										FTimerHandle VerifyTimer;
										GetWorld()->GetTimerManager().SetTimer(VerifyTimer, FTimerDelegate::CreateWeakLambda(this, [this, Before, Key]()
										{
											TActorIterator<AMFRaceDirector> Restarted(GetWorld());
											if (!Restarted) return;
											FMFRaceHudInfo After;
											Restarted->FillHud(After);
											const bool bPass = Before.bCanRestart && Before.ElapsedS > 0.5f
												&& After.Phase == EMFRacePhase::Countdown && After.ElapsedS == 0.f
												&& After.Name == Before.Name && After.Checkpoint == 1 && After.Lap == 1
												&& After.MoneyEarned == 0 && After.BestS == Before.BestS;
											UE_LOG(LogTemp, Display, TEXT("Grenoble race restart QA: %s %s (%.2f -> %.2f s, checkpoint %d)"),
												*Key.GetFName().ToString(), bPass ? TEXT("PASS") : TEXT("FAIL"), Before.ElapsedS, After.ElapsedS, After.Checkpoint);
										}), 0.25f, false);
									}), 5.0f, false);
								}
							}
						}), 7.0f, false);
					}
				}
				if (bDuel)
				{
					if (TActorIterator<AMFStreetRacers> Racers(GetWorld()); Racers)
					{
						Racers->FollowForQA(0);
						if (DuelMode != TEXT("prompt"))
						{
							FTimerHandle DuelTimer;
							GetWorld()->GetTimerManager().SetTimer(DuelTimer, FTimerDelegate::CreateWeakLambda(this, [this, DuelMode]()
							{
								if (TActorIterator<AMFStreetRacers> Street(GetWorld()); Street)
								{
									if (DuelMode == TEXT("pad") || DuelMode == TEXT("key"))
									{
										APlayerController* DuelPC = GetWorld()->GetFirstPlayerController();
										if (!DuelPC) return;
										const FKey Button = DuelMode == TEXT("pad") ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter;
										UE_LOG(LogTemp, Display, TEXT("Grenoble QA: duel input %s prompt=%d"), *Button.ToString(), Street->GetPromptIndex());
										for (EInputEvent Event : { IE_Pressed, IE_Released })
											DuelPC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Button, Event,
												Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
										return;
									}
									UE_LOG(LogTemp, Display, TEXT("Grenoble QA: duel %s"), Street->StartDuelForQA(0) ? TEXT("started") : TEXT("did not start"));
								}
							}), 6.0f, false);
						}
					}
				}
			}), 3.0f, false);
		}
	}
	// -GrenobleChaseQA: an order loaded at the warehouse nearest to the bike and a patrol car closing in, filmed from in
	// front of it, the meters held short of a verdict (=rear: from behind it; =view: from the rider's camera). =busted:
	// the car stops the bike, as before Opération Donut; =donut: the same after it; =evaded: the car stays 170 m back
	// until the bike is clear. =ride (with -GrenobleDuelQA=prompt, which carries the bike along Kenzo's loop): the patrol
	// takes an interest for real and follows the bike's own track through the streets, filmed from 7 m behind the car;
	// every 2 s the log gives the gap, both speeds and how high the car's origin rides above the road.
	{
		FString ChaseMode;
		const bool bChase = FParse::Param(FCommandLine::Get(), TEXT("GrenobleChaseQA"))
			|| FParse::Value(FCommandLine::Get(), TEXT("GrenobleChaseQA="), ChaseMode);
		const bool bRide = ChaseMode == TEXT("ride");
		if (bChase)
		{
			FTimerHandle LoadTimer;
			GetWorld()->GetTimerManager().SetTimer(LoadTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Taxi)
				{
					Taxi->StartQAOrder(EMFTaxiJob::Delivery, true);
				}
			}), 3.0f, false);
		}
		if (bChase && bRide)
		{
			// Once the bike rides behind Kenzo (its first hop there would break the patrol's track): spotted, for sure.
			FTimerHandle ArmTimer;
			GetWorld()->GetTimerManager().SetTimer(ArmTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				TActorIterator<AMFTaxiService> Taxi(GetWorld());
				TActorIterator<AMFPoliceChase> Police(GetWorld());
				if (Taxi && Police)
				{
					Police->OnLoaded(**Taxi, 1.f);
				}
			}), 4.5f, false);
			struct FRideMark
			{
				TWeakObjectPtr<ACameraActor> Camera;
				FVector LastCar = FVector::ZeroVector;
				FVector LastBike = FVector::ZeroVector;
				int32 Calls = 0;
			};
			const TSharedRef<FRideMark> Mark = MakeShared<FRideMark>();
			FTimerHandle RideTimer;
			GetWorld()->GetTimerManager().SetTimer(RideTimer, FTimerDelegate::CreateWeakLambda(this, [this, Mark]()
			{
				APlayerController* PC = GetWorld()->GetFirstPlayerController();
				const APawn* Rider = PC ? PC->GetPawn() : nullptr;
				TActorIterator<AMFPoliceChase> Car(GetWorld());
				if (!Rider || !Car || !Car->IsChasing()) return;
				const FVector At = Car->GetActorLocation();
				if (!Mark->Camera.IsValid())
				{
					if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>())
					{
						Camera->AttachToActor(*Car, FAttachmentTransformRules::KeepRelativeTransform);
						Camera->SetActorRelativeLocation(FVector(-700.0, 0.0, 350.0));
						Camera->SetActorRelativeRotation(FRotator(-12.0, 0.0, 0.0));
						Camera->GetCameraComponent()->SetFieldOfView(70.f);
						PC->SetViewTarget(Camera);
						Mark->Camera = Camera;
					}
					Mark->LastCar = At;
					Mark->LastBike = Rider->GetActorLocation();
					return;
				}
				if (++Mark->Calls % 4 != 0) return;
				FHitResult Road;
				FCollisionQueryParams Query(TEXT("GrenobleChaseRide"), false, Rider);
				Query.AddIgnoredActor(*Car);
				const bool bRoad = GetWorld()->LineTraceSingleByChannel(Road, At + FVector(0.0, 0.0, 100.0), At - FVector(0.0, 0.0, 400.0), ECC_Visibility, Query);
				UE_LOG(LogTemp, Display, TEXT("Grenoble QA: ride, gap %.0f m, car %.0f km/h, bike %.0f km/h, car origin %s above the road, pitch %.1f"),
					Car->GetGapM(), FVector::Dist2D(At, Mark->LastCar) / 100.0 / 2.0 * 3.6, FVector::Dist2D(Rider->GetActorLocation(), Mark->LastBike) / 100.0 / 2.0 * 3.6,
					bRoad ? *FString::Printf(TEXT("%.0f cm"), At.Z - Road.ImpactPoint.Z) : TEXT("(no road)"), Car->GetActorRotation().Pitch);
				Mark->LastCar = At;
				Mark->LastBike = Rider->GetActorLocation();
			}), 0.5f, true);
		}
		if (bChase && !bRide)
		{
			const bool bVerdict = ChaseMode == TEXT("busted") || ChaseMode == TEXT("evaded") || ChaseMode == TEXT("donut");
			// The verdicts land a couple of seconds before -GrenobleCapture's picture (20 s in).
			const float StartS = ChaseMode == TEXT("evaded") ? 13.f : bVerdict ? 15.f : 4.f;
			FTimerHandle ChaseTimer;
			GetWorld()->GetTimerManager().SetTimer(ChaseTimer, FTimerDelegate::CreateWeakLambda(this, [this, ChaseMode, bVerdict]()
			{
				TActorIterator<AMFTaxiService> Taxi(GetWorld());
				TActorIterator<AMFPoliceChase> Police(GetWorld());
				if (!Taxi || !Police) return;
				const bool bEvaded = ChaseMode == TEXT("evaded");
				Police->StartForQA(**Taxi, bEvaded ? 170.f : bVerdict ? 11.f : 45.f, bEvaded, !bVerdict, ChaseMode == TEXT("donut"));
				if (bVerdict || ChaseMode == TEXT("view")) return;
				// Once the car has closed in: three-quarters on, from 8 m up the street (=rear: from 8 m down it), close
				// enough to check the light bar, the lettering, the lamps and the wheels on the road. Along the street,
				// the walls leave the camera where it is put.
				const double Ahead = ChaseMode == TEXT("rear") ? -1.0 : 1.0;
				FTimerHandle CameraTimer;
				GetWorld()->GetTimerManager().SetTimer(CameraTimer, FTimerDelegate::CreateWeakLambda(this, [this, Ahead]()
				{
					APlayerController* PC = GetWorld()->GetFirstPlayerController();
					AMFOpenWorldBike* Rider = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
					TActorIterator<AMFPoliceChase> Car(GetWorld());
					if (!Rider || !Car) return;
					const FVector At = Car->GetActorLocation();
					const FVector Mid = At + Car->GetActorForwardVector() * (100.0 * Ahead) + FVector(0.0, 0.0, 60.0);
					FVector Eye = At + Car->GetActorForwardVector() * (800.0 * Ahead) + Car->GetActorRightVector() * 500.0 + FVector(0.0, 0.0, 200.0);
					FHitResult Wall;
					FCollisionQueryParams Query(TEXT("GrenobleChaseShot"), false, Rider);
					Query.AddIgnoredActor(*Car);
					if (GetWorld()->LineTraceSingleByChannel(Wall, Mid, Eye, ECC_Visibility, Query))
					{
						Eye = Wall.Location + (Mid - Eye).GetSafeNormal() * 60.0;
					}
					if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Mid - Eye).Rotation()))
					{
						Camera->GetCameraComponent()->SetFieldOfView(55.f);
						PC->SetViewTarget(Camera);
					}
				}), 9.0f, false);
			}), StartS, false);
		}
	}
	// -GrenobleTramQA: the bike waits on a line A platform and a tram pulls in 12 s later, filmed from past the head end of
	// the platform (=view: from the rider's camera; =aerial: from above it; =sign: the stop's sign from across the track).
	// =hit: the bike stands on the track in front of
	// a tram at full speed, which reaches it 8.5 s later (18.5 s in), filmed from the side. Every 2 s the log gives the
	// tram nearest the bike.
	{
		FString TramMode;
		const bool bTrams = FParse::Param(FCommandLine::Get(), TEXT("GrenobleTramQA"))
			|| FParse::Value(FCommandLine::Get(), TEXT("GrenobleTramQA="), TramMode);
		if (bTrams)
		{
			FTimerHandle TramTimer;
			GetWorld()->GetTimerManager().SetTimer(TramTimer, FTimerDelegate::CreateWeakLambda(this, [this, TramMode]()
			{
				if (TActorIterator<AMFTramNetwork> Trams(GetWorld()); Trams)
				{
					Trams->StartQA(TramMode);
				}
				else
				{
					UE_LOG(LogTemp, Warning, TEXT("Grenoble trams QA: no tram network"));
				}
			}), TramMode == TEXT("hit") ? 10.0f : 4.0f, false);
		}
	}
	// -GrenobleBusQA: the bike waits by a line C1 stop and a bus pulls in 12 s later, filmed from the street ahead (=view:
	// from the rider's camera; =aerial: from above; =sign: the stop's sign). =block: the bike stands in the lane ahead of a
	// bus at full speed, which stops short of it 13 s in and sounds its horn; =hit: the bike cuts in 9 m ahead of it, too
	// late for it to stop (19 s in), both filmed from the side. Every 2 s the log gives the bus nearest the bike.
	{
		FString BusMode;
		const bool bBuses = FParse::Param(FCommandLine::Get(), TEXT("GrenobleBusQA"))
			|| FParse::Value(FCommandLine::Get(), TEXT("GrenobleBusQA="), BusMode);
		if (bBuses)
		{
			FTimerHandle BusTimer;
			GetWorld()->GetTimerManager().SetTimer(BusTimer, FTimerDelegate::CreateWeakLambda(this, [this, BusMode]()
			{
				if (TActorIterator<AMFBusNetwork> Buses(GetWorld()); Buses)
				{
					Buses->StartQA(BusMode);
				}
				else
				{
					UE_LOG(LogTemp, Warning, TEXT("Grenoble buses QA: no bus network"));
				}
			}), BusMode == TEXT("hit") ? 10.0f : 4.0f, false);
		}
	}
	// -GrenobleTrafficQA: the bike at the kerb before a busy junction, cars all round (=view: from the rider's camera;
	// =aerial: from above). =block: the bike stands in a lane and a car comes up to it, stops and sounds its horn; =hit: the
	// bike cuts in front of a car too close for it to stop, about 19 s in; =parked: parked motorbikes or scooters close up;
	// =moto: a motorbike of the traffic, followed. Every 2 s the log gives the traffic round the bike.
	{
		FString TrafficMode;
		const bool bTraffic = FParse::Param(FCommandLine::Get(), TEXT("GrenobleTrafficQA"))
			|| FParse::Value(FCommandLine::Get(), TEXT("GrenobleTrafficQA="), TrafficMode);
		if (bTraffic)
		{
			FTimerHandle TrafficTimer;
			GetWorld()->GetTimerManager().SetTimer(TrafficTimer, FTimerDelegate::CreateWeakLambda(this, [this, TrafficMode]()
			{
				if (TActorIterator<AMFGrenobleTraffic> Traffic(GetWorld()); Traffic)
				{
					Traffic->StartQA(TrafficMode);
				}
				else
				{
					UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic QA: no traffic"));
				}
			}), TrafficMode == TEXT("hit") ? 14.0f : 4.0f, false);
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture")))
	{

		int32 StuntShot = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("GrenobleStuntShot="), StuntShot)
			&& StuntShot > 0 && StuntShot <= int32(EMFRiderPose::ReverseSeat))
		{
			FTimerHandle PhotoTimer;
			GetWorld()->GetTimerManager().SetTimer(PhotoTimer, FTimerDelegate::CreateWeakLambda(this, [this, StuntShot]()
			{
				APlayerController* PC = GetWorld()->GetFirstPlayerController();
				APawn* Player = PC ? PC->GetPawn() : nullptr;
				const UMFGarageSubsystem* Garage = GetGameInstance()->GetSubsystem<UMFGarageSubsystem>();
				const UMFBikeDefinition* Def = Garage ? Garage->GetBikeDefinition(TEXT("mbk-stunt-38")) : nullptr;
				if (!Player || !Def) return;
				FVector At = Player->GetActorLocation() + Player->GetActorRightVector() * 280;
				FHitResult Hit;
				FCollisionQueryParams Query(SCENE_QUERY_STAT(MFStuntQA), false, Player);
				if (GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0,0,500), At - FVector(0,0,700), ECC_Visibility, Query))
					At.Z = Hit.ImpactPoint.Z + 2;
				AMFDragRider* Probe = GetWorld()->SpawnActor<AMFDragRider>(At, Player->GetActorRotation());
				if (!Probe) return;
				Probe->SetActorEnableCollision(false);
				Probe->ApplyLook(Def->Look);
				if (!Probe->TryGaragePilot(TEXT("vivy"))) return;
				Probe->SetTrickPose(static_cast<EMFRiderPose>(StuntShot));
				const FTransform Frame = Probe->GetActorTransform();
				const FVector Eye = Frame.TransformPosition(FVector(StuntShot == int32(EMFRiderPose::ReverseSeat) ? -200 : 205, 325, 142));
				const FVector Aim = Frame.TransformPosition(FVector(42,0,105));
				if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Aim-Eye).Rotation()))
				{
					Camera->GetCameraComponent()->SetFieldOfView(48.f);
					PC->SetViewTarget(Camera);
					if (AHUD* HUD = PC->GetHUD()) HUD->bShowHUD = false;
					UE_LOG(LogTemp, Display, TEXT("Grenoble stunt shot %d: Vivy / Stunt 38"), StuntShot);
				}
			}), 8.f, false);
		}
		FString ArmRider;
		if (FParse::Value(FCommandLine::Get(), TEXT("GrenobleRiderArmPhotoQA="), ArmRider)
			&& (ArmRider == TEXT("vivy") || ArmRider == TEXT("lina")))
		{
			FTimerHandle ArmTimer;
			GetWorld()->GetTimerManager().SetTimer(ArmTimer, FTimerDelegate::CreateWeakLambda(this, [this, ArmRider]()
			{
				APlayerController* PC = GetWorld()->GetFirstPlayerController();
				AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
				const UMFGarageSubsystem* Garage = GetGameInstance()->GetSubsystem<UMFGarageSubsystem>();
				if (!Bike || !Garage) return;
				const bool bVivy = ArmRider == TEXT("vivy");
				const UMFBikeDefinition* Definition = Garage->GetBikeDefinition(bVivy ? TEXT("mbk-stunt-38") : TEXT("honda-sh125i"));
				if (!Definition) return;
				Bike->PreviewBike(*Definition);
				if (!Bike->PreviewGaragePilot(FName(*ArmRider))) return;
				const FVector Base = Bike->GetActorLocation();
				const FVector At = Base + Bike->GetActorForwardVector() * 185. + Bike->GetActorRightVector() * 275. + FVector(0., 0., 106.);
				const FRotator Facing = (Base + FVector(0., 0., 60.) - At).Rotation();
				if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(At, Facing))
				{
					Camera->GetCameraComponent()->SetFieldOfView(46.f);
					PC->SetViewTarget(Camera);
					if (AHUD* HUD = PC->GetHUD()) HUD->bShowHUD = false;
					UE_LOG(LogTemp, Display, TEXT("Grenoble rider arm photo QA: pilot=%s bike=%s"),
						*Bike->GetMountedMetaHumanPilotIdForQA().ToString(), *Bike->GetBikeVisualIdentityForQA().ToString());
				}
			}), 9.f, false);
		}
		// Inspect the current real player mount at the garage spawn without changing gear or saving.
		if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleRiderLegPhotoQA")))
		{
			FTimerHandle LegPhotoTimer;
			GetWorld()->GetTimerManager().SetTimer(LegPhotoTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				APlayerController* PC = GetWorld()->GetFirstPlayerController();
				const AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
				if (!Bike || Bike->GetMountedMetaHumanPilotIdForQA().IsNone()) return;
				const FVector Base = Bike->GetActorLocation();
				const FVector At = Base - Bike->GetActorForwardVector() * 330. + Bike->GetActorRightVector() * 235. + FVector(0., 0., 103.);
				const FRotator Facing = (Base + FVector(0., 0., 38.) - At).Rotation();
				if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(At, Facing))
				{
					Camera->GetCameraComponent()->SetFieldOfView(55.f);
					PC->SetViewTarget(Camera);
					if (AHUD* HUD = PC->GetHUD()) HUD->bShowHUD = false;
					UE_LOG(LogTemp, Display, TEXT("Grenoble rider leg photo QA: mounted pilot=%s"), *Bike->GetMountedMetaHumanPilotIdForQA().ToString());
				}
			}), 9.f, false);
		}
		// What a vertical ray finds under the rider, now and when the picture is taken.
		const auto ReportGround = [this](const TCHAR* When)
		{
			const APlayerController* PC = GetWorld()->GetFirstPlayerController();
			const APawn* Rider = PC ? PC->GetPawn() : nullptr;
			TActorIterator<AMFGrenobleMap> City(GetWorld());
			if (!Rider || !City) return;
			const FVector At = Rider->GetActorLocation();
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(MFGrenobleQA), false, Rider);
			const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 20000), At - FVector(0, 0, 100000), ECC_Visibility, Query);
			UE_LOG(LogTemp, Display, TEXT("Grenoble QA %s: rider at %s, start %s, ground %s (%s) at Z %.0f"), When,
				*At.ToCompactString(), *City->GetSpawnTransform().GetLocation().ToCompactString(),
				bHit ? TEXT("hit") : TEXT("missing"), (bHit && Hit.GetComponent()) ? *Hit.GetComponent()->GetName() : TEXT("-"),
				bHit ? Hit.ImpactPoint.Z : 0.0);
			// The Bastille fort (about 263 m above place Victor-Hugo) and the Isère plain 3 km west.
			for (const FVector2D& EastNorth : { FVector2D(80.0, 1060.0), FVector2D(-3000.0, 500.0) })
			{
				FHitResult Probe;
				const FVector Top = City->ToWorld(EastNorth.X, EastNorth.Y, 1500.0);
				const bool bProbe = GetWorld()->LineTraceSingleByChannel(Probe, Top, City->ToWorld(EastNorth.X, EastNorth.Y, -500.0), ECC_Visibility, Query);
				UE_LOG(LogTemp, Display, TEXT("Grenoble QA %s: probe %.0f m E, %.0f m N -> %s (%s) %.1f m above the start square"), When,
					EastNorth.X, EastNorth.Y, bProbe ? TEXT("hit") : TEXT("missing"),
					(bProbe && Probe.GetComponent()) ? *Probe.GetComponent()->GetName() : TEXT("-"),
					bProbe ? (Probe.ImpactPoint.Z - City->ToWorld(0.0, 0.0, 0.0).Z) / 100.0 : 0.0);
			}
		};
		ReportGround(TEXT("start"));
		// Every 2 s, what stat unit shows: frames per second, then the game, render and RHI threads and the GPU.
		struct FFrameMark { uint64 Frame = 0; double Seconds = 0.0; };
		const TSharedRef<FFrameMark> Mark = MakeShared<FFrameMark>(FFrameMark{ GFrameCounter, FPlatformTime::Seconds() });
		FTimerHandle TimingTimer;
		GetWorld()->GetTimerManager().SetTimer(TimingTimer, FTimerDelegate::CreateWeakLambda(this, [Mark]()
		{
			const double Now = FPlatformTime::Seconds();
			const uint64 Frames = GFrameCounter - Mark->Frame;
			const double FrameMs = Frames > 0 ? (Now - Mark->Seconds) * 1000.0 / static_cast<double>(Frames) : 0.0;
			UE_LOG(LogTemp, Display, TEXT("Grenoble QA timing: %.1f fps (%.1f ms) | game %.1f ms, render %.1f ms, RHI %.1f ms, GPU %.1f ms"),
				FrameMs > 0.0 ? 1000.0 / FrameMs : 0.0, FrameMs,
				FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
				FPlatformTime::ToMilliseconds(GRHIThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)));
			Mark->Frame = GFrameCounter;
			Mark->Seconds = Now;
		}), 2.0f, true);
		FTimerHandle EarlyTimer;
		GetWorld()->GetTimerManager().SetTimer(EarlyTimer, FTimerDelegate::CreateWeakLambda(this, [ReportGround]() { ReportGround(TEXT("2s")); }), 2.0f, false);
		FString LongCapture;
		const float CaptureDelay = FParse::Value(FCommandLine::Get(), TEXT("GrenobleTeleportArrivalQA="), LongCapture) ? 115.f : (FParse::Param(FCommandLine::Get(),TEXT("GrenobleReverseInputQA")) ? 45.f : 20.f);
		FTimerHandle CaptureTimer;
		GetWorld()->GetTimerManager().SetTimer(CaptureTimer, FTimerDelegate::CreateWeakLambda(this, [this, ReportGround]()
		{
			ReportGround(TEXT("capture"));
			FScreenshotRequest::RequestScreenshot(false);
			UE_LOG(LogTemp, Display, TEXT("Grenoble: screenshot requested"));
			FTimerHandle QuitTimer;
			GetWorld()->GetTimerManager().SetTimer(QuitTimer, FTimerDelegate::CreateLambda([]()
			{
				FPlatformMisc::RequestExit(false);
			}), 3.0f, false);
		}), CaptureDelay, false);
	}
#endif
}

void AMFGrenobleGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	TActorIterator<AMFGrenobleMap> Map(GetWorld());
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	if (!Map || !Bike)
	{
		return;
	}
	if (!bGroundReady)
	{
		const FTransform Start = StartTransform;
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(MFGrenobleStart), false, Bike);
		const bool bFound = GetWorld()->LineTraceSingleByChannel(Hit, Start.GetLocation() + FVector(0.0, 0.0, 500.0),
			Start.GetLocation() - FVector(0.0, 0.0, 500.0), ECC_Visibility, Query);
		WaitForGroundS += DeltaSeconds;
		if (!bFound && WaitForGroundS < 30.f)
		{
			Bike->PlaceAt(Start);
			return;
		}
		bGroundReady = true;
		Bike->PlaceAt(Start);
		if (bFound)
		{
			UE_LOG(LogTemp, Display, TEXT("Grenoble: road under the start ready after %.1f s"), WaitForGroundS);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("Grenoble: still no collision under the start after %.0f s, letting the bike go"), WaitForGroundS);
		}
	}
	if (Story == EGarage38::Boot && EntryProfile != EEntryProfile::Menu) EnterCity(EntryProfile, *Bike);
#if !UE_BUILD_SHIPPING
	TickNativeEntryQA(*Bike);
#endif
	if (Story != EGarage38::Off && Story != EGarage38::Boot && Story != EGarage38::FreeRide)
	{
		TickGarage38(DeltaSeconds, *Bike);
	}
	// In the Isère or the Drac: a moment under the surface and the bike is fished out at the nearest place.
	float SurfaceZ = 0.f;
	if (Map->GetWaterSurfaceZ(Bike->GetActorLocation(), SurfaceZ) && Bike->GetActorLocation().Z < SurfaceZ)
	{
		UnderwaterS += DeltaSeconds;
		if (UnderwaterS > 1.2f)
		{
			UnderwaterS = 0.f;
			UE_LOG(LogTemp, Display, TEXT("Grenoble: into the river, out at the nearest place"));
			Bike->RescueToNearestPlace();
		}
	}
	else
	{
		UnderwaterS = 0.f;
	}
}

void AMFGrenobleGameMode::SpawnPlaces(AMFGrenobleMap& Map)
{
	int32 Shops = 0;
	for (const FMFGrenoblePlace& Place : Map.GetPlaces())
	{
		EMFCityShopKind Kind = EMFCityShopKind::Garage;
		switch (Place.Kind)
		{
		case EMFGrenoblePlaceKind::Dealer: Kind = EMFCityShopKind::Dealer; break;
		case EMFGrenoblePlaceKind::Garage: Kind = EMFCityShopKind::Garage; break;
		case EMFGrenoblePlaceKind::Parts: Kind = EMFCityShopKind::PartsShop; break;
		default: continue; // petrol stations carry their own signs (AMFGrenobleMap); taxi stops belong to the taxi
		}
		// The stand on the pavement facing the road, the frame to stop in on the road in front.
		const FTransform Stand = Map.GetStandTransform(Place);
		AMFCityGarage* Shop = GetWorld()->SpawnActorDeferred<AMFCityGarage>(AMFCityGarage::StaticClass(), Stand, this, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Shop)
		{
			continue;
		}
		Shop->ShopKind = Kind;
		Shop->bPlacedInWorld = true;
		Shop->PlaceId = Place.Id;
		Shop->Brand = (Kind == EMFCityShopKind::Dealer && !Place.Brand.IsEmpty()) ? FName(*Place.Brand) : NAME_None;
		Shop->DealerName = Place.Name;
		Shop->Address = Place.Address;
		Shop->EntranceWorld = Map.GetRoadTransform(Place);
		Shop->FinishSpawning(Stand);
		++Shops;
	}
	if (AMFTaxiService* Taxi = GetWorld()->SpawnActor<AMFTaxiService>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		// -GrenobleNight: night rates and night orders whatever the clock says.
		Taxi->SetForceNight(FParse::Param(FCommandLine::Get(), TEXT("GrenobleNight")));
		// The patrol car that may take an interest in a delivery.
		GetWorld()->SpawnActor<AMFPoliceChase>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble: %d shops at their real addresses, taxi service and police on"), Shops);
}

void AMFGrenobleGameMode::SpawnRaces(AMFGrenobleMap& Map)
{
	AMFRaceDirector* Director = nullptr;
	if (TActorIterator<AMFRaceDirector> It(GetWorld()); It)
	{
		Director = *It;
	}
	if (!Director)
	{
		Director = GetWorld()->SpawnActor<AMFRaceDirector>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (!Director || !Director->SetupGrenoble(Map))
	{
		return;
	}
	if (AMFStreetRacers* Racers = GetWorld()->SpawnActor<AMFStreetRacers>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		Racers->Setup(*Director);
	}
}
