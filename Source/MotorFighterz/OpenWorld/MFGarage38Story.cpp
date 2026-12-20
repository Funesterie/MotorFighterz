// Garage 38: opt-in Grenoble prologue, using the existing race director.
#include "MFGrenobleGameMode.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MFGrenobleMap.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MFOpenWorldBike.h"
#include "MFDragRider.h"
#include "MFBikeDefinition.h"
#include "MFGarageSubsystem.h"
#include "Engine/GameInstance.h"
#include "MFRaceDirector.h"

namespace Garage38
{
	// Staging props only: no overlap, navigation, or race collision changes.
	void AddFabStartDressing(UWorld& World, AMFOpenWorldBike& Bike, const FTransform& Start)
	{
		const auto Asset = [](const TCHAR* Path) { return LoadObject<UStaticMesh>(nullptr, Path); };
		UStaticMesh* Cone = Asset(TEXT("/Game/Fab/Megascans/3D/Traffic_Cone_uhrhabqfa/Medium/uhrhabqfa_tier_2/StaticMeshes/uhrhabqfa_tier_2.uhrhabqfa_tier_2"));
		UStaticMesh* Flywheel = Asset(TEXT("/Game/Fab/Megascans/3D/Rusty_Metal_Flywheel_wcljagy/Medium/wcljagy_tier_2/StaticMeshes/wcljagy_tier_2.wcljagy_tier_2"));
		UStaticMesh* Cube = Asset(TEXT("/Engine/BasicShapes/Cube.Cube"));
		const FVector Fwd = Start.GetRotation().GetForwardVector().GetSafeNormal2D();
		const FVector Side(-Fwd.Y, Fwd.X, 0.0);
		const FVector Origin = Start.GetLocation();
		const FRotator Facing = Fwd.Rotation();
		const auto Ground = [&](double Forward, double Lateral, FVector& At)
		{
			At = Origin + Fwd * Forward + Side * Lateral;
			const FCollisionQueryParams Query(SCENE_QUERY_STAT(Garage38Dressing), false, &Bike);
			FHitResult Hit;
			if (!World.LineTraceSingleByChannel(Hit, At + FVector(0, 0, 200), At - FVector(0, 0, 330), ECC_Visibility, Query)
				|| !Hit.GetActor() || !Hit.GetActor()->IsA<AMFGrenobleMap>() || Hit.ImpactNormal.Z < 0.7) return false;
			At = Hit.ImpactPoint;
			return true;
		};
		const auto Place = [&](UStaticMesh* Mesh, const FVector& Base, const FRotator& Rot, const FVector& Scale)
		{
			if (!Mesh) return static_cast<UStaticMeshComponent*>(nullptr);
			const FBox LocalBox = Mesh->GetBoundingBox();
			const FBox WorldBox = LocalBox.TransformBy(FTransform(Rot, FVector::ZeroVector, Scale));
			const FVector Pivot = Base - FVector(WorldBox.GetCenter().X, WorldBox.GetCenter().Y, WorldBox.Min.Z);
			AStaticMeshActor* Prop = World.SpawnActor<AStaticMeshActor>(Pivot, Rot);
			if (!Prop) return static_cast<UStaticMeshComponent*>(nullptr);
			Prop->Tags.Add(TEXT("Garage38FabDressing"));
			Prop->SetActorEnableCollision(false);
			UStaticMeshComponent* Comp = Prop->GetStaticMeshComponent();
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetCanEverAffectNavigation(false);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetGenerateOverlapEvents(false);
			Comp->SetStaticMesh(Mesh);
			Prop->SetActorScale3D(Scale);
			return Comp;
		};
		int32 ConeCount = 0;
		FVector At;
		for (double Edge : {-1.0, 1.0})
		{
			for (double Forward : {175.0, 380.0})
			{
				if (Ground(Forward, Edge * 205.0, At) && Place(Cone, At, Facing, FVector(1.0))) ++ConeCount;
			}
		}

		bool bFlywheelPlaced = false;
		if (Flywheel && Cube && Ground(85.0, -235.0, At))
		{
			constexpr double BenchHeight = 85.0;
			if (UStaticMeshComponent* Bench = Place(Cube, At, Facing, FVector(1.05, 0.52, BenchHeight / 100.0)))
			{
				if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
					TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenDarkFacade.M_NossenDarkFacade")))
				{
					Bench->SetMaterial(0, Material);
				}
				bFlywheelPlaced = Place(Flywheel, At + FVector(0, 0, BenchHeight + 1.4),
					Facing + FRotator(0, 22, 0), FVector(1.0)) != nullptr;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Garage38FabDressing: %d cones; flywheel %s; collision disabled."),
			ConeCount, bFlywheelPlaced ? TEXT("placed") : TEXT("unavailable"));
	}


	constexpr float ShotSeconds = 2.8f;
	constexpr int32 ShotCount = 3;
	const TCHAR* RouteId(bool bQuais)
	{
		return bQuais ? TEXT("sprint-quais") : TEXT("sprint-grands-cours");
	}
}

bool AMFGrenobleGameMode::Garage38Racing() const { return Story == EGarage38::Racing; }
bool AMFGrenobleGameMode::Garage38HasVivy() const { return Story != EGarage38::Off && bStoryVivy; }

bool AMFGrenobleGameMode::Garage38Modal() const
{
	return Story == EGarage38::Boot || Story == EGarage38::Intro || Story == EGarage38::Pilot || Story == EGarage38::Route || Story == EGarage38::Ending;
}

void AMFGrenobleGameMode::ClearGarage38Previews()
{
	for (AMFDragRider* Preview : Garage38Previews)
	{
		if (IsValid(Preview)) Preview->Destroy();
	}
	Garage38Previews.Reset();
	Garage38PreviewFocus = FVector::ZeroVector;
}

void AMFGrenobleGameMode::SpawnGarage38Previews(const AMFOpenWorldBike& Bike)
{
	ClearGarage38Previews();
	const UGameInstance* Session = GetGameInstance();
	const UMFGarageSubsystem* Garage = Session ? Session->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	if (!Garage || !GetWorld()) return;
	Garage38Previews.SetNum(2);

	// Put two non-interactive visual actors on the street, away from the real gameplay pawn.
	const FVector Fwd = StartTransform.GetRotation().GetForwardVector().GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal();
	const FVector Pad = StartTransform.GetLocation() + Fwd * 670.0;
	const bool bTryMeta = UsesMetaHumanPilots();
	const FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(Garage38PreviewGround), false, &Bike);
	UStaticMesh* VivyRider = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/MotorFighterz/Art/Vivy/SM_VivyStunt_Rider.SM_VivyStunt_Rider"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	for (int32 I = 0; I < Garage38Previews.Num(); ++I)
	{
		const bool bVivy = I == 1;
		// In the MetaHuman gallery use the display Beta even when another bike is equipped.
		// The confirmation still uses the real garage selection; looking does not equip this bike.
		const UMFBikeDefinition* Definition = bVivy ? Garage->GetBikeDefinition(TEXT("mbk-stunt-38"))
			: bTryMeta ? Garage->GetBikeDefinition(TEXT("beta-rr-80")) : Garage->GetCurrentBike();
		if (!Definition && !bVivy) Definition = Garage->GetBikeDefinition(TEXT("beta-rr-80"));
		if (!Definition || !Definition->Look.BodyMesh.LoadSynchronous()) continue;
		FMFBikeLook Look = Definition->Look;
		if (bVivy && VivyRider) Look.RiderMesh = VivyRider;

		FVector Spot = Pad + Side * (bVivy ? -166.0 : 166.0);
		FHitResult Floor;
		if (GetWorld()->LineTraceSingleByChannel(Floor, Spot + FVector(0,0,180), Spot - FVector(0,0,300),
			ECC_Visibility, GroundQuery) && Floor.GetActor() && Floor.GetActor()->IsA<AMFGrenobleMap>() && Floor.ImpactNormal.Z > 0.7)
		{
			Spot.Z = Floor.ImpactPoint.Z;
		}
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FRotator Turn = Fwd.Rotation() + FRotator(0.0, bVivy ? 12.0 : -10.0, 0.0);
		AMFDragRider* Preview = GetWorld()->SpawnActor<AMFDragRider>(Spot, Turn, Params);
		if (!Preview) continue;
		Preview->Tags.Add(TEXT("Garage38PilotGallery"));
		Preview->SetActorEnableCollision(false);
		Preview->ApplyLook(Look);
		if (!bVivy)
		{
			const int32 Paint = Garage->GetPaintIndex(Definition->BikeId);
			Preview->SetBodyPaintColor(Paint > 0, UMFGarageSubsystem::PaintColor(Paint));
			Preview->SetRiderWardrobe(Garage->GetCurrentRiderWardrobe());
		}
		else Preview->SetBodyPaintColor(false, FLinearColor::White);
		Preview->SetBikeVisualIdentity(Definition->BikeId);
		Preview->SetRiderVisible(true);
		const bool bMeta = bTryMeta && Preview->TryGarage38MetaPilot(bVivy);

		// A small soft key for each pilot keeps dark gear and faces legible, with no shadows or gameplay lights.
		UPointLightComponent* Key = NewObject<UPointLightComponent>(Preview);
		Key->SetupAttachment(Preview->GetRootComponent());
		Key->SetRelativeLocation(FVector(175.0, -38.0, 215.0));
		Key->SetMobility(EComponentMobility::Movable);
		Key->SetIntensityUnits(ELightUnits::Lumens);
		Key->SetIntensity(550.0);
		Key->SetAttenuationRadius(395.0);
		Key->SetLightColor(bVivy ? FLinearColor(1.f, 0.79f, 0.92f) : FLinearColor(0.75f, 0.88f, 1.f));
		Key->SetCastShadows(false);
		Key->SetLightingChannels(true, true, false);
		Preview->AddInstanceComponent(Key);
		Key->RegisterComponent();
		Garage38Previews[I] = Preview;
		UE_LOG(LogTemp, Display, TEXT("Garage38Preview: %s standing by on %s (%s)."),
			bVivy ? TEXT("Vivy") : TEXT("Djeff Rei"), *Definition->BikeId.ToString(),
			bMeta ? TEXT("calibrated MetaHuman") : TEXT("authored rider"));
	}
}

void AMFGrenobleGameMode::BeginGarage38(AMFOpenWorldBike& Bike)
{
	Story = EGarage38::Intro;
	Bike.SetControlsLocked(true);
	Garage38::AddFabStartDressing(*GetWorld(), Bike, StartTransform);
	Garage38Camera = GetWorld()->SpawnActor<ACameraActor>(Bike.GetActorLocation(), Bike.GetActorRotation());
	if (Garage38Camera)
	{
		Garage38Camera->GetCameraComponent()->SetFieldOfView(68.f);
		// A temporary cinematography key, owned by the camera and destroyed before the race.
		UPointLightComponent* Key = NewObject<UPointLightComponent>(Garage38Camera, TEXT("Garage38CinemaKey"));
		Key->SetupAttachment(Garage38Camera->GetRootComponent());
		Key->SetRelativeLocation(FVector(95.f, -45.f, 95.f));
		Key->SetMobility(EComponentMobility::Movable);
		Key->SetIntensityUnits(ELightUnits::Lumens);
		Key->SetIntensity(1250.f);
		Key->SetAttenuationRadius(560.f);
		Key->SetLightColor(FLinearColor(0.82f, 0.90f, 1.f));
		Key->SetCastShadows(false);
		Key->SetLightingChannels(true, true, false);
		Garage38Camera->AddInstanceComponent(Key);
		Key->RegisterComponent();
		UpdateGarage38Camera(0.f, Bike);
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) PC->SetViewTarget(Garage38Camera);
	}
#if !UE_BUILD_SHIPPING
	// Requires capture mode: even a completed test race cannot write a real garage save.
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture")))
	{
		FParse::Value(FCommandLine::Get(), TEXT("Garage38StoryQA="), StoryQA);
		FString GalleryPilot;
		if (FParse::Value(FCommandLine::Get(), TEXT("Garage38PilotPreview="), GalleryPilot)
			&& (GalleryPilot.Equals(TEXT("vivy"), ESearchCase::IgnoreCase) || GalleryPilot.Equals(TEXT("jeff"), ESearchCase::IgnoreCase)))
		{
			StoryQA = GalleryPilot + TEXT("-gallery");
		}
		if (StoryQA.IsEmpty() && UsesMetaHumanPilots())
		{
			FString Portrait;
			if (FParse::Value(FCommandLine::Get(), TEXT("Garage38MetaPortrait="), Portrait)
				&& (Portrait.Equals(TEXT("vivy"), ESearchCase::IgnoreCase) || Portrait.Equals(TEXT("jeff"), ESearchCase::IgnoreCase)))
			{
				StoryQA = Portrait + TEXT("-portrait");
			}
		}
	}
#endif
	UE_LOG(LogTemp, Display, TEXT("Garage38: intro"));
}

int32 AMFGrenobleGameMode::GetGarage38Shot() const
{
	return Story == EGarage38::Intro ? FMath::Clamp(StoryShot, 0, Garage38::ShotCount - 1) : 2;
}

void AMFGrenobleGameMode::UpdateGarage38Camera(float DeltaSeconds, AMFOpenWorldBike& Bike)
{
	if (!Garage38Camera) return;
	if (Story == EGarage38::Pilot && Garage38Previews.IsValidIndex(StoryChoice) && IsValid(Garage38Previews[StoryChoice]))
	{
		const AMFDragRider* Featured = Garage38Previews[StoryChoice];
		const FVector Bearing = StartTransform.GetRotation().GetForwardVector().GetSafeNormal2D();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Bearing).GetSafeNormal();
		FVector Centre = Featured->GetActorLocation();
		if (const AMFDragRider* Other = Garage38Previews[1 - StoryChoice]; IsValid(Other))
		{
			Centre = FMath::Lerp(Other->GetActorLocation(), Centre, 0.61);
		}
		const FVector NextFocus = Centre + Bearing * 59.0 + FVector(0.0, 0.0, 97.0);
		Garage38PreviewFocus = Garage38PreviewFocus.IsNearlyZero() ? NextFocus
			: FMath::VInterpTo(Garage38PreviewFocus, NextFocus, DeltaSeconds, 5.f);
		const FVector Eye = Garage38PreviewFocus + Bearing * 500.0 + Right * 18.0 + FVector(0.0, 0.0, 28.0);
		Garage38Camera->GetCameraComponent()->SetFieldOfView(58.f);
		Garage38Camera->SetActorLocationAndRotation(Eye, (Garage38PreviewFocus - Eye).Rotation());
		return;
	}
	Garage38Camera->GetCameraComponent()->SetFieldOfView(68.f);
	const FVector Anchor = Bike.GetActorLocation();
	const FVector Fwd = Bike.GetActorForwardVector();
	const FVector Side = Bike.GetActorRightVector();
	const float Dolly = FMath::Clamp(StorySeconds / Garage38::ShotSeconds, 0.f, 1.f);
	const int32 Shot = GetGarage38Shot();
	FVector Focus = Anchor + FVector(0, 0, 55);
	FVector Offset;
	if (Shot == 0)
	{
		Offset = -Fwd * (780.f - 190.f * Dolly) + Side * 350.f + FVector(0, 0, 300);
		Focus += Fwd * 230.f;
	}
	else if (Shot == 1)
	{
		Offset = -Fwd * 175.f - Side * (185.f - 42.f * Dolly) + FVector(0, 0, 52);
	}
	else
	{
		Offset = Fwd * (310.f - 34.f * Dolly) + Side * 208.f + FVector(0, 0, 108);
		Focus = Anchor + FVector(0, 0, 18);
	}
	FVector Eye = Anchor + Offset;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(Garage38Camera), false, &Bike);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Focus, Eye, ECC_Visibility, Params) && Hit.Distance > 105.f)
	{
		Eye = Hit.Location + ((Focus - Eye).GetSafeNormal() * 20.f);
	}
	// Cuts between shots; the movement within each one is driven by the shot clock.
	Garage38Camera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
}

bool AMFGrenobleGameMode::Garage38Input(int32 Direction)
{
	if (!Garage38Modal()) return false;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	if (!Bike) return true;
	if (Story == EGarage38::Boot)
	{
		if (Direction != 0) BootChoice = (BootChoice + (Direction > 0 ? 1 : 2)) % 3;
		else if (bGroundReady)
		{
			const EEntryProfile Profiles[] = { EEntryProfile::Libre, EEntryProfile::Histoire, EEntryProfile::Fluide };
			EnterCity(Profiles[BootChoice], *Bike);
		}
		return true;
	}
	if (Direction != 0)
	{
		if (Story == EGarage38::Pilot || Story == EGarage38::Route)
		{
			const int32 NewChoice = Direction > 0 ? 1 : 0;
			if (Story == EGarage38::Pilot && StoryChoice != NewChoice)
			{
				UE_LOG(LogTemp, Display, TEXT("Garage38Preview: highlighted %s without applying to player."),
					NewChoice == 1 ? TEXT("Vivy") : TEXT("Djeff Rei"));
			}
			StoryChoice = NewChoice;
			StoryError.Reset();
		}
		return true;
	}
	if (StoryChoiceCooldown > 0.f) return true;
	StoryChoiceCooldown = 0.18f;
	switch (Story)
	{
	case EGarage38::Intro:
		StorySeconds = 0.f;
		if (++StoryShot >= Garage38::ShotCount)
		{
			Story = EGarage38::Pilot;
			StoryChoice = 0;
			SpawnGarage38Previews(*Bike);
			if (Garage38Previews.ContainsByPredicate([](const TObjectPtr<AMFDragRider>& P){ return IsValid(P.Get()); }))
				Bike->SetGarage38GalleryVisible(true);
			UE_LOG(LogTemp, Display, TEXT("Garage38: pilot selection"));
		}
		break;
	case EGarage38::Pilot:
		bStoryVivy = StoryChoice == 1;
		if (bStoryVivy && !Bike->EnableVivyRide())
		{
			bStoryVivy = false;
			StoryError = TEXT("Le Stunt 38 est indisponible. Choisis Jeff pour partir.");
			break;
		}
		if (!bStoryVivy) Bike->EnableNossenVehicleLook();
		if (UsesMetaHumanPilots())
		{
			if (!Bike->TryGarage38MetaPilot(bStoryVivy))
			{
				UE_LOG(LogTemp, Display, TEXT("Garage38 MetaPilot: original rider retained"));
			}
		}
		ClearGarage38Previews();
		Bike->SetGarage38GalleryVisible(false);
		Story = EGarage38::Route;
		StoryChoice = bStoryVivy ? 1 : 0;
		StoryError.Reset();
		UE_LOG(LogTemp, Display, TEXT("Garage38: pilot %s"), bStoryVivy ? TEXT("Vivy") : TEXT("Jeff"));
		break;
	case EGarage38::Route:
	{
		bStoryRouteQuais = StoryChoice == 1;
		TActorIterator<AMFRaceDirector> Director(GetWorld());
		if (!Director || !Director->StartEvent(Director->FindEvent(Garage38::RouteId(bStoryRouteQuais))))
		{
			StoryError = TEXT("Le départ n'est pas prêt. Réessaie dans un instant.");
			break;
		}
		PC->SetViewTarget(Bike);
		if (Garage38Camera) { Garage38Camera->Destroy(); Garage38Camera = nullptr; }
		StoryError.Reset();
		Story = EGarage38::Racing;
		UE_LOG(LogTemp, Display, TEXT("Garage38: race %s"), Garage38::RouteId(bStoryRouteQuais));
		break;
	}
	case EGarage38::Ending:
		if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->GetPhase() == EMFRacePhase::Finished)
		{
			Director->CancelEvent();
		}
		Bike->SetControlsLocked(false);
		Story = EGarage38::FreeRide;
		UE_LOG(LogTemp, Display, TEXT("Garage38: free ride"));
		break;
	default:
		break;
	}
	return true;
}

void AMFGrenobleGameMode::Garage38AbandonRace()
{
	if (Story != EGarage38::Racing) return;
	// Explicit consent in the pause menu is not an unexpected interruption (which retries at Route).
	// Keep the selected pilot/motorcycle and do not play the finish sequence or award the race.
	Story = EGarage38::FreeRide;
	bStoryWon = false;
	StoryError.Reset();
	UE_LOG(LogTemp, Display, TEXT("Garage38: abandoned to free ride with %s"), bStoryVivy ? TEXT("Vivy") : TEXT("Jeff"));
}

void AMFGrenobleGameMode::TickGarage38(float DeltaSeconds, AMFOpenWorldBike& Bike)
{
	StoryChoiceCooldown = FMath::Max(0.f, StoryChoiceCooldown - DeltaSeconds);
	StorySeconds += DeltaSeconds;
	if (Story == EGarage38::Intro && StorySeconds >= Garage38::ShotSeconds)
	{
		Garage38Input(0);
	}
	if (Garage38Camera && Garage38Modal()) UpdateGarage38Camera(DeltaSeconds, Bike);
	if (Story == EGarage38::Racing)
	{
		if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director)
		{
			if (Director->GetPhase() == EMFRacePhase::Finished)
			{
				FMFRaceHudInfo Result;
				Director->FillHud(Result);
				bStoryWon = Result.bWon;
				// Settle the race before the story owns the control lock.
				Director->CancelEvent();
				Story = EGarage38::Ending;
				Bike.SetControlsLocked(true);
				UE_LOG(LogTemp, Display, TEXT("Garage38: finish %s %.2fs"), bStoryWon ? TEXT("win") : TEXT("finish"), Result.ElapsedS);
			}
			else if (Director->GetPhase() == EMFRacePhase::Idle)
			{
				Story = EGarage38::Route;
				Bike.SetControlsLocked(true);
				StoryError = TEXT("Course interrompue. Choisis un nouveau départ.");
			}
		}
	}
#if !UE_BUILD_SHIPPING
	if (StoryQA.IsEmpty() || StoryChoiceCooldown > 0.f) return;
	StoryQAWait += DeltaSeconds;
	if (StoryQAWait < 0.32f) return;
	StoryQAWait = 0.f;
	if (Story == EGarage38::Pilot)
	{
		Garage38Input(StoryQA.StartsWith(TEXT("vivy"), ESearchCase::IgnoreCase) ? 1 : -1);
		if (StoryQA.EndsWith(TEXT("-gallery")))
		{
			const bool bReady = Garage38Previews.IsValidIndex(StoryChoice) && IsValid(Garage38Previews[StoryChoice]);
			UE_LOG(LogTemp, Display, TEXT("Garage38 Pilot Gallery QA: %s %s, no selection applied."),
				bReady ? TEXT("PASS") : TEXT("unavailable"), *StoryQA);
			StoryQA.Reset();
			return;
		}
		Garage38Input(0);
		if (StoryQA.EndsWith(TEXT("-portrait")) && Story == EGarage38::Route)
		{
			UE_LOG(LogTemp, Display, TEXT("Garage38: portrait selected %s"), *StoryQA);
			StoryQA.Reset(); // stay on the gallery camera for the capture
		}
	}
	else if (Story == EGarage38::Route)
	{
		if (StoryQA.EndsWith(TEXT("-recovery"))) Garage38Input(1);
		Garage38Input(0);
	}
	else if (Story == EGarage38::Racing && StoryQAStops < 90 && !StoryQA.EndsWith(TEXT("-abandon")))
	{
		if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->GetPhase() == EMFRacePhase::Racing)
		{
			TArray<FVector> Line;
			FVector Next, Rival;
			if (Director->GetRaceMapWorld(Line, Next, Rival))
			{
				if (StoryQA.EndsWith(TEXT("-recovery")) && StoryQAStops >= 2 && StoryQAStops < 6)
				{
					const int32 RaceIndex = Director->FindEvent(TEXT("sprint-quais"));
					FMFRaceHudInfo Info;
					Director->FillHud(Info);
					if (RaceIndex != INDEX_NONE && Info.Checkpoint >= 3)
					{
						const auto& Race = Director->GetEvents()[RaceIndex];
						const float GateS = Race.CheckpointS[2];
						FVector2D Centre, Along;
						if (StoryQAStops == 2)
						{
							MFRaceEvents::SampleDense(Race.RouteM, Race.RouteCumulativeM, GateS + 14.f, Centre, Along);
							const auto Past = Centre + 18.f * FVector2D(-Along.Y, Along.X);
							Bike.PlaceAt(FTransform(FRotator::ZeroRotator, Director->ToWorld(Past, Race.RouteZAt(GateS + 14.f))));
						}
						else if (StoryQAStops == 3)
						{
							const bool bRecovered = Director->RecoverBike();
							FMFRaceHudInfo After;
							Director->FillHud(After);
							const bool bPass = Info.bMissedCheckpoint && Info.DistanceToNextM > 9.f && bRecovered
								&& After.Checkpoint == 3 && FMath::IsNearlyEqual(Info.ElapsedS, After.ElapsedS)
								&& FVector2D::Distance(Director->ToCityM(Bike.GetActorLocation()), Race.PointsM[2]) < 15.f;
							UE_LOG(LogTemp, Display, TEXT("Garage38 Recovery QA: %s missed=%d distance=%.1fm recovered=%d clock=%.2f/%.2f point=%d/%d"),
								bPass ? TEXT("PASS") : TEXT("FAIL"), Info.bMissedCheckpoint, Info.DistanceToNextM, bRecovered,
								Info.ElapsedS, After.ElapsedS, After.Checkpoint, After.Checkpoints);
							if (!bPass) { StoryQA.Reset(); return; }
							const float S = GateS - 14.f;
							MFRaceEvents::SampleDense(Race.RouteM, Race.RouteCumulativeM, S, Centre, Along);
							const FVector Start = Director->ToWorld(Centre, Race.RouteZAt(S));
							const FVector Dest = Director->ToWorld(Centre + Along, Race.RouteZAt(S));
							if (!Bike.TryPlaceOnRoad(FTransform((Dest - Start).Rotation(), Start)))
							{
								UE_LOG(LogTemp, Error, TEXT("Garage38 Recovery QA: cannot place before gate 3"));
								StoryQA.Reset(); return;
							}
							Bike.SetDebugInput(0.65f, 0.f, 0.f, false);
						}
						else if (StoryQAStops == 4)
						{
							if (Info.Checkpoint == 3 && Info.ElapsedS < 14.f) return;
							Bike.ClearDebugInput();
							UE_LOG(LogTemp, Display, TEXT("Garage38 Recovery QA: %s drove through the gate, now %d/%d"),
								Info.Checkpoint == 4 ? TEXT("PASS") : TEXT("FAIL"), Info.Checkpoint, Info.Checkpoints);
							if (Info.Checkpoint != 4) { StoryQA.Reset(); return; }
							StoryQAStops = 6;
							return;
						}
						++StoryQAStops;
						return;
					}
				}
				FTransform At = Bike.GetActorTransform();
				Next.Z = At.GetLocation().Z;
				At.SetLocation(Next);
				Bike.PlaceAt(At);
				++StoryQAStops;
			}
		}
	}
	else if (Story == EGarage38::Ending && StoryQAStops > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("Garage38 QA: PASS %s %s, %d checkpoint inputs"),
			bStoryVivy ? TEXT("Vivy") : TEXT("Jeff"), Garage38::RouteId(bStoryRouteQuais), StoryQAStops);
		StoryQA.Reset();
		Garage38Input(0);
	}
#endif
}

bool AMFGrenobleGameMode::Garage38Card(FMFGarage38Card& Out) const
{
	if (!Garage38Modal()) return false;
	Out.Kicker = TEXT("MOTORFIGHTERZ   /   GRENOBLE");
	switch (Story)
	{
	case EGarage38::Boot:
		Out.bStartup = true;
		Out.Title = TEXT("GARAGE 38");
		Out.LineA = BootChoice == 0 ? TEXT("Roule librement, explore la ville et lance tes courses.")
			: BootChoice == 1 ? TEXT("Choisis ton pilote et joue le prologue du Garage 38.")
			: TEXT("Le même prologue et les mêmes pilotes, avec un rendu plus fluide.");
		Out.LineB = bGroundReady ? TEXT("Les trois modes utilisent le même Grenoble.") : TEXT("Chargement de la route…");
		Out.OptionA = TEXT("BALADE LIBRE");
		Out.OptionB = TEXT("HISTOIRE");
		Out.OptionC = TEXT("HISTOIRE FLUIDE");
		Out.Hint = TEXT("Q / D ou croix directionnelle   |   ENTRÉE / CROIX : jouer");
		Out.Selection = BootChoice;
		break;
	case EGarage38::Intro:
		Out.bLetterbox = true;
		Out.Title = TEXT("GARAGE 38");
		if (StoryShot == 0)
		{
			Out.LineA = TEXT("Grenoble. Les dernieres rames traversent Victor-Hugo.");
			Out.LineB = TEXT("Dans le garage, deux moteurs tournent encore.");
		}
		else if (StoryShot == 1)
		{
			Out.LineA = TEXT("KENZO // RADIO");
			Out.LineB = TEXT("Je vous attends sur la ligne. On verra qui tient le rythme.");
		}
		else
		{
			Out.LineA = TEXT("VIVY // GARAGE 38");
			Out.LineB = TEXT("Personne ne roule a ta place. Choisis ton guidon.");
		}
		Out.Hint = TEXT("ENTREE / CROIX : plan suivant");
		break;
	case EGarage38::Pilot:
		Out.bPilotGallery = true;
		Out.Title = TEXT("CHOISIS TON PILOTE");
		Out.LineA = StoryChoice == 1 ? TEXT("VIVY    /    MBK STUNT 38")
			: UsesMetaHumanPilots() ? TEXT("DJEFF REI    /    APERCU SUR BETA 38")
			: TEXT("DJEFF REI    /    MOTO DU GARAGE");
		Out.LineB = StoryError;
		Out.OptionA = TEXT("DJEFF REI   /   MOTO DU GARAGE");
		Out.OptionB = TEXT("VIVY   /   MBK STUNT 38");
		Out.Selection = StoryChoice;
		Out.Hint = TEXT("Q / D ou croix directionnelle   |   ENTREE / CROIX : valider");
		break;
	case EGarage38::Route:
		Out.Title = TEXT("LE PREMIER DEPART");
		Out.LineA = bStoryVivy ? TEXT("VIVY // Le Stunt est pret. Je prends la ligne que tu choisis.")
			: TEXT("JEFF // Pas de grand discours. Montre-moi le premier virage.");
		Out.LineB = StoryError.IsEmpty() ? TEXT("Choisis un sprint. Le chrono part sur la grille.") : StoryError;
		Out.OptionA = TEXT("LES GRANDS COURS");
		Out.OptionB = TEXT("LES QUAIS DE L'ISERE");
		Out.Selection = StoryChoice;
		Out.Hint = TEXT("Q / D ou croix directionnelle   |   ENTREE / CROIX : partir");
		break;
	case EGarage38::Ending:
		Out.bLetterbox = true;
		Out.Title = bStoryWon ? TEXT("GRENOBLE T'A ENTENDU") : TEXT("DEBOUT SUR LA LIGNE");
		Out.LineA = bStoryWon ? TEXT("KENZO // Garde ce rythme. La prochaine, c'est chez moi.")
			: TEXT("KENZO // Le chrono se rattrape. Finir, ca s'apprend pas.");
		Out.LineB = TEXT("GARAGE 38 // Prologue termine. La ville est a toi.");
		Out.Hint = TEXT("ENTREE / CROIX : rouler librement");
		break;
	default:
		return false;
	}
	return true;
}
