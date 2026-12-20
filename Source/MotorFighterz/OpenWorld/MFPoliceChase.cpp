// MotorFighterz — the police on a delivery's tail, and the patrols that saw the rider.

#include "MFPoliceChase.h"

#include "Algo/BinarySearch.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "MFDragSimulator.h"
#include "MFGarageSubsystem.h"
#include "MFOpenWorldBike.h"
#include "MFTaxiService.h"

namespace MFPolice
{
	/** The bike's origin rides this high over the road (its collision box: 50 cm half height, 15 cm clearance). */
	constexpr float BikeRideHeightCm = 65.f;
	/** The siren, on the car's roof by its light bar (cm). */
	const FVector SirenAt(-20.f, 0.f, 124.f);
	const FLinearColor NoticeBlue(0.25f, 0.5f, 1.f);
	/** The two-tone's timbre: a horn, its first harmonics. */
	const float Harmonics[] = { 0.55f, 0.3f, 0.18f, 0.1f, 0.06f };
}

EMFChaseOutcome FMFChaseMeters::Update(float DeltaS, float GapM, float BikeKmh)
{
	const bool bCornered = GapM <= CatchGapM && FMath::Abs(BikeKmh) < CatchKmh;
	Catch = FMath::Clamp(Catch + (bCornered ? 1.f : -0.5f) * DeltaS / CatchS, 0.f, 1.f);
	const bool bClear = GapM >= EscapeGapM;
	Escape = FMath::Clamp(Escape + (bClear ? 1.f : -2.f) * DeltaS / EscapeS, 0.f, 1.f);
	if (Catch >= 1.f)
	{
		return EMFChaseOutcome::Caught;
	}
	return Escape >= 1.f ? EMFChaseOutcome::ShakenOff : EMFChaseOutcome::None;
}

void FMFChaseTrail::Record(const FVector& WorldCm)
{
	if (Points.IsEmpty())
	{
		Points.Add(WorldCm);
		AlongM.Add(0.f);
		return;
	}
	const float FromLastM = static_cast<float>(FVector::Dist(Points.Last(), WorldCm) / 100.0);
	if (FromLastM >= StepM)
	{
		AlongM.Add(AlongM.Last() + FromLastM);
		Points.Add(WorldCm);
	}
}

void FMFChaseTrail::StartFrom(const FVector& FromCm, const FVector& Facing, const FVector& BikeCm)
{
	Reset();
	FVector Ahead(Facing.X, Facing.Y, 0.0);
	if (!Ahead.Normalize())
	{
		Ahead = FVector::ForwardVector;
	}
	Record(FromCm);
	FVector At = FromCm;
	const FVector ToBike = BikeCm - FromCm;
	if (FVector::DotProduct(FVector(ToBike.X, ToBike.Y, 0.0), Ahead) < 0.0)
	{
		// The bike is behind it: round to its left (the world's Y is to the right of X) and back the other way.
		const FVector Left(Ahead.Y, -Ahead.X, 0.0);
		const double Radius = UTurnM * 100.0;
		const FVector Centre = FromCm + Left * Radius;
		for (int32 k = 1; k <= 6; ++k)
		{
			const double Angle = UE_DOUBLE_PI * k / 6.0;
			At = Centre - Left * (Radius * FMath::Cos(Angle)) + Ahead * (Radius * FMath::Sin(Angle));
			Record(At);
		}
	}
	else if (ToBike.Size2D() > 2000.0)
	{
		// Ahead, perhaps off to a side: a few metres on first, then turning towards it.
		At = FromCm + Ahead * FMath::Min(600.0, ToBike.Size2D() * 0.25);
		Record(At);
	}
	// Then straight to the bike.
	const double Length = FVector::Dist(At, BikeCm);
	for (double Cm = StepM * 100.0; Cm < Length; Cm += StepM * 100.0)
	{
		Record(At + (BikeCm - At) * (Cm / Length));
	}
	Record(BikeCm);
}

FVector FMFChaseTrail::Sample(float DistanceM, FVector* OutDirection) const
{
	if (OutDirection)
	{
		*OutDirection = FVector::ForwardVector;
	}
	const int32 N = Points.Num();
	if (N == 0)
	{
		return FVector::ZeroVector;
	}
	if (N == 1)
	{
		return Points[0];
	}
	const float D = FMath::Clamp(DistanceM, AlongM[0], AlongM.Last());
	// The segment [i, i + 1] that holds D.
	const int32 i = FMath::Clamp(static_cast<int32>(Algo::UpperBound(AlongM, D)) - 1, 0, N - 2);
	const float Span = FMath::Max(AlongM[i + 1] - AlongM[i], KINDA_SMALL_NUMBER);
	const float Alpha = FMath::Clamp((D - AlongM[i]) / Span, 0.f, 1.f);
	if (OutDirection)
	{
		*OutDirection = (Points[i + 1] - Points[i]).GetSafeNormal();
	}
	return Points[i] + (Points[i + 1] - Points[i]) * Alpha;
}

float FMFChaseTrail::DistanceAt(const FVector& WorldCm) const
{
	return Points.IsEmpty() ? 0.f : EndM() + static_cast<float>(FVector::Dist(Points.Last(), WorldCm) / 100.0);
}

float FMFChaseTrail::BendSpeedLimit(float FromM, float ToM, float LateralMps2, float BrakeMps2) const
{
	const auto Flat = [](const FVector& V) { return FVector2D(V.X, V.Y).GetSafeNormal(); };
	float Limit = TNumericLimits<float>::Max();
	const int32 N = Points.Num();
	for (int32 i = FMath::Max(1, static_cast<int32>(Algo::UpperBound(AlongM, FromM))); i < N - 1 && AlongM[i] <= ToM; ++i)
	{
		const FVector2D In = Flat(Points[i] - Points[i - 1]);
		const FVector2D Out = Flat(Points[i + 1] - Points[i]);
		const float TurnRad = FMath::Acos(FMath::Clamp(static_cast<float>(FVector2D::DotProduct(In, Out)), -1.f, 1.f));
		const float SpanM = FMath::Max(0.5f * (AlongM[i + 1] - AlongM[i - 1]), 0.5f);
		const float Curvature = TurnRad / SpanM;
		if (Curvature < 1e-4f)
		{
			continue;
		}
		const float AtBendMps = FMath::Sqrt(LateralMps2 / Curvature);
		Limit = FMath::Min(Limit, FMath::Sqrt(AtBendMps * AtBendMps + 2.f * BrakeMps2 * FMath::Max(0.f, AlongM[i] - FromM)));
	}
	return Limit;
}

void FMFChaseTrail::TrimBefore(float DistanceM)
{
	// In chunks: no shuffling of the whole track every frame.
	const int32 Behind = static_cast<int32>(Algo::UpperBound(AlongM, DistanceM)) - 1;
	if (Behind >= 64 && Behind < Points.Num() - 2)
	{
		Points.RemoveAt(0, Behind, EAllowShrinking::No);
		AlongM.RemoveAt(0, Behind, EAllowShrinking::No);
	}
}

void FMFChaseDriver::Step(const FMFChaseTrail& Trail, float BikeAlongM, float BikeSpeedMps, float TopMps, float DeltaS)
{
	if (DeltaS <= 0.f || Trail.IsEmpty())
	{
		return;
	}
	const float BikeMps = FMath::Max(0.f, BikeSpeedMps);
	const float GapAlongM = BikeAlongM - AlongM;
	// Flat out, but able to come down to the bike's speed by the time it is KeepBehindM behind it (on half the brakes)...
	const float RoomM = FMath::Max(0.f, GapAlongM - KeepBehindM);
	float Wanted = FMath::Min(TopMps, FMath::Sqrt(BikeMps * BikeMps + BrakeMps2 * RoomM));
	if (GapAlongM < KeepBehindM)
	{
		Wanted = FMath::Min(Wanted, BikeMps * 0.8f);
	}
	// ...and to take every bend within its braking distance.
	const float LookM = SpeedMps * SpeedMps / (2.f * BrakeMps2) + 12.f;
	Wanted = FMath::Min(Wanted, Trail.BendSpeedLimit(AlongM, AlongM + LookM, GripMps2, BrakeMps2));
	SpeedMps = SpeedMps < Wanted ? FMath::Min(Wanted, SpeedMps + PullMps2 * DeltaS) : FMath::Max(Wanted, SpeedMps - BrakeMps2 * DeltaS);
	// Never into the bike, never past the end of the track.
	const float Limit = FMath::Min(Trail.EndM(), BikeAlongM - KeepBehindM * 0.6f);
	AlongM = FMath::Max(Trail.StartM(), FMath::Min(AlongM + SpeedMps * DeltaS, FMath::Max(AlongM, Limit)));
	if (AlongM >= Limit)
	{
		SpeedMps = FMath::Min(SpeedMps, BikeMps);
	}
}

void FMFChaseDriver::SetMoto(bool bMoto)
{
	PullMps2 = bMoto ? MotoAccelMps2 : AccelMps2;
	GripMps2 = bMoto ? MotoLateralMps2 : LateralMps2;
	KeepBehindM = bMoto ? MotoKeepBackM : KeepBackM;
}

UMFSirenWave::UMFSirenWave(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetSampleRate(RateHz);
	NumChannels = 1;
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = true;
	bCanProcessAsync = true;
}

void UMFSirenWave::SetTones(float InLowHz, float InHighHz, float InToneS)
{
	ToneLowHz = FMath::Max(InLowHz, 20.f);
	ToneHighHz = FMath::Max(InHighHz, 20.f);
	ToneLengthS = FMath::Max(InToneS, 0.05f);
}

int32 UMFSirenWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	OutAudio.Reset();
	OutAudio.AddUninitialized(NumSamples * static_cast<int32>(sizeof(int16)));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());
	const double StepS = 1.0 / RateHz;
	const double Tone = ToneLengthS;
	const double Low = ToneLowHz;
	const double High = ToneHighHz;
	for (int32 i = 0; i < NumSamples; ++i)
	{
		// The phase runs on across the change of tone: no click.
		const bool bHigh = FMath::Fmod(TimeS, 2.0 * Tone) >= Tone;
		PhaseCycles = FMath::Fmod(PhaseCycles + (bHigh ? High : Low) * StepS, 1.0);
		float Sample = 0.f;
		for (int32 h = 0; h < UE_ARRAY_COUNT(MFPolice::Harmonics); ++h)
		{
			Sample += MFPolice::Harmonics[h] * static_cast<float>(FMath::Sin(UE_DOUBLE_TWO_PI * (h + 1) * PhaseCycles));
		}
		Out[i] = static_cast<int16>(FMath::Clamp(Sample * 0.55f, -1.f, 1.f) * 32767.f);
		TimeS += StepS;
	}
	return NumSamples;
}

AMFPoliceChase::AMFPoliceChase()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

float AMFPoliceChase::ChanceFor(bool bPoliceOrder, int32 SugarKg, int32 TeaPacks, bool bNight, int32 DeliveriesDone)
{
	if (bPoliceOrder || DeliveriesDone <= 0 || (SugarKg <= 0 && TeaPacks <= 0))
	{
		return 0.f;
	}
	const bool bSugar = SugarKg > 0;
	return bNight ? (bSugar ? 0.6f : 0.3f) : (bSugar ? 0.2f : 0.1f);
}

void AMFPoliceChase::BeginPlay()
{
	Super::BeginPlay();
	const auto MakeRoot = [this](const TCHAR* Name)
	{
		USceneComponent* Point = NewObject<USceneComponent>(this, Name);
		Point->SetMobility(EComponentMobility::Movable);
		Point->SetupAttachment(Root);
		AddInstanceComponent(Point);
		Point->RegisterComponent();
		return Point;
	};
	// The car, as it always was (its beams down the road too), and the motorbike of the patrols that ride one.
	CarRoot = MakeRoot(TEXT("CarRoot"));
	MotoRoot = MakeRoot(TEXT("MotoRoot"));
	if (!MFEmergency::BuildPoliceCar(*this, *CarRoot, FVector::ZeroVector, true, CarRig))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble police: the template sports car is missing (Content/Vehicles/SportsCar), no chases"));
	}
	if (!MFEmergency::FindPoliceMotoLook(this, MotoLook) || !MFEmergency::BuildPoliceMoto(*this, *MotoRoot, MotoLook,
		MFEmergency::PoliceMotoHeadLampCm, MFEmergency::PoliceMotoHeadLampSize, MFEmergency::PoliceMotoTailLampCm, MotoRig))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble police: no police motorbike (the garage's Beta is missing): its patrols chase in the car"));
	}
	// The two-tone, from the roof, fading to silence at 85 m.
	SirenWave = NewObject<UMFSirenWave>(this);
	Siren = NewObject<UAudioComponent>(this);
	Siren->SetupAttachment(Root);
	Siren->SetRelativeLocation(MFPolice::SirenAt);
	Siren->bAutoActivate = false;
	Siren->bAllowSpatialization = true;
	Siren->bOverrideAttenuation = true;
	Siren->AttenuationOverrides.bAttenuate = true;
	Siren->AttenuationOverrides.bSpatialize = true;
	Siren->AttenuationOverrides.AttenuationShapeExtents = FVector(1200.f, 0.f, 0.f);
	Siren->AttenuationOverrides.FalloffDistance = 7300.f;
	Siren->SetVolumeMultiplier(0.32f);
	Siren->SetSound(SirenWave);
	Siren->RegisterComponent();
	Hide();
}

AMFOpenWorldBike* AMFPoliceChase::GetBike() const
{
	return Cast<AMFOpenWorldBike>(UGameplayStatics::GetPlayerPawn(this, 0));
}

UMFGarageSubsystem* AMFPoliceChase::GetGarage() const
{
	const UGameInstance* Game = GetGameInstance();
	return Game ? Game->GetSubsystem<UMFGarageSubsystem>() : nullptr;
}

void AMFPoliceChase::Notice(const FString& Title, const FString& Detail) const
{
	if (UMFGarageSubsystem* Garage = GetGarage())
	{
		Garage->PostNotice(Title, Detail, MFPolice::NoticeBlue);
	}
}

double AMFPoliceChase::Now() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

void AMFPoliceChase::Hide()
{
	SetActorHiddenInGame(true);
	if (Root)
	{
		Root->SetVisibility(false, true);
	}
	CarRig.Flash(0.0, false, false);
	MotoRig.Flash(0.0, false, false);
	MotoRig.SetMountedPilotVisible(false);
	if (Siren && Siren->IsPlaying())
	{
		Siren->FadeOut(1.f, 0.f);
	}
	bPlaced = false;
}

void AMFPoliceChase::Show()
{
	SetActorHiddenInGame(false);
	Root->SetVisibility(true, false);
	if (CarRoot)
	{
		CarRoot->SetVisibility(!bMoto, true);
	}
	if (MotoRoot)
	{
		MotoRoot->SetVisibility(bMoto, true);
		MotoRig.SetMountedPilotVisible(bMoto);
		MotoRoot->SetRelativeRotation(FRotator::ZeroRotator);
	}
	LeanDeg = 0.f;
}

void AMFPoliceChase::OnLoaded(AMFTaxiService& InTaxi, float Chance)
{
	// A patrol's own chase goes on: no second patrol for the load.
	if (bPatrol && State != EState::Idle)
	{
		return;
	}
	Drop();
	if (State == EState::Done)
	{
		State = EState::Idle;
		Hide();
	}
	Taxi = &InTaxi;
	bQAHold = bQANoOutcome = bQANoFine = false;
	QAAfterDonut.Reset();
	const AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || Chance <= 0.f || FMath::FRand() >= Chance || !CarRig.IsBuilt())
	{
		return;
	}
	State = EState::Armed;
	bPatrol = false;
	ArmedS = FMath::FRandRange(MinDelayS, MaxDelayS);
	Trail.Reset();
	Trail.Record(Bike->GetActorLocation());
	LastBikeLocation = Bike->GetActorLocation();
	BikeGroundMps = FMath::Abs(Bike->GetSpeedKmh()) / 3.6f;
	UE_LOG(LogTemp, Display, TEXT("Grenoble police: a patrol spotted the load (%.0f %% odds), behind the bike in %.1f s"), Chance * 100.f, ArmedS);
}

void AMFPoliceChase::Drop(bool bLostTrack)
{
	if (State == EState::Armed)
	{
		State = EState::Idle;
		return;
	}
	if (State != EState::Chasing || (bPatrol && !bLostTrack))
	{
		return;
	}
	if (bLostTrack)
	{
		Notice(TEXT("PLUS DE POLICE"), bPatrol ? FString(TEXT("La patrouille a perdu ta trace  ·  pas d'amende"))
			: FString(TEXT("La patrouille a perdu ta trace · pas de prime de fuite pour autant")));
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble police: %s dropped after %.0f s"), bPatrol ? TEXT("a patrol's chase") : TEXT("chase"), ChaseS);
	State = EState::Idle;
	LastChaseEndS = Now();
	Hide();
}

void AMFPoliceChase::ShakeOff()
{
	if (bPatrol)
	{
		return;     // the shop does not decide a patrol's chase
	}
	if (State == EState::Chasing)
	{
		Finish(EMFChaseOutcome::ShakenOff, false);
	}
	else if (State == EState::Armed)
	{
		State = EState::Idle;
	}
}

void AMFPoliceChase::Begin()
{
	AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || Trail.IsEmpty())
	{
		State = EState::Idle;
		return;
	}
	State = EState::Chasing;
	bPatrol = false;
	bMoto = false;
	Offence = EMFOffence::None;
	Fine = 0;
	ChaseS = 0.f;
	Meters = FMFChaseMeters();
	Driver.SetMoto(false);
	// Not quite the bike's pace: flat out on a straight, the rider pulls away; it is the bends and the stops that count.
	const float BikeTopMps = FMath::Max(FMFDragSimulator::SimulateTopSpeedMps(Bike->GetStats(), false), 12.f);
	CarTopMps = FMath::Max(BikeTopMps * FMFChaseDriver::TopShare, 11.f);
	const FVector BikeAt = Bike->GetActorLocation();
	Driver.AlongM = FMath::Max(Trail.StartM(), Trail.DistanceAt(BikeAt) - StartBehindM);
	Driver.SpeedMps = FMath::Clamp(BikeGroundMps, 12.f, CarTopMps);
	LastBikeLocation = BikeAt;
	Show();
	bPlaced = false;
	PlaceCar(0.f);
	GapM = static_cast<float>(FVector::Dist2D(GetActorLocation(), BikeAt) / 100.0);
	if (Siren)
	{
		SirenWave->SetTones(MFEmergency::PoliceLowHz, MFEmergency::PoliceHighHz, MFEmergency::PoliceToneS);
		if (GapM < 85.f) Siren->FadeIn(0.5f, 1.f);
	}
	Notice(TEXT("LES FLICS AUX FESSES !"), TEXT("Une voiture de police te prend en chasse · sème-la à plus de 150 m avant de livrer"));
	UE_LOG(LogTemp, Display, TEXT("Grenoble police: chase on, the car %.0f m behind, top %.0f km/h (the bike %.0f km/h)"),
		GapM, CarTopMps * 3.6f, BikeTopMps * 3.6f);
}

bool AMFPoliceChase::IsFreeForPatrol() const
{
	return State == EState::Idle && CarRig.IsBuilt() && Now() - LastChaseEndS >= PatrolCalmS;
}

bool AMFPoliceChase::StartFromPatrol(const FVector& GroundCm, const FVector& Facing, float SpeedMps, bool bMotoPatrol, EMFOffence InOffence,
	float BikeKmh, float LimitKmh)
{
	AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || !IsFreeForPatrol())
	{
		return false;
	}
	State = EState::Chasing;
	bPatrol = true;
	bMoto = bMotoPatrol && MotoRig.IsBuilt();
	Offence = InOffence;
	Fine = FMFPatrolWatch::FineFor(InOffence, BikeKmh, LimitKmh);
	OffenceName = FMFPatrolWatch::Name(InOffence);
	OffenceDetail = FMFPatrolWatch::Detail(InOffence, BikeKmh, LimitKmh);
	bQAHold = bQANoOutcome = bQANoFine = false;
	QAAfterDonut.Reset();
	ChaseS = 0.f;
	Meters = FMFChaseMeters();
	// From where the patrol is, turning round if the bike went past it, then on the bike's own track.
	const FVector BikeAt = Bike->GetActorLocation();
	Trail.StartFrom(GroundCm + FVector(0.0, 0.0, MFPolice::BikeRideHeightCm), Facing, BikeAt);
	LastBikeLocation = BikeAt;
	BikeGroundMps = FMath::Abs(Bike->GetSpeedKmh()) / 3.6f;
	Driver.SetMoto(bMoto);
	const float BikeTopMps = FMath::Max(FMFDragSimulator::SimulateTopSpeedMps(Bike->GetStats(), false), 12.f);
	CarTopMps = FMath::Max(BikeTopMps * (bMoto ? FMFChaseDriver::MotoTopShare : FMFChaseDriver::TopShare), 11.f);
	Driver.AlongM = Trail.StartM();
	Driver.SpeedMps = FMath::Clamp(SpeedMps, 0.f, CarTopMps);
	Show();
	bPlaced = false;
	PlaceCar(0.f);
	GapM = static_cast<float>(FVector::Dist2D(GetActorLocation(), BikeAt) / 100.0);
	if (Siren)
	{
		SirenWave->SetTones(MFEmergency::PoliceLowHz, MFEmergency::PoliceHighHz, MFEmergency::PoliceToneS);
		if (GapM < 85.f) Siren->FadeIn(0.3f, 1.f);
	}
	Notice(TEXT("LA POLICE T'A VU !"), FString::Printf(TEXT("%s  ·  %s  ·  sème-la, sinon %d € d'amende"), *OffenceName, *OffenceDetail, Fine));
	UE_LOG(LogTemp, Display, TEXT("Grenoble police: a patrol %s saw the rider (%s, %s): chase on %.0f m away, %s first, top %.0f km/h, fine %d €"),
		bMoto ? TEXT("motorbike") : TEXT("car"), *OffenceName, *OffenceDetail, GapM,
		Trail.Points.Num() > 1 && FVector::DotProduct((Trail.Points[1] - Trail.Points[0]).GetSafeNormal2D(), Facing.GetSafeNormal2D()) < 0.9 ? TEXT("a U-turn") : TEXT("straight on"),
		CarTopMps * 3.6f, Fine);
	return true;
}

void AMFPoliceChase::SetPatrolQA(bool bNoOutcome, bool bNoFine)
{
	bQANoOutcome = bNoOutcome;
	bQANoFine = bNoFine;
}

void AMFPoliceChase::Finish(EMFChaseOutcome Outcome, bool bGaveUp)
{
	UE_LOG(LogTemp, Display, TEXT("Grenoble police: %s%s after %.0f s, the %s %.0f m from the bike"), bPatrol ? TEXT("a patrol's chase ") : TEXT(""),
		Outcome == EMFChaseOutcome::Caught ? TEXT("caught") : bGaveUp ? TEXT("gave up") : TEXT("shaken off"), ChaseS,
		bMoto ? TEXT("motorbike") : TEXT("car"), GapM);
	// Done before the taxi hears of it: what it does may end the order, and ending the order calls Drop.
	State = EState::Done;
	LastChaseEndS = Now();
	// A stop: the car stays behind the bike a moment, lights on. Shaken off: it is far away, it just goes.
	DoneS = Outcome == EMFChaseOutcome::Caught ? 5.f : 0.f;
	if (Siren && Siren->IsPlaying())
	{
		Siren->FadeOut(Outcome == EMFChaseOutcome::Caught ? 1.5f : 0.6f, 0.f);
	}
	if (bPatrol)
	{
		// A patrol's: the fine, or nothing.
		if (Outcome == EMFChaseOutcome::Caught)
		{
			const FString Detail = FString::Printf(TEXT("%s  ·  %s"), *OffenceName, *OffenceDetail);
			UMFGarageSubsystem* Garage = GetGarage();
			if (bQANoFine || !Garage)
			{
				Notice(FString::Printf(TEXT("CONTRÔLE DE POLICE  -%d €"), Fine), Detail);
				UE_LOG(LogTemp, Display, TEXT("Grenoble police QA: a fine of %d € (%s), not taken from the save"), Fine, *Detail);
			}
			else
			{
				const int32 Paid = Garage->PayFine(Fine, TEXT("CONTRÔLE DE POLICE"), Detail);
				UE_LOG(LogTemp, Display, TEXT("Grenoble police: fined %d € (%d € paid), %d € left"), Fine, Paid, Garage->GetMoney());
			}
		}
		else
		{
			Notice(bGaveUp ? TEXT("LA PATROUILLE ABANDONNE") : TEXT("PATROUILLE SEMÉE"), TEXT("Plus de police aux trousses  ·  pas d'amende"));
		}
	}
	else if (AMFTaxiService* Service = Taxi.Get())
	{
		if (Outcome == EMFChaseOutcome::Caught)
		{
			Service->PoliceCaught(QAAfterDonut);
		}
		else
		{
			Service->PoliceShakenOff(bGaveUp);
		}
	}
	if (DoneS <= 0.f && State == EState::Done)
	{
		State = EState::Idle;
		Hide();
	}
}

bool AMFPoliceChase::IsBarLit(bool bLeft) const
{
	if (State != EState::Chasing && State != EState::Done)
	{
		return false;
	}
	// Double flashes, left then right, five times every four seconds.
	return FMFBeacon::IsLit(Now(), bLeft, FMFBeacon::PolicePeriodS);
}

void AMFPoliceChase::Flash()
{
	const bool bOn = State == EState::Chasing || State == EState::Done;
	(bMoto ? MotoRig : CarRig).Flash(Now(), bOn, true);
}

void AMFPoliceChase::PlaceCar(float DeltaS)
{
	// The car (origin between its axles, riding over the road) or the motorbike (on the road at mid-wheelbase).
	const float FrontAxleM = bMoto ? MotoLook.WheelbaseCm / 200.f : MFEmergency::PoliceFrontAxleM;
	const float RearAxleM = bMoto ? MotoLook.WheelbaseCm / 200.f : MFEmergency::PoliceRearAxleM;
	const float RideCm = bMoto ? 0.f : MFEmergency::PoliceRideHeightCm;
	const FVector Centre = Trail.Sample(Driver.AlongM);
	FVector Heading = Trail.Sample(Driver.AlongM + FrontAxleM) - Trail.Sample(Driver.AlongM - RearAxleM);
	Heading.Z = 0.0;
	if (!Heading.Normalize())
	{
		Trail.Sample(Driver.AlongM, &Heading);
		Heading.Z = 0.0;
		if (!Heading.Normalize())
		{
			Heading = GetActorForwardVector();
		}
	}
	// The road under each axle, the bike and its rider out of the way.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MFPoliceGround), false, this);
	if (AMFOpenWorldBike* Bike = GetBike())
	{
		Query.AddIgnoredActor(Bike);
		TArray<AActor*> Attached;
		Bike->GetAttachedActors(Attached);
		Query.AddIgnoredActors(Attached);
	}
	const double TrackGroundZ = Centre.Z - MFPolice::BikeRideHeightCm;
	const auto GroundAt = [this, &Query, TrackGroundZ](const FVector& Where, double& OutZ)
	{
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, FVector(Where.X, Where.Y, TrackGroundZ + 150.0),
			FVector(Where.X, Where.Y, TrackGroundZ - 1500.0), ECC_Visibility, Query))
		{
			OutZ = Hit.ImpactPoint.Z;
			return true;
		}
		return false;
	};
	double FrontZ = TrackGroundZ;
	double RearZ = TrackGroundZ;
	const bool bFront = GroundAt(Centre + Heading * (FrontAxleM * 100.0), FrontZ);
	const bool bRear = GroundAt(Centre - Heading * (RearAxleM * 100.0), RearZ);
	if (bFront != bRear)
	{
		(bFront ? RearZ : FrontZ) = bFront ? FrontZ : RearZ;
	}
	const double PitchDeg = FMath::RadiansToDegrees(FMath::Atan2(FrontZ - RearZ, (FrontAxleM + RearAxleM) * 100.0));
	const FVector Where(Centre.X, Centre.Y, 0.5 * (FrontZ + RearZ) + RideCm);
	const FRotator Turn(FMath::Clamp(PitchDeg, -25.0, 25.0), Heading.Rotation().Yaw, 0.0);
	if (!bPlaced || DeltaS <= 0.f)
	{
		SetActorLocationAndRotation(Where, Turn);
		bPlaced = true;
		LastYawDeg = static_cast<float>(Turn.Yaw);
	}
	else
	{
		SetActorLocationAndRotation(Where, FMath::RInterpTo(GetActorRotation(), Turn, DeltaS, 10.f));
	}
	if (bMoto)
	{
		// Leaning into the bends (from how fast it turns), its wheels turning.
		const float Yaw = static_cast<float>(GetActorRotation().Yaw);
		if (DeltaS > 0.f)
		{
			const float YawRate = FMath::FindDeltaAngleDegrees(LastYawDeg, Yaw) / DeltaS;
			const float Lean = FMath::RadiansToDegrees(FMath::Atan(Driver.SpeedMps * FMath::DegreesToRadians(YawRate) / 9.81f));
			LeanDeg = FMath::FInterpTo(LeanDeg, FMath::Clamp(Lean, -35.f, 35.f), DeltaS, 6.f);
		}
		LastYawDeg = Yaw;
		if (MotoRoot)
		{
			MotoRoot->SetRelativeRotation(FRotator(0.f, 0.f, LeanDeg));
		}
		const float RearRadiusM = FMath::Max(MotoLook.RearWheelRadiusCm / 100.f, 0.1f);
		WheelSpinDeg = FMath::Fmod(WheelSpinDeg - FMath::RadiansToDegrees(Driver.SpeedMps * DeltaS / RearRadiusM), 360.f);
		if (MotoRig.Wheels.IsValidIndex(0) && MotoRig.Wheels[0])
		{
			MotoRig.Wheels[0]->SetRelativeRotation(FRotator(WheelSpinDeg, 0.f, 0.f));
		}
		if (MotoRig.Wheels.IsValidIndex(1) && MotoRig.Wheels[1])
		{
			MotoRig.Wheels[1]->SetRelativeRotation(FRotator(WheelSpinDeg * MotoLook.RearWheelRadiusCm / FMath::Max(MotoLook.FrontWheelRadiusCm, 1.f), 0.f, 0.f));
		}
	}
	else
	{
		// The wheels roll; the left ones, turned round, the other way.
		WheelSpinDeg = FMath::Fmod(WheelSpinDeg + FMath::RadiansToDegrees(Driver.SpeedMps * DeltaS / (MFEmergency::PoliceWheelRadiusCm / 100.f)), 360.f);
		MFEmergency::SpinCarWheels(CarRig, WheelSpinDeg);
	}
	Flash();
}

void AMFPoliceChase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (State == EState::Idle)
	{
		return;
	}
	AMFOpenWorldBike* Bike = GetBike();
	if (!Bike)
	{
		return;
	}
	const FVector BikeAt = Bike->GetActorLocation();
	// A jump the taxi did not hear about: the track is broken.
	if (State != EState::Done && FVector::Dist(BikeAt, LastBikeLocation) > 6000.0)
	{
		LastBikeLocation = BikeAt;
		Drop(State == EState::Chasing);
		return;
	}
	// The bike's speed over the ground, not its speedometer: a wheel spinning against a wall does not get it away, and a
	// bike that is carried along still moves. Smoothed over about a tenth of a second; a hop the size of a respawn is
	// not speed.
	if (DeltaSeconds > 0.f)
	{
		const float MovedMps = FMath::Min(static_cast<float>(FVector::Dist2D(BikeAt, LastBikeLocation) / 100.0) / DeltaSeconds, 120.f);
		BikeGroundMps = FMath::FInterpTo(BikeGroundMps, MovedMps, DeltaSeconds, 10.f);
	}
	LastBikeLocation = BikeAt;
	switch (State)
	{
	case EState::Armed:
		Trail.Record(BikeAt);
		ArmedS -= DeltaSeconds;
		if (ArmedS <= 0.f && Trail.EndM() - Trail.StartM() >= MinTrailM)
		{
			Begin();
		}
		break;
	case EState::Chasing:
	{
		ChaseS += DeltaSeconds;
		Trail.Record(BikeAt);
		const float BikeKmh = BikeGroundMps * 3.6f;
		if (!bQAHold)
		{
			Driver.Step(Trail, Trail.DistanceAt(BikeAt), BikeKmh / 3.6f, CarTopMps, DeltaSeconds);
		}
		PlaceCar(DeltaSeconds);
		GapM = static_cast<float>(FVector::Dist2D(GetActorLocation(), BikeAt) / 100.0);
		if (Siren && !bQAHold)
		{
			if (GapM >= 85.f && Siren->IsPlaying()) Siren->Stop();
			else if (GapM < 80.f && !Siren->IsPlaying()) Siren->FadeIn(0.3f, 1.f);
		}
		EMFChaseOutcome Outcome = Meters.Update(DeltaSeconds, GapM, BikeKmh);
		if (bQANoOutcome)
		{
			Meters.Catch = FMath::Min(Meters.Catch, 0.96f);
			Meters.Escape = FMath::Min(Meters.Escape, 0.96f);
			Outcome = EMFChaseOutcome::None;
		}
		const bool bGaveUp = Outcome == EMFChaseOutcome::None && !bQANoOutcome && ChaseS >= (bPatrol ? PatrolGiveUpS : GiveUpS);
		if (Outcome != EMFChaseOutcome::None || bGaveUp)
		{
			Finish(bGaveUp ? EMFChaseOutcome::ShakenOff : Outcome, bGaveUp);
			break;
		}
		Trail.TrimBefore(Driver.AlongM - 40.f);
		break;
	}
	case EState::Done:
		DoneS -= DeltaSeconds;
		Flash();
		if (DoneS <= 0.f)
		{
			State = EState::Idle;
			Hide();
		}
		break;
	default:
		break;
	}
}

void AMFPoliceChase::StartForQA(AMFTaxiService& InTaxi, float BehindM, bool bHold, bool bNoOutcome, bool bAfterDonut)
{
	AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || !CarRig.IsBuilt())
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble QA: no chase (no bike or no police car)"));
		return;
	}
	if (State != EState::Idle)
	{
		State = EState::Idle;
		Hide();
	}
	Taxi = &InTaxi;
	// A straight track behind the bike, as if it had come down the street it stands in.
	FVector Back = -Bike->GetActorForwardVector();
	Back.Z = 0.0;
	Back.Normalize();
	const FVector At = Bike->GetActorLocation();
	Trail.Reset();
	for (float M = FMath::Max(250.f, BehindM + 60.f); M > 0.f; M -= FMFChaseTrail::StepM)
	{
		Trail.Record(At + Back * (M * 100.0));
	}
	Trail.Record(At);
	LastBikeLocation = At;
	BikeGroundMps = 0.f;
	Begin();
	Driver.AlongM = FMath::Max(Trail.StartM(), Trail.DistanceAt(At) - BehindM);
	Driver.SpeedMps = bHold ? 0.f : 8.f;
	bQAHold = bHold;
	bQANoOutcome = bNoOutcome;
	QAAfterDonut = bAfterDonut;
	bPlaced = false;
	PlaceCar(0.f);
	GapM = static_cast<float>(FVector::Dist2D(GetActorLocation(), At) / 100.0);
	UE_LOG(LogTemp, Display, TEXT("Grenoble QA: chase, the car %.0f m behind%s%s%s"), GapM, bHold ? TEXT(", held") : TEXT(""),
		bNoOutcome ? TEXT(", no outcome") : TEXT(""), bAfterDonut ? TEXT(", after Opération Donut") : TEXT(", before Opération Donut"));
}
