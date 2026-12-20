// MotorFighterz — the police on a delivery's tail: 3 kg of sugar at 2 a.m. on avenue Jean-Jaurès, with the cops right
// behind; and the patrols of the traffic that saw the rider speeding, running a red or pulling a wheelie.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Misc/Optional.h"
#include "MFEmergencyVehicles.h"
#include "Sound/SoundWaveProcedural.h"
#include "MFPoliceChase.generated.h"

class AMFOpenWorldBike;
class AMFTaxiService;
class UAudioComponent;
class UMFGarageSubsystem;

/** How a chase ends. */
enum class EMFChaseOutcome : uint8
{
	None,
	/** The CONTRÔLE meter filled: the patrol car stopped the bike. */
	Caught,
	/** The FUITE meter filled: the patrol lost the bike. */
	ShakenOff
};

/** The two meters of a chase, as in the street-racing games. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFChaseMeters
{
	/** CONTRÔLE fills while the car is this close (m) and the bike this slow (km/h)... */
	static constexpr float CatchGapM = 14.f;
	static constexpr float CatchKmh = 20.f;
	/** ...in this long, and drains at half that pace otherwise. */
	static constexpr float CatchS = 2.5f;
	/** FUITE fills while the car is this far behind (m), in this long, and drains twice as fast when it comes back. */
	static constexpr float EscapeGapM = 150.f;
	static constexpr float EscapeS = 5.f;

	/** 0..1 */
	float Catch = 0.f;
	float Escape = 0.f;

	/** One step, from the straight-line gap between the car and the bike and the bike's speed. */
	EMFChaseOutcome Update(float DeltaS, float GapM, float BikeKmh);
};

/** The bike's track, as the patrol car follows it: a point every 2 m and how far along the track each one is. No
 *  UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFChaseTrail
{
	static constexpr float StepM = 2.f;
	/** A patrol that sees the bike behind it turns round on this radius (m). */
	static constexpr float UTurnM = 4.f;

	/** World positions (cm). */
	TArray<FVector> Points;
	/** Distance along the track to each point (m), from where it began. */
	TArray<float> AlongM;

	void Reset() { Points.Reset(); AlongM.Reset(); }
	bool IsEmpty() const { return Points.IsEmpty(); }
	/** Adds this position once it is StepM from the last point. */
	void Record(const FVector& WorldCm);
	/** A patrol going after the bike: the track from where the patrol is (cm, as high over the road as the bike rides),
	 *  facing Facing, to the bike: straight there when the bike is ahead of it, a U-turn to its left first otherwise. */
	void StartFrom(const FVector& FromCm, const FVector& Facing, const FVector& BikeCm);
	float StartM() const { return AlongM.IsEmpty() ? 0.f : AlongM[0]; }
	float EndM() const { return AlongM.IsEmpty() ? 0.f : AlongM.Last(); }
	/** The point this far along (clamped to the ends), and the direction of travel there. */
	FVector Sample(float DistanceM, FVector* OutDirection = nullptr) const;
	/** How far along the track this position is: its end, plus the way from the last point. */
	float DistanceAt(const FVector& WorldCm) const;
	/** The fastest a car at FromM may go to take every bend up to ToM, with this much grip and braking (m/s^2). */
	float BendSpeedLimit(float FromM, float ToM, float LateralMps2, float BrakeMps2) const;
	/** Forgets the track behind this distance, a few points at a time. */
	void TrimBefore(float DistanceM);
};

/** The patrol car on the bike's track: flat out to catch up, slower in the bends, never into the bike. No UObject:
 *  unit-tested. */
struct MOTORFIGHTERZ_API FMFChaseDriver
{
	static constexpr float AccelMps2 = 4.5f;
	static constexpr float BrakeMps2 = 9.f;
	static constexpr float LateralMps2 = 7.f;
	/** The car keeps this far behind the bike, along its track. */
	static constexpr float KeepBackM = 9.f;
	/** The car's top speed, as a share of the bike's: flat out on a straight, the bike gets away. */
	static constexpr float TopShare = 0.88f;
	/** A police motorbike pulls away harder, takes the bends faster, keeps closer, and is nearly as fast as the bike. */
	static constexpr float MotoAccelMps2 = 6.5f;
	static constexpr float MotoLateralMps2 = 8.5f;
	static constexpr float MotoKeepBackM = 7.f;
	static constexpr float MotoTopShare = 0.95f;

	/** This driver's own pull, grip and distance: the car's unless SetMoto. */
	float PullMps2 = AccelMps2;
	float GripMps2 = LateralMps2;
	float KeepBehindM = KeepBackM;
	/** Where the car is along the track (m), and its speed. */
	float AlongM = 0.f;
	float SpeedMps = 0.f;

	/** One step towards the bike, BikeAlongM along the same track; TopMps is the car's own top speed. */
	void Step(const FMFChaseTrail& Trail, float BikeAlongM, float BikeSpeedMps, float TopMps, float DeltaS);
	/** Drives as a police motorbike (true) or as the car. */
	void SetMoto(bool bMoto);
};

/** The French two-tone, generated as it plays: the police's la (435 Hz) then ré (580 Hz), half a second each, unless
 *  SetTones gives others (the ambulances'). */
UCLASS()
class MOTORFIGHTERZ_API UMFSirenWave : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	UMFSirenWave(const FObjectInitializer& ObjectInitializer);

	static constexpr int32 RateHz = 22050;
	static constexpr float LowHz = 435.f;
	static constexpr float HighHz = 580.f;
	static constexpr float ToneS = 0.5f;

	void SetTones(float InLowHz, float InHighHz, float InToneS);
	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

private:
	/** Set on the game thread, read on the audio render thread: a tone changed mid-sample is only heard a little early. */
	float ToneLowHz = LowHz;
	float ToneHighHz = HighHz;
	float ToneLengthS = ToneS;
	/** Audio render thread only. */
	double PhaseCycles = 0.0;
	double TimeS = 0.0;
};

/**
 * The police after the rider. On a delivery: a white Police nationale car with its blue light bar. When an order is
 * loaded it may be spotted (ChanceFor: sugar at night above all); a few seconds later, once the bike has ridden 80 m, the
 * car turns up 70 m behind and follows the bike's own track, its siren on. Shake it off (more than 150 m for 5 s: +25 %
 * on the fare) or get stopped (within 14 m, under 20 km/h, for 2.5 s): before Opération Donut the load is seized; after
 * it, the officers keep a kilo "for the donuts" and a fifth of the fare. The shop stays shut while the car is within
 * 150 m. The taxi service (AMFTaxiService) pays and cancels; this actor drives, flashes and wails.
 * A patrol of the traffic (a car, or a motorbike) that sees the rider speeding, running a red or pulling a wheelie hands
 * its chase over here (StartFromPatrol): the same meters, a fine when stopped, nothing when shaken off; deliveries do not
 * end it.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFPoliceChase : public AActor
{
	GENERATED_BODY()

public:
	AMFPoliceChase();

	virtual void Tick(float DeltaSeconds) override;

	/** The car shows up this long after the order is loaded (s)... */
	static constexpr float MinDelayS = 4.f;
	static constexpr float MaxDelayS = 8.f;
	/** ...once the bike has ridden this far (m), and this far behind it along its track (m). */
	static constexpr float MinTrailM = 80.f;
	static constexpr float StartBehindM = 70.f;
	/** The patrol is called back after this long: shaken off all the same. A patrol of the traffic gives up sooner. */
	static constexpr float GiveUpS = 180.f;
	static constexpr float PatrolGiveUpS = 100.f;
	/** After a chase, no patrol of the traffic starts another for this long (s). */
	static constexpr float PatrolCalmS = 40.f;
	/** The shop stays shut while the car is closer than this (m). */
	static constexpr float ShopShutM = FMFChaseMeters::EscapeGapM;

	/** Odds that a patrol spots a load: none for the police's own orders, none on the very first delivery; sugar at
	 *  night (60 %) above tea by day (10 %). */
	static float ChanceFor(bool bPoliceOrder, int32 SugarKg, int32 TeaPacks, bool bNight, int32 DeliveriesDone);

	/** An order was just loaded: with these odds, a patrol car follows it a few seconds later (not during a patrol's own
	 *  chase). */
	void OnLoaded(AMFTaxiService& Taxi, float Chance);
	/** The order is gone (delivered, cancelled, jumped away): the car leaves and nobody wins. bLostTrack: the bike was
	 *  fished out of the river or put back on the road, the rider is told the patrol lost them. A patrol's chase only
	 *  ends on a lost track. */
	void Drop(bool bLostTrack = false);
	/** The shop took the order with the car more than ShopShutM behind: shaken off (a delivery's chase only). */
	void ShakeOff();

	/** A patrol of the traffic, a car or a motorbike (bMotoPatrol) standing at GroundCm (on the road, world) facing Facing
	 *  at SpeedMps, saw the rider at it: the chase starts from there, siren on. False when a chase is on, or was a moment
	 *  ago, or there is no police car to chase with. */
	bool StartFromPatrol(const FVector& GroundCm, const FVector& Facing, float SpeedMps, bool bMotoPatrol, EMFOffence InOffence,
		float BikeKmh, float LimitKmh);
	/** Whether a patrol of the traffic may start a chase now. */
	bool IsFreeForPatrol() const;

	bool IsChasing() const { return State == EState::Chasing; }
	/** A patrol's chase is on (or just over): its offence and fine. */
	bool IsPatrolChase() const { return bPatrol && State != EState::Idle; }
	bool IsMotoPatrol() const { return bPatrol && bMoto; }
	const FString& GetOffenceName() const { return OffenceName; }
	int32 GetFine() const { return Fine; }
	/** From the car to the bike, as the crow flies (m). */
	float GetGapM() const { return GapM; }
	/** The car's (or the motorbike's) speed (m/s); it stands where this actor is, facing its forward. */
	float GetSpeedMps() const { return Driver.SpeedMps; }
	const FMFChaseMeters& GetMeters() const { return Meters; }
	float GetChaseS() const { return ChaseS; }
	/** Each half of the light bar, lit now or not. */
	bool IsBarLit(bool bLeft) const;

	/** QA (-GrenobleChaseQA): the chase starts at once on a straight track behind the bike, the car BehindM back. bHold:
	 *  the car stays put; bNoOutcome: the meters never decide; bAfterDonut: the officers act as after Opération Donut,
	 *  or as before it, whatever the save says. */
	void StartForQA(AMFTaxiService& Taxi, float BehindM, bool bHold, bool bNoOutcome, bool bAfterDonut);
	/** QA (-GrenobleTrafficQA=witness...): a patrol's chase where the meters never decide (bNoOutcome), and a fine that is
	 *  written to the log and shown, never taken from the save (bNoFine). */
	void SetPatrolQA(bool bNoOutcome, bool bNoFine);

protected:
	virtual void BeginPlay() override;

private:
	enum class EState : uint8
	{
		Idle,
		/** Spotted: the car turns up once the delay is over and the bike has ridden far enough. */
		Armed,
		Chasing,
		/** Over: the car stays a moment with its lights on (a stop), then leaves. */
		Done
	};

	void Begin();
	void Finish(EMFChaseOutcome Outcome, bool bGaveUp);
	void Hide();
	/** Shows the car or the motorbike (bMoto). */
	void Show();
	/** Puts the car (or the motorbike) on the ground at its place on the track, turns the wheels, flashes the lamps. */
	void PlaceCar(float DeltaS);
	void Flash();
	AMFOpenWorldBike* GetBike() const;
	UMFGarageSubsystem* GetGarage() const;
	void Notice(const FString& Title, const FString& Detail) const;
	double Now() const;

	UPROPERTY(VisibleAnywhere, Category = "Police")
	TObjectPtr<USceneComponent> Root;

	/** The car, and the motorbike: one shown at a time. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> CarRoot;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> MotoRoot;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Siren;

	UPROPERTY(Transient)
	TObjectPtr<UMFSirenWave> SirenWave;

	/** What turns and flashes on each (their components hang from CarRoot and MotoRoot). */
	FMFBeaconRig CarRig;
	FMFBeaconRig MotoRig;
	FMFBikeLook MotoLook;
	TWeakObjectPtr<AMFTaxiService> Taxi;
	EState State = EState::Idle;
	FMFChaseTrail Trail;
	FMFChaseDriver Driver;
	FMFChaseMeters Meters;
	float ArmedS = 0.f;
	float ChaseS = 0.f;
	float DoneS = 0.f;
	float GapM = 0.f;
	/** The car's own top speed (m/s), from the bike's when the chase begins. */
	float CarTopMps = 30.f;
	float WheelSpinDeg = 0.f;
	/** The motorbike leaning into the bends, from how fast it turns. */
	float LeanDeg = 0.f;
	float LastYawDeg = 0.f;
	FVector LastBikeLocation = FVector::ZeroVector;
	/** How fast the bike really moves over the ground (m/s), smoothed: what the car and the meters go by. */
	float BikeGroundMps = 0.f;
	bool bPlaced = false;
	/** A patrol's chase (no delivery), on a motorbike or in the car; what it saw and what it costs. */
	bool bPatrol = false;
	bool bMoto = false;
	EMFOffence Offence = EMFOffence::None;
	int32 Fine = 0;
	FString OffenceName;
	FString OffenceDetail;
	/** When the last chase ended (s, world time). */
	double LastChaseEndS = -1.0e9;
	bool bQAHold = false;
	bool bQANoOutcome = false;
	bool bQANoFine = false;
	/** QA: a stop as after Opération Donut (true) or before it (false), whatever the save says. */
	TOptional<bool> QAAfterDonut;
};
