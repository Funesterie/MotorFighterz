// MotorFighterz — the riders of Grenoble: they ride loops of real streets, and ride up to one to race it.

#include "MFStreetRacers.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "MFBikeDefinition.h"
#include "MFCityGarage.h"
#include "MFDragRider.h"
#include "MFGarageSubsystem.h"
#include "MFGrenobleMap.h"
#include "MFOpenWorldBike.h"
#include "MFRaceDirector.h"
#include "MFRaceEvents.h"

namespace MFStreetCast
{
	// Made-up riders, each on a make sold in Grenoble, each on a loop of grenoble_courses.json. Start: share of the
	// loop where it begins; cruise: m/s on the straights; pace: how hard it rides a duel before any defeat.
	struct FEntry
	{
		const TCHAR* Id;
		const TCHAR* Name;
		const TCHAR* Brand;
		const TCHAR* Loop;
		float Start;
		float CruiseMps;
		float Pace;
	};
	const FEntry Cast[] = {
		{ TEXT("kenzo"), TEXT("Kenzo"), TEXT("Yamaha"),   TEXT("boulevards"), 0.00f, 15.f, 0.93f },
		{ TEXT("mila"),  TEXT("Mila"),  TEXT("Ducati"),   TEXT("boulevards"), 0.50f, 16.f, 0.97f },
		{ TEXT("sacha"), TEXT("Sacha"), TEXT("Kawasaki"), TEXT("berriat"),    0.20f, 13.f, 0.92f },
		{ TEXT("nours"), TEXT("Nours"), TEXT("KTM"),      TEXT("ile-verte"),  0.60f, 14.f, 0.95f },
		{ TEXT("lina"),  TEXT("Lina"),  TEXT("Honda"),    TEXT("sud"),        0.35f, 12.f, 0.90f },
		{ TEXT("tibo"),  TEXT("Tibo"),  TEXT("Suzuki"),   TEXT("europole"),   0.80f, 11.f, 0.88f },
	};
	constexpr float AccelMps2 = 3.f;
	constexpr float BrakeMps2 = 6.f;
	constexpr float TurnRateDegS = 180.f;
	constexpr float QAFollowM = 12.f;

	float Wrap(float S, float Length)
	{
		if (Length <= 0.f)
		{
			return S;
		}
		S = FMath::Fmod(S, Length);
		return S < 0.f ? S + Length : S;
	}
}

AMFStreetRacers::AMFStreetRacers()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AMFStreetRacers::Setup(AMFRaceDirector& InDirector)
{
	Director = &InDirector;
	const TArray<FMFStreetLoop>& Loops = InDirector.GetStreetLoops();
	const UGameInstance* GameInstance = GetGameInstance();
	const UMFGarageSubsystem* Garage = GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	const UMFBikeDefinition* Fallback = Garage ? Garage->GetCurrentBike() : nullptr;
	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (const MFStreetCast::FEntry& Entry : MFStreetCast::Cast)
	{
		const FName LoopId(Entry.Loop);
		const int32 Loop = Loops.IndexOfByPredicate([&LoopId](const FMFStreetLoop& Candidate) { return Candidate.Id == LoopId; });
		if (Loop == INDEX_NONE || Loops[Loop].LengthM() <= 0.f)
		{
			continue;
		}
		FRacer Racer;
		Racer.Id = FName(Entry.Id);
		Racer.Name = Entry.Name;
		Racer.Brand = FName(Entry.Brand);
		Racer.Loop = Loop;
		Racer.CruiseMps = Entry.CruiseMps;
		Racer.BasePace = Entry.Pace;
		// A supermotard of the make when its dealer sells one, else its first model, else the player's bike.
		const TArray<UMFBikeDefinition*> Bikes = Garage ? Garage->GetBrandBikes(Racer.Brand) : TArray<UMFBikeDefinition*>();
		const UMFBikeDefinition* const* Street = Bikes.FindByPredicate([](const UMFBikeDefinition* Bike)
		{
			return Bike && Bike->VehicleCategory == EMFVehicleCategory::Supermotard;
		});
		const UMFBikeDefinition* Bike = Street ? *Street : (Bikes.Num() ? Bikes[0] : Fallback);
		Racer.Look = Bike ? Bike->Look : FMFBikeLook();
		Racer.BikeId = Bike ? Bike->BikeId : NAME_None;

		const FMFStreetLoop& Path = Loops[Loop];
		Racer.S = MFStreetCast::Wrap(Entry.Start * Path.LengthM(), Path.LengthM());
		Racer.SpeedMps = FMath::Min(Racer.CruiseMps, Path.SpeedLimitAt(Racer.S));
		FVector2D Pos, Dir;
		float Z = 0.f;
		Path.Sample(Racer.S, Pos, Dir, Z);
		Racer.HeadingDeg = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));

		AMFDragRider* Puppet = GetWorld()->SpawnActor<AMFDragRider>(AMFDragRider::StaticClass(), GetActorTransform(), Params);
		if (!Puppet)
		{
			continue;
		}
		Puppet->ApplyLook(Racer.Look);
		Puppet->SetRivalLivery(true);
		Puppet->SetBodyPaintColor(true, AMFGrenobleMap::BrandColor(Racer.Brand.ToString()));
		Puppet->SetBikeVisualIdentity(Racer.BikeId);
		Puppet->TryGrenobleStreetPilot(Racer.Id);
		Puppet->SetRiderVisible(true);
		Puppet->SetActorEnableCollision(false);
		Racers.Add(Racer);
		Puppets.Add(Puppet);
		Ride(Racers.Last(), *Puppet, 0.f);
	}
	UE_LOG(LogTemp, Display, TEXT("MFStreetRacers: %d riders on %d loops, duels %s"), Racers.Num(), Loops.Num(),
		AreDuelsOn() ? TEXT("on") : TEXT("off (H / Share)"));
}

AMFOpenWorldBike* AMFStreetRacers::GetBike() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
}

bool AMFStreetRacers::AreDuelsOn() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UMFGarageSubsystem* Garage = GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	return !Garage || Garage->AreStreetDuelsOn();
}

void AMFStreetRacers::ToggleDuels()
{
	UGameInstance* GameInstance = GetGameInstance();
	if (UMFGarageSubsystem* Garage = GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr)
	{
		Garage->SetStreetDuelsOn(!Garage->AreStreetDuelsOn());
		UE_LOG(LogTemp, Display, TEXT("MFStreetRacers: duels %s"), Garage->AreStreetDuelsOn() ? TEXT("on") : TEXT("off"));
	}
}

int32 AMFStreetRacers::Wins(const FRacer& Racer) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UMFGarageSubsystem* Garage = GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	return Garage ? Garage->GetStreetDuelWins(Racer.Id) : 0;
}

int32 AMFStreetRacers::WinReward(const FRacer& Racer) const
{
	// Beating a rider again pays more: it is getting faster.
	return DuelWinReward + 40 * FMath::Min(Wins(Racer), 5);
}

float AMFStreetRacers::DuelPace(const FRacer& Racer) const
{
	return FMath::Clamp(Racer.BasePace + 0.01f * Wins(Racer), 0.85f, 1.f);
}

bool AMFStreetRacers::CanChallenge(const AMFOpenWorldBike& Bike) const
{
	const AMFRaceDirector* Race = Director.Get();
	if (!AreDuelsOn() || !Race || Race->GetPhase() != EMFRacePhase::Idle || Race->HasPrompt())
	{
		return false;
	}
	// Not with a client or a crate on the back seat, nor from a menu or a shop.
	if (Bike.IsVivyRide() || Bike.IsTeleportMenuOpen() || Bike.HasPassenger() || Bike.HasCargo())
	{
		return false;
	}
	for (TActorIterator<AMFCityGarage> Workshop(GetWorld()); Workshop; ++Workshop)
	{
		if (Workshop->IsOpen()) return false;
	}
	return true;
}

void AMFStreetRacers::Ride(FRacer& Racer, AMFDragRider& Puppet, float DeltaS)
{
	const AMFRaceDirector* Race = Director.Get();
	if (!Race || !Race->GetStreetLoops().IsValidIndex(Racer.Loop))
	{
		return;
	}
	const FMFStreetLoop& Loop = Race->GetStreetLoops()[Racer.Loop];
	// Its cruising speed, slowing for the bends of the street (the loop's own speeds, looking 6 m ahead).
	const float Wanted = FMath::Min(Racer.CruiseMps, FMath::Min(Loop.SpeedLimitAt(Racer.S), Loop.SpeedLimitAt(Racer.S + 6.f)));
	Racer.SpeedMps = Racer.SpeedMps < Wanted ? FMath::Min(Wanted, Racer.SpeedMps + MFStreetCast::AccelMps2 * DeltaS)
		: FMath::Max(Wanted, Racer.SpeedMps - MFStreetCast::BrakeMps2 * DeltaS);
	Racer.S = MFStreetCast::Wrap(Racer.S + Racer.SpeedMps * DeltaS, Loop.LengthM());

	FVector2D Pos, Dir;
	float Z = 0.f;
	Loop.Sample(Racer.S, Pos, Dir, Z);
	const float WantedDeg = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
	const float Before = Racer.HeadingDeg;
	if (DeltaS > 0.f)
	{
		const float Step = MFStreetCast::TurnRateDegS * DeltaS;
		Racer.HeadingDeg = FMath::UnwindDegrees(Racer.HeadingDeg + FMath::Clamp(FMath::FindDeltaAngleDegrees(Racer.HeadingDeg, WantedDeg), -Step, Step));
		const float YawRateRad = FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(Before, Racer.HeadingDeg)) / DeltaS;
		const float WantedLean = FMath::RadiansToDegrees(FMath::Atan(Racer.SpeedMps * YawRateRad / 9.81f));
		Racer.LeanDeg = FMath::FInterpTo(Racer.LeanDeg, FMath::Clamp(WantedLean, -40.f, 40.f), DeltaS, 6.f);
	}
	else
	{
		Racer.HeadingDeg = WantedDeg;
	}
	// The puppet's origin is its rear contact patch: the middle of the bike on the line.
	const float HeadingRad = FMath::DegreesToRadians(Racer.HeadingDeg);
	const FVector2D Forward(FMath::Cos(HeadingRad), FMath::Sin(HeadingRad));
	const FVector2D Rear = Pos - Forward * (Racer.Look.WheelbaseCm * 0.005f);
	const FVector World = Race->ToWorld(Rear, Z);
	const float WorldYaw = (Race->ToWorld(Rear + Forward, Z) - World).Rotation().Yaw;
	Puppet.SetActorLocationAndRotation(World, FRotator(0.f, WorldYaw, 0.f));
	Puppet.ApplyFreeRideState(Racer.SpeedMps, Racer.LeanDeg, false, false, FMath::Max(DeltaS, 1e-3f));
}

void AMFStreetRacers::Tick(float DeltaS)
{
	Super::Tick(DeltaS);
	AMFRaceDirector* Race = Director.Get();
	if (!Race)
	{
		return;
	}
	const TArray<FMFStreetLoop>& Loops = Race->GetStreetLoops();
	const FName Dueling = Race->GetDuelRacerId();
	for (int32 i = 0; i < Racers.Num(); ++i)
	{
		FRacer& Racer = Racers[i];
		AMFDragRider* Puppet = Puppets.IsValidIndex(i) ? Puppets[i].Get() : nullptr;
		if (!Puppet || !Loops.IsValidIndex(Racer.Loop))
		{
			continue;
		}
		Racer.RematchS = FMath::Max(Racer.RematchS - DeltaS, 0.f);
		if (Racer.bDueling)
		{
			if (Dueling == Racer.Id)
			{
				continue; // the director's rival rides for it
			}
			// Back on its loop where the duel left it.
			Racer.bDueling = false;
			Racer.S = MFStreetCast::Wrap(Racer.DuelStartS + Race->GetRivalDistanceM(), Loops[Racer.Loop].LengthM());
			Racer.SpeedMps = 6.f;
			Racer.RematchS = RematchDelayS;
			Puppet->SetActorHiddenInGame(false);
		}
		Ride(Racer, *Puppet, DeltaS);
	}

	AMFOpenWorldBike* Bike = GetBike();
	if (Bike && Racers.IsValidIndex(QAFollowIndex) && Race->GetPhase() == EMFRacePhase::Idle)
	{
		// QA: 12 m behind the rider, on its line, facing its way.
		const FRacer& Racer = Racers[QAFollowIndex];
		FVector2D Pos, Dir;
		float Z = 0.f;
		Loops[Racer.Loop].Sample(Racer.S - MFStreetCast::QAFollowM, Pos, Dir, Z);
		const FVector World = Race->ToWorld(Pos, Z);
		Bike->PlaceAt(FTransform(FRotator(0.f, (Race->ToWorld(Pos + Dir, Z) - World).Rotation().Yaw, 0.f), World));
	}

	// Keep an offer briefly after crossing paths, unless the player warped away.
	const int32 Previous = PromptIndex;
	PromptGraceS = FMath::Max(0.f, PromptGraceS - DeltaS);
	PromptIndex = INDEX_NONE;
	if (Bike && CanChallenge(*Bike))
	{
		float Best = ChallengeRadiusM * 100.f;
		for (int32 i = 0; i < Racers.Num(); ++i)
		{
			if (Racers[i].bDueling || Racers[i].RematchS > 0.f || !Puppets.IsValidIndex(i) || !Puppets[i])
			{
				continue;
			}
			const float Distance = FVector::Dist(Bike->GetActorLocation(), Puppets[i]->GetActorLocation());
			if (Distance <= Best)
			{
				Best = Distance;
				PromptIndex = i;
			}
		}
		if (PromptIndex != INDEX_NONE) PromptGraceS = 2.5f;
		else if (PromptGraceS > 0.f && Puppets.IsValidIndex(Previous) && Puppets[Previous] &&
			FVector::Dist(Bike->GetActorLocation(), Puppets[Previous]->GetActorLocation()) <= 15000.f)
			PromptIndex = Previous;
	}
}

bool AMFStreetRacers::HandleAction()
{
	const AMFOpenWorldBike* Bike = GetBike();
	return Racers.IsValidIndex(PromptIndex) && Bike && CanChallenge(*Bike) && StartDuel(PromptIndex);
}

const AMFDragRider* AMFStreetRacers::GetPuppetForQA(int32 Index) const
{
	return Puppets.IsValidIndex(Index) ? Puppets[Index].Get() : nullptr;
}

bool AMFStreetRacers::StartDuelForQA(int32 Index)
{
	return StartDuel(Index);
}

bool AMFStreetRacers::StartDuel(int32 Index)
{
	AMFRaceDirector* Race = Director.Get();
	if (!Race || !Racers.IsValidIndex(Index) || !Puppets.IsValidIndex(Index) || !Puppets[Index])
	{
		return false;
	}
	FRacer& Racer = Racers[Index];
	if (!Race->GetStreetLoops().IsValidIndex(Racer.Loop))
	{
		return false;
	}
	// From where it rides, along its own loop: rider against rider.
	FMFRaceEventDef Duel = MFRaceEvents::MakeDuel(Race->GetStreetLoops()[Racer.Loop], Racer.S, DuelLengthM,
		FName(*FString::Printf(TEXT("duel-%s"), *Racer.Id.ToString())), FString::Printf(TEXT("Duel contre %s"), *Racer.Name));
	Duel.WinReward = WinReward(Racer);
	Duel.FinishReward = DuelFinishReward;
	if (!Race->StartDuel(Duel, Racer.Look, AMFGrenobleMap::BrandColor(Racer.Brand.ToString()), Racer.Id, Racer.BikeId, Racer.Name, DuelPace(Racer)))
	{
		return false;
	}
	Racer.bDueling = true;
	Racer.DuelStartS = Racer.S;
	Puppets[Index]->SetActorHiddenInGame(true);
	QAFollowIndex = INDEX_NONE;
	PromptIndex = INDEX_NONE;
	return true;
}

bool AMFStreetRacers::GetRacerView(int32 Index, FMFStreetRacerView& Out) const
{
	const AMFRaceDirector* Race = Director.Get();
	if (!Race || !Racers.IsValidIndex(Index) || !Puppets.IsValidIndex(Index) || !Puppets[Index])
	{
		return false;
	}
	const FRacer& Racer = Racers[Index];
	Out.Name = Racer.Name;
	Out.Brand = Racer.Brand.ToString();
	Out.LoopName = Race->GetStreetLoops().IsValidIndex(Racer.Loop) ? Race->GetStreetLoops()[Racer.Loop].Name : FString();
	Out.World = Puppets[Index]->GetActorLocation();
	const AMFOpenWorldBike* Bike = GetBike();
	Out.DistanceM = Bike ? FVector::Dist(Bike->GetActorLocation(), Out.World) / 100.f : 0.f;
	Out.Wins = Wins(Racer);
	Out.WinReward = WinReward(Racer);
	Out.bDueling = Racer.bDueling;
	return true;
}
