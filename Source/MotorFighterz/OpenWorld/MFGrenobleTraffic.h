// MotorFighterz — the traffic of Grenoble: cars and motorbikes on the map's real streets, the way they run (one-way
// streets, speed limits, junctions taken in turn), all round the rider; and the motorbikes and scooters parked along the
// pavements.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFBikeTypes.h"
#include "MFEmergencyVehicles.h"
#include "MFTramNetwork.h"
#include "MFGrenobleTraffic.generated.h"

class AMFGrenobleMap;
class AMFOpenWorldBike;
class AMFPoliceChase;
class UAudioComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMFBusHornWave;
class UMFSirenWave;
class UStaticMesh;
class UStaticMeshComponent;

/** How a driver goes along: the intelligent driver model (M. Treiber), towards the speed it wants, keeping its distance
 *  to what is ahead. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTrafficDriver
{
	/** Pulls away at most this hard (m/s²)... */
	float AccelMps2 = 1.8f;
	/** ...brakes this hard in the ordinary way... */
	float ComfortMps2 = 2.5f;
	/** ...keeps this much time to what is ahead (s)... */
	float HeadwayS = 1.2f;
	/** ...and stands this far behind it (m). */
	float StandM = 2.f;
	/** The hardest anyone brakes (m/s²). */
	static constexpr float MaxBrakeMps2 = 7.f;
	/** The sideways grip a bend is taken with (m/s²). */
	static constexpr float BendMps2 = 2.6f;

	/** The acceleration (m/s²) at SpeedMps, wanting DesiredMps, GapM (bumper to bumper; negative: nothing ahead) behind
	 *  something going LeaderMps; standing StandM behind it, or StandOverrideM when given (a stop line). */
	float Accel(float SpeedMps, float DesiredMps, float GapM, float LeaderMps, float StandOverrideM = -1.f) const;
	/** The fastest it can go now to be down to LimitMps DistanceM further on, braking in the ordinary way. */
	float Approach(float LimitMps, float DistanceM) const;
	/** The fastest a bend this tight (m) is taken. */
	static float BendMps(float RadiusM);
};

/** A junction's lights, unseen: the approaches take turns, a group of them at a time (those that cross nothing, the main
 *  road's two ways first), as long as cars wait at the others, with an all-red between two turns until the junction is
 *  clear. A group nobody comes up to is skipped. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTrafficSignal
{
	/** A green no one uses is given away after this long (s). */
	static constexpr float UnusedS = 1.f;
	/** The longest green while cars wait elsewhere: the main road's (group 0), the others'. */
	static constexpr float MainGreenS = 18.f;
	static constexpr float SideGreenS = 10.f;
	/** All red between two greens, at least... */
	static constexpr float ClearS = 1.5f;
	/** ...and until the junction is empty, but no longer than this. */
	static constexpr float ClearMaxS = 6.f;

	int32 Green = 0;
	/** While clearing: the group that goes next. */
	int32 Next = INDEX_NONE;
	float PhaseS = 0.f;

	bool IsGreen(int32 Group) const { return Next == INDEX_NONE && Group == Green; }
	bool IsClearing() const { return Next != INDEX_NONE; }
	/** One step: Demand has bit g set when cars wait at or come up to group g; bInside while cars are still crossing. */
	void Update(int32 GroupCount, uint32 Demand, bool bInside, float DeltaS);
};

/** The way a car takes from one lane into the next across a junction: a cubic Bézier from where it leaves the one to
 *  where it joins the other, tangent to both. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTrafficCurve
{
	static constexpr int32 Segments = 10;
	FVector Controls[4] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
	/** How far along it each of its points at t = k / Segments is (m). */
	float AlongM[Segments + 1] = {};
	/** How tight a turn it is: its length over the angle it turns through (m; very large when straight). */
	float RadiusM = 1.0e6f;

	void Build(const FVector& From, const FVector& FromDirection, const FVector& To, const FVector& ToDirection);
	float GetLengthM() const { return AlongM[Segments]; }
	/** The point this far along (clamped), and the way it goes there (flat, unit). */
	FVector Sample(float AtM, FVector* OutDirection = nullptr) const;
};

/** What is ahead of a car: its way from its front wheels, a point every StepM. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTrafficLookAhead
{
	static constexpr float StepM = 2.5f;
	static constexpr int32 Steps = 40;
	static constexpr float RangeM = StepM * Steps;

	FVector Points[Steps + 1];
	/** Fewer where its way ends. */
	int32 Count = 0;

	/** How far along (m) the way comes within HalfWidthM of the point (flat, and within 3 m up or down: not on a bridge
	 *  over it), the first time; negative if it does not. */
	float GapTo(const FVector& PointM, float HalfWidthM) const;
};

/** What a car does about another vehicle found in its way. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTrafficYield
{
	enum class EWay : uint8 { Ignore, Follow, Wait };
	/** Another vehicle going OtherDirection at OtherMps, found GapM ahead in the way of a car going Direction (flat, unit):
	 *  followed when it goes the same way; let be when it comes the other way (on its own side of the street); waited
	 *  for when it comes from the right (priorité à droite), when it stands right in the way, or when it is already
	 *  crossing closer than the car (going OwnMps) can stop. An urgent car (bPriority: lights and siren on) waits for no
	 *  one from the right; an urgent one crossing (bOtherPriority) is waited for by all the others. */
	static EWay Judge(const FVector2D& Direction, const FVector2D& OtherDirection, float OtherMps, float GapM, float OwnMps = 0.f,
		bool bPriority = false, bool bOtherPriority = false);
	/** A vehicle crossing closer than this (m), plus the distance to stop at CloseBrakeMps2, is waited for. */
	static constexpr float CloseM = 4.f;
	static constexpr float CloseBrakeMps2 = 4.5f;
};

/** The streets as the traffic drives them, from Tools/Grenoble/build_grenoble_circulation.py: lanes on the right of each
 *  street's axis the way they run, where each leads, the junctions that take turns, and the two-wheelers parked along the
 *  pavements. Metres, map frame (east, north, up). No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTrafficNetwork
{
	struct FLane
	{
		int32 FirstPoint = 0;
		int32 PointCount = 0;
		int32 FirstNext = 0;
		int32 NextCount = 0;
		float LengthM = 0.f;
		float SpeedMps = 50.f / 3.6f;
		float WidthM = 7.f;
		/** The stop line stands this far back from the lane's end (m)... */
		float StopM = 0.f;
		/** ...for this junction, where the lane goes with this group of approaches; none on most lanes. */
		int32 Junction = INDEX_NONE;
		int32 Group = INDEX_NONE;
		/** 8 a motorway ... 1 a living street. */
		uint8 Rank = 2;
		bool bOneWay = false;
	};

	struct FJunction
	{
		FVector2D CentreM = FVector2D::ZeroVector;
		float RadiusM = 10.f;
		int32 GroupCount = 0;
	};

	struct FParked
	{
		FVector PositionM = FVector::ZeroVector;
		float YawDeg = 0.f;
		/** 0 a motorbike, 1 a scooter. */
		uint8 Kind = 0;
	};

	TArray<FLane> Lanes;
	TArray<FVector> Points;
	/** How far along its lane each point is (m). */
	TArray<float> AlongM;
	/** The fastest each point is driven past: the bend there, and the lane's limit. */
	TArray<float> PointMps;
	TArray<int32> Next;
	TArray<FJunction> Junctions;
	TArray<FParked> Parked;
	bool bOffRoadParking = false;

	/** Reads the file; false, with the reason, when it is not a traffic file. */
	bool Parse(const FString& Text, FString& OutError);
	void Reset();

	TConstArrayView<int32> NextOf(int32 Lane) const { return TConstArrayView<int32>(Next.GetData() + Lanes[Lane].FirstNext, Lanes[Lane].NextCount); }
	/** The point this far along a lane (clamped), and the way the lane runs there (flat, unit). */
	FVector Sample(int32 Lane, float AtM, FVector* OutDirection = nullptr) const;
	/** Where a car leaves lane From for lane To (m along From) and where it joins To (m along To): the corner cut. */
	void Ends(int32 From, int32 To, float& OutLeaveM, float& OutJoinM) const;
	/** The way between those two points. */
	FMFTrafficCurve Connector(int32 From, int32 To) const;
	/** Where the front of a car on Lane, going on to To (or INDEX_NONE), stops for its junction (m along Lane). */
	float StopAt(int32 Lane, int32 To) const;
	/** The first point of Lane past AtM (an index into Points; one past its last when none). */
	int32 PointAfter(int32 Lane, float AtM) const;
};

/**
 * The traffic of Grenoble: cars (five models from the Vehicle Variety Pack) and motorbikes (the garage's looks, a rider on
 * each) on the streets of Tools/Grenoble/build_grenoble_circulation.py, all round the camera: they come in between
 * SpawnMinM and SpawnMaxM (unseen, or far), and leave past DropM. Each keeps to its lane on the right, at the limit, slows
 * for bends, follows what is ahead, gives way to the right, waits its turn at the junctions, stops for a tram or a bus
 * crossing its way, and stops short of the bike, sounding its horn if it stays in the way. A car that runs into the bike
 * knocks it over; the bike that runs into a car stops against it, or comes off when it was fast. The motorbikes and
 * scooters parked along the pavements are drawn within ParkedRangeM. The buses queue behind the cars as well.
 * Among them, a few patrols of the Police nationale (cars and motorbikes) and SAMU ambulances: on a call, lights and siren
 * on, they go through the reds and the traffic pulls over to let them by. A patrol that sees the rider speeding, running
 * a red where cars wait or pulling a wheelie goes after them (the chase is AMFPoliceChase's, with a fine at the end).
 */
UCLASS()
class MOTORFIGHTERZ_API AMFGrenobleTraffic : public AActor
{
	GENERATED_BODY()

public:
	AMFGrenobleTraffic();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Reads the streets and sets the traffic up on the map. False (with the reason in the log) when the file is missing
	 *  or damaged: the city is ridden without traffic then. */
	bool Setup(AMFGrenobleMap& Map);
	/** Ordered local fallback on actual directional lanes, with no change to the traffic simulation. */
	void FindLocalTeleportLanes(const FTransform& Address, double RadiusM, TArray<FTransform>& Out) const;

	/** Relative to the project's Content folder: Tools/Grenoble/build_grenoble_circulation.py writes it. */
	UPROPERTY(EditAnywhere, Category = "Traffic")
	FString TrafficFile = TEXT("NossenData/Grenoble/grenoble_circulation.json");

	/** As many cars and motorbikes as this round the camera. */
	static constexpr int32 CarTarget = 56;
	static constexpr int32 MotoTarget = 12;
	/** They come in this far from the camera (m); within SeenM only out of its sight; they leave past DropM. */
	static constexpr float SpawnMinM = 140.f;
	static constexpr float SpawnMaxM = 430.f;
	static constexpr float SeenM = 300.f;
	static constexpr float DropM = 520.f;
	/** The parked motorbikes and scooters are drawn this close to the camera (m). */
	static constexpr float ParkedRangeM = 220.f;
	/** A car brakes for the bike this close to its way (beyond its own half width, m), and sounds its horn when the bike
	 *  keeps it waiting this long (s). */
	static constexpr float BikeHalfWidthM = 0.5f;
	static constexpr float HornAfterS = 1.2f;
	/** Faster than this (m/s), a car's front knocks the bike over; the bike comes off when it runs into a car faster than
	 *  BikeCrashMps. */
	static constexpr float KnockMps = 2.5f;
	static constexpr float BikeCrashMps = 9.5f;
	/** The police and the ambulances round the camera: patrol cars, police motorbikes, ambulances. */
	static constexpr int32 PoliceCarTarget = 2;
	static constexpr int32 PoliceMotoTarget = 1;
	static constexpr int32 AmbulanceTarget = 1;
	/** On a call they go this much over the limits, never faster than UrgentTopMps; they slow to UrgentRedMps over a red
	 *  line and make the junctions this close ahead red for the others (m). */
	static constexpr float UrgentKeen = 1.35f;
	static constexpr float UrgentTopMps = 25.f;
	static constexpr float UrgentRedMps = 6.f;
	static constexpr float UrgentJunctionM = 70.f;
	/** The pulled over and the urgent move sideways this fast (m/s). */
	static constexpr float SideMps = 1.4f;
	/** Sirens are heard this far (m), as many as SirenCount at a time; the blue lamps light the street this close. */
	static constexpr float SirenRangeM = 65.f;
	static constexpr int32 SirenCount = 1;
	static constexpr float BeaconLightM = 160.f;
	/** A patrol that saw the rider goes after them this long after (s): lights and siren first. */
	static constexpr float PatrolReactS = 0.9f;

	const FMFTrafficNetwork& GetNetwork() const { return Net; }
	int32 GetCarCount() const;
	int32 GetMotoCount() const;
	/** The cars and motorbikes within RangeM of this point as the rest of the street sees them: points along them from
	 *  front to back (added to Out). */
	void GetStreetBodies(const FVector& NearWorld, float RangeM, TArray<FMFStreetBody>& Out) const;
	/** The speed limit (km/h) of the lane the bike rides, or 0 when it rides none (off the streets, the wrong way). */
	float GetBikeLimitKmh() const;
	float GetRedAheadM() const { return RedAheadM; }
	/** How many patrols and ambulances there are, and how many on a call. */
	int32 GetEmergencyCount(EMFTrafficRole TrafficRole, bool bUrgentOnly) const;

	/** QA (-GrenobleTrafficQA): "view" (default): the bike at the kerb before a busy junction, cars all round; "aerial":
	 *  the same junction from above; "block": the bike stands in a lane and a car comes up to it, stops and sounds its
	 *  horn; "hit": the bike cuts in front of a car too close for it to stop; "parked": a group of parked motorbikes or
	 *  scooters close up; "moto": a motorbike of the traffic, followed; "police" / "policemoto": a patrol on a call,
	 *  followed, the cars ahead pulling over; "ambulance": an ambulance on a call coming up behind four cars;
	 *  "witness" / "witnessmoto": a simulated speeding offence and handover to the chase;
	 * "witnessfine": same, with a simulated fine, never taken from the save. */
	void StartQA(const FString& Mode);

private:
	enum EModel : int32 { Hatchback, Pickup, SportsCar, Suv, BoxTruck, CarModelCount };

	/** A car model: its mesh's size (m) and wheelbase, how often it is met. */
	struct FCarModel
	{
		const TCHAR* Path = nullptr;
		float LengthM = 4.f;
		float HalfWidthM = 0.9f;
		float HeightM = 1.4f;
		float WheelbaseM = 2.5f;
		float Share = 1.f;
	};

	/** A motorbike look from the garage, with its lamps (cm, from the rear wheel's contact point). */
	struct FMotoLook
	{
		FMFBikeLook Look;
		FVector HeadLamp = FVector::ZeroVector;
		FVector HeadLampSize = FVector(0.02f, 0.1f, 0.04f);
		FVector TailLamp = FVector::ZeroVector;
	};

	struct FVehicle
	{
		uint32 Id = 0;
		bool bMoto = false;
		/** A car model, or a motorbike look. */
		int32 Model = 0;
		/** The lanes ahead: Route[0] the one it is on, or leaving on a connector into Route[1]. */
		TArray<int32, TInlineAllocator<16>> Route;
		/** On Route[0] (m from its start)... */
		float S = 0.f;
		/** ...or, when >= 0, this far along the connector into Route[1]. */
		float ConnU = -1.f;
		FMFTrafficCurve Conn;
		float SpeedMps = 0.f;
		/** How much over or under the limits this driver goes. */
		float Keen = 1.f;
		FMFTrafficDriver Driver;
		/** The front and rear axles (metres, map frame): the front one on the way, the rear one drawn after it. */
		FVector FrontM = FVector::ZeroVector;
		FVector RearM = FVector::ZeroVector;
		float LengthM = 4.f;
		float HalfWidthM = 0.9f;
		float HeightM = 1.4f;
		float WheelbaseM = 2.5f;
		/** The junction it is crossing (since its stop line), and how far it has gone since. */
		int32 InJunction = INDEX_NONE;
		float InJunctionM = 0.f;
		/** Standing still this long (s); waiting for the bike or for a vehicle crossing; going through the crossing ones
		 *  for this long after waiting too long (a deadlock broken). */
		float StillS = 0.f;
		float BikeWaitS = 0.f;
		float CrossWaitS = 0.f;
		float GhostS = 0.f;
		/** Standing after running into the bike, and the horn's rest. */
		float HoldS = 0.f;
		float HornRestS = 0.f;
		bool bBraking = false;
		int32 Puppet = INDEX_NONE;
		float LastYawDeg = 0.f;
		float LeanDeg = 0.f;
		float WheelDeg = 0.f;
		/** A patrol or an ambulance, and on a call (lights and siren on) for UrgentS more (s; until handed over when it
		 *  goes after the rider). */
		EMFTrafficRole TrafficRole = EMFTrafficRole::None;
		bool bUrgent = false;
		float UrgentS = 0.f;
		/** Pulled over to the right (+) or swung out to the left (-) of its lane (m), and where it is going; making way
		 *  for an urgent one this frame. */
		FVector PreviousCentreM = FVector::ZeroVector;
		float SideM = 0.f;
		float SideGoalM = 0.f;
		bool bYielding = false;
		/** A patrol watching the bike: how long it has seen it too fast, on its back wheel; what it saw (at what speed,
		 *  under what limit) and how long before it goes after it. */
		float SpeedingS = 0.f;
		float WheelieS = 0.f;
		EMFOffence Offence = EMFOffence::None;
		float OffenceKmh = 0.f;
		float OffenceLimitKmh = 0.f;
		float ReactS = 0.f;
	};

	/** Something a car can find in its way this frame: a point on a vehicle's axis, or the bike (metres, map frame). */
	struct FObstacle
	{
		FVector PointM = FVector::ZeroVector;
		FVector2D Direction = FVector2D(1.0, 0.0);
		float HalfWidthM = 1.f;
		float SpeedMps = 0.f;
		/** The vehicle it belongs to (an index into Vehicles), or INDEX_NONE. */
		int32 Vehicle = INDEX_NONE;
		FMFStreetBody::EKind Kind = FMFStreetBody::EKind::Car;
		bool bBike = false;
		/** Lights and siren on: waited for at the crossings, never gone through. */
		bool bUrgent = false;
	};

	/** A junction's state: its lights and who comes up to it this frame. */
	struct FJunctionState
	{
		FMFTrafficSignal Signal;
		uint32 Demand = 0;
		int32 Inside = 0;
		bool bTouched = false;
		/** The last frame an urgent vehicle came up to it: red for all the others then. */
		uint32 UrgentFrame = 0;
	};

	/** Walking a vehicle's way ahead of it. */
	struct FWalk
	{
		int32 Index = 0;
		bool bConn = false;
		float At = 0.f;
		FMFTrafficCurve Curve;
		int32 Vertex = 0;
		float WalkedM = 0.f;
		bool bEnd = false;
	};

	/** A stop line met ahead. */
	struct FStopLine
	{
		int32 Junction = INDEX_NONE;
		int32 Group = INDEX_NONE;
		float AheadM = 0.f;
	};

	/** What a vehicle sees ahead this frame. */
	struct FPlan
	{
		FMFTrafficLookAhead Ahead;
		/** The speed it may go now: the limits, bends and connectors ahead, slowed for in time. */
		float AllowedMps = 0.f;
		FStopLine Stops[2];
		int32 StopCount = 0;
	};

	/** A drawn vehicle: a car's body, or a motorbike's rig (body, wheels, rider, lamps); a patrol's or an ambulance's with
	 *  its blue lamps (Rig). */
	struct FPuppet
	{
		bool bMoto = false;
		int32 Model = 0;
		EMFTrafficRole TrafficRole = EMFTrafficRole::None;
		bool bUsed = false;
		TObjectPtr<USceneComponent> Root = nullptr;
		TObjectPtr<UStaticMeshComponent> FrontWheel = nullptr;
		TObjectPtr<UStaticMeshComponent> RearWheel = nullptr;
		TWeakObjectPtr<AActor> MetaRider;
		TObjectPtr<UStaticMeshComponent> LegacyRider = nullptr;
		bool bMetaNear = false;
		FMFBeaconRig Rig;
	};

	/** Something with its lights and siren on that the traffic makes way for: one of its own, or the chase's car. */
	struct FUrgent
	{
		FVector2D PointM = FVector2D::ZeroVector;
		FVector2D Direction = FVector2D(1.0, 0.0);
		float HalfWidthM = 1.f;
		/** An index into Vehicles, or INDEX_NONE for the chase's car. */
		int32 Vehicle = INDEX_NONE;
	};

	struct FHornSlot
	{
		uint32 Vehicle = 0;
		float LeftS = 0.f;
	};

	bool LoadCars();
	void LoadMotos();
	void BuildIndex();
	void BuildParked();
	void BuildHorns();
	void BuildSirens();

	/** The way ahead of a vehicle, its speed limit, the stop lines on it. */
	void Plan(const FVehicle& V, FPlan& Out) const;
	FVector Walk(const FVehicle& V, FWalk& W, float StepM, FPlan* OutPlan) const;
	void ExtendRoute(FVehicle& V, FRandomStream& Stream) const;
	int32 ChooseNext(int32 Lane, FRandomStream& Stream) const;
	/** Moves a vehicle along its way by DistanceM. */
	void Advance(FVehicle& V, float DistanceM);
	void UpdateVehicles(float DeltaS, AMFOpenWorldBike* Bike, const FVector& EyeM);
	/** Who pulls over for whom, who swings out to get by. */
	void UpdateWay(float DeltaS);
	void UpdateSirens(const FVector& EyeM, float DeltaS);
	/** The lane the bike rides, its limit, a red it goes through. */
	void TrackBike(AMFOpenWorldBike& Bike, float DeltaS);
	/** The patrols watching the bike, and going after it. */
	void WatchBike(AMFOpenWorldBike& Bike, float DeltaS);
	/** The patrol at Index goes after the rider: the chase takes it over. */
	bool HandOver(int32 Index);
	/** Puts a patrol or an ambulance on a call, or off it. */
	void SetUrgent(FVehicle& V, bool bOn, float ForS);
	void UpdateSignals(float DeltaS);
	void UpdateHazards(AMFOpenWorldBike& Bike);
	void UpdatePuppets(float DeltaS, const FVector& EyeM);
	void UpdateParked(const FVector& EyeM);
	void UpdateCrowd(const FVector& EyeM, const FVector2D& EyeForward, AMFOpenWorldBike* Bike);
	bool TrySpawn(bool bMoto, const FVector& EyeM, const FVector2D& EyeForward, const FVector& BikeM, float MinM, float MaxM, bool bAnywhere,
		EMFTrafficRole TrafficRole = EMFTrafficRole::None);
	int32 AddVehicle(bool bMoto, int32 Lane, float AtM, float SpeedMps, EMFTrafficRole TrafficRole = EMFTrafficRole::None);
	void RemoveVehicle(int32 Index);
	int32 TakePuppet(bool bMoto, int32 Model, EMFTrafficRole TrafficRole);
	/** Whether vehicles of this role can be drawn (their meshes found). */
	bool CanDraw(EMFTrafficRole TrafficRole, bool bMoto) const;
	void Honk(const FVehicle& V, int32 Blasts);
	void Hit(FVehicle& V, const FVector& LocalM, const FVector& Separation, float BikeMps, AMFOpenWorldBike& Bike);
	/** The vehicle's direction (unit, 3D) and middle on its lane (metres, map frame); its middle where it is drawn,
	 *  pulled over or swung out (SideM); its right (flat, unit). */
	static FVector DirectionOf(const FVehicle& V);
	static FVector CentreOf(const FVehicle& V);
	static FVector DrawnCentreOf(const FVehicle& V);
	static FVector RightOf(const FVehicle& V);
	/** How far over the limits it goes now: more on a call. */
	static float KeenOf(const FVehicle& V) { return V.bUrgent ? UrgentKeen : V.Keen; }
	/** How far the kerb is to the right of a lane (m): a two-way street's lanes run a little right of its axis, a one-way
	 *  street's in its right half. */
	float KerbOf(int32 Lane) const;
	FVehicle* FindVehicle(uint32 Id);

	/** Map frame: metres (east, north, up) to this actor's centimetres (X east, Y south, Z up), and back from the world. */
	static FVector ToLocal(const FVector& M) { return FVector(M.X * 100.0, -M.Y * 100.0, M.Z * 100.0); }
	static FVector ToLocalDirection(const FVector& M) { return FVector(M.X, -M.Y, M.Z); }
	FVector ToWorld(const FVector& M) const { return GetActorTransform().TransformPosition(ToLocal(M)); }
	FVector ToWorldVector(const FVector& M) const { return GetActorTransform().TransformVector(ToLocal(M)); }
	FVector ToMetres(const FVector& World) const;
	FVector ToMetresDirection(const FVector& World) const;

	UPROPERTY(VisibleAnywhere, Category = "Traffic")
	TObjectPtr<USceneComponent> Root;

	/** Per car model, its mesh, then the materials it is drawn with (its lamps lit). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> CarMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> CarMaterials;

	/** Per motorbike look: body, rear wheel, front wheel, rider. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> MotoMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> LampMaterials;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Cube;

	/** Every drawn part of the puppets, for the garbage collector. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Parts;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> ParkedMotos;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> ParkedScooters;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Horns;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMFBusHornWave>> HornWaves;

	/** The sirens, passed round the nearest vehicles on a call. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Sirens;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMFSirenWave>> SirenWaves;

	FMFTrafficNetwork Net;
	TArray<FJunctionState> Signals;
	TArray<int32> Touched;
	FCarModel CarModels[CarModelCount];
	/** Per car model, where its materials start in CarMaterials and how many. */
	int32 CarMaterialFirst[CarModelCount] = {};
	int32 CarMaterialCount[CarModelCount] = {};
	bool bCarModel[CarModelCount] = {};
	TArray<FMotoLook> MotoLooks;
	TArray<FVehicle> Vehicles;
	TArray<FPuppet> Puppets;
	TArray<FObstacle> Obstacles;
	TArray<FHornSlot> HornSlots;
	int32 NextHorn = 0;
	/** Per siren, the vehicle it goes with (0: none). */
	TArray<uint32> SirenFor;
	TArray<FUrgent> Urgents;
	/** The police motorbike's look (an index into MotoLooks), and whether the police car's meshes are there. */
	int32 PoliceMotoLook = INDEX_NONE;
	bool bPoliceCar = false;
	/** Counted each frame: the junctions an urgent vehicle came up to remember it. */
	uint32 FrameNo = 1;
	/** The lanes and the parked two-wheelers by square of CellM metres. */
	static constexpr double CellM = 100.0;
	int32 CellsPerSide = 0;
	TArray<TArray<int32>> LaneCells;
	TArray<TArray<int32>> ParkedCells;
	FVector ParkedCentreM = FVector(1.0e9, 1.0e9, 0.0);
	float ParkedCheckS = 0.f;
	/** The buses, the trams and the police chase, looked for every few seconds until found. */
	TWeakObjectPtr<AActor> Buses;
	TWeakObjectPtr<AActor> Trams;
	TWeakObjectPtr<AMFPoliceChase> Chase;
	/** The bike: the lane it rides (and how far along), that lane's limit, when it was last found on one; the last red it
	 *  went through (AgeS, its speed), and the patrols' rest after a chase. */
	int32 BikeLane = INDEX_NONE;
	float BikeLaneS = 0.f;
	float BikeLimitKmh = 0.f;
	float RedAheadM = -1.f;
	float RedSinceS = 0.f;
	float BikeSearchS = 0.f;
	float RanRedAgeS = -100.f;
	float RanRedKmh = 0.f;
	int32 Calls = 0;
	int32 PulledOver = 0;
	int32 HandedOver = 0;
	float SearchS = 0.f;
	FRandomStream Random;
	uint32 NextId = 1;
	bool bFilled = false;
	/** After a knock-down the bike is left alone this long. */
	float ImmuneS = 0.f;
	TOptional<FVector> PreviousRiderM;
	int32 Spawned = 0;
	int32 Dropped = 0;
	int32 Knocks = 0;
	int32 HonksLogged = 0;
	bool bQA = false;
	float QALogS = 0.f;
	/** QA: cars may come in anywhere round this point (metres) within this range, as many as this. */
	bool bQAAnywhere = false;
	FVector QAFocusM = FVector::ZeroVector;
	float QAFocusRangeM = 0.f;
	int32 QACarTarget = 0;
	/** QA "hit": the bike is put here when this car's front comes within 7.5 m of that point; the camera follows
	 *  QAFollow; the junction watched. */
	uint32 QAHitCar = 0;
	FVector QAHitPointM = FVector::ZeroVector;
	FTransform QAWarpTo;
	uint32 QAFollow = 0;
	float QASirenStartS = -1.f;
	bool bQALookingAway = false;
	int32 QAJunction = INDEX_NONE;
	TWeakObjectPtr<AActor> QACamera;
	/** Allow the QA chase to finish without touching the save. */
	bool bQAWitnessFine = false;
	/** Time since the traffic was set up (s): it fills the streets once the camera is in place. */
	float AgeS = 0.f;
};
