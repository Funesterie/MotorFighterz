// MotorFighterz — runs one drag race: strip, lights, player + AI simulations, result.

#include "MFDragRaceManager.h"

#include "Components/PostProcessComponent.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "MFBikeDefinition.h"
#include "MFDragRider.h"
#include "MFGarageSubsystem.h"
#include "UObject/ConstructorHelpers.h"
#include "Sound/SoundWave.h"

namespace MFRace
{
	constexpr float BikeLengthM = 1.3f;
	constexpr float StripBehindStartM = 30.f;
	constexpr float BrakeDecel = 7.f;          // m/s^2 after the finish line
	constexpr float StopBeforeStripEndM = 15.f;

	UStaticMeshComponent* MakeStripPart(AActor* Owner, const TCHAR* Name, USceneComponent* Parent, UStaticMesh* Mesh,
		UMaterialInterface* Material)
	{
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Parent);
		Part->SetStaticMesh(Mesh);
		Part->SetMaterial(0, Material); // basic shapes don't default to a paintable material in 5.8
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Part;
	}

	void Paint(UStaticMeshComponent* Part, const FLinearColor& Color)
	{
		// Always start from BasicShapeMaterial: a level instance saved earlier may carry another material.
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (Part && Base)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Part);
			Mid->SetVectorParameterValue(TEXT("Color"), Color);
			Part->SetMaterial(0, Mid);
		}
	}
}

AMFDragRaceManager::AMFDragRaceManager()
{
	PrimaryActorTick.bCanEverTick = true;
	RiderClass = AMFDragRider::StaticClass();

	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	EngineIdleAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineIdleAudio"));
	EngineIdleAudio->SetupAttachment(Root);
	EngineIdleAudio->bAutoActivate = false;
	EngineIdleAudio->bAllowSpatialization = false;
	EngineMidAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineMidAudio"));
	EngineMidAudio->SetupAttachment(Root);
	EngineMidAudio->bAutoActivate = false;
	EngineMidAudio->bAllowSpatialization = false;
	EngineHighAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineHighAudio"));
	EngineHighAudio->SetupAttachment(Root);
	EngineHighAudio->bAutoActivate = false;
	EngineHighAudio->bAllowSpatialization = false;
	MusicAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("MusicAudio"));
	MusicAudio->SetupAttachment(Root);
	MusicAudio->bAutoActivate = false;
	MusicAudio->bAllowSpatialization = false;
	NitroAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("NitroAudio"));
	NitroAudio->SetupAttachment(Root);
	NitroAudio->bAutoActivate = false;
	NitroAudio->bAllowSpatialization = false;

	Exposure = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Exposure"));
	Exposure->SetupAttachment(Root);
	Exposure->bUnbound = true;
	FPostProcessSettings& Post = Exposure->Settings;
	Post.bOverride_AutoExposureMethod = true;
	Post.AutoExposureMethod = AEM_Manual;
	Post.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Post.AutoExposureApplyPhysicalCameraExposure = false;
	Post.bOverride_AutoExposureBias = true;

	UMaterialInterface* Mat = ShapeMaterial.Object;
	Ground = MFRace::MakeStripPart(this, TEXT("Ground"), Root, PlaneMesh.Object, Mat);
	Strip = MFRace::MakeStripPart(this, TEXT("Strip"), Root, PlaneMesh.Object, Mat);
	StartLine = MFRace::MakeStripPart(this, TEXT("StartLine"), Root, CubeMesh.Object, Mat);
	FinishLine = MFRace::MakeStripPart(this, TEXT("FinishLine"), Root, CubeMesh.Object, Mat);
	LaneDivider = MFRace::MakeStripPart(this, TEXT("LaneDivider"), Root, CubeMesh.Object, Mat);
}

void AMFDragRaceManager::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	LayoutStrip();
}

void AMFDragRaceManager::LayoutStrip()
{
	Exposure->Settings.AutoExposureBias = ExposureBias;

	// Basic shapes are 1 m wide at scale 1, so scales below read as metres.
	const float StartM = -MFRace::StripBehindStartM;
	const float EndM = RaceDistanceM + RunOffM;
	const float WidthM = LaneSpacingM * 2.f + 6.f;

	Ground->SetRelativeLocation(FVector((StartM + EndM) * 50.f, 0.f, -2.f));
	Ground->SetRelativeScale3D(FVector(EndM - StartM + 2000.f, 1200.f, 1.f));

	Strip->SetRelativeLocation(FVector((StartM + EndM) * 50.f, 0.f, 0.f));
	Strip->SetRelativeScale3D(FVector(EndM - StartM, WidthM, 1.f));

	StartLine->SetRelativeLocation(FVector(0.f, 0.f, 0.5f));
	StartLine->SetRelativeScale3D(FVector(0.4f, WidthM, 0.01f));

	FinishLine->SetRelativeLocation(FVector(RaceDistanceM * 100.f, 0.f, 0.5f));
	FinishLine->SetRelativeScale3D(FVector(1.f, WidthM, 0.01f));

	LaneDivider->SetRelativeLocation(FVector(RaceDistanceM * 50.f, 0.f, 0.5f));
	LaneDivider->SetRelativeScale3D(FVector(RaceDistanceM, 0.15f, 0.01f));

	MFRace::Paint(Ground, FLinearColor(0.07f, 0.08f, 0.05f));
	MFRace::Paint(Strip, FLinearColor(0.025f, 0.025f, 0.03f));
	MFRace::Paint(StartLine, FLinearColor::White);
	MFRace::Paint(FinishLine, FLinearColor(0.9f, 0.05f, 0.05f));
	MFRace::Paint(LaneDivider, FLinearColor(0.9f, 0.75f, 0.1f));
}

void AMFDragRaceManager::BeginPlay()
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
	if (MusicAudio)
	{
		MusicAudio->SetSound(LoadLoop(TEXT("/Game/MotorFighterz/Audio/MF_EpicRide.MF_EpicRide")));
		MusicAudio->SetVolumeMultiplier(0.04f);
		MusicAudio->Play();
	}
	if (NitroAudio)
	{
		NitroAudio->SetSound(LoadObject<USoundWave>(nullptr, TEXT("/Game/MotorFighterz/Audio/MF_AirNitroBurst.MF_AirNitroBurst")));
		NitroAudio->SetVolumeMultiplier(0.45f);
	}
	// Dynamic materials made by OnConstruction in the editor are not carried into PIE copies.
	LayoutStrip();
	SpawnRiders();
	if (USoundWave* StartWave = LoadObject<USoundWave>(nullptr, TEXT("/Game/MotorFighterz/Audio/MF_TwoStrokeStart.MF_TwoStrokeStart")))
	{
		UGameplayStatics::PlaySoundAtLocation(this, StartWave,
			PlayerRider ? PlayerRider->GetActorLocation() : GetActorLocation());
	}
	ResetRace();
}

void AMFDragRaceManager::SpawnRiders()
{
	UClass* Class = RiderClass ? RiderClass.Get() : AMFDragRider::StaticClass();
	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	PlayerRider = GetWorld()->SpawnActor<AMFDragRider>(Class, GetLaneStart(-1.f), GetActorRotation(), Params);
	OpponentRider = GetWorld()->SpawnActor<AMFDragRider>(Class, GetLaneStart(1.f), GetActorRotation(), Params);
	if (PlayerRider)
	{
		PlayerRider->SetPaintColor(PlayerColor);
	}
	if (OpponentRider)
	{
		OpponentRider->SetPaintColor(OpponentColor);
		OpponentRider->SetRivalLivery(true); // same vehicle as the player, but not the player's clothes
		OpponentRider->ApplyLook(FMFBikeLook()); // opponents ride the generic enduro
	}
}

FVector AMFDragRaceManager::GetLaneStart(float LaneSign) const
{
	// Front wheel on the start line; the rider origin is the rear contact patch.
	const UMFBikeDefinition* Bike = LaneSign < 0.f ? PlayerBike.Get() : OpponentBike.Get();
	const float WheelbaseCm = Bike ? Bike->Look.WheelbaseCm : MFRace::BikeLengthM * 100.f;
	return GetActorLocation()
		+ GetActorRightVector() * LaneSign * LaneSpacingM * 50.f
		- GetActorForwardVector() * WheelbaseCm;
}

FMFBikeStats AMFDragRaceManager::ResolveStats(const UMFBikeDefinition* Bike, const FMFBikeLoadout& Loadout) const
{
	return Bike ? Bike->ComputeStats(Loadout) : FMFBikeStats();
}

UMFGarageSubsystem* AMFDragRaceManager::GetGarage() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return bUseGarage && GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr;
}

void AMFDragRaceManager::PullFromGarage()
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (!Garage)
	{
		return;
	}
	const FMFLadderRung Rung = Garage->GetCurrentRung();
	PlayerBike = Garage->GetCurrentBike();
	PlayerLoadout = Garage->GetCurrentLoadout();
	OpponentBike = PlayerBike; // same model, the rung decides its parts
	OpponentLoadout = Rung.Loadout;
	OpponentProfile = Rung.Profile;
	OpponentName = Rung.OpponentName;
	RungIndex = Rung.Index;
}

void AMFDragRaceManager::ResetRace()
{
	PullFromGarage();
	if (PlayerRider)
	{
		PlayerRider->ApplyLook(PlayerBike ? PlayerBike->Look : FMFBikeLook());
		if (const UMFGarageSubsystem* Garage = GetGarage())
		{
			PlayerRider->SetBodyPaintColor(Garage->GetCurrentPaintIndex() != 0, Garage->GetCurrentPaintColor());
			PlayerRider->SetRiderWardrobe(Garage->GetCurrentRiderWardrobe());
		}
	}
	if (PlayerRider) PlayerRider->SetBikeVisualIdentity(PlayerBike ? PlayerBike->BikeId : NAME_None);
	if (OpponentRider)
	{
		OpponentRider->ApplyLook(OpponentBike ? OpponentBike->Look : FMFBikeLook());
		OpponentRider->SetBikeVisualIdentity(OpponentBike ? OpponentBike->BikeId : NAME_None);
	}
	PlayerSim.Reset(ResolveStats(PlayerBike, PlayerLoadout), RaceDistanceM);
	OpponentSim.Reset(ResolveStats(OpponentBike, OpponentLoadout), RaceDistanceM);
	PlayerSim.SetThrottle(bPlayerThrottle);

	PlayerVisual = FRiderVisual();
	OpponentVisual = FRiderVisual();
	State = EMFRaceState::Idle;
	StateTimeS = 0.f;
	RedLightsLit = 0;
	LastShiftQuality = EMFShiftQuality::None;
	LastShiftWorldTime = -1000.0;
	Result = FMFRaceResult();

	UpdateRider(PlayerRider, PlayerSim, PlayerVisual, -1.f, 0.f);
	UpdateRider(OpponentRider, OpponentSim, OpponentVisual, 1.f, 0.f);
}

void AMFDragRaceManager::StartCountdown()
{
	if (State == EMFRaceState::Countdown || State == EMFRaceState::Racing)
	{
		return;
	}
	ResetRace();

	Rng.Initialize(RandomSeed != 0 ? RandomSeed : FMath::Rand());
	const float OpponentLaunch = OpponentSim.GetOptimalLaunchRpmFraction()
		+ Rng.FRandRange(-OpponentProfile.LaunchRpmError, OpponentProfile.LaunchRpmError);
	OpponentSim.SetStagingRpm(OpponentLaunch * OpponentSim.GetStats().RedlineRpm);
	OpponentShiftAt = OpponentProfile.ShiftRpmFraction + Rng.FRandRange(-OpponentProfile.ShiftJitter, OpponentProfile.ShiftJitter);

	State = EMFRaceState::Countdown;
	StateTimeS = 0.f;
	RedLightsLit = 1;
	OnLightsChanged.Broadcast(RedLightsLit);
}

void AMFDragRaceManager::SetPlayerThrottle(bool bHeld)
{
	bPlayerThrottle = bHeld;
	PlayerSim.SetThrottle(bHeld);
}

EMFShiftQuality AMFDragRaceManager::PlayerShiftUp()
{
	if (State != EMFRaceState::Racing || (PlayerBike && PlayerBike->bAutomaticTransmission))
	{
		return EMFShiftQuality::None;
	}
	const EMFShiftQuality Quality = PlayerSim.ShiftUp();
	if (Quality != EMFShiftQuality::None)
	{
		LastShiftQuality = Quality;
		LastShiftWorldTime = GetWorld()->GetTimeSeconds();
		++Result.TotalShifts;
		Result.PerfectShifts += Quality == EMFShiftQuality::Perfect ? 1 : 0;
		OnPlayerShift.Broadcast(Quality);
	}
	return Quality;
}

bool AMFDragRaceManager::PlayerNitro()
{
	return State == EMFRaceState::Racing && PlayerSim.TriggerNitro();
}

void AMFDragRaceManager::SetPlayerStagingRpmFraction(float RpmFraction)
{
	PlayerSim.SetStagingRpm(RpmFraction * PlayerSim.GetStats().RedlineRpm);
}

void AMFDragRaceManager::SetGarageView(bool bInGarage)
{
	if (PlayerRider)
	{
		PlayerRider->SetRiderVisible(true);
	}
	if (OpponentRider)
	{
		OpponentRider->SetActorHiddenInGame(bInGarage);
	}
}

bool AMFDragRaceManager::IsPlayerLaunchInGreen() const
{
	return PlayerSim.GetPhase() != FMFDragSimulator::EPhase::Staging && PlayerSim.GetLaunchError() <= LaunchZoneHalfWidth;
}

float AMFDragRaceManager::GetTimeSinceLastShift() const
{
	return static_cast<float>(GetWorld()->GetTimeSeconds() - LastShiftWorldTime);
}

void AMFDragRaceManager::Tick(float DeltaS)
{
	Super::Tick(DeltaS);

	switch (State)
	{
	case EMFRaceState::Idle:
		PlayerSim.Tick(DeltaS); // free revving at the line
		break;

	case EMFRaceState::Countdown:
	{
		StateTimeS += DeltaS;
		PlayerSim.Tick(DeltaS);
		const int32 Lit = FMath::Min(3, FMath::FloorToInt(StateTimeS / CountdownStepS) + 1);
		if (StateTimeS >= 3.f * CountdownStepS)
		{
			RedLightsLit = 0;
			PlayerSim.Launch();
			OpponentSim.Launch();
			State = EMFRaceState::Racing;
			StateTimeS = 0.f;
			Result.LaunchQuality = PlayerSim.GetLaunchQuality();
			OnGreenLight.Broadcast();
		}
		else if (Lit != RedLightsLit)
		{
			RedLightsLit = Lit;
			OnLightsChanged.Broadcast(RedLightsLit);
		}
		break;
	}

	case EMFRaceState::Racing:
		StateTimeS += DeltaS;
		PlayerSim.Tick(DeltaS);
		// Scooters are driven with throttle and nitro only. Ratios are an arcade approximation;
		// automatic changes do not count towards the manual-shift score or trigger its popup.
		if (PlayerBike && PlayerBike->bAutomaticTransmission
			&& PlayerSim.GetPhase() == FMFDragSimulator::EPhase::Racing && PlayerSim.GetRpmFraction() >= 0.96f)
		{
			PlayerSim.ShiftUp();
		}
		OpponentSim.Tick(DeltaS);
		TickOpponentAI();
		Result.PlayerTopSpeedKmh = FMath::Max(Result.PlayerTopSpeedKmh, GetPlayerSpeedKmh());
		if (PlayerSim.IsFinished() && OpponentSim.IsFinished())
		{
			FinishRace();
		}
		break;

	case EMFRaceState::Finished:
		break;
	}

	UpdateRider(PlayerRider, PlayerSim, PlayerVisual, -1.f, DeltaS);
	UpdateRider(OpponentRider, OpponentSim, OpponentVisual, 1.f, DeltaS);
	UpdateRaceAudio(DeltaS);
}

void AMFDragRaceManager::UpdateRaceAudio(float DeltaS)
{
	EngineStartupBlend = FMath::Min(1.f, EngineStartupBlend + DeltaS / 1.8f);
	const bool bNitroActive = PlayerSim.IsNitroActive();
	if (bNitroActive && !bAudioNitroWasActive && NitroAudio && NitroAudio->Sound)
	{
		NitroAudio->Stop();
		NitroAudio->Play();
	}
	bAudioNitroWasActive = bNitroActive;

	const float Rpm = FMath::Clamp(PlayerSim.GetRpmFraction(), 0.f, 1.25f);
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
	if (MusicAudio)
	{
		const bool bRaceOn = State == EMFRaceState::Countdown || State == EMFRaceState::Racing;
		const float TargetVolume = bRaceOn ? 0.13f : 0.035f;
		MusicAudio->SetVolumeMultiplier(FMath::FInterpTo(MusicAudio->VolumeMultiplier, TargetVolume, DeltaS, 2.5f));
	}
}

void AMFDragRaceManager::TickOpponentAI()
{
	if (OpponentSim.GetPhase() == FMFDragSimulator::EPhase::Racing && OpponentSim.GetRpmFraction() >= OpponentShiftAt)
	{
		if (OpponentSim.ShiftUp() != EMFShiftQuality::None)
		{
			OpponentShiftAt = OpponentProfile.ShiftRpmFraction
				+ Rng.FRandRange(-OpponentProfile.ShiftJitter, OpponentProfile.ShiftJitter);
		}
	}
	if (OpponentProfile.bUsesNitro && OpponentSim.CanUseNitro()
		&& OpponentSim.GetDistanceM() >= OpponentProfile.NitroAtDistanceFraction * RaceDistanceM)
	{
		OpponentSim.TriggerNitro();
	}
}

void AMFDragRaceManager::UpdateRider(AMFDragRider* Rider, const FMFDragSimulator& Sim, FRiderVisual& Visual, float LaneSign, float DeltaS)
{
	if (!Rider)
	{
		return;
	}
	if (Sim.IsFinished())
	{
		// Past the line the simulation stops; brake the puppet down the run-off.
		Visual.SpeedMps = FMath::Max(0.f, Visual.SpeedMps - MFRace::BrakeDecel * DeltaS);
		Visual.DistanceM = FMath::Min(Visual.DistanceM + Visual.SpeedMps * DeltaS,
			RaceDistanceM + RunOffM - MFRace::StopBeforeStripEndM);
	}
	else
	{
		Visual.DistanceM = Sim.GetDistanceM();
		Visual.SpeedMps = Sim.GetSpeedMps();
	}
	const bool bRunning = !Sim.IsFinished() && Sim.GetPhase() != FMFDragSimulator::EPhase::Staging;
	FMFRiderPose Pose;
	Pose.DistanceM = Visual.DistanceM;
	Pose.bPowerWheelie = bRunning && Sim.IsWheelie();
	// Needle inside the green zone at the light: show-off wheelie (the rider holds its duration).
	Pose.bLaunchWheelie = bRunning && Sim.GetLaunchError() <= LaunchZoneHalfWidth;
	Pose.bNitro = bRunning && Sim.IsNitroActive();
	Pose.bShifting = bRunning && Sim.GetPhase() == FMFDragSimulator::EPhase::Shifting;
	Rider->ApplyRaceState(GetLaneStart(LaneSign), GetActorForwardVector(), Pose, DeltaS);
}

void AMFDragRaceManager::FinishRace()
{
	State = EMFRaceState::Finished;
	Result.PlayerTimeS = PlayerSim.GetFinishTimeS();
	Result.OpponentTimeS = OpponentSim.GetFinishTimeS();
	Result.bPlayerWon = Result.PlayerTimeS > 0.f
		&& (Result.OpponentTimeS < 0.f || Result.PlayerTimeS < Result.OpponentTimeS);
	Result.RungIndex = RungIndex;
	if (UMFGarageSubsystem* Garage = GetGarage())
	{
		Result.MoneyEarned = Garage->ReportRace(Result);
	}
	OnRaceFinished.Broadcast(Result);
}
