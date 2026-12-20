// MotorFighterz — the police and the ambulances of Grenoble: how they look (a Police nationale car and motorbike, a SAMU
// ambulance), how their lights flash, how the traffic makes way for them, and what a patrol makes of the rider.

#pragma once

#include "CoreMinimal.h"
#include "MFBikeTypes.h"
#include "UObject/ObjectPtr.h"

class AActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** What a vehicle of the traffic is, besides a car or a motorbike. */
enum class EMFTrafficRole : uint8
{
	None,
	/** A patrol of the Police nationale: the white car with its light bar, or a motorbike. */
	Police,
	/** A SAMU ambulance. */
	Ambulance
};

/** What a patrol may see the rider do. */
enum class EMFOffence : uint8
{
	None,
	Speeding,
	RedLight,
	/** A wheelie in the street: a rodéo. */
	Wheelie,
	/** Riding into a police vehicle. */
	Rammed
};

/** What a patrol makes of the rider, and what it costs when it stops them. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFPatrolWatch
{
	/** A patrol sees this far ahead (m), within this cosine of its way (about 70 degrees either side)... */
	static constexpr float SeeM = 60.f;
	static constexpr float SightCos = 0.34f;
	/** ...and all round it this close. */
	static constexpr float AroundM = 15.f;
	/** Speeding: this much over the limit (km/h), never slower than MinKmh, seen for SpeedingS. */
	static constexpr float MarginKmh = 25.f;
	static constexpr float MinKmh = 65.f;
	static constexpr float SpeedingS = 0.4f;
	/** A rodéo: a wheelie faster than this (km/h), seen for WheelieS. */
	static constexpr float WheelieKmh = 20.f;
	static constexpr float WheelieS = 0.8f;
	/** Running a red: over the stop line faster than this (km/h). */
	static constexpr float RedLightKmh = 15.f;
	/** This far over the limit (km/h) or more, the fine is the higher one. */
	static constexpr float WellOverKmh = 40.f;

	/** Whether a patrol at PatrolM going PatrolDirection (unit) sees the bike at BikeM (metres, flat). */
	static bool Sees(const FVector2D& PatrolM, const FVector2D& PatrolDirection, const FVector2D& BikeM);
	static bool IsSpeeding(float BikeKmh, float LimitKmh);
	/** The fine (euros). Game amounts after the French ones: 135, the fixed fine for speeding or a red light, and 375 when
	 *  well over the limit; a rodéo 500 and riding into the police 750, offences that would go to court. */
	static int32 FineFor(EMFOffence Offence, float BikeKmh, float LimitKmh);
	/** "EXCÈS DE VITESSE", "FEU ROUGE GRILLÉ", "RODÉO URBAIN", "PATROUILLE PERCUTÉE". */
	static FString Name(EMFOffence Offence);
	/** "94 km/h en zone 50", ... */
	static FString Detail(EMFOffence Offence, float BikeKmh, float LimitKmh);
};

/** How the traffic makes way for a vehicle with its lights and siren on. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFEmergencyWay
{
	/** One coming up behind in its lane this close (m) is made way for, and one coming the other way this close. */
	static constexpr float BehindM = 70.f;
	static constexpr float AheadM = 80.f;
	/** Its own lane: this far either side of its way (m); the other way's lane: this far. */
	static constexpr float LaneM = 3.f;
	static constexpr float OtherLaneM = 9.f;
	/** With less room than this to the kerb (m), it keeps going rather than stop in the way; it pulls over this far at most. */
	static constexpr float MinRoomM = 0.9f;
	static constexpr float MaxPullM = 1.8f;
	/** The urgent one swings out at most this far (m) to get by. */
	static constexpr float MaxPassM = 2.4f;

	/** Whether a vehicle at OwnM going OwnDirection pulls over for an urgent one at UrgentM going UrgentDirection (metres,
	 *  flat; unit directions): when it comes up behind in the same lane, or towards it down the street. */
	static bool MakesWay(const FVector2D& OwnM, const FVector2D& OwnDirection, const FVector2D& UrgentM, const FVector2D& UrgentDirection, float ClearanceM = -1.f);
	/** How far right (m) a vehicle this wide pulls over, the kerb KerbM to the right of its lane. */
	static float PullOverM(float KerbM, float HalfWidthM);
	/** How far left (m) the urgent one goes to get by a vehicle pulled over OtherSideM to the right. */
	static float PassM(float OwnHalfWidthM, float OtherHalfWidthM, float OtherSideM);
};

/** The light bars: double flashes, left then right. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFBeacon
{
	static constexpr float PolicePeriodS = 0.8f;
	static constexpr float AmbulancePeriodS = 0.6f;
	static bool IsLit(double TimeS, bool bLeft, float PeriodS);
};

/** The parts of an emergency vehicle that turn or light up, as MFEmergency builds them. The components belong to the
 *  actor they were built on, under Root. */
struct MOTORFIGHTERZ_API FMFBeaconRig
{
	/** The blue lenses and the lights they throw, each on the left or the right half of the pattern. */
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Lenses;
	TArray<bool> LensLeft;
	TArray<TObjectPtr<UPointLightComponent>> Lights;
	TArray<bool> LightLeft;
	/** A car's: front left, front right, rear left, rear right; a motorbike's: rear, front. */
	TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
	/** Everything hangs from it. */
	TObjectPtr<USceneComponent> Root = nullptr;
	TWeakObjectPtr<AActor> MetaRider;
	TWeakObjectPtr<UStaticMeshComponent> LegacyRider;
	void SetMountedPilotVisible(bool bVisible) const;
	float PeriodS = FMFBeacon::PolicePeriodS;
	/** A light's brightness when lit (lm). */
	float Lumens = 9000.f;
	FLinearColor On = FLinearColor(0.12f, 0.35f, 1.f);
	FLinearColor Off = FLinearColor(0.015f, 0.03f, 0.09f);
	/** What is lit now (bit i: lens i; bit 16 + i: light i): only what changes is touched. */
	uint32 LitMask = 0;

	bool IsBuilt() const { return Root != nullptr; }
	/** Flashes the lenses (bOn), and their lights too when bLights; all dark otherwise. */
	void Flash(double TimeS, bool bOn, bool bLights);
};

/** The look of the police and the ambulances, built under a component of their owner. */
namespace MFEmergency
{
	/** The vehicle template's car (Content/Vehicles/SportsCar): axles from its origin (m), wheel radius and how high its
	 *  origin rides over the road (cm), its wheels' centres (cm), its size (m). */
	constexpr float PoliceFrontAxleM = 1.35f;
	constexpr float PoliceRearAxleM = 1.292f;
	constexpr float PoliceWheelRadiusCm = 39.3f;
	constexpr float PoliceRideHeightCm = 39.3f - 25.75f;
	extern MOTORFIGHTERZ_API const FVector PoliceWheelAt[4];
	constexpr float PoliceLengthM = 4.71f;
	constexpr float PoliceHalfWidthM = 0.97f;
	constexpr float PoliceHeightM = 1.42f;
	/** The box truck of the Vehicle Variety Pack, made an ambulance this size. */
	constexpr float AmbulanceScale = 0.86f;
	/** The two-tones: the police's la-ré (as the chase always had it), and a lower, quicker one for the ambulances. */
	constexpr float PoliceLowHz = 435.f;
	constexpr float PoliceHighHz = 580.f;
	constexpr float PoliceToneS = 0.5f;
	constexpr float AmbulanceLowHz = 435.f;
	constexpr float AmbulanceHighHz = 488.f;
	constexpr float AmbulanceToneS = 0.45f;
	/** The police motorbike: the garage's Beta, and its lamps (cm, from the rear wheel's foot), as the traffic has them. */
	inline const FName PoliceMotoBikeId(TEXT("beta-rr-80"));
	inline const FVector PoliceMotoHeadLampCm(119.f, 0.f, 87.8f);
	inline const FVector PoliceMotoHeadLampSize(0.016f, 0.14f, 0.055f);
	inline const FVector PoliceMotoTailLampCm(-44.15f, 0.f, 89.2f);

	/** The garage's look for the police motorbike (its collection made with Outer); false when it has no Beta. */
	MOTORFIGHTERZ_API bool FindPoliceMotoLook(UObject* Outer, FMFBikeLook& OutLook);

	/** The Police nationale car: the template's car painted white, its light bar, POLICE on the bar and both sides, its lamps;
	 *  two beams down the road too when bBeams. Its origin (between the axles) OriginCm from Parent. False without its meshes. */
	MOTORFIGHTERZ_API bool BuildPoliceCar(AActor& Owner, USceneComponent& Parent, const FVector& OriginCm, bool bBeams, FMFBeaconRig& Out);
	/** Turns a police car's wheels (as BuildPoliceCar gave them) to SpinDeg; the left ones are turned round. */
	MOTORFIGHTERZ_API void SpinCarWheels(const FMFBeaconRig& Rig, float SpinDeg);
	/** A police motorbike: the garage look given in white and blue, its rider in uniform with a white helmet, blue lamps front
	 *  and back, its lamps (cm from the rear wheel's foot). On the ground at the middle of its wheelbase, under Parent. */
	MOTORFIGHTERZ_API bool BuildPoliceMoto(AActor& Owner, USceneComponent& Parent, const FMFBikeLook& Look, const FVector& HeadLampCm,
		const FVector& HeadLampSize, const FVector& TailLampCm, FMFBeaconRig& Out);
	/** A SAMU ambulance: the box truck (with these materials: its lamps lit) at AmbulanceScale, its box white with an orange
	 *  band, SAMU 38 on its sides, AMBULANCE backwards over its cab, blue lamps at its corners. On the ground at its middle. */
	MOTORFIGHTERZ_API bool BuildAmbulance(AActor& Owner, USceneComponent& Parent, UStaticMesh* Truck,
		TConstArrayView<TObjectPtr<UMaterialInterface>> Materials, FMFBeaconRig& Out);
}
