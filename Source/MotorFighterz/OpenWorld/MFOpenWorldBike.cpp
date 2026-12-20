// MotorFighterz — rideable bike for the open world (arcade, keyboard or pad).

#include "MFOpenWorldBike.h"

#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/AudioComponent.h"
#include "Components/InputComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "HAL/PlatformProcess.h"
#include "MFBikeDefinition.h"
#include "MFCityGenerator.h"
#include "MFGrenobleMap.h"
#include "MFGrenobleGameMode.h"
#include "MFDragRider.h"
#include "MFGarageSubsystem.h"
#include "MFLocalRadioComponent.h"
#include "MFRaceDirector.h"
#include "MFCityGarage.h"
#include "MFStreetRacers.h"
#include "MFTaxiService.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundWave.h"
#include "UnrealClient.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace MFOpenWorld
{
	// The collision box floats a little above the road so sweeps never scrape the ground.
	constexpr float BoxHalfHeightCm = 50.f;
	constexpr float GroundClearanceCm = 15.f;
	constexpr float GravityCmS2 = 981.f;
	constexpr float StepUpCm = 40.f; // kerbs and slabs the ground probe may climb in one go

	// Some Windows pad backends miss the trigger/shoulder chord in their event stream.
	// Supplement only this chord, only on the owning local viewport while it has focus.
	bool ReadNativeReverseChord(const APlayerController* Pad)
	{
#if PLATFORM_WINDOWS
		const ULocalPlayer* Player = Pad ? Pad->GetLocalPlayer() : nullptr;
		if (!Player || !Player->ViewportClient || !Player->ViewportClient->Viewport
			|| !Player->ViewportClient->Viewport->HasFocus()) return false;
		const int32 Id=Player->GetControllerId();
		if (Id<0 || Id>3) return false;
		struct FRawState { uint32 Packet; uint16 Buttons; uint8 LT,RT; int16 LX,LY,RX,RY; };
		static_assert(sizeof(FRawState)==16);
		using FRead=uint32 (WINAPI*)(uint32,FRawState*);
		static const FRead Read=[]() -> FRead
		{
			const HMODULE XInput=::LoadLibraryExW(L"xinput1_4.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
			return XInput ? reinterpret_cast<FRead>(FPlatformProcess::GetDllExport(XInput,TEXT("XInputGetState"))) : nullptr;
		}();
		FRawState S={};
		return Read && Read(uint32(Id),&S)==0 && (S.Buttons&0x0200)!=0 && S.LT>=55 && S.RT>=55;
#else
		return false;
#endif
	}

	AMFCityGarage* FindWorkshop(UWorld* World, const FVector& PlayerLocation, bool bOpenOnly = false)
	{
		AMFCityGarage* Nearest = nullptr;
		float BestDistance = TNumericLimits<float>::Max();
		for (TActorIterator<AMFCityGarage> It(World); It; ++It)
		{
			if (It->IsOpen()) return *It;
			if (bOpenOnly || !It->IsInReach()) continue;
			const float Distance = FVector::DistSquared(PlayerLocation, It->GetEntranceTransform().GetLocation());
			if (Distance < BestDistance) { BestDistance = Distance; Nearest = *It; }
		}
		return Nearest;
	}
}

AMFOpenWorldBike::AMFOpenWorldBike()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessPlayer = EAutoReceiveInput::Disabled;

	Collision = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Collision->SetBoxExtent(FVector(95.f, 32.f, MFOpenWorld::BoxHalfHeightCm));
	Collision->SetCollisionProfileName(TEXT("Pawn"));
	SetRootComponent(Collision);

	CameraArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraArm"));
	CameraArm->SetupAttachment(Collision);
	CameraArm->SetRelativeLocation(FVector(0.f, 0.f, 70.f));
	CameraArm->SetRelativeRotation(FRotator(-10.f, 0.f, 0.f));
	CameraArm->TargetArmLength = 520.f;
	CameraArm->bDoCollisionTest = true;
	CameraArm->bEnableCameraLag = true;
	CameraArm->CameraLagSpeed = 10.f;
	CameraArm->bEnableCameraRotationLag = true;
	CameraArm->CameraRotationLagSpeed = 6.f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraArm, USpringArmComponent::SocketName);
	Camera->SetFieldOfView(BaseFieldOfView);
	EngineIdleAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineIdleAudio"));
	EngineIdleAudio->SetupAttachment(Collision);
	EngineIdleAudio->bAutoActivate = false;
	EngineIdleAudio->bAllowSpatialization = true;
	EngineMidAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineMidAudio"));
	EngineMidAudio->SetupAttachment(Collision);
	EngineMidAudio->bAutoActivate = false;
	EngineMidAudio->bAllowSpatialization = true;
	EngineHighAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineHighAudio"));
	EngineHighAudio->SetupAttachment(Collision);
	EngineHighAudio->bAutoActivate = false;
	EngineHighAudio->bAllowSpatialization = true;
	MusicAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("MusicAudio"));
	MusicAudio->SetupAttachment(Collision);
	MusicAudio->bAutoActivate = false;
	MusicAudio->bAllowSpatialization = false;
	LocalRadio = CreateDefaultSubobject<UMFLocalRadioComponent>(TEXT("LocalRadio"));
	NitroAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("NitroAudio"));
	NitroAudio->SetupAttachment(Collision);
	NitroAudio->bAutoActivate = false;
	NitroAudio->bAllowSpatialization = true;
	TireSkidAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("TireSkidAudio"));
	TireSkidAudio->SetupAttachment(Collision);
	TireSkidAudio->bAutoActivate = false;
	TireSkidAudio->bAllowSpatialization = true;
	SkidMarks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SkidMarks"));
	SkidMarks->SetupAttachment(Collision);
	SkidMarks->SetAbsolute(true, true, true);
	SkidMarks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkidMarks->SetCastShadow(false);
}

void AMFOpenWorldBike::BeginPlay()
{
	Super::BeginPlay();
	const auto LoadLoop = [](const TCHAR* Path) -> USoundWave*
	{
		USoundWave* Wave = LoadObject<USoundWave>(nullptr, Path);
		if (Wave) Wave->bLooping = true;
		return Wave;
	};
	if (EngineIdleAudio)
	{
		EngineIdleAudio->SetSound(LoadLoop(TEXT("/Game/MotorFighterz/Audio/MF_TwoStrokeIdle.MF_TwoStrokeIdle")));
		EngineIdleAudio->SetVolumeMultiplier(0.52f);
		EngineIdleAudio->Play();
	}
	if (EngineMidAudio)
	{
		EngineMidAudio->SetSound(LoadLoop(TEXT("/Game/MotorFighterz/Audio/MF_TwoStrokeMid.MF_TwoStrokeMid")));
		EngineMidAudio->SetVolumeMultiplier(0.f);
		EngineMidAudio->Play();
	}
	if (EngineHighAudio)
	{
		EngineHighAudio->SetSound(LoadLoop(TEXT("/Game/MotorFighterz/Audio/MF_TwoStrokeHigh.MF_TwoStrokeHigh")));
		EngineHighAudio->SetVolumeMultiplier(0.f);
		EngineHighAudio->Play();
	}
	if (LocalRadio) LocalRadio->SetChannel(MusicAudio);
	if (NitroAudio)
	{
		NitroAudio->SetSound(LoadObject<USoundWave>(nullptr, TEXT("/Game/MotorFighterz/Audio/MF_AirNitroBurst.MF_AirNitroBurst")));
		NitroAudio->SetVolumeMultiplier(0.45f);
	}
	if (TireSkidAudio)
	{
		TireSkidAudio->SetSound(LoadObject<USoundWave>(nullptr, TEXT("/Game/MotorFighterz/Audio/MF_TireSkid.MF_TireSkid")));
		TireSkidAudio->SetVolumeMultiplier(0.55f);
	}
	if (UAudioComponent* StartAudio = NewObject<UAudioComponent>(this, TEXT("EngineStartAudio")))
	{
		StartAudio->bAutoDestroy = true;
		StartAudio->bAllowSpatialization = true;
		StartAudio->SetSound(LoadObject<USoundWave>(nullptr, TEXT("/Game/MotorFighterz/Audio/MF_TwoStrokeStart.MF_TwoStrokeStart")));
		StartAudio->RegisterComponent();
		StartAudio->AttachToComponent(Collision, FAttachmentTransformRules::KeepRelativeTransform);
		StartAudio->Play();
	}
	SkidMarks->SetWorldTransform(FTransform::Identity);
	SkidMarks->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
	if (UMaterialInterface* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		UMaterialInstanceDynamic* Mat=UMaterialInstanceDynamic::Create(Base,this);
		Mat->SetVectorParameterValue(TEXT("Color"),FLinearColor(0.012f,0.014f,0.016f));
		SkidMarks->SetMaterial(0,Mat);
	}

	// Ride the garage's current vehicle with its installed parts.
	const UMFBikeDefinition* Bike = nullptr;
	FMFBikeStats Stats;
	FLinearColor GaragePaint = FLinearColor::White;
	bool bCustomPaint = false;
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (UMFGarageSubsystem* Garage = GameInstance->GetSubsystem<UMFGarageSubsystem>())
		{
			Bike = Garage->GetCurrentBike();
			Stats = Garage->GetCurrentStats();
			GaragePaint = Garage->GetCurrentPaintColor();
			bCustomPaint = Garage->GetCurrentPaintIndex() > 0;
		}
	}
	Dynamics.Reset(Stats);

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Visual = GetWorld()->SpawnActor<AMFDragRider>(AMFDragRider::StaticClass(), GetActorTransform(), Params);
	if (Visual)
	{
		const FMFBikeLook Look = Bike ? Bike->Look : FMFBikeLook();
		WheelbaseCm = Look.WheelbaseCm;
		FitBikeBox(Look);
		CargoOffsetCm = Look.CargoOffset;
		Visual->SetPaintColor(FLinearColor(0.95f, 0.4f, 0.05f));
		Visual->ApplyLook(Look);
		Visual->SetBodyPaintColor(bCustomPaint, GaragePaint);
		Visual->SetBikeVisualIdentity(Bike ? Bike->BikeId : NAME_None);
		Visual->SetRiderVisible(true);
		// The puppet's origin is the rear contact patch: centre the bike on the box, wheels on the road.
		Visual->AttachToComponent(Collision, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		Collision->IgnoreActorWhenMoving(Visual, true);
		Visual->SetActorRelativeLocation(FVector(-WheelbaseCm * 0.5f, 0.f,
			-(MFOpenWorld::BoxHalfHeightCm + MFOpenWorld::GroundClearanceCm)));
	}
	if (bNossenVehicleLook) ApplyNossenVehicleLook();
	Respawn();
}

void AMFOpenWorldBike::Respawn()
{
	bTeleportMenu = false;
	if (AMFCityGarage* Workshop = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation(), true))
	{
		Workshop->CloseGarage();
		return;
	}
	// Back to the start also means giving up the race, if one is on.
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->GetPhase() != EMFRacePhase::Idle)
	{
		Director->CancelEvent();
	}
	bControlsLocked = false;
	FTransform Start = GetActorTransform();
	TActorIterator<AMFCityGenerator> City(GetWorld());
	if (City)
	{
		Start = City->GetSpawnTransform();
	}
	else if (TActorIterator<AMFGrenobleMap> Grenoble(GetWorld()); Grenoble && Grenoble->IsLoaded())
	{
		Start = Grenoble->GetSpawnTransform();
	}
	PlaceAt(Start);
}

void AMFOpenWorldBike::RestartRacePressed()
{
	const auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>();
	if (bTeleportMenu || bGarageView || (bVivyRide && !(StoryMode && StoryMode->Garage38Racing()))) return;
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director)
	{
		Director->RestartEvent();
	}
}

void AMFOpenWorldBike::RaceBackOrNitroPressed()
{
	if (bCityPlan) AbandonRacePressed();
	else if (!GetWorld()->IsPaused()) NitroPressed();
}

void AMFOpenWorldBike::AbandonRacePressed()
{
	// Round/B is nitro in free ride. It can only confirm a forfeit on the paused city plan.
	if (!bCityPlan || !GetWorld()->IsPaused()) return;
	TActorIterator<AMFRaceDirector> Director(GetWorld());
	if (!Director || !Director->CanAbandonEvent()) return;
	if (!bRaceAbandonArmed)
	{
		bRaceAbandonArmed = true;
		return;
	}

	ToggleCityPlan();
	if (bCityPlan || GetWorld()->IsPaused() || !Director->AbandonEvent()) return;
	if (auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>())
	{
		StoryMode->Garage38AbandonRace();
	}
	if (UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr)
	{
		Garage->PostNotice(TEXT("COURSE ABANDONNÉE"), TEXT("Aucune récompense. Le chrono n'est pas enregistré."),
			FLinearColor(1.f, .61f, .29f));
	}
}

void AMFOpenWorldBike::ActionPressed()
{
	if (auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Input(0)) return;
	if (bTeleportMenu) { TeleportConfirm(); return; }
	if (bVivyRide)
	{
		// The story's borrowed scooter stays outside the economy until the rider chooses the actual garage.
		if (AMFCityGarage* Shop = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation());
			Shop && Shop->ShopKind == EMFCityShopKind::Garage)
		{
			if (Shop->IsOpen()) Shop->ConfirmUpgrade(); else Shop->TryOpen();
		}
		return;
	}
	// Honour the visible offer even when passing a garage entrance.
	if (TActorIterator<AMFStreetRacers> Racers(GetWorld()); Racers && Racers->HandleAction()) return;
	if (AMFCityGarage* Workshop = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation()))
	{
		if (Workshop->IsOpen()) { Workshop->ConfirmUpgrade(); return; }
		if (Workshop->TryOpen()) { return; }
	}
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->HandleAction())
	{
		return;
	}
}

void AMFOpenWorldBike::StreetDuelsPressed()
{
	if (TActorIterator<AMFStreetRacers> Racers(GetWorld()); Racers)
	{
		Racers->ToggleDuels();
	}
}

void AMFOpenWorldBike::PlaceAt(const FTransform& Start)
{
	ResetLiftShortcut();
	HeadingDeg = Start.Rotator().Yaw;
	bAirborne = false;
	AirTimeS = 0.f;
	VerticalSpeedCmS = 0.f;
	GroundVzCmS = 0.f;
	VisualPitchDeg = 0.f;
	UnderwaterS = 0.f;
	KnockDownS = 0.f;
	Tricks.Bail(FString());
	Tricks.ResetAir();
	Dynamics.Reset(Dynamics.GetStats());
	bWasSkidding = false;
	SetActorLocationAndRotation(Start.GetLocation() + FVector(0.f, 0.f, MFOpenWorld::BoxHalfHeightCm + MFOpenWorld::GroundClearanceCm),
		FRotator(0.f, HeadingDeg, 0.f));
}

bool AMFOpenWorldBike::TryPlaceOnRoad(const FTransform& Expected)
{
	const FVector At = Expected.GetLocation();
	FHitResult Surface;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MFBikeRecovery), false, this);
	if (Visual) Query.AddIgnoredActor(Visual);
	if (!GetWorld()->LineTraceSingleByChannel(Surface, At + FVector(0, 0, 130), At - FVector(0, 0, 140), ECC_Visibility, Query)
		|| !Surface.GetComponent() || !Surface.GetComponent()->ComponentHasTag(AMFCityGenerator::RideableTag())
		|| Surface.ImpactNormal.Z < 0.72f || FMath::Abs(Surface.ImpactPoint.Z - At.Z) > 85.f)
	{
		return false;
	}
	const FVector Centre = Surface.ImpactPoint + FVector(0, 0, MFOpenWorld::BoxHalfHeightCm + MFOpenWorld::GroundClearanceCm);
	if (GetWorld()->OverlapBlockingTestByProfile(Centre, Expected.GetRotation(), Collision->GetCollisionProfileName(),
			FCollisionShape::MakeBox(Collision->GetScaledBoxExtent()), Query))
	{
		return false;
	}
	PlaceAt(FTransform(Expected.GetRotation(), Surface.ImpactPoint));
	return true;
}

void AMFOpenWorldBike::KnockDown(const FVector& PushCm, const FString& Reason)
{
	if (KnockDownS > 0.f || bGarageView)
	{
		return;
	}
	Tricks.Bail(Reason);
	Dynamics.SetSpeed(0.f);
	// Both wheels down, and as long to get back on it as it lies there.
	Dynamics.ForceRecovery(KnockDownTotalS);
	const FVector Flat(PushCm.X, PushCm.Y, 0.f);
	// It falls away from the blow.
	KnockSide = FVector::DotProduct(Flat, GetActorRightVector()) >= 0.f ? 1.f : -1.f;
	KnockDownS = KnockDownTotalS;
	AddActorWorldOffset(Flat, true);
}

void AMFOpenWorldBike::BumpInto(const FVector& PushCm, float KeepSpeed)
{
	if (FMath::Abs(Dynamics.GetSpeedMps()) > 8.f)
	{
		Tricks.Bail(TEXT("CHOC ! COMBO PERDU"));
	}
	Dynamics.ScaleSpeed(KeepSpeed);
	AddActorWorldOffset(FVector(PushCm.X, PushCm.Y, 0.f), true);
}

FName AMFOpenWorldBike::GetBikeVisualIdentityForQA() const
{
	return Visual ? Visual->GetBikeVisualIdentity() : NAME_None;
}

void AMFOpenWorldBike::RefreshFromGarage()
{
	if (bVivyRide && !bGarageView) return;
	if (bGarageView) bVivyRide = false;
	UMFGarageSubsystem* Garage=GetGameInstance()?GetGameInstance()->GetSubsystem<UMFGarageSubsystem>():nullptr;
	if (!Garage || !Garage->GetCurrentBike()) return;
	Dynamics.Reset(Garage->GetCurrentStats());
	const FMFBikeLook& Look=Garage->GetCurrentBike()->Look;
	WheelbaseCm=Look.WheelbaseCm;
	FitBikeBox(Look);
	CargoOffsetCm=Look.CargoOffset;
	if (Visual)
	{
		Visual->ApplyLook(Look);
		Visual->SetBodyPaintColor(Garage->GetCurrentPaintIndex() > 0, Garage->GetCurrentPaintColor());
		Visual->SetBikeVisualIdentity(Garage->GetCurrentBike()->BikeId);
		Visual->SetRiderWardrobe(Garage->GetCurrentRiderWardrobe());
		if (bNossenVehicleLook) ApplyNossenVehicleLook();
		Visual->SetRiderVisible(true);
		Visual->SetActorRelativeLocation(FVector(-WheelbaseCm*0.5f,0.f,-(MFOpenWorld::BoxHalfHeightCm+MFOpenWorld::GroundClearanceCm)));
		if (bGarageView || !bGarage38PilotRequested) PreviewGaragePilot(Garage->GetCurrentPilotId());
		else RestoreGarage38MetaPilot(Look);
		if (bPassenger) SetPassenger(true); // a new look brings a new pilot mesh to sit behind
		if (bCargo) SetCargo(true); // and another back seat for the crate
	}
}

void AMFOpenWorldBike::PreviewBike(const UMFBikeDefinition& Bike)
{
	if (!Visual || (bVivyRide && !bGarageView)) return;
	WheelbaseCm=Bike.Look.WheelbaseCm;
	CargoOffsetCm=Bike.Look.CargoOffset;
	Visual->ApplyLook(Bike.Look);
	Visual->SetBodyPaintColor(Bike.BrandPaint>0,UMFGarageSubsystem::PaintColor(Bike.BrandPaint));
	Visual->SetBikeVisualIdentity(Bike.BikeId);
	if (bNossenVehicleLook) ApplyNossenVehicleLook();
	Visual->SetRiderVisible(true);
	Visual->SetActorRelativeLocation(FVector(-WheelbaseCm*0.5f,0.f,-(MFOpenWorld::BoxHalfHeightCm+MFOpenWorld::GroundClearanceCm)));
	RestoreGarage38MetaPilot(Bike.Look);
	if (bPassenger) SetPassenger(true);
	if (bCargo) SetCargo(true);
}

FName AMFOpenWorldBike::GetCurrentMountedPilotId() const
{
	return Visual ? Visual->GetStreetPilotId() : NAME_None;
}

AActor* AMFOpenWorldBike::GetTaxiMetaPassengerForQA() const
{
	return Visual ? Visual->GetTaxiMetaPassenger() : nullptr;
}

void AMFOpenWorldBike::SetPassenger(bool bOn, FName ClientId)
{
	bPassenger=bOn;
	if (!bOn) PassengerPilotId=NAME_None;
	else if (!ClientId.IsNone()) PassengerPilotId=ClientId;
	if (Visual && Visual->SetTaxiMetaPassenger(PassengerPilotId))
	{
		if (PassengerMesh) PassengerMesh->SetVisibility(false);
		return;
	}
	UStaticMeshComponent* Pilot=nullptr;
	if (Visual)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes;
		Visual->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh->GetFName()==TEXT("RiderMesh")) { Pilot=Mesh; break; }
		}
	}
	if (!bOn || !Pilot || !Pilot->GetStaticMesh())
	{
		if (PassengerMesh) PassengerMesh->SetVisibility(false);
		return;
	}
	if (!PassengerMesh)
	{
		PassengerMesh=NewObject<UStaticMeshComponent>(this,TEXT("TaxiPassenger"));
		AddInstanceComponent(PassengerMesh);
		PassengerMesh->SetMobility(EComponentMobility::Movable);
		PassengerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PassengerMesh->SetGenerateOverlapEvents(false);
		PassengerMesh->SetCanEverAffectNavigation(false);
		PassengerMesh->SetupAttachment(Pilot);
		PassengerMesh->RegisterComponent();
	}
	// The same figure as the pilot, a seat further back: it leans and pitches with the bike.
	PassengerMesh->AttachToComponent(Pilot,FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	PassengerMesh->SetRelativeLocation(FVector(-34.f,0.f,6.f));
	PassengerMesh->SetStaticMesh(Pilot->GetStaticMesh());
	for (int32 Slot=0;Slot<Pilot->GetNumMaterials();++Slot) PassengerMesh->SetMaterial(Slot,Pilot->GetMaterial(Slot));
	PassengerMesh->SetVisibility(true);
}

void AMFOpenWorldBike::SetCargo(bool bOn)
{
	bCargo=bOn;
	UStaticMeshComponent* Pilot=nullptr;
	if (Visual)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes;
		Visual->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh->GetFName()==TEXT("RiderMesh")) { Pilot=Mesh; break; }
		}
	}
	if (!bOn || !Pilot)
	{
		if (CargoMesh) CargoMesh->SetVisibility(false);
		return;
	}
	if (!CargoMesh)
	{
		CargoMesh=NewObject<UStaticMeshComponent>(this,TEXT("DeliveryCrate"));
		AddInstanceComponent(CargoMesh);
		CargoMesh->SetMobility(EComponentMobility::Movable);
		CargoMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		CargoMesh->SetGenerateOverlapEvents(false);
		CargoMesh->SetCanEverAffectNavigation(false);
		CargoMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
		if (UMaterialInterface* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* Wood=UMaterialInstanceDynamic::Create(Base,this);
			Wood->SetVectorParameterValue(TEXT("Color"),FLinearColor(0.30f,0.17f,0.07f));
			CargoMesh->SetMaterial(0,Wood);
		}
		CargoMesh->SetupAttachment(Pilot);
		CargoMesh->RegisterComponent();
	}
	// On the back seat, right behind the rider (the rider mesh's origin is the rear contact patch,
	// so the seat height comes from the bike's look): it leans and pitches with the bike.
	CargoMesh->AttachToComponent(Pilot,FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	CargoMesh->SetRelativeLocation(CargoOffsetCm);
	CargoMesh->SetWorldScale3D(FVector(0.36f,0.34f,0.28f));
	CargoMesh->SetVisibility(true);
}

bool AMFOpenWorldBike::CanOpenCityTeleport() const
{
	if (bGarageView) return false;
	if (const auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Modal()) return false;
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director)
	{
		const auto Phase = Director->GetPhase();
		if (Phase == EMFRacePhase::Countdown || Phase == EMFRacePhase::Racing) return false;
	}
	TActorIterator<AMFGrenobleMap> Grenoble(GetWorld());
	return Grenoble && Grenoble->GetPlaces().Num() > 0;
}

void AMFOpenWorldBike::RespawnPressed()
{
	if (const auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Modal()) return;
	if (bTeleportMenu) { CloseTeleportMenu(); return; }
	if (bCityPlan)
	{
		// The large map owns pause. Transfer to the destination picker by closing it first.
		// During a race keep the paused map on screen; a key press here must not move the bike.
		if (!CanOpenCityTeleport()) return;
		ToggleCityPlan();
		if (!bCityPlan && !GetWorld()->IsPaused()) OpenTeleportMenu();
		return;
	}
	if (GetWorld()->IsPaused()) return;
	if (bGarageView) { Respawn(); return; }
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->CanRecoverBike())
	{
		Director->RecoverBike();
		return;
	}
	if (CanOpenCityTeleport())
	{
		OpenTeleportMenu(); // includes the Stunt: picking a destination does not change the selected bike.
		return;
	}
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director
		&& (Director->GetPhase() == EMFRacePhase::Countdown || Director->GetPhase() == EMFRacePhase::Racing)) return;
	Respawn();
}

void AMFOpenWorldBike::OpenTeleportMenu()
{
	CancelPadRadioPress();
	bArrowLeft = bArrowRight = false;
	bTeleportMenu=true;
	ResetLiftShortcut();
	bTeleportDestinationBlocked=false;
	bControlsLocked=true;
	bUseDebugInput=false;
	bKeyThrottle=bKeyBrake=bKeyFrontBrake=bKeyRearBrake=bKeyLeft=bKeyRight=bKeyNitro=false;
	bKeyStunt=bRiderForward=bRiderBack=bRiderLeft=bRiderRight=false;
	bLeftClick=bRightClick=false;
	// The bike stops where it is while the rider picks a place.
	PlaceAt(FTransform(FRotator(0.f,HeadingDeg,0.f),GetActorLocation()-FVector(0.f,0.f,MFOpenWorld::BoxHalfHeightCm+MFOpenWorld::GroundClearanceCm)));
	TeleportIndex=0;
	BuildTeleportEntries();
}

void AMFOpenWorldBike::CloseTeleportMenu()
{
	bTeleportMenu=false;
	bTeleportDestinationBlocked=false;
	bControlsLocked=false;
}

void AMFOpenWorldBike::BuildTeleportEntries()
{
	TeleportEntries.Reset();
	TActorIterator<AMFGrenobleMap> It(GetWorld());
	const AMFGrenobleMap* Grenoble=It?*It:nullptr;
	if (!Grenoble) return;
	const TArray<FMFGrenoblePlace>& Places=Grenoble->GetPlaces();
	for (int32 Index=0;Index<Places.Num();++Index)
	{
		const EMFGrenoblePlaceKind Kind=Places[Index].Kind;
		const bool bShop=Kind==EMFGrenoblePlaceKind::Dealer || Kind==EMFGrenoblePlaceKind::Garage || Kind==EMFGrenoblePlaceKind::Parts;
		if ((TeleportTab==0 && bShop) || (TeleportTab==1 && Kind==EMFGrenoblePlaceKind::Station)) TeleportEntries.Add(Index);
	}
	const FVector Here=GetActorLocation();
	TeleportEntries.Sort([&](int32 A,int32 B)
	{
		return FVector::DistSquared2D(Here,Grenoble->GetRoadTransform(Places[A]).GetLocation())
			< FVector::DistSquared2D(Here,Grenoble->GetRoadTransform(Places[B]).GetLocation());
	});
	TeleportIndex=FMath::Clamp(TeleportIndex,0,FMath::Max(0,TeleportEntries.Num()-1));
}

void AMFOpenWorldBike::TeleportMove(int32 Direction)
{
	if (TeleportEntries.IsEmpty() || Direction==0) return;
	bTeleportDestinationBlocked=false;
	TeleportIndex=(TeleportIndex+TeleportEntries.Num()+(Direction>0?1:-1))%TeleportEntries.Num();
}

void AMFOpenWorldBike::TeleportSwitchTab(int32 Direction)
{
	if (Direction==0) return;
	bTeleportDestinationBlocked=false;
	TeleportTab=(TeleportTab+TeleportTabCount+(Direction>0?1:-1))%TeleportTabCount;
	TeleportIndex=0;
	BuildTeleportEntries();
}

void AMFOpenWorldBike::TeleportConfirm()
{
	TActorIterator<AMFGrenobleMap> Grenoble(GetWorld());
	if (!Grenoble || !TeleportEntries.IsValidIndex(TeleportIndex) || !Grenoble->GetPlaces().IsValidIndex(TeleportEntries[TeleportIndex]))
	{
		CloseTeleportMenu();
		return;
	}
	const FMFGrenoblePlace& Place = Grenoble->GetPlaces()[TeleportEntries[TeleportIndex]];
	FTransform Safe;
	if (!FindCityArrival(**Grenoble, Place, Safe))
	{
		// Leave the choice open without invoking the fare, race or location change.
		bTeleportDestinationBlocked = true;
		UE_LOG(LogTemp, Display, TEXT("Grenoble teleport: %s temporarily unavailable (no safe departure)"), *Place.Id);
		return;
	}
	const double OffsetM = FVector::Dist2D(Safe.GetLocation(), Grenoble->GetRoadTransform(Place).GetLocation()) * .01;
	UE_LOG(LogTemp, Display, TEXT("Grenoble teleport: %s verified on arrival (%.1f m from marker)"), *Place.Id, OffsetM);
	CommitWarp(Safe, true, true);
}

void AMFOpenWorldBike::WarpTo(const FTransform& Where, bool bByChoice)
{
	CommitWarp(Where, bByChoice, false);
}

void AMFOpenWorldBike::CommitWarp(const FTransform& Where, bool bByChoice, bool bGroundVerified)
{
	if (AMFCityGarage* Workshop = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation(), true))
	{
		Workshop->CloseGarage();
	}
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->GetPhase() != EMFRacePhase::Idle)
	{
		Director->CancelEvent();
	}
	if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Taxi)
	{
		Taxi->NotifyTeleport(bByChoice);
	}
	bTeleportMenu = false;
	bTeleportDestinationBlocked = false;
	bControlsLocked = false;
	TeleportHold = Where;
	// Never resnap a verified arrival with the older, unchecked general-purpose warp trace.
	TeleportHoldS = bGroundVerified ? 0.f : 6.f;
	PlaceAt(Where);
}

void AMFOpenWorldBike::RescueToNearestPlace()
{
	TActorIterator<AMFGrenobleMap> Grenoble(GetWorld());
	if (!Grenoble) { Respawn(); return; }
	TArray<const FMFGrenoblePlace*> Candidates;
	for (const FMFGrenoblePlace& Place : Grenoble->GetPlaces())
	{
		if (Place.Kind != EMFGrenoblePlaceKind::Taxi) Candidates.Add(&Place);
	}
	const FVector Here = GetActorLocation();
	Candidates.Sort([&](const FMFGrenoblePlace& A, const FMFGrenoblePlace& B)
	{
		return FVector::DistSquared2D(Here, Grenoble->GetRoadTransform(A).GetLocation())
			< FVector::DistSquared2D(Here, Grenoble->GetRoadTransform(B).GetLocation());
	});
	const FMFGrenoblePlace* Nearest = nullptr;
	FTransform Safe;
	for (const FMFGrenoblePlace* Candidate : Candidates)
	{
		if (FindCityArrival(**Grenoble, *Candidate, Safe)) { Nearest = Candidate; break; }
	}
	if (!Nearest)
	{
		// On a cold load, try again on the next river-rescue tick rather than placing the bike in an unknown hull.
		if (ProbeCityArrival(Grenoble->GetSpawnTransform(), Safe)) CommitWarp(Safe, false, true);
		return;
	}
	CommitWarp(Safe, false, true);
	if (UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr)
	{
		Garage->PostNotice(TEXT("PLOUF !"), FString::Printf(TEXT("Repêché · tu repars de %s"), *Nearest->Name), FLinearColor(0.3f, 0.8f, 1.f));
	}
}

void AMFOpenWorldBike::SetGarageView(bool bOpen)
{
	CancelPadRadioPress();
	bArrowLeft = bArrowRight = false;
	bGarageView=bOpen;
	if (bOpen) ResetLiftShortcut();
	bControlsLocked=bOpen;
	bUseDebugInput=false;
	bKeyThrottle=bKeyBrake=bKeyFrontBrake=bKeyRearBrake=bKeyLeft=bKeyRight=bKeyNitro=false;
	bKeyStunt=bRiderForward=bRiderBack=bRiderLeft=bRiderRight=false;
	bLeftClick=bRightClick=false;
	CameraArm->bDoCollisionTest=!bOpen;
	CameraArm->bEnableCameraLag=!bOpen;
	CameraArm->bEnableCameraRotationLag=!bOpen;
	CameraArm->TargetArmLength=bOpen?450.f:520.f;
	CameraArm->SocketOffset=bOpen?FVector(0,-160,0):FVector::ZeroVector;
	CameraArm->SetRelativeLocation(bOpen?FVector(0,0,-10):FVector(0,0,70));
	CameraArm->SetRelativeRotation(bOpen?FRotator(-12,GarageOrbitDeg,0):FRotator(-10,0,0));
	// Show the actual rider on the workshop stand so clothing choices can be previewed.
	if (Visual) Visual->SetRiderVisible(true);
}

void AMFOpenWorldBike::SetGaragePilotPickerView(bool bOpen)
{
	if (!bGarageView || !CameraArm) return;
	CameraArm->TargetArmLength = bOpen ? 535.f : 450.f;
	CameraArm->SocketOffset = bOpen ? FVector(0., -146., 0.) : FVector(0., -160., 0.);
	CameraArm->SetRelativeLocation(bOpen ? FVector(0., 0., 42.) : FVector(0., 0., -10.));
}

void AMFOpenWorldBike::ToggleCityPlan()
{
	bArrowLeft = bArrowRight = false;
	const auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>();
	if (!bCityPlan && StoryMode && StoryMode->Garage38Modal()) return;
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;
	if (bCityPlan)
	{
		if (!PC->SetPause(false)) return;
		bCityPlan = false;
		bRaceAbandonArmed = false;
	}
	else if (bGarageView || bTeleportMenu || !TActorIterator<AMFGrenobleMap>(GetWorld()))
	{
		GaragePressed();
		return;
	}
	else
	{
		if (GetWorld()->IsPaused() || !PC->SetPause(true)) return;
		bCityPlan = true;
		CancelPadRadioPress();
		ResetLiftShortcut();
		bRaceAbandonArmed = false;
		CityZoom = CityLayer = 0;
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble map: %s"), bCityPlan ? TEXT("open") : TEXT("closed"));
}

void AMFOpenWorldBike::PlanIn() { if (bCityPlan) CityZoom = FMath::Min(3, CityZoom + 1); }
void AMFOpenWorldBike::PlanOut() { if (bCityPlan) CityZoom = FMath::Max(0, CityZoom - 1); }
void AMFOpenWorldBike::PlanNext() { if (bCityPlan) CityLayer = (CityLayer + 1) % 5; }
void AMFOpenWorldBike::PlanPrevious() { if (bCityPlan) CityLayer = (CityLayer + 4) % 5; }

void AMFOpenWorldBike::GaragePressed()
{
	if (const auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Modal()) return;
	if (bTeleportMenu) { CloseTeleportMenu(); return; }
	if (AMFCityGarage* Workshop = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation()))
	{
		if (bVivyRide && Workshop->ShopKind != EMFCityShopKind::Garage) return;
		if (Workshop->IsOpen())
		{
			if (!Workshop->CancelPilotPicker()) Workshop->CloseGarage();
		}
		else Workshop->TryOpen();
	}
}
void AMFOpenWorldBike::GaragePilotPressed()
{
	if (!bGarageView || GetWorld()->IsPaused()) return;
	if (AMFCityGarage* Workshop = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation(), true))
		Workshop->TogglePilotPicker();
}
void AMFOpenWorldBike::PadGaragePilotOrBrakePressed()
{
	if (bGarageView)
	{
		if (AMFCityGarage* Workshop = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation(), true))
		{
			if (Workshop->CanPickPilot() || Workshop->IsPilotPickerOpen())
			{
				Workshop->TogglePilotPicker();
				return;
			}
		}
	}
	RearBrakePressed();
}
void AMFOpenWorldBike::NitroPressed()
{
	if (bTeleportMenu) { CloseTeleportMenu(); return; }
	if (bGarageView) { GaragePressed(); return; }
	bKeyNitro=true;
}
// With the teleport menu open, throttle / brake and the D-pad pick a place, left / right, L1 / R1 and Tab switch the tab.
void AMFOpenWorldBike::ThrottlePressed() { if(bTeleportMenu) TeleportMove(-1); else if(bGarageView) MenuUp(); else bKeyThrottle=true; }
void AMFOpenWorldBike::BrakePressed() { if(bTeleportMenu) TeleportMove(1); else if(bGarageView) MenuDown(); else bKeyBrake=true; }
void AMFOpenWorldBike::PadReversePressed() { if(bTeleportMenu) TeleportSwitchTab(-1); else if(bGarageView) PreviousCategory(); else bKeyBrake=true; }
void AMFOpenWorldBike::LeftPressed() { if (auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Input(-1)) return; if(bTeleportMenu) TeleportSwitchTab(-1); else if(bGarageView) MenuLeft(); else bKeyLeft=true; }
void AMFOpenWorldBike::RightPressed() { if (auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Input(1)) return; if(bTeleportMenu) TeleportSwitchTab(1); else if(bGarageView) MenuRight(); else bKeyRight=true; }
void AMFOpenWorldBike::ArrowPressed(int32 Direction)
{
	// Menus always win, even with Alt held. Story/startup owns arrow navigation before riding.
	const auto* Story = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>();
	if (bCityPlan || bTeleportMenu || bGarageView || (Story && Story->Garage38Modal()))
	{
		if (Direction < 0) MenuLeft(); else MenuRight();
		return;
	}
	if (bControlsLocked || GetWorld()->IsPaused()) return;
	const auto* PC = Cast<APlayerController>(GetController());
	if (PC && PC->IsInputKeyDown(EKeys::LeftAlt))
	{
		if (LocalRadio) LocalRadio->SkipTrack(Direction);
		return;
	}
	if (Direction < 0) bArrowLeft = true; else bArrowRight = true;
}

void AMFOpenWorldBike::MenuUp() { if (bCityPlan) { PlanIn(); return; } if(bTeleportMenu) { TeleportMove(-1); return; } if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->NavigatePart(-1); }
void AMFOpenWorldBike::MenuDown()
{ if (bCityPlan) { PlanOut(); return; }
	if (bTeleportMenu) { TeleportMove(1); return; }
	if (auto* G = MFOpenWorld::FindWorkshop(GetWorld(), GetActorLocation(), true)) { G->NavigatePart(1); return; }
	RestartRacePressed();
}
void AMFOpenWorldBike::MenuLeft() { if (auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Input(-1)) return; if (bCityPlan) { PlanPrevious(); return; } if(bTeleportMenu) { TeleportSwitchTab(-1); return; } if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->NavigateBike(-1); }
void AMFOpenWorldBike::MenuRight() { if (auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode && StoryMode->Garage38Input(1)) return; if (bCityPlan) { PlanNext(); return; } if(bTeleportMenu) { TeleportSwitchTab(1); return; } if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->NavigateBike(1); }
void AMFOpenWorldBike::PreviousCategory() { if(bTeleportMenu) { TeleportSwitchTab(-1); return; } if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->NavigateCategory(-1); }
void AMFOpenWorldBike::NextCategory() { if(bTeleportMenu) { TeleportSwitchTab(1); return; } if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->NavigateCategory(1); }
void AMFOpenWorldBike::StuntPressed() { if(bTeleportMenu) TeleportSwitchTab(1); else if(bGarageView) NextCategory(); else bKeyStunt=true; }
void AMFOpenWorldBike::PaintPressed() { if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->NavigatePaint(1); }
void AMFOpenWorldBike::RiderPaintPressed() { if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->NavigateRiderWardrobe(1); }
void AMFOpenWorldBike::SelectHelmetPressed() { if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->SelectWardrobeItem(0); }
void AMFOpenWorldBike::SelectJacketPressed() { if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->SelectWardrobeItem(1); }
void AMFOpenWorldBike::SelectPantsPressed() { if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->SelectWardrobeItem(2); }
void AMFOpenWorldBike::SelectBootsPressed() { if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->SelectWardrobeItem(3); }
void AMFOpenWorldBike::CycleWardrobeItem() { if(auto* G=MFOpenWorld::FindWorkshop(GetWorld(),GetActorLocation(),true)) G->CycleWardrobeItem(1); }
void AMFOpenWorldBike::LeftClickPressed() { if(bGarageView) CycleWardrobeItem(); else bLeftClick=true; }
void AMFOpenWorldBike::RightClickPressed() { if(bGarageView) RiderPaintPressed(); else bRightClick=true; }
void AMFOpenWorldBike::PadTrianglePressed() { if (bGarageView && !GetWorld()->IsPaused()) PaintPressed(); else RespawnPressed(); }

void AMFOpenWorldBike::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);

	auto Hold = [Input, this](const FKey& Key, void (AMFOpenWorldBike::*Down)(), void (AMFOpenWorldBike::*Up)())
	{
		Input->BindKey(Key, IE_Pressed, this, Down);
		Input->BindKey(Key, IE_Released, this, Up).bExecuteWhenPaused = true;
	};
	for (const FKey& Key : { EKeys::W, EKeys::Z, EKeys::Up })
	{
		Hold(Key, &AMFOpenWorldBike::ThrottlePressed, &AMFOpenWorldBike::ThrottleReleased);
	}
	for (const FKey& Key : { EKeys::S, EKeys::Down })
	{
		Hold(Key, &AMFOpenWorldBike::BrakePressed, &AMFOpenWorldBike::BrakeReleased);
	}
	Hold(EKeys::LeftControl,&AMFOpenWorldBike::FrontBrakePressed,&AMFOpenWorldBike::FrontBrakeReleased);
	Hold(EKeys::Gamepad_LeftShoulder,&AMFOpenWorldBike::PadReversePressed,&AMFOpenWorldBike::BrakeReleased);
	Hold(EKeys::F,&AMFOpenWorldBike::FrontBrakePressed,&AMFOpenWorldBike::FrontBrakeReleased);
	Hold(EKeys::SpaceBar,&AMFOpenWorldBike::RearBrakePressed,&AMFOpenWorldBike::RearBrakeReleased);
	Hold(EKeys::Gamepad_FaceButton_Left,&AMFOpenWorldBike::PadGaragePilotOrBrakePressed,&AMFOpenWorldBike::RearBrakeReleased);
	Input->BindKey(EKeys::V,IE_Pressed,this,&AMFOpenWorldBike::GaragePilotPressed);
	Input->BindKey(EKeys::Y, IE_Pressed, this, &AMFOpenWorldBike::ToggleRadio);
	Input->BindKey(EKeys::F7, IE_Pressed, this, &AMFOpenWorldBike::NextRadioStation);
	for (const FKey& Key : { EKeys::A, EKeys::Q })
		Hold(Key, &AMFOpenWorldBike::LeftPressed, &AMFOpenWorldBike::LeftReleased);
	Hold(EKeys::D, &AMFOpenWorldBike::RightPressed, &AMFOpenWorldBike::RightReleased);
	Input->BindKey(EKeys::Left, IE_Pressed, this, &AMFOpenWorldBike::ArrowLeftPressed).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Right, IE_Pressed, this, &AMFOpenWorldBike::ArrowRightPressed).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Left, IE_Released, this, &AMFOpenWorldBike::ArrowLeftReleased).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Right, IE_Released, this, &AMFOpenWorldBike::ArrowRightReleased).bExecuteWhenPaused = true;
	for (const FKey& Key : { EKeys::LeftShift, EKeys::N })
	{
		Hold(Key, &AMFOpenWorldBike::NitroPressed, &AMFOpenWorldBike::NitroReleased);
	}
	Input->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Pressed, this, &AMFOpenWorldBike::RaceBackOrNitroPressed).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Released, this, &AMFOpenWorldBike::NitroReleased).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Delete, IE_Pressed, this, &AMFOpenWorldBike::AbandonRacePressed).bExecuteWhenPaused = true;
	for (const FKey& Key : { EKeys::R })
	{
		Input->BindKey(Key, IE_Pressed, this, &AMFOpenWorldBike::RespawnPressed).bExecuteWhenPaused = true;
	}
	for (const FKey& Key : { EKeys::Enter, EKeys::E, EKeys::Gamepad_FaceButton_Bottom })
	{
		Input->BindKey(Key, IE_Pressed, this, &AMFOpenWorldBike::ActionPressed);
	}
	Input->BindAxisKey(EKeys::Gamepad_RightTriggerAxis, this, &AMFOpenWorldBike::PadThrottle);
	Input->BindAxisKey(EKeys::Gamepad_LeftTriggerAxis, this, &AMFOpenWorldBike::PadBrake);
	Input->BindAxisKey(EKeys::Gamepad_LeftX, this, &AMFOpenWorldBike::PadSteer);
	Input->BindAxisKey(EKeys::Gamepad_RightY, this, &AMFOpenWorldBike::PadRiderPitch);
	Input->BindAxisKey(EKeys::Gamepad_RightX, this, &AMFOpenWorldBike::PadRiderLean);
	Hold(EKeys::Gamepad_RightShoulder,&AMFOpenWorldBike::StuntPressed,&AMFOpenWorldBike::StuntReleased);
	Hold(EKeys::T,&AMFOpenWorldBike::StuntPressed,&AMFOpenWorldBike::StuntReleased);
	Hold(EKeys::I,&AMFOpenWorldBike::RiderForwardPressed,&AMFOpenWorldBike::RiderForwardReleased);
	Hold(EKeys::K,&AMFOpenWorldBike::RiderBackPressed,&AMFOpenWorldBike::RiderBackReleased);
	Hold(EKeys::J,&AMFOpenWorldBike::RiderLeftPressed,&AMFOpenWorldBike::RiderLeftReleased);
	Hold(EKeys::L,&AMFOpenWorldBike::RiderRightPressed,&AMFOpenWorldBike::RiderRightReleased);
	// Trick poses: L3 / R3 (sticks pressed in), U / O on the keyboard; both at once = standing on the seat.
	Hold(EKeys::Gamepad_LeftThumbstick,&AMFOpenWorldBike::LeftClickPressed,&AMFOpenWorldBike::LeftClickReleased);
	Hold(EKeys::Gamepad_RightThumbstick,&AMFOpenWorldBike::RightClickPressed,&AMFOpenWorldBike::RightClickReleased);
	Hold(EKeys::U,&AMFOpenWorldBike::LeftClickPressed,&AMFOpenWorldBike::LeftClickReleased);
	Hold(EKeys::O,&AMFOpenWorldBike::RightClickPressed,&AMFOpenWorldBike::RightClickReleased);
	Input->BindKey(EKeys::Gamepad_FaceButton_Top,IE_Pressed,this,&AMFOpenWorldBike::PadTrianglePressed).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::C,IE_Pressed,this,&AMFOpenWorldBike::PaintPressed);
	Input->BindKey(EKeys::P,IE_Pressed,this,&AMFOpenWorldBike::RiderPaintPressed);
	Input->BindKey(EKeys::One,IE_Pressed,this,&AMFOpenWorldBike::SelectHelmetPressed);
	Input->BindKey(EKeys::Two,IE_Pressed,this,&AMFOpenWorldBike::SelectJacketPressed);
	Input->BindKey(EKeys::Three,IE_Pressed,this,&AMFOpenWorldBike::SelectPantsPressed);
	Input->BindKey(EKeys::Four,IE_Pressed,this,&AMFOpenWorldBike::SelectBootsPressed);
	for (const FKey& Key : { EKeys::H,EKeys::Gamepad_Special_Left })
		Input->BindKey(Key,IE_Pressed,this,&AMFOpenWorldBike::StreetDuelsPressed);
	for (const FKey& Key : { EKeys::M, EKeys::Gamepad_Special_Right })
		Input->BindKey(Key,IE_Pressed,this,&AMFOpenWorldBike::ToggleCityPlan).bExecuteWhenPaused = true;
	for (const FKey& Key : { EKeys::MouseScrollUp, EKeys::PageUp })
		Input->BindKey(Key,IE_Pressed,this,&AMFOpenWorldBike::PlanIn).bExecuteWhenPaused = true;
	for (const FKey& Key : { EKeys::MouseScrollDown, EKeys::PageDown })
		Input->BindKey(Key,IE_Pressed,this,&AMFOpenWorldBike::PlanOut).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Home,IE_Pressed,this,&AMFOpenWorldBike::PlanPrevious).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::End,IE_Pressed,this,&AMFOpenWorldBike::PlanNext).bExecuteWhenPaused = true;
	for (const FKey& Key : { EKeys::G,EKeys::BackSpace })
		Input->BindKey(Key,IE_Pressed,this,&AMFOpenWorldBike::GaragePressed);
	Input->BindKey(EKeys::Gamepad_DPad_Up, IE_Pressed, this, &AMFOpenWorldBike::PadRadioUpPressed).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Gamepad_DPad_Up, IE_Released, this, &AMFOpenWorldBike::PadRadioUpReleased).bExecuteWhenPaused = true;
	for (const FKey& Key : { EKeys::Gamepad_DPad_Down })
		Input->BindKey(Key,IE_Pressed,this,&AMFOpenWorldBike::MenuDown).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Gamepad_DPad_Left, IE_Pressed, this, &AMFOpenWorldBike::PadRadioLeftPressed).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Gamepad_DPad_Right, IE_Pressed, this, &AMFOpenWorldBike::PadRadioRightPressed).bExecuteWhenPaused = true;
	Input->BindKey(EKeys::Tab,IE_Pressed,this,&AMFOpenWorldBike::NextCategory);
	Input->BindKey(EKeys::F5, IE_Pressed, this, &AMFOpenWorldBike::RestartRacePressed);
}

void AMFOpenWorldBike::SetDebugInput(float Throttle, float Brake, float Steer, bool bNitro)
{
	DebugInput=FMFFreeRideInput();
	DebugInput.Throttle = FMath::Clamp(Throttle, 0.f, 1.f);
	DebugInput.Brake = FMath::Clamp(Brake, 0.f, 1.f);
	DebugInput.Steer = FMath::Clamp(Steer, -1.f, 1.f);
	DebugInput.bNitro = bNitro;
	bUseDebugInput = true;
}

void AMFOpenWorldBike::SetDebugBrakes(float Front,float Rear)
{
	DebugInput.FrontBrake=FMath::Clamp(Front,0.f,1.f);
	DebugInput.RearBrake=FMath::Clamp(Rear,0.f,1.f);
	bUseDebugInput=true;
}

void AMFOpenWorldBike::ClearDebugInput()
{
	bUseDebugInput = false;
	bDebugLeftClick = bDebugRightClick = false;
}

void AMFOpenWorldBike::SetDebugTrickButtons(bool bLeft, bool bRight)
{
	bDebugLeftClick = bLeft;
	bDebugRightClick = bRight;
	bUseDebugInput = true;
}

void AMFOpenWorldBike::SetDebugStunt(bool bEnabled, float Pitch, float Lean)
{
	DebugInput.bStunt=bEnabled;
	DebugInput.RiderPitch=FMath::Clamp(Pitch,-1.f,1.f);
	DebugInput.RiderLean=FMath::Clamp(Lean,-1.f,1.f);
	bUseDebugInput=true;
}

void AMFOpenWorldBike::ResetLiftShortcut()
{
	LiftShortcut = ELiftShortcut::None;
	LiftShortcutPitch = 0.f;
	bLiftShortcutNeedsRelease = true;
}

void AMFOpenWorldBike::UpdateLiftShortcut()
{
	// Unreal's right-Y axis is positive forward; thresholds are after its configured dead zone.
	constexpr float EngagePitch = .42f, ReleasePitch = .29f;
	const float PadPitch = PadRiderPitchValue;
	const bool bKeyPitch = bRiderForward != bRiderBack;
	if (bControlsLocked || bGarageView || bCityPlan || bTeleportMenu || bAirborne || KnockDownS > 0.f
		|| TeleportHoldS > 0.f || Dynamics.IsStuntRecovering() || Dynamics.GetSpeedMps() < -.05f || bUseDebugInput)
	{
		ResetLiftShortcut();
		return;
	}
	if (bLiftShortcutNeedsRelease)
	{
		// No held-input surprise on resuming from a modal, warp, reverse or a jump.
		if (!bKeyPitch && FMath::Abs(PadPitch) < ReleasePitch)
			bLiftShortcutNeedsRelease = false;
		else
			return;
	}
	if (bKeyStunt)
	{
		// The original R1/T bindings still own all of their weight and trick controls.
		LiftShortcut = ELiftShortcut::None;
		LiftShortcutPitch = 0.f;
		return;
	}
	const bool bHadWheelie = LiftShortcut == ELiftShortcut::Wheelie;
	const bool bHadStoppie = LiftShortcut == ELiftShortcut::Stoppie;
	const float Throttle = FMath::Max(PadThrottleValue, bKeyThrottle ? 1.f : 0.f);
	const float FrontBrake = FMath::Max(PadBrakeValue, bKeyFrontBrake ? 1.f : 0.f);
	const bool bMainOrRearBrake = bKeyBrake || bKeyRearBrake;
	const bool bPadWheelie = PadPitch <= -(bHadWheelie ? ReleasePitch : EngagePitch)
		&& FMath::Abs(PadRiderLeanValue) < -PadPitch + (bHadWheelie ? .08f : 0.f);
	const bool bPadStoppie = PadPitch >= (bHadStoppie ? ReleasePitch : EngagePitch)
		&& FMath::Abs(PadRiderLeanValue) < PadPitch + (bHadStoppie ? .08f : 0.f);
	const bool bKeyWheelie = bRiderBack && !bRiderForward;
	const bool bKeyStoppie = bRiderForward && !bRiderBack;
	LiftShortcut = ELiftShortcut::None;
	LiftShortcutPitch = 0.f;
	if (!bMainOrRearBrake && FrontBrake < .1f && Throttle >= (bHadWheelie ? .22f : .28f)
		&& (bPadWheelie || bKeyWheelie) && !bRiderForward)
	{
		LiftShortcut = ELiftShortcut::Wheelie;
		LiftShortcutPitch = bKeyWheelie ? -1.f : PadPitch;
	}
	else if (!bMainOrRearBrake && Throttle < .16f && FrontBrake >= (bHadStoppie ? .64f : .73f)
		&& (bPadStoppie || bKeyStoppie) && !bRiderBack)
	{
		LiftShortcut = ELiftShortcut::Stoppie;
		LiftShortcutPitch = bKeyStoppie ? 1.f : PadPitch;
	}
}

FMFFreeRideInput AMFOpenWorldBike::ComposeInput() const
{
	FMFFreeRideInput Input;
	if (bControlsLocked || bCityPlan || bTeleportMenu || bGarageView || KnockDownS > 0.f)
	{
		Input.bAirborne = bAirborne;
		return Input;
	}
	if (bUseDebugInput)
	{
		Input = DebugInput;
	}
	else
	{
		Input.Throttle = FMath::Max(bKeyThrottle ? 1.f : 0.f, PadThrottleValue);
		Input.Brake = bKeyBrake ? 1.f : 0.f;
		Input.FrontBrake=FMath::Max(bKeyFrontBrake?1.f:0.f,PadBrakeValue);
		Input.RearBrake=bKeyRearBrake?1.f:0.f;
		const float KeySteer = ((bKeyRight || bArrowRight) ? 1.f : 0.f) - ((bKeyLeft || bArrowLeft) ? 1.f : 0.f);
		Input.Steer = FMath::Clamp(KeySteer + PadSteerValue, -1.f, 1.f);
		Input.bNitro = bKeyNitro;
		Input.bStunt = bKeyStunt;
		Input.RiderPitch = FMath::Clamp(PadRiderPitchValue + (bRiderForward?1.f:0.f) - (bRiderBack?1.f:0.f),-1.f,1.f);
		Input.RiderLean = FMath::Clamp(PadRiderLeanValue + (bRiderRight?1.f:0.f) - (bRiderLeft?1.f:0.f),-1.f,1.f);
		if (!bKeyStunt && LiftShortcut != ELiftShortcut::None)
		{
			Input.bStunt = true;
			Input.RiderPitch = LiftShortcutPitch;
			Input.RiderLean = 0.f;
		}
	}
	Input.bAirborne = bAirborne;
	// The full chord reserves both triggers for the pose. From rest, allow a gentle rollout;
	// once rolling, coast. The main and rear brake still have priority over the trick.
	if (Dynamics.GetSpeedMps() >= 0.f && ComposeTrickInput().bReverseSeatChord)
	{
		const bool bRolling = Dynamics.GetSpeedMps() >= (Tricks.GetTrick()==EMFTrick::ReverseSeat
			? FMFTrickSystem::ReverseSeatHoldMps : FMFTrickSystem::ReverseSeatMinMps);
		Input.Throttle = bRolling ? 0.f : FMath::Clamp(Input.Throttle,.53f,.78f);
		Input.FrontBrake = 0.f;
		Input.bStunt = Input.bNitro = false;
		Input.RiderPitch = Input.RiderLean = 0.f;
	}
	Input.bHoldWheelie = Tricks.HoldsWheelie();
	if (Tricks.UsesStick())
	{
		// The right stick is doing the trick: it no longer shifts the rider's weight.
		Input.RiderPitch = 0.f;
		Input.RiderLean = 0.f;
	}
	return Input;
}

FMFTrickInput AMFOpenWorldBike::ComposeTrickInput() const
{
	FMFTrickInput Input;
	Input.SpeedMps = Dynamics.GetSpeedMps();
	Input.WheelieDeg = Dynamics.GetWheelieDeg();
	Input.StoppieDeg = Dynamics.GetStoppieDeg();
	// Kerb drops and small bumps are not jumps.
	Input.bAirborne = bAirborne && AirTimeS > 0.1f;
	if (bControlsLocked || bGarageView || bCityPlan || bTeleportMenu || KnockDownS > 0.f)
	{
		return Input;
	}
	if (bUseDebugInput)
	{
		Input.bModifier = DebugInput.bStunt;
		Input.StickX = DebugInput.RiderLean;
		Input.StickY = DebugInput.RiderPitch;
		Input.bLeftClick = bDebugLeftClick;
		Input.bRightClick = bDebugRightClick;
		Input.bReverseSeatChord = !Input.bAirborne && Input.bModifier && DebugInput.Throttle > .24f && DebugInput.FrontBrake > .24f
			&& DebugInput.RearBrake < .05f && DebugInput.Brake < .05f;
		return Input;
	}
	Input.bModifier = bKeyStunt;
	Input.StickY = FMath::Clamp(PadRiderPitchValue + (bRiderForward?1.f:0.f) - (bRiderBack?1.f:0.f),-1.f,1.f);
	Input.StickX = FMath::Clamp(PadRiderLeanValue + (bRiderRight?1.f:0.f) - (bRiderLeft?1.f:0.f),-1.f,1.f);
	Input.bLeftClick = bLeftClick;
	Input.bRightClick = bRightClick;
	const APlayerController* Pad = Cast<APlayerController>(GetController());
	const bool bPadGas = PadThrottleValue > .24f || (Pad && Pad->IsInputKeyDown(EKeys::Gamepad_RightTrigger));
	const bool bPadBrake = PadBrakeValue > .24f || (Pad && Pad->IsInputKeyDown(EKeys::Gamepad_LeftTrigger));
	const bool bModifier = Input.bModifier || (Pad && Pad->IsInputKeyDown(EKeys::Gamepad_RightShoulder));
	const bool bEngineChord=bModifier && ((bPadGas && bPadBrake) || (bKeyThrottle && bKeyFrontBrake));
	Input.bReverseSeatChord = !Input.bAirborne && !bKeyRearBrake && !bKeyBrake
		&& (bEngineChord || MFOpenWorld::ReadNativeReverseChord(Pad));
	if (Input.bReverseSeatChord) Input.bModifier = true;
	return Input;
}

void AMFOpenWorldBike::UpdateTricks(float DeltaS)
{
	// Losing the balance on one wheel ends the combo.
	const bool bRecovering = Dynamics.IsStuntRecovering();
	if (bRecovering && !bWasRecovering)
	{
		Tricks.Bail(TEXT("CHUTE ! COMBO PERDU"));
	}
	bWasRecovering = bRecovering;
	// The sea is below the beach: under it for a moment, the bike goes back to the start.
	if (GetActorLocation().Z - MFOpenWorld::BoxHalfHeightCm - MFOpenWorld::GroundClearanceCm < -80.f)
	{
		UnderwaterS += DeltaS;
		if (UnderwaterS > 1.2f)
		{
			Tricks.Bail(TEXT("PLOUF ! COMBO PERDU"));
			Respawn();
			return;
		}
	}
	else
	{
		UnderwaterS = 0.f;
	}
	Tricks.Step(ComposeTrickInput(), DeltaS);

	// Banked combos count for good: they unlock concessions and may win a colour part.
	UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	if (Tricks.GetBankCount() != ReportedBankCount)
	{
		if (Garage && Tricks.GetBankCount() > ReportedBankCount)
		{
			Garage->ReportTrickCombo(Tricks.GetLastBankedScore());
		}
		ReportedBankCount = Tricks.GetBankCount();
	}
	// A part won on the move goes on straight away, without stopping the bike.
	if (Garage && Garage->GetLoadoutSerial() != SeenLoadoutSerial)
	{
		SeenLoadoutSerial = Garage->GetLoadoutSerial();
		if (!bGarageView)
		{
			Dynamics.SetStats(Garage->GetCurrentStats());
		}
	}
}

void AMFOpenWorldBike::Tick(float DeltaS)
{
	Super::Tick(DeltaS);
	DeltaS=FMath::Min(DeltaS,0.25f);
	if (TeleportHoldS > 0.f)
	{
		// After a jump: the collision under a far place may still be cooking. Keep the bike there until a trace finds
		// the road, then set it right on it.
		TeleportHoldS -= DeltaS;
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(MFTeleportGround), false, this);
		const FVector At = TeleportHold.GetLocation();
		if (GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 300.f), At - FVector(0.f, 0.f, 600.f), ECC_Visibility, Query))
		{
			TeleportHoldS = 0.f;
			PlaceAt(FTransform(TeleportHold.GetRotation(), Hit.ImpactPoint));
		}
		else
		{
			PlaceAt(TeleportHold);
		}
	}
	if(bGarageView)
	{
		GarageOrbitDeg=FMath::Fmod(GarageOrbitDeg+DeltaS*7.f,360.f);
		CameraArm->SetRelativeRotation(FRotator(-12,GarageOrbitDeg,0));
	}

	else if (bNossenVehicleLook)
	{
		// In a fall the follow arm can be trapped between the rider and a facade.
		// Look down from above the pavement until the bike gets back on its wheels.
		const float Fall = FMath::Clamp(KnockDownS / 0.65f, 0.f, 1.f);
		const float Pitch = FMath::FInterpTo(static_cast<float>(CameraArm->GetRelativeRotation().Pitch),
			-10.f - 52.f * Fall, DeltaS, Fall > 0.f ? 15.f : 7.f);
		CameraArm->SetRelativeRotation(FRotator(Pitch,0,0));
		CameraArm->TargetArmLength = 520.f - 115.f * Fall;
		CameraArm->SetRelativeLocation(FVector(0,0,70.f - 87.f * Fall));
	}

	// Tricks read the pad against the bike as it is now, so a pose that holds the wheelie takes
	// over in this very frame, before the dynamics would let the front wheel drop (low frame rates).
	if (PadRadioUpS >= 0. && !CanUsePadRadio()) CancelPadRadioPress();
	UpdateLiftShortcut();
	UpdateTricks(DeltaS);
	Dynamics.Step(ComposeInput(), DeltaS);
	UpdateRideAudio(DeltaS);
	HeadingDeg = FMath::UnwindDegrees(HeadingDeg + Dynamics.GetYawRateDegS() * DeltaS);
	SetActorRotation(FRotator(0.f, HeadingDeg, 0.f));
	PreMoveLocation = GetActorLocation();
	MoveAndSlide(DeltaS);
	FollowGround(DeltaS);
	UpdateSkidMarks();

	// Knocked down: on its side within a quarter of a second, lying there, stood back up over the last 0.6 s.
	float LeanDeg = Dynamics.GetLeanDeg();
	if (KnockDownS > 0.f)
	{
		KnockDownS = FMath::Max(0.f, KnockDownS - DeltaS);
		LeanDeg = KnockSide * 80.f * FMath::Min(1.f, (KnockDownTotalS - KnockDownS) / 0.25f) * FMath::Min(1.f, KnockDownS / 0.6f);
	}
	if (Visual)
	{
		Visual->ApplyFreeRideState(Dynamics.GetSpeedMps(), LeanDeg, Dynamics.IsNitroActive(),
			Dynamics.IsShifting(), DeltaS,Dynamics.GetStoppieDeg(),Dynamics.IsRearLocked(),
			Dynamics.GetWheelieDeg(),Dynamics.GetRiderPitch(),Dynamics.GetRiderLean());
		// The old Vivy-only mesh has no compatible rig. Her assembled story pilot does.
		const bool bLegacyVivy = bVivyRide && !IsValid(Visual->GetGarage38MetaPilot());
		Visual->SetTrickPose((bGarageView || bLegacyVivy) ? EMFRiderPose::Ride : Tricks.GetPose());
		if (bNossenBetaLook) { RefreshNossenRiderLook(); UpdateBrakeLight(); }
		UpdateVisualPitch(DeltaS);
	}
	Camera->SetFieldOfView(bGarageView?55.f:BaseFieldOfView + FieldOfViewPerKmh * FMath::Abs(GetSpeedKmh()));
}

void AMFOpenWorldBike::UpdateRideAudio(float DeltaS)
{
	EngineStartupBlend = FMath::Min(1.f, EngineStartupBlend + DeltaS / 1.8f);
	const bool bNitroActive = Dynamics.IsNitroActive();
	if (bNitroActive && !bAudioNitroWasActive && NitroAudio && NitroAudio->Sound)
	{
		NitroAudio->Stop();
		NitroAudio->Play();
	}
	bAudioNitroWasActive = bNitroActive;
	const float SkidSpeed = FMath::Clamp(Dynamics.GetSpeedMps() / 14.f, 0.f, 1.f);
	const float SkidSlip = FMath::Clamp(FMath::Abs(Dynamics.GetSlipDeg()) / 26.f, 0.f, 1.f);
	if (TireSkidAudio && !TireSkidAudio->IsPlaying() && Dynamics.IsRearLocked()
		&& SkidSpeed > 0.28f && SkidSlip > 0.08f)
	{
		TireSkidAudio->SetVolumeMultiplier(0.55f * SkidSpeed * SkidSlip);
		TireSkidAudio->SetPitchMultiplier(FMath::FRandRange(0.95f, 1.05f));
		TireSkidAudio->Play();
	}

	const float Rpm = FMath::Clamp(Dynamics.GetRpmFraction(), 0.f, 1.25f);
	const float MidBlend = FMath::SmoothStep(0.12f, 0.55f, Rpm);
	const float HighBlend = FMath::SmoothStep(0.52f, 0.94f, Rpm);
	if (EngineIdleAudio)
	{
		EngineIdleAudio->SetVolumeMultiplier(EngineStartupBlend * 0.54f * (1.f - MidBlend * 0.88f));
		EngineIdleAudio->SetPitchMultiplier(FMath::Lerp(0.92f, 1.24f, FMath::Clamp(Rpm * 1.65f, 0.f, 1.f)));
	}
	if (EngineMidAudio)
	{
		EngineMidAudio->SetVolumeMultiplier(EngineStartupBlend * 0.65f * MidBlend * (1.f - HighBlend * 0.58f));
		EngineMidAudio->SetPitchMultiplier(FMath::Lerp(0.90f, 1.38f, FMath::Clamp((Rpm - 0.08f) / 0.64f, 0.f, 1.f)));
	}
	if (EngineHighAudio)
	{
		EngineHighAudio->SetVolumeMultiplier(EngineStartupBlend * (bNitroActive ? 0.82f : 0.70f) * HighBlend);
		EngineHighAudio->SetPitchMultiplier(FMath::Lerp(0.98f, bNitroActive ? 1.48f : 1.36f,
			FMath::Clamp((Rpm - 0.42f) / 0.72f, 0.f, 1.f)));
	}
}

void AMFOpenWorldBike::ToggleRadio()
{
	if (LocalRadio && !bControlsLocked && !bCityPlan && !bTeleportMenu) LocalRadio->Toggle();
}

void AMFOpenWorldBike::NextRadioStation()
{
	if (LocalRadio && !bControlsLocked && !bCityPlan && !bTeleportMenu) LocalRadio->NextStation();
}

bool AMFOpenWorldBike::CanUsePadRadio() const
{
	if (!LocalRadio || !GetWorld() || GetWorld()->IsPaused() || bControlsLocked || bCityPlan
		|| bTeleportMenu || bGarageView || bAirborne || KnockDownS > 0.f
		|| bKeyStunt || bLeftClick || bRightClick
		|| Dynamics.GetWheelieDeg() > 8.f || Dynamics.GetStoppieDeg() > 8.f)
	{
		return false;
	}
	if (const auto* Story = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); Story && (Story->Garage38Modal() || Story->Garage38Racing()))
	{
		return false;
	}
	TActorIterator<AMFRaceDirector> Director(GetWorld());
	return !Director || Director->GetPhase() == EMFRacePhase::Idle;
}

void AMFOpenWorldBike::PadRadioUpPressed()
{
	CancelPadRadioPress();
	if (!CanUsePadRadio())
	{
		MenuUp();
		return;
	}
	PadRadioUpS = FPlatformTime::Seconds();
}

void AMFOpenWorldBike::PadRadioUpReleased()
{
	const double PressedAt = PadRadioUpS;
	CancelPadRadioPress();
	// Menu navigation takes effect only at press. A hold started in a menu never tunes on release.
	if (PressedAt < 0. || !CanUsePadRadio()) return;
	if (FPlatformTime::Seconds() - PressedAt >= .65) LocalRadio->NextStation();
	else LocalRadio->Toggle();
}

void AMFOpenWorldBike::PadRadioLeftPressed()
{
	if (CanUsePadRadio()) LocalRadio->SkipTrack(-1);
	else MenuLeft();
}

void AMFOpenWorldBike::PadRadioRightPressed()
{
	if (CanUsePadRadio()) LocalRadio->SkipTrack(1);
	else MenuRight();
}

FString AMFOpenWorldBike::GetRadioDisplayText() const
{
	return LocalRadio ? LocalRadio->GetDisplayText() : FString();
}

#if !UE_BUILD_SHIPPING
bool AMFOpenWorldBike::HasEngineAudioForQA() const
{
	return EngineIdleAudio && EngineIdleAudio->Sound && EngineIdleAudio->IsPlaying()
		&& EngineMidAudio && EngineMidAudio->Sound && MusicAudio && EngineIdleAudio != MusicAudio;
}
#endif

void AMFOpenWorldBike::FitBikeBox(const FMFBikeLook& Look)
{
	// Rear and front contact patches are centred around the actor. Leave a small margin at tyre edges.
	HalfLengthM = FMath::Clamp((Look.WheelbaseCm * 0.5f + FMath::Max(Look.FrontWheelRadiusCm, Look.RearWheelRadiusCm) - 3.f) * 0.01f, 0.7f, 1.35f);
	Collision->SetBoxExtent(FVector(HalfLengthM * 100.f, 32.f, MFOpenWorld::BoxHalfHeightCm));
}

void AMFOpenWorldBike::MoveAndSlide(float DeltaS)
{
	const FVector Forward = GetActorForwardVector().RotateAngleAxis(-Dynamics.GetSlipDeg(),FVector::UpVector);
	const FVector Delta = Forward * Dynamics.GetSpeedMps() * 100.f * DeltaS;
	if (Delta.IsNearlyZero())
	{
		return;
	}
	FHitResult Hit;
	AddActorWorldOffset(Delta, true, &Hit);
	if (!Hit.bBlockingHit)
	{
		return;
	}

	// Walls: lose speed by how square the hit was, slide along the rest, and turn with the wall
	// on a glancing blow so the rider is not pinned against it.
	const FVector Normal = FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.f).GetSafeNormal();
	const float HeadOn = FMath::Abs(FVector::DotProduct(Forward, Normal));
	if (HeadOn > 0.7f && FMath::Abs(Dynamics.GetSpeedMps()) > 8.f)
	{
		Tricks.Bail(TEXT("CHOC ! COMBO PERDU"));
	}
	Dynamics.ScaleSpeed(FMath::Lerp(0.85f, 0.1f, HeadOn));
	const FVector Slide = FVector::VectorPlaneProject(Delta * (1.f - Hit.Time), Normal);
	AddActorWorldOffset(Slide, true);
	if (HeadOn < 0.7f && !Slide.IsNearlyZero())
	{
		HeadingDeg = FMath::UnwindDegrees(FMath::FInterpTo(HeadingDeg,
			HeadingDeg + FMath::FindDeltaAngleDegrees(HeadingDeg, Slide.Rotation().Yaw), DeltaS, 8.f));
	}
}

void AMFOpenWorldBike::UpdateSkidMarks()
{
	const bool bSkid=Dynamics.IsRearLocked() && !bAirborne && !bGarageView;
	const FVector Point=GetActorLocation()-GetActorForwardVector()*WheelbaseCm*0.5f
		-FVector(0,0,MFOpenWorld::BoxHalfHeightCm+MFOpenWorld::GroundClearanceCm-2.f);
	if(bSkid && bWasSkidding)
	{
		const FVector Delta=Point-LastSkidPoint;
		if(Delta.SizeSquared()>625.f && Delta.SizeSquared()<250000.f)
		{
			const FTransform Mark(Delta.Rotation(),(Point+LastSkidPoint)*0.5f,FVector(Delta.Size()/100.f,0.12f,0.012f));
			if(SkidMarks->GetInstanceCount()<192) SkidMarks->AddInstance(Mark,true);
			else { SkidMarks->UpdateInstanceTransform(SkidCursor,Mark,true,true); SkidCursor=(SkidCursor+1)%192; }
			LastSkidPoint=Point;
		}
	}
	else LastSkidPoint=Point;
	bWasSkidding=bSkid;
}

void AMFOpenWorldBike::FollowGround(float DeltaS)
{
	using namespace MFOpenWorld;
	FVector Location = GetActorLocation();
	const float BottomZ = Location.Z - BoxHalfHeightCm - GroundClearanceCm;
	// Kerbs and slabs, plus whatever a ramp of up to ~40° rises in one frame at this speed.
	const float StepUp = StepUpCm + FMath::Abs(Dynamics.GetSpeedMps()) * 100.f * DeltaS * 0.85f;

	FCollisionQueryParams Query(SCENE_QUERY_STAT(MFBikeGround), false, this);
	if (Visual)
	{
		Query.AddIgnoredActor(Visual);
	}
	// Ramps, decks, piers and hills don't stop the collision box (it would catch on every slope):
	// standing inside one's side, taller than a step, means the bike rode into it. That is a wall.
	FHitResult Top;
	if (GetWorld()->LineTraceSingleByChannel(Top, FVector(Location.X, Location.Y, BottomZ + 600.f),
			FVector(Location.X, Location.Y, BottomZ), ECC_Visibility, Query)
		&& Top.ImpactPoint.Z > BottomZ + StepUp && Top.GetComponent()
		&& Top.GetComponent()->ComponentHasTag(AMFCityGenerator::RideableTag()))
	{
		if (FMath::Abs(Dynamics.GetSpeedMps()) > 8.f)
		{
			Tricks.Bail(TEXT("CHOC ! COMBO PERDU"));
		}
		Dynamics.ScaleSpeed(0.25f);
		Location.X = PreMoveLocation.X;
		Location.Y = PreMoveLocation.Y;
		SetActorLocation(Location);
	}

	FHitResult Ground;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Ground,
		FVector(Location.X, Location.Y, BottomZ + StepUp), FVector(Location.X, Location.Y, BottomZ - 5000.f),
		ECC_Visibility, Query);

	if (!bAirborne)
	{
		// Follow the road down a slope as fast as it was already falling, plus a kerb.
		const float SnapDown = 3.f + FMath::Max(0.f, -GroundVzCmS) * DeltaS * 1.5f;
		if (bHit && Ground.ImpactPoint.Z >= BottomZ - SnapDown)
		{
			// On the ground: sit on it, and remember how fast the surface under the wheels rises.
			const float SurfaceVz = FMath::Clamp((Ground.ImpactPoint.Z - BottomZ) / FMath::Max(DeltaS, 0.001f), -4000.f, 4000.f);
			GroundVzCmS = FMath::Lerp(GroundVzCmS, SurfaceVz, 1.f - FMath::Exp(-12.f * DeltaS));
			SetActorLocation(FVector(Location.X, Location.Y, Ground.ImpactPoint.Z + BoxHalfHeightCm + GroundClearanceCm));
			return;
		}
		// The road fell away (crest, ramp lip, ledge): fly off with the speed the surface was rising at.
		bAirborne = true;
		AirTimeS = 0.f;
		VerticalSpeedCmS = GroundVzCmS;
		Tricks.NotifyTakeoff();
	}
	AirTimeS += DeltaS;
	VerticalSpeedCmS -= GravityCmS2 * DeltaS;
	float NewBottom = BottomZ + VerticalSpeedCmS * DeltaS;
	if (bHit && NewBottom <= Ground.ImpactPoint.Z)
	{
		NewBottom = Ground.ImpactPoint.Z;
		Land();
	}
	SetActorLocation(FVector(Location.X, Location.Y, NewBottom + BoxHalfHeightCm + GroundClearanceCm));
}

void AMFOpenWorldBike::Land()
{
	const float ImpactCmS = -VerticalSpeedCmS;
	const float Air = AirTimeS;
	bAirborne = false;
	// Landing on a down slope keeps following it instead of hopping.
	GroundVzCmS = FMath::Max(VerticalSpeedCmS, -2500.f);
	VerticalSpeedCmS = 0.f;
	AirTimeS = 0.f;
	if (Tricks.NotifyLanding())
	{
		// Still in a pose at touch-down: the rider bails and gets back in the saddle.
		Dynamics.ScaleSpeed(0.35f);
		Dynamics.ForceRecovery(1.4f);
	}
	else if (ImpactCmS > 1100.f && Air > 0.4f)
	{
		Dynamics.ScaleSpeed(0.9f); // heavy landing: the suspension eats some speed
	}
}

void AMFOpenWorldBike::UpdateVisualPitch(float DeltaS)
{
	using namespace MFOpenWorld;
	const float HalfBase = WheelbaseCm * 0.5f;
	float Target = 0.f;
	if (bAirborne)
	{
		// Nose follows the flight path.
		const float Horizontal = FMath::Max(FMath::Abs(Dynamics.GetSpeedMps()) * 100.f, 300.f);
		Target = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(VerticalSpeedCmS, Horizontal)), -40.f, 40.f);
	}
	else if (!bGarageView)
	{
		// Slope under the wheels, from the ground under both contact patches.
		const FVector Location = GetActorLocation();
		const FVector Forward = GetActorForwardVector();
		const float BottomZ = Location.Z - BoxHalfHeightCm - GroundClearanceCm;
		const float Reach = HalfBase * 0.84f + 10.f; // tan(40°) of half the wheelbase
		FCollisionQueryParams Query(SCENE_QUERY_STAT(MFBikeSlope), false, this);
		if (Visual)
		{
			Query.AddIgnoredActor(Visual);
		}
		FHitResult Front;
		FHitResult Rear;
		const FVector F = Location + Forward * HalfBase;
		const FVector R = Location - Forward * HalfBase;
		if (GetWorld()->LineTraceSingleByChannel(Front, FVector(F.X, F.Y, BottomZ + Reach), FVector(F.X, F.Y, BottomZ - Reach), ECC_Visibility, Query)
			&& GetWorld()->LineTraceSingleByChannel(Rear, FVector(R.X, R.Y, BottomZ + Reach), FVector(R.X, R.Y, BottomZ - Reach), ECC_Visibility, Query)
			&& !Front.bStartPenetrating && !Rear.bStartPenetrating)
		{
			Target = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Front.ImpactPoint.Z - Rear.ImpactPoint.Z, WheelbaseCm)), -40.f, 40.f);
		}
	}
	VisualPitchDeg = FMath::FInterpTo(VisualPitchDeg, Target, DeltaS, bAirborne ? 2.5f : 12.f);
	const float Rad = FMath::DegreesToRadians(VisualPitchDeg);
	// The puppet pivots on its rear contact patch: keep the middle of the bike on the ground point.
	Visual->SetActorRelativeRotation(FRotator(VisualPitchDeg, 0.f, 0.f));
	Visual->SetActorRelativeLocation(FVector(-HalfBase * FMath::Cos(Rad), 0.f,
		-(BoxHalfHeightCm + GroundClearanceCm) - HalfBase * FMath::Sin(Rad)));
}
