// MotorFighterz — NFS-style meeting points in the open world: ride up, press Enter, race.

#include "MFRaceDirector.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MFBikeDefinition.h"
#include "MFCityGenerator.h"
#include "MFCityGarage.h"
#include "MFDragRider.h"
#include "MFGarageSubsystem.h"
#include "MFGrenobleMap.h"
#include "MFOpenWorldBike.h"

namespace MFRaceLook
{
	const TCHAR* Cylinder = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	const TCHAR* Cube = TEXT("/Engine/BasicShapes/Cube.Cube");
	const TCHAR* GlowMaterial = TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial");
	const TCHAR* PlainMaterial = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");

	// Emissive colours stay under ~5, above that the glow saturates to white.
	FLinearColor ForKind(EMFRaceKind Kind)
	{
		switch (Kind)
		{
		case EMFRaceKind::Drag: return FLinearColor(4.f, 1.3f, 0.1f);    // orange
		case EMFRaceKind::Circuit: return FLinearColor(0.4f, 3.5f, 0.6f); // green
		default: return FLinearColor(0.3f, 1.4f, 4.f);                    // blue
		}
	}
	const FLinearColor Checkpoint(0.3f, 2.8f, 3.5f);
	const FLinearColor FinishLine(4.f, 3.3f, 0.6f);
	// Black letters on a glowing panel: lit or coloured text goes dark at dusk.
	const FLinearColor Ink(0.012f, 0.012f, 0.016f);
	const FLinearColor Steel(0.03f, 0.032f, 0.036f);

	constexpr float BeamHeightM = 40.f;
	constexpr float GateHalfWidthM = 7.5f;
	constexpr float GateHeightM = 5.f;
	constexpr float BannerHeightM = 6.6f;    // middle of the banner, above the road
	constexpr float RivalMergeM = 30.f;      // the rival leaves its start lane for the centreline over this distance
	constexpr float AimAheadM = 35.f;        // the HUD arrow points this far along the streets
	constexpr float RadarStepM = 15.f;
}

// OpenCity was retired on 17/12/2026: Grenoble is the only city left.
const TCHAR* AMFRaceDirector::CityMap = TEXT("/Game/MotorFighterz/Maps/Grenoble");
const TCHAR* AMFRaceDirector::GrenoblePrefix = TEXT("grenoble-");

AMFRaceDirector::AMFRaceDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

UStaticMeshComponent* AMFRaceDirector::AddShape(const TCHAR* Name, const TCHAR* MeshPath)
{
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), Name));
	Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, MeshPath));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetupAttachment(Root);
	Mesh->RegisterComponent();
	return Mesh;
}

UMaterialInstanceDynamic* AMFRaceDirector::Glow(UStaticMeshComponent* Mesh, const FLinearColor& Color)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, MFRaceLook::GlowMaterial);
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
	Material->SetVectorParameterValue(TEXT("Color"), Color);
	Mesh->SetMaterial(0, Material);
	return Material;
}

void AMFRaceDirector::Paint(UStaticMeshComponent* Mesh, const FLinearColor& Color)
{
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, MFRaceLook::PlainMaterial))
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Mesh->SetMaterial(0, Material);
	}
}

UTextRenderComponent* AMFRaceDirector::AddText(const FString& Words, float SizeCm, const FVector& World, const FRotator& Rotation)
{
	UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this, MakeUniqueObjectName(this, UTextRenderComponent::StaticClass(), TEXT("MarkerLabel")));
	Label->SetupAttachment(Root);
	Label->RegisterComponent();
	Label->SetText(FText::FromString(Words));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetWorldSize(SizeCm);
	Label->SetTextRenderColor(MFRaceLook::Ink.ToFColor(true));
	Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Label->SetCastShadow(false);
	Label->SetWorldLocationAndRotation(World, Rotation);
	MarkerLabels.Add(Label);
	return Label;
}

void AMFRaceDirector::BeginPlay()
{
	Super::BeginPlay();
	if (!bHasFrame)
	{
		// The grid city makes its own events; Grenoble's game mode has already called SetupGrenoble.
		City = TActorIterator<AMFCityGenerator>(GetWorld()) ? *TActorIterator<AMFCityGenerator>(GetWorld()) : nullptr;
		if (City)
		{
			Frame = City->GetActorTransform();
			bHasFrame = true;
			Events = MFRaceEvents::MakeCityEvents(City->BlockSizeM + City->RoadWidthM, City->BlocksX, City->BlocksY);
			LoadBestTimes();
			BuildMarkers();
			// Back from the drag game (?Spot=<event id>): start at that meeting point.
			if (const AGameModeBase* GameMode = GetWorld()->GetAuthGameMode())
			{
				const FString Spot = UGameplayStatics::ParseOption(GameMode->OptionsString, TEXT("Spot"));
				SpotId = Spot.IsEmpty() ? NAME_None : FName(*Spot);
			}
		}
	}

	// The checkpoint gate: two pillars and a crossbar, moved from checkpoint to checkpoint.
	for (const TCHAR* Name : { TEXT("GateLeft"), TEXT("GateRight"), TEXT("GateTop") })
	{
		UStaticMeshComponent* Part = AddShape(Name, MFRaceLook::Cube);
		GateParts.Add(Part);
		GateMaterials.Add(Glow(Part, MFRaceLook::Checkpoint));
	}
	ShowGate(false);

	// The rival: the same puppet as the player, in rival colours (or a city rider's own bike for a duel).
	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Rival = GetWorld()->SpawnActor<AMFDragRider>(AMFDragRider::StaticClass(), GetActorTransform(), Params);
	if (Rival)
	{
		const FMFBikeLook Look = CurrentBikeLook();
		RivalWheelbaseCm = Look.WheelbaseCm;
		Rival->ApplyLook(Look);
		Rival->SetRivalLivery(true);
		Rival->SetRiderVisible(true);
		Rival->SetActorEnableCollision(false);
		Rival->SetActorHiddenInGame(true);
	}
}

bool AMFRaceDirector::SetupGrenoble(const AMFGrenobleMap& Map)
{
	Frame = Map.GetFrameTransform();
	bHasFrame = true;
	bGrenoble = true;
	City = nullptr;
	const FString Path = FPaths::ProjectContentDir() / CoursesFile;
	FString Json;
	FString Error;
	TArray<FMFRaceEventDef> Parsed;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		UE_LOG(LogTemp, Warning, TEXT("MFRace: %s missing, no race in Grenoble (Tools/Grenoble/build_grenoble_courses.py writes it)"), *Path);
		return false;
	}
	if (!MFRaceEvents::ParseGrenobleCourses(Json, Parsed, Loops, Error))
	{
		UE_LOG(LogTemp, Warning, TEXT("MFRace: %s: %s"), *Path, *Error);
		return false;
	}
	for (FMFRaceEventDef& Event : Parsed)
	{
		Event.Id = FName(*(FString(GrenoblePrefix) + Event.Id.ToString()));
	}
	Events = MoveTemp(Parsed);
	LoadBestTimes();
	BuildMarkers();
	UE_LOG(LogTemp, Display, TEXT("MFRace: Grenoble, %d races on the real streets, %d loops for the city's riders"), Events.Num(), Loops.Num());
	return true;
}

void AMFRaceDirector::LoadBestTimes()
{
	BestTimes.Reset();
	const UGameInstance* GameInstance = GetGameInstance();
	if (const UMFGarageSubsystem* Garage = GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr)
	{
		for (const FMFRaceEventDef& Event : Events)
		{
			const float Best = Garage->GetCityBestTime(Event.Id);
			if (Best > 0.f) BestTimes.Add(Event.Id, Best);
		}
	}
}

int32 AMFRaceDirector::FindEvent(const FString& Id) const
{
	for (int32 i = 0; i < Events.Num(); ++i)
	{
		const FString Name = Events[i].Id.ToString();
		if (Name == Id || Name == FString(GrenoblePrefix) + Id)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

void AMFRaceDirector::BuildMarkers()
{
	for (int32 i = 0; i < Events.Num(); ++i)
	{
		const FMFRaceEventDef& Event = Events[i];
		const FVector2D At = Event.PointsM[0];
		// A real route knows the height of its road: the tiles may still be waiting for their collision.
		const float Z = Event.HasRoute() && Event.RouteZCm.Num() ? Event.RouteZCm[0] : GroundZ(At);
		const FLinearColor Color = MFRaceLook::ForKind(Event.Kind);

		// A tall thin beam seen from across town, and a glowing pad on the road.
		UStaticMeshComponent* Beam = AddShape(TEXT("MarkerBeam"), MFRaceLook::Cylinder);
		Beam->SetWorldLocation(ToWorld(At, Z + MFRaceLook::BeamHeightM * 50.f));
		Beam->SetWorldScale3D(FVector(0.8f, 0.8f, MFRaceLook::BeamHeightM));
		Glow(Beam, Color);
		MarkerMeshes.Add(Beam);

		UStaticMeshComponent* Pad = AddShape(TEXT("MarkerPad"), MFRaceLook::Cylinder);
		Pad->SetWorldLocation(ToWorld(At, Z + 8.f));
		Pad->SetWorldScale3D(FVector(MeetRadiusM * 1.6f, MeetRadiusM * 1.6f, 0.04f));
		Glow(Pad, Color * 0.35f);
		MarkerMeshes.Add(Pad);

		AddBanner(Event, Z);
	}
}

void AMFRaceDirector::AddBanner(const FMFRaceEventDef& Event, float ZCm)
{
	const FVector2D At = Event.PointsM[0];
	const FVector2D Dir = Event.StartDirection();
	const FVector2D Right(-Dir.Y, Dir.X);
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)) + FrameYaw();
	// Across the whole road, and wide enough for the name (the letters are about 0.45 of their height wide).
	constexpr float TitleCm = 60.f;
	const float RoadM = Event.LaneOffsetM * 4.f + 1.f;
	const float WidthM = FMath::Clamp(FMath::Max(RoadM, Event.Name.Len() * TitleCm * 0.0045f + 1.4f), 6.f, 17.f);
	const float MidZ = ZCm + MFRaceLook::BannerHeightM * 100.f;
	const FRotator Rotation(0.f, Yaw, 0.f);

	UStaticMeshComponent* Panel = AddShape(TEXT("MarkerBanner"), MFRaceLook::Cube);
	Panel->SetWorldLocationAndRotation(ToWorld(At, MidZ), Rotation);
	Panel->SetWorldScale3D(FVector(0.3f, WidthM, 1.5f));
	Glow(Panel, MFRaceLook::ForKind(Event.Kind) * 0.3f);
	MarkerMeshes.Add(Panel);
	for (const float Side : { -1.f, 1.f })
	{
		UStaticMeshComponent* Pole = AddShape(TEXT("MarkerPole"), MFRaceLook::Cylinder);
		const float PoleM = (MidZ - ZCm) / 100.f - 0.75f;
		Pole->SetWorldLocationAndRotation(ToWorld(At + Right * Side * (WidthM * 0.5f - 0.15f), ZCm + PoleM * 50.f), Rotation);
		Pole->SetWorldScale3D(FVector(0.22f, 0.22f, PoleM));
		Paint(Pole, MFRaceLook::Steel);
		MarkerMeshes.Add(Pole);
	}
	// Both faces: riders come up to the start from behind, and the others meet it head on.
	const FString Sub = Event.Kind == EMFRaceKind::Drag ? FString(TEXT("DRAG  ·  402 M  ·  RENDEZ-VOUS"))
		: FString::Printf(TEXT("%s  ·  %s  ·  RENDEZ-VOUS"), *Event.KindLabel(), *FString::Printf(TEXT("%.1f KM"), Event.RouteLengthM() / 1000.f).Replace(TEXT("."), TEXT(",")));
	for (const float Face : { -1.f, 1.f })
	{
		const FRotator Facing(0.f, Yaw + (Face < 0.f ? 180.f : 0.f), 0.f);
		AddText(Event.Name, TitleCm, ToWorld(At + Dir * Face * 0.16f, MidZ + 28.f), Facing);
		AddText(Sub, 26.f, ToWorld(At + Dir * Face * 0.16f, MidZ - 38.f), Facing);
	}
}

void AMFRaceDirector::ShowMarkers(bool bVisible)
{
	for (UStaticMeshComponent* Mesh : MarkerMeshes)
	{
		Mesh->SetVisibility(bVisible);
	}
	for (UTextRenderComponent* Label : MarkerLabels)
	{
		Label->SetVisibility(bVisible);
	}
}

AMFOpenWorldBike* AMFRaceDirector::GetBike() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
}

FMFBikeLook AMFRaceDirector::CurrentBikeLook() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UMFGarageSubsystem* Garage = GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	const UMFBikeDefinition* Bike = Garage ? Garage->GetCurrentBike() : nullptr;
	return Bike ? Bike->Look : FMFBikeLook();
}

float AMFRaceDirector::FrameYaw() const
{
	return bHasFrame ? Frame.Rotator().Yaw : 0.f;
}

FVector2D AMFRaceDirector::ToCityM(const FVector& World) const
{
	const FVector Local = bHasFrame ? Frame.InverseTransformPosition(World) : World;
	return FVector2D(Local.X, Local.Y) / 100.f;
}

FVector AMFRaceDirector::ToWorld(const FVector2D& CityM, float ZCm) const
{
	const FVector Local(CityM.X * 100.f, CityM.Y * 100.f, ZCm);
	return bHasFrame ? Frame.TransformPosition(Local) : Local;
}

float AMFRaceDirector::GroundZ(const FVector2D& CityM) const
{
	// Local height of the road at this point (the city ground answers visibility traces).
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MFRaceGround), false, this);
	if (Rival)
	{
		Query.AddIgnoredActor(Rival);
	}
	if (const AMFOpenWorldBike* Bike = GetBike())
	{
		Query.AddIgnoredActor(Bike);
	}
	if (GetWorld()->LineTraceSingleByChannel(Hit, ToWorld(CityM, 3000.f), ToWorld(CityM, -3000.f), ECC_Visibility, Query))
	{
		return bHasFrame ? Frame.InverseTransformPosition(Hit.ImpactPoint).Z : Hit.ImpactPoint.Z;
	}
	return 0.f;
}

float AMFRaceDirector::RoadZ(const FVector2D& CityM, float HintCm) const
{
	// From 2.5 m above the expected road: a bridge deck over a street is higher, the road under a bridge lower.
	FHitResult Hit;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MFRaceRoad), false, this);
	if (Rival)
	{
		Query.AddIgnoredActor(Rival);
	}
	if (const AMFOpenWorldBike* Bike = GetBike())
	{
		Query.AddIgnoredActor(Bike);
	}
	if (GetWorld()->LineTraceSingleByChannel(Hit, ToWorld(CityM, HintCm + 250.f), ToWorld(CityM, HintCm - 800.f), ECC_Visibility, Query)
		&& !Hit.bStartPenetrating)
	{
		const float Z = bHasFrame ? Frame.InverseTransformPosition(Hit.ImpactPoint).Z : Hit.ImpactPoint.Z;
		if (Z < HintCm + 120.f)
		{
			return Z;
		}
	}
	return HintCm;
}

int32 AMFRaceDirector::FindNearbyEvent() const
{
	const AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || FMath::Abs(Bike->GetSpeedKmh()) > MeetMaxSpeedKmh)
	{
		return INDEX_NONE;
	}
	const FVector2D At = ToCityM(Bike->GetActorLocation());
	for (int32 i = 0; i < Events.Num(); ++i)
	{
		if (FVector2D::Distance(At, Events[i].PointsM[0]) <= MeetRadiusM)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

bool AMFRaceDirector::HandleAction()
{
	if (Phase == EMFRacePhase::Idle && NearbyIndex != INDEX_NONE)
	{
		// No racing on duty: the client or the order gets off first.
		if (const AMFOpenWorldBike* Bike = GetBike(); Bike && (Bike->HasPassenger() || Bike->HasCargo()))
		{
			if (UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr)
			{
				Garage->PostNotice(TEXT("PAS DE COURSE EN SERVICE"), Bike->HasCargo() ? FString(TEXT("Livre d'abord la commande, puis reviens au rendez-vous"))
					: FString(TEXT("Dépose d'abord ton client, puis reviens au rendez-vous")), FLinearColor(1.f, 0.78f, 0.05f));
			}
			return true;
		}
		StartEvent(NearbyIndex);
		return true;
	}
	if (Phase == EMFRacePhase::Finished)
	{
		CancelEvent();
		return true;
	}
	return Phase != EMFRacePhase::Idle;
}

bool AMFRaceDirector::CanStart() const
{
	for (TActorIterator<AMFCityGarage> Workshop(GetWorld()); Workshop; ++Workshop)
	{
		if (Workshop->IsOpen()) return false;
	}
	return GetBike() && bHasFrame && Phase != EMFRacePhase::Countdown && Phase != EMFRacePhase::Racing;
}

bool AMFRaceDirector::StartEvent(int32 Index)
{
	if (!Events.IsValidIndex(Index) || !CanStart())
	{
		return false;
	}
	// A drag is raced here too, a quarter mile against the rival in the next lane: the separate
	// drag strip maps were removed when Grenoble became the only map.
	DuelRacerId = NAME_None;
	DuelRacerName.Reset();
	if (!Begin(Events[Index], CurrentBikeLook(), RivalPace * Events[Index].PaceMultiplier, true))
	{
		return false;
	}
	ActiveIndex = Index;
	return true;
}

const AMFDragRider* AMFRaceDirector::GetRivalForQA() const
{
	return Rival.Get();
}

bool AMFRaceDirector::StartDuel(const FMFRaceEventDef& Duel, const FMFBikeLook& RivalLook, const FLinearColor& RivalPaint, FName RacerId, FName BikeId,
	const FString& RacerName, float Pace)
{
	if (!Duel.HasRoute() || Duel.PointsM.Num() < 2 || !CanStart())
	{
		return false;
	}
	if (!Begin(Duel, RivalLook, Pace, false, RivalPaint))
	{
		return false;
	}
	ActiveIndex = INDEX_NONE;
	DuelRacerId = RacerId;
	DuelRacerName = RacerName;
	if (Rival)
	{
		Rival->SetBikeVisualIdentity(BikeId);
		Rival->TryGrenobleStreetPilot(RacerId);
	}
	UE_LOG(LogTemp, Display, TEXT("MFRace: duel contre %s, %.0f m"), *RacerName, Duel.RouteLengthM());
	return true;
}

bool AMFRaceDirector::Begin(const FMFRaceEventDef& Event, const FMFBikeLook& RivalLook, float Pace, bool bRivalLivery,
	const FLinearColor& RivalPaint)
{
	AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || Event.PointsM.Num() < 2)
	{
		return false;
	}
	Active = Event;
	bActive = true;
	const FVector2D Dir = Active.StartDirection();
	const FVector2D Right(-Dir.Y, Dir.X); // Unreal: X forward, Y right
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)) + FrameYaw();
	const float Lane = Active.LaneOffsetM;
	const bool bStreets = Active.HasRoute();

	// Bike on the right-hand lane, rival on the left, both on the start line.
	const FVector2D PlayerStart = Active.PointsM[0] + Right * Lane;
	const float StartZ = bStreets && Active.RouteZCm.Num() ? RoadZ(PlayerStart, Active.RouteZCm[0]) : GroundZ(PlayerStart);
	Bike->PlaceAt(FTransform(FRotator(0.f, Yaw, 0.f), ToWorld(PlayerStart, StartZ)));
	Bike->SetControlsLocked(true);

	ActivePath = Active.FlattenPath();
	ActivePathCumM = MFRaceEvents::Cumulative(ActivePath);
	TArray<FVector2D> RivalPath = ActivePath;
	if (bStreets)
	{
		// The streets: from its lane onto the centreline over the first metres, then the speeds of every bend.
		for (int32 i = 0; i < RivalPath.Num() && ActivePathCumM[i] < MFRaceLook::RivalMergeM; ++i)
		{
			RivalPath[i] -= Right * Lane * (1.f - ActivePathCumM[i] / MFRaceLook::RivalMergeM);
		}
		RivalRunner.ResetOnStreets(RivalPath, Bike->GetStats(), Pace);
	}
	else
	{
		// The grid: the rival rides the centre line; on a drag it keeps its own lane all the way.
		for (int32 i = 0; i < RivalPath.Num(); ++i)
		{
			if (i == 0 || Active.Kind == EMFRaceKind::Drag)
			{
				RivalPath[i] -= Right * Lane;
			}
		}
		RivalRunner.Reset(RivalPath, Bike->GetStats(), Pace);
	}
	if (Rival)
	{
		RivalWheelbaseCm = RivalLook.WheelbaseCm;
		Rival->ResetGrenobleStreetPilot();
		Rival->ApplyLook(RivalLook);
		Rival->SetRivalLivery(bRivalLivery);
		if (bRivalLivery) Rival->TryGaragePilot(TEXT("sacha"));
		Rival->SetBodyPaintColor(RivalPaint.A > 0.f, RivalPaint);
		Rival->SetActorHiddenInGame(false);
	}
	PoseRival(0.f);

	// The radar's copy of the route: one lap, a point every ~15 m.
	RaceMapWorld.Reset();
	const TArray<FVector2D> Lap = bStreets ? Active.RouteM : ActivePath;
	const TArray<float> LapCum = MFRaceEvents::Cumulative(Lap);
	const float LapM = LapCum.Num() ? LapCum.Last() : 0.f;
	for (float S = 0.f; ; S += MFRaceLook::RadarStepM)
	{
		FVector2D Pos, Along;
		MFRaceEvents::SampleDense(Lap, LapCum, FMath::Min(S, LapM), Pos, Along);
		RaceMapWorld.Add(ToWorld(Pos));
		if (S >= LapM)
		{
			break;
		}
	}

	Progress.Begin(Active, CheckpointRadiusM);
	Phase = EMFRacePhase::Countdown;
	PhaseTimeS = 0.f;
	PlayerTimeS = 0.f;
	bWon = false;
	bNewBest = false;
	MoneyEarned = 0;
	ShowMarkers(false);
	PlaceGate();
	ShowGate(true);
	return true;
}

bool AMFRaceDirector::CanRestartEvent() const
{
	return bActive && Phase == EMFRacePhase::Racing && Events.IsValidIndex(ActiveIndex) && DuelRacerId.IsNone();
}

bool AMFRaceDirector::RestartEvent()
{
	if (!CanRestartEvent()) return false;
	const FMFRaceEventDef& Event = Events[ActiveIndex];
	if (!Begin(Event, CurrentBikeLook(), RivalPace * Event.PaceMultiplier, true)) return false;
	UE_LOG(LogTemp, Display, TEXT("MFRace: restarted %s"), *Event.Id.ToString());
	return true;
}

bool AMFRaceDirector::CanRecoverBike() const
{
	return bGrenoble && CanRestartEvent() && Active.HasRoute();
}

bool AMFRaceDirector::RecoverBike()
{
	AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || !CanRecoverBike() || FMath::Abs(Bike->GetSpeedKmh()) > 10.f) return false;

	const float Previous = Progress.GetPreviousDistanceM();
	// Never place in front of the last cleared gate. Try the centre and adjacent lanes;
	// a live ground trace and bike-box overlap reject missing collision and walls.
	for (const float Back : {0.f, 3.f, 7.f, 12.f})
	{
		const float S = FMath::Max(Previous - Back, 0.f);
		FVector2D Centre, Along;
		MFRaceEvents::SampleDense(ActivePath, ActivePathCumM, S, Centre, Along);
		const FVector2D Side(-Along.Y, Along.X);
		const FRotator Yaw(0.f, FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)) + FrameYaw(), 0.f);
		for (const float Lane : {0.f, 2.f, -2.f})
		{
			const FVector At = ToWorld(Centre + Side * Lane, Active.RouteZAt(S));
			if (Bike->TryPlaceOnRoad(FTransform(Yaw, At)))
			{
				UE_LOG(LogTemp, Display, TEXT("MFRace: recovered %s at %.1fm, next %d/%d, clock %.2f"),
					*Active.Id.ToString(), S, Progress.GetNextIndex() + 1, Progress.GetCheckpointCount(), Progress.GetElapsedS());
				return true;
			}
		}
	}
	return false;
}

bool AMFRaceDirector::CanAbandonEvent() const
{
	return bActive && (Phase == EMFRacePhase::Countdown || Phase == EMFRacePhase::Racing);
}

bool AMFRaceDirector::AbandonEvent()
{
	if (!CanAbandonEvent()) return false;
	UE_LOG(LogTemp, Display, TEXT("MFRace: abandoned %s (%s; no settlement)"),
		*Active.Id.ToString(), DuelRacerId.IsNone() ? TEXT("event") : TEXT("duel"));
	// This deliberately never calls Finish. Keep the rival distance so the duel puppet can rejoin its loop.
	CancelEvent();
	return true;
}

void AMFRaceDirector::CancelEvent()
{
	if (AMFOpenWorldBike* Bike = GetBike())
	{
		Bike->SetControlsLocked(false);
	}
	Phase = EMFRacePhase::Idle;
	ActiveIndex = INDEX_NONE;
	bActive = false;
	DuelRacerId = NAME_None;
	PhaseTimeS = 0.f;
	ShowGate(false);
	if (Rival)
	{
		Rival->SetActorHiddenInGame(true);
		Rival->ResetGrenobleStreetPilot();
	}
	ShowMarkers(true);
}

void AMFRaceDirector::ShowGate(bool bVisible)
{
	for (UStaticMeshComponent* Part : GateParts)
	{
		Part->SetVisibility(bVisible);
	}
}

void AMFRaceDirector::PlaceGate()
{
	if (!bActive || GateParts.Num() < 3 || Progress.IsFinished())
	{
		ShowGate(false);
		return;
	}
	// Across the road, square to the way the rider arrives.
	const TArray<FVector2D>& Checkpoints = Progress.GetCheckpoints();
	const int32 Next = Progress.GetNextIndex();
	const FVector2D Target = Checkpoints[Next];
	FVector2D Dir;
	float Z = 0.f;
	float W = MFRaceLook::GateHalfWidthM;
	const int32 PerLap = Active.CheckpointS.Num();
	if (Active.HasRoute() && PerLap > 0)
	{
		// The street's own direction a few metres before the checkpoint, its road height, its width.
		const float S = Active.CheckpointS[Next % PerLap];
		FVector2D Pos;
		MFRaceEvents::SampleDense(Active.RouteM, Active.RouteCumulativeM, FMath::Max(S - 3.f, 0.f), Pos, Dir);
		Z = RoadZ(Target, Active.RouteZAt(S));
		W = FMath::Clamp(Active.LaneOffsetM * 2.f + 1.5f, 4.5f, MFRaceLook::GateHalfWidthM);
	}
	else
	{
		const FVector2D From = Next > 0 ? Checkpoints[Next - 1] : Active.PointsM[0];
		Dir = (Target - From).GetSafeNormal();
		Z = GroundZ(Target);
	}
	const FVector2D Right(-Dir.Y, Dir.X);
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)) + FrameYaw();
	const float H = MFRaceLook::GateHeightM;

	GateParts[0]->SetWorldLocationAndRotation(ToWorld(Target - Right * W, Z + H * 50.f), FRotator(0.f, Yaw, 0.f));
	GateParts[0]->SetWorldScale3D(FVector(0.5f, 0.5f, H));
	GateParts[1]->SetWorldLocationAndRotation(ToWorld(Target + Right * W, Z + H * 50.f), FRotator(0.f, Yaw, 0.f));
	GateParts[1]->SetWorldScale3D(FVector(0.5f, 0.5f, H));
	GateParts[2]->SetWorldLocationAndRotation(ToWorld(Target, Z + H * 100.f), FRotator(0.f, Yaw, 0.f));
	GateParts[2]->SetWorldScale3D(FVector(0.5f, W * 2.f + 0.5f, 0.5f));

	const bool bFinishLine = Next == Checkpoints.Num() - 1;
	for (UMaterialInstanceDynamic* Material : GateMaterials)
	{
		Material->SetVectorParameterValue(TEXT("Color"), bFinishLine ? MFRaceLook::FinishLine : MFRaceLook::Checkpoint);
	}
}

void AMFRaceDirector::PoseRival(float DeltaS)
{
	if (!Rival)
	{
		return;
	}
	const FVector2D Pos = RivalRunner.GetPositionM();
	const float HeadingRad = FMath::DegreesToRadians(RivalRunner.GetHeadingDeg());
	const FVector2D Forward(FMath::Cos(HeadingRad), FMath::Sin(HeadingRad));
	// The puppet's origin is its rear contact patch: put the middle of the bike on the line.
	const FVector2D Rear = Pos - Forward * (RivalWheelbaseCm * 0.005f);
	const float Z = bActive && Active.HasRoute() ? RoadZ(Pos, Active.RouteZAt(RivalRunner.GetDistanceM())) : GroundZ(Pos);
	Rival->SetActorLocationAndRotation(ToWorld(Rear, Z), FRotator(0.f, RivalRunner.GetHeadingDeg() + FrameYaw(), 0.f));
	Rival->ApplyFreeRideState(RivalRunner.GetSpeedMps(), RivalRunner.GetLeanDeg(), false, RivalRunner.IsShifting(), FMath::Max(DeltaS, 1e-3f));
}

void AMFRaceDirector::Finish()
{
	if (Phase != EMFRacePhase::Racing || !bActive) return;
	PlayerTimeS = Progress.GetElapsedS();
	bWon = !(RivalRunner.IsFinished() && RivalRunner.GetFinishTimeS() < PlayerTimeS);
	const bool bDuel = !DuelRacerId.IsNone();
	UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	if (bDuel)
	{
		// A duel has no record: money and the win against that rider.
		bNewBest = false;
		MoneyEarned = Garage ? Garage->ReportStreetDuel(DuelRacerId, DuelRacerName, bWon, Active.WinReward, Active.FinishReward) : 0;
	}
	else
	{
		const float* Best = BestTimes.Find(Active.Id);
		bNewBest = !Best || PlayerTimeS < *Best;
		if (bNewBest)
		{
			BestTimes.Add(Active.Id, PlayerTimeS);
		}
		MoneyEarned = Garage ? Garage->ReportCityRace(Active.Id, bWon, PlayerTimeS, Active.WinReward, Active.FinishReward) : 0;
	}
	Phase = EMFRacePhase::Finished;
	PhaseTimeS = 0.f;
	ShowGate(false);
	UE_LOG(LogTemp, Display, TEXT("MFRace: %s %s en %.2f s (rival %.2f s) -> %s"), bDuel ? TEXT("DUEL") : *Active.KindLabel(),
		bDuel ? *DuelRacerName : *Active.Name, PlayerTimeS, RivalRunner.GetFinishTimeS(), bWon ? TEXT("victoire") : TEXT("defaite"));
}

void AMFRaceDirector::Tick(float DeltaS)
{
	Super::Tick(DeltaS);
	if (!bHasFrame)
	{
		return;
	}
	PhaseTimeS += DeltaS;
	AMFOpenWorldBike* Bike = GetBike();

	switch (Phase)
	{
	case EMFRacePhase::Idle:
		if (!SpotId.IsNone() && Bike)
		{
			PlaceBikeAtSpot();
		}
		NearbyIndex = FindNearbyEvent();
		break;

	case EMFRacePhase::Countdown:
		if (PhaseTimeS >= CountdownS)
		{
			Phase = EMFRacePhase::Racing;
			PhaseTimeS = 0.f;
			if (Bike)
			{
				Bike->SetControlsLocked(false);
			}
		}
		break;

	case EMFRacePhase::Racing:
		if (!Bike)
		{
			CancelEvent();
			break;
		}
		RivalRunner.Step(DeltaS);
		PoseRival(DeltaS);
		if (Progress.Update(ToCityM(Bike->GetActorLocation()), DeltaS))
		{
			if (Progress.IsFinished())
			{
				Finish();
			}
			else
			{
				PlaceGate();
			}
		}
		break;

	case EMFRacePhase::Finished:
		// The rival rolls on to its own finish line while the results are up.
		RivalRunner.Step(DeltaS);
		PoseRival(DeltaS);
		if (PhaseTimeS >= ResultsS)
		{
			CancelEvent();
		}
		break;
	}
}

void AMFRaceDirector::FillHud(FMFRaceHudInfo& Out) const
{
	Out = FMFRaceHudInfo();
	Out.Phase = Phase;
	if (Phase == EMFRacePhase::Idle)
	{
		if (Events.IsValidIndex(NearbyIndex))
		{
			const FMFRaceEventDef& Event = Events[NearbyIndex];
			Out.bPromptVisible = true;
			Out.PromptKind = Event.KindLabel();
			Out.PromptName = Event.Name;
			Out.PromptLengthM = Event.RouteLengthM();
			Out.PromptReward = Event.WinReward;
			Out.Difficulty = Event.Difficulty;
			const float* Best = BestTimes.Find(Event.Id);
			Out.PromptBestS = Best ? *Best : -1.f;
		}
		return;
	}
	if (!bActive)
	{
		return;
	}
	const FMFRaceEventDef& Event = Active;
	Out.bDuel = !DuelRacerId.IsNone();
	Out.bCanRestart = CanRestartEvent();
	Out.bCanRecover = CanRecoverBike();
	Out.RivalName = DuelRacerName;
	Out.Kind = Out.bDuel ? FString(TEXT("DUEL DE RUE")) : Event.KindLabel();
	Out.Name = Out.bDuel ? FString::Printf(TEXT("contre %s"), *DuelRacerName) : Event.Name;
	Out.Difficulty = Event.Difficulty;
	Out.MoneyEarned = MoneyEarned;
	Out.CountdownS = FMath::Max(CountdownS - PhaseTimeS, 0.f);
	Out.ElapsedS = Phase == EMFRacePhase::Finished ? PlayerTimeS : Progress.GetElapsedS();
	Out.Checkpoint = FMath::Min(Progress.GetNextIndex() + 1, Progress.GetCheckpointCount());
	Out.Checkpoints = Progress.GetCheckpointCount();
	Out.Lap = Progress.GetLap();
	Out.Laps = Progress.GetLaps();
	Out.bWon = bWon;
	Out.bNewBest = bNewBest;
	Out.RivalTimeS = RivalRunner.GetFinishTimeS();
	Out.NextStreet = Progress.GetNextStreet();
	const float* Best = Out.bDuel ? nullptr : BestTimes.Find(Event.Id);
	Out.BestS = Best ? *Best : -1.f;

	if (const AMFOpenWorldBike* Bike = GetBike())
	{
		const FVector2D At = ToCityM(Bike->GetActorLocation());
		const float Done = Progress.GetDistanceDoneM(At);
		FVector2D Aim = Progress.GetNextCheckpoint();
		Out.DistanceToNextM = (Aim - At).Size();
		if (Event.HasRoute() && ActivePathCumM.Num() == ActivePath.Num() && ActivePath.Num() >= 2)
		{
			// Along the streets: what is left to the checkpoint, and an arrow to the line a little further on.
			const float NextS = Progress.GetNextDistanceM();
			// A projection onto a road is not proof of crossing the gate: the rider may be on
			// a parallel street. Never show 0 m while the physical checkpoint is still away.
			Out.DistanceToNextM = FMath::Max(NextS - Done, Out.DistanceToNextM);
			Out.bMissedCheckpoint = Progress.IsPastMissedCheckpoint(At);
			if (!Out.bMissedCheckpoint)
			{
				FVector2D Along;
				MFRaceEvents::SampleDense(ActivePath, ActivePathCumM, FMath::Min(Done + MFRaceLook::AimAheadM, NextS), Aim, Along);
			}
		}
		const FVector2D ToAim = Aim - At;
		const float WantedDeg = FMath::RadiansToDegrees(FMath::Atan2(ToAim.Y, ToAim.X)) + FrameYaw();
		Out.BearingDeg = FMath::FindDeltaAngleDegrees(Bike->GetActorRotation().Yaw, WantedDeg);
		Out.GapM = Done - RivalRunner.GetDistanceM();
		Out.Position = Phase == EMFRacePhase::Finished ? (bWon ? 1 : 2) : (Out.GapM >= 0.f ? 1 : 2);
	}
}

bool AMFRaceDirector::GetMeetingTransform(const FString& EventId, FTransform& Out) const
{
	const int32 Index = FindEvent(EventId);
	if (Index == INDEX_NONE || !bHasFrame)
	{
		return false;
	}
	// A few metres before the meeting point, on the right-hand lane, facing it.
	const FMFRaceEventDef& Event = Events[Index];
	const FVector2D Dir = Event.StartDirection();
	const FVector2D Right(-Dir.Y, Dir.X);
	const FVector2D At = Event.PointsM[0] - Dir * 15.f + Right * Event.LaneOffsetM;
	const float Z = Event.HasRoute() && Event.RouteZCm.Num() ? Event.RouteZCm[0] : GroundZ(At);
	Out = FTransform(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)) + FrameYaw(), 0.f), ToWorld(At, Z));
	return true;
}

void AMFRaceDirector::PlaceBikeAtSpot()
{
	AMFOpenWorldBike* Bike = GetBike();
	FTransform Start;
	const bool bFound = GetMeetingTransform(SpotId.ToString(), Start);
	SpotId = NAME_None;
	if (Bike && bFound)
	{
		Bike->PlaceAt(Start);
	}
}

bool AMFRaceDirector::GetRaceMap(TArray<FVector2D>& OutRoute, FVector2D& OutNext, FVector2D& OutRival) const
{
	if ((Phase != EMFRacePhase::Countdown && Phase != EMFRacePhase::Racing) || !bActive)
	{
		return false;
	}
	OutRoute = ActivePath;
	OutNext = Progress.GetNextCheckpoint();
	OutRival = RivalRunner.GetPositionM();
	return true;
}

bool AMFRaceDirector::GetRaceMapWorld(TArray<FVector>& OutRoute, FVector& OutNext, FVector& OutRival) const
{
	if ((Phase != EMFRacePhase::Countdown && Phase != EMFRacePhase::Racing) || !bActive)
	{
		return false;
	}
	OutRoute = RaceMapWorld;
	OutNext = ToWorld(Progress.GetNextCheckpoint());
	OutRival = ToWorld(RivalRunner.GetPositionM());
	return true;
}
