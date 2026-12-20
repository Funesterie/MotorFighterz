// MotorFighterz — the buses of Grenoble: the Chrono, Chrono péri and Proximo lines of the M réso network on their real
// routes, their stops, and the buses that run them, wait for a bike in their way, sound their horn at it, and queue
// behind each other.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HAL/ThreadSafeCounter.h"
#include "MFTramNetwork.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "MFBusNetwork.generated.h"

class AMFGrenobleMap;
class AMFOpenWorldBike;
class UAudioComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UTextRenderComponent;

/** A bus as the game draws it: one 12 m body, or for the Chrono lines an 18 m articulated bus, two bodies (10.5 m and 7 m)
 *  on a bellows. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFBusLayout
{
	static constexpr float WidthM = 2.55f;
	static constexpr float RigidM = 12.f;
	static constexpr float FrontM = 10.5f;
	static constexpr float BellowsM = 0.5f;
	static constexpr float RearM = 7.f;
	static constexpr float ArticulatedM = FrontM + BellowsM + RearM;

	static int32 BodyCount(bool bArticulated) { return bArticulated ? 2 : 1; }
	static float LengthM(bool bArticulated) { return bArticulated ? ArticulatedM : RigidM; }
	/** Body Index (0 at the head) runs from this far behind the head... */
	static float FrontOf(bool bArticulated, int32 Index) { return bArticulated && Index > 0 ? FrontM + BellowsM : 0.f; }
	/** ...to this far. */
	static float BackOf(bool bArticulated, int32 Index) { return !bArticulated ? RigidM : Index > 0 ? ArticulatedM : FrontM; }
};

/** How a bus keeps to its timetable when something is in its way: it runs at a share of the timetable's pace (1: on time),
 *  slows down to stop short of what is ahead, pulls away again, and makes up a little of the time lost. No UObject:
 *  unit-tested. */
struct MOTORFIGHTERZ_API FMFBusPace
{
	/** Stops this far short of what is in its way (m)... */
	static constexpr float StopShortM = 4.f;
	/** ...braking along the curve of a firm stop (m/s²): the speed it can still stop from in the room left... */
	static constexpr float PlanMps2 = 2.f;
	/** ...and never harder than this, however late it sees it (it can hit a bike that cuts in). */
	static constexpr float BrakeMps2 = 3.5f;
	/** Pulls away again like a full bus. */
	static constexpr float PullMps2 = 1.f;
	/** Late, it runs up to this much faster than the timetable (and waits less at its stops) until it is on time. */
	static constexpr float CatchUp = 1.1f;

	/** The next pace: from Pace, the timetable running at ScheduleMps, GapM to what is in the way (m from the head;
	 *  negative: nothing), late by LagS. */
	static float Next(float Pace, float ScheduleMps, float GapM, double LagS, float DeltaS);
};

/** What is ahead of a bus: its path from its head, a point every StepM. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFBusLookAhead
{
	static constexpr float StepM = 2.f;
	static constexpr int32 Steps = 23;
	static constexpr float RangeM = StepM * Steps;

	FVector Points[Steps + 1];

	void Build(const FMFTramPath& Path, double HeadM);
	/** The same, Where giving the point the bus runs through at a distance along its path (m). */
	template <typename FWhere>
	void Build(double HeadM, FWhere&& Where)
	{
		for (int32 k = 0; k <= Steps; ++k)
		{
			Points[k] = Where(HeadM + k * StepM);
		}
	}
	/** How far along from the head (m) the path comes within HalfWidthM of the point (flat, and within 3 m up or down:
	 *  not on a bridge over it), the first time; negative if it does not within RangeM. */
	float GapTo(const FVector& PointM, float HalfWidthM) const;
};

/** What a bus does about a bike: waits for it, sounds the horn, and the bumper. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFBusHazard
{
	/** A bus waits for a bike this close to its path: half a bus, half a bike and a little room... */
	static constexpr float BikeHalfWidthM = 1.9f;
	/** ...or for a bus ahead going its way, this close (two half-widths, a little less). */
	static constexpr float BusHalfWidthM = 2.3f;
	static constexpr float BikeHalfLengthM = 0.8f;
	/** It sounds the horn at a bike it has to brake for, this close. */
	static constexpr float HornGapM = 28.f;
	/** A body touches the bike when the bike's centre comes this close to it: the bike's own half length and half width. */
	static constexpr float ReachAlongM = 0.8f;
	static constexpr float ReachAcrossM = 0.34f;
	/** Faster than this (m/s), a bus's front knocks the bike over; slower, or with its side, it is a wall. */
	static constexpr float KnockMps = 2.5f;

	/** The bike, in a body's own frame (metres: X along from the body's middle, Y across, Z up from the road), touches a
	 *  body this long. */
	static bool Touches(const FVector& LocalM, float BodyLengthM);
	/** That touch is the front of the head body running into the bike. */
	static bool IsFrontHit(const FVector& LocalM, float BodyLengthM);
};

/** A city bus's two-tone horn: short blasts, generated as they play. */
UCLASS()
class MOTORFIGHTERZ_API UMFBusHornWave : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	UMFBusHornWave(const FObjectInitializer& ObjectInitializer);

	static constexpr int32 RateHz = 22050;
	static constexpr float LowHz = 349.f;
	static constexpr float HighHz = 440.f;
	static constexpr float BlastS = 0.26f;
	static constexpr float GapS = 0.13f;

	/** The next sound played gives this many blasts (game thread, before Play). */
	void Honk(int32 Count) { Requested.Set(Count); }
	/** How long Count blasts sound. */
	static float LengthS(int32 Count) { return BlastS * Count + GapS * FMath::Max(Count - 1, 0); }
	/** Its two tones (Hz): a bus's unless set before it first plays (a car's horn is higher). */
	void SetTones(float InLowHz, float InHighHz) { ToneLowHz = InLowHz; ToneHighHz = InHighHz; }

	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

private:
	FThreadSafeCounter Requested;
	float ToneLowHz = LowHz;
	float ToneHighHz = HighHz;
	/** Audio render thread only. */
	double TimeS = 100.0;
	int32 Sounding = 0;
};

/** A bus as the radar shows it. */
struct FMFBusView
{
	FVector HeadWorld = FVector::ZeroVector;
	FVector TailWorld = FVector::ZeroVector;
	FLinearColor Color = FLinearColor::White;
	FString Ref;
};

/**
 * The bus lines of Grenoble (Chrono C1 to C8, Chrono péri C10 and C14, Proximo 15 to 25), from
 * Tools/Grenoble/build_grenoble_bus.py: the M réso network's GTFS (routes, stops, evening frequencies) set on the map's
 * own streets. Each line is a loop (out, turn, back, turn) with its stops; this actor puts up a pole at every stop (a
 * shelter at the busier ones) and runs the buses on a timetable, as many per line as keep its evening interval. The
 * buses within ShowRangeM of the camera are drawn. A bus waits for a bike in its way and sounds its horn at it, queues
 * behind the bus ahead, then makes up the time lost; a bike that cuts in too close is knocked over. Standing, a bus is a
 * wall.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFBusNetwork : public AActor
{
	GENERATED_BODY()

public:
	AMFBusNetwork();

	virtual void Tick(float DeltaSeconds) override;

	/** Reads the network and builds it on the map. False (with the reason in the log) when the file is missing or
	 *  damaged: the city is ridden without buses then. */
	bool Setup(AMFGrenobleMap& Map);

	/** Relative to the project's Content folder: Tools/Grenoble/build_grenoble_bus.py writes it. */
	UPROPERTY(EditAnywhere, Category = "Buses")
	FString NetworkFile = TEXT("NossenData/Grenoble/grenoble_bus.json");

	/** Buses closer to the camera than this (m) are drawn, as many as the pools hold; they also queue behind each other. */
	static constexpr float ShowRangeM = 600.f;
	static constexpr int32 RigidPoolSize = 14;
	static constexpr int32 ArticulatedPoolSize = 14;
	/** The stops' names and line numbers are lettered within this of the camera (m), this many stops at once. */
	static constexpr float LetterRangeM = 110.f;
	static constexpr int32 LetteredStops = 16;
	static constexpr int32 MaxStopLines = 4;

	int32 GetLineCount() const { return Lines.Num(); }
	int32 GetBusCount() const;
	int32 GetStopCount() const { return Stops.Num(); }
	/** The buses out of the tunnels within RangeM of this point. */
	void GetBusViews(const FVector& NearWorld, float RangeM, TArray<FMFBusView>& Out) const;
	/** The same buses as the street traffic sees them: points every 3 m along them (added to Out). */
	void GetStreetBodies(const FVector& NearWorld, float RangeM, TArray<FMFStreetBody>& Out) const;

	/** QA (-GrenobleBusQA): the bike waits by a line C1 stop near the middle of town and a bus pulls in 12 s later,
	 *  filmed from the street ahead ("stop"; "view": from the rider's camera; "aerial": from above; "sign": the stop's
	 *  sign). "block": the bike stands in the lane ahead of a bus at full speed, which stops short of it and sounds its
	 *  horn. "hit": the bike cuts in front of a bus too close for it to stop. */
	void StartQA(const FString& Mode);

private:
	struct FLine
	{
		FString Ref;
		FString Network;
		FLinearColor Color = FLinearColor::White;
		/** Where the outbound run starts [0] and ends [1]: the headsign reads [1] on the way out, [0] on the way back. */
		FString Termini[2];
		double SplitM = 0.0;
		double HeadwayS = 600.0;
		bool bArticulated = false;
		FMFTramPath Path;
		FMFTramTimetable Timetable;
		/** Out of town and in tunnels, from and to (m along the loop): the buses are not drawn there. */
		TArray<FVector2D> Hidden;
		/** At its stops, where its front stands (m along the loop) and how far it pulls in to the kerb there (m), in order. */
		TArray<FVector2D> Pulls;
		int32 BusCount = 1;
		/** Added to the clock for this line: spreads the lines apart; QA sets it. */
		double ClockOffsetS = 0.0;
		/** Per bus: how late it runs (s), its pace (share of the timetable's), the horn's rest, and how long it stands
		 *  still after running into the bike. */
		TArray<double> LagS;
		TArray<float> Pace;
		TArray<float> HornRestS;
		TArray<float> HoldS;
	};

	struct FStop
	{
		FString Name;
		/** The pole's foot (m, map frame), the way the buses go past it, and the side of the pavement. */
		FVector PoleM = FVector::ZeroVector;
		FVector2D Direction = FVector2D(1.0, 0.0);
		FVector2D Out = FVector2D(0.0, -1.0);
		TArray<int32> Lines;
		bool bShelter = false;
	};

	/** Where one body of a bus is: its middle and its axis (metres, map frame). */
	struct FBodyPose
	{
		FVector CentreM = FVector::ZeroVector;
		FVector AxisM = FVector::ForwardVector;
		bool bHidden = false;
	};

	/** A drawn bus: one or two bodies, the destination and the line number on its front. */
	struct FPuppet
	{
		bool bArticulated = false;
		int32 FirstBody = 0;
		int32 Line = INDEX_NONE;
		int32 Bus = INDEX_NONE;
		int32 ShownLine = INDEX_NONE;
		int32 ShownTerminus = INDEX_NONE;
		bool bShown = false;
		bool bBodyShown[2] = {};
	};

	/** A bus near the bike or the camera this frame. */
	struct FActive
	{
		int32 Line = INDEX_NONE;
		int32 Bus = INDEX_NONE;
		double HeadM = 0.0;
		float ScheduleMps = 0.f;
		FVector HeadPosM = FVector::ZeroVector;
		FVector Direction = FVector::ForwardVector;
	};

	/** A horn sounding from a bus's front. */
	struct FHornSlot
	{
		int32 Line = INDEX_NONE;
		int32 Bus = INDEX_NONE;
		float LeftS = 0.f;
	};

	/** A stop lettered now: its index, or none. */
	struct FLetterSlot
	{
		int32 Stop = INDEX_NONE;
	};

	bool Load(const FString& Path);
	void BuildMaterials();
	void BuildStops();
	void BuildPuppets();
	UInstancedStaticMeshComponent* MakeSet(const TCHAR* Name, UMaterialInterface* Material, bool bShadow);
	UTextRenderComponent* MakeText(USceneComponent* Parent, const FString& Words, float SizeCm, const FTransform& Where, float CullCm);
	UProceduralMeshComponent* MakeMesh(const FName& Name, bool bShadow);
	UMaterialInterface* Paint(const FLinearColor& Colour, float Roughness) const;
	UMaterialInterface* Glow(const FLinearColor& Colour) const;

	/** Where bus Bus of line Line has its head now (by its own clock: late by its lag), and the timetable's speed. */
	double BusHead(int32 Line, int32 Bus, double Now, float* OutScheduleMps = nullptr) const;
	/** How far right of its path (m) a bus of the line runs at AtM: pulled in to the kerb at a stop, easing in before it
	 *  and out after. */
	double PullAt(const FLine& Line, double AtM) const;
	/** Where a bus of the line runs at AtM (m): its path, pulled in at the stops. */
	FVector Where(const FLine& Line, double AtM, FVector* OutDirection = nullptr) const;
	FBodyPose GetBodyPose(const FLine& Line, double HeadM, int32 Body) const;
	static bool IsHidden(const FLine& Line, double AtM);
	static bool InCity(const FVector& PointM, double HalfM);
	/** The stop's frame (cm, this actor's space): X the way the buses go, Y towards the pavement, origin at the pole. */
	FTransform StopFrame(const FStop& Stop) const;

	void UpdatePaces(double Now, float DeltaS, AMFOpenWorldBike* Bike, const FVector& EyeM);
	void UpdateHazards(AMFOpenWorldBike& Bike);
	void UpdatePuppets(double Now, const FVector& EyeM);
	void UpdateLettering(const FVector& EyeM);
	void Honk(int32 Line, int32 Bus, int32 Blasts, double HeadM);
	void Hit(int32 LineIndex, int32 Bus, const FBodyPose& Pose, float BodyLengthM, const FVector& LocalM, float SpeedMps, bool bFront,
		AMFOpenWorldBike& Bike);

	/** Map frame: metres (east, north, up) to this actor's centimetres (X east, Y south, Z up), and back from the world. */
	static FVector ToLocal(const FVector& M) { return FVector(M.X * 100.0, -M.Y * 100.0, M.Z * 100.0); }
	static FVector ToLocalDirection(const FVector& M) { return FVector(M.X, -M.Y, M.Z); }
	FVector ToWorld(const FVector& M) const { return GetActorTransform().TransformPosition(ToLocal(M)); }
	FVector ToWorldVector(const FVector& M) const { return GetActorTransform().TransformVector(ToLocal(M)); }
	FVector ToMetres(const FVector& World) const;

	UPROPERTY(VisibleAnywhere, Category = "Buses")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Sets;

	/** The stops' signs and the shelters' lit panels, glowing on dark cores (see MFTramNetwork: the engine's emissive
	 *  material is additive and not built for instanced meshes). */
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> SignPanels;

	/** LetteredStops x (the name on both faces, then the line numbers on both faces). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> Letters;

	/** The rigid puppets' bodies, then the articulated ones' (front, rear). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> Bodies;

	/** Per puppet: the destination, then the line number, on its front. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> Headsigns;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Horns;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMFBusHornWave>> HornWaves;

	/** Shell, dark parts, windows, windscreen, destination panel, white and red lamps, wheels' hubs. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> BusMaterials;

	/** Per line: the band along the bodies, and the glowing square behind its number. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> LineBands;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> LineSquares;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Cube;

	TArray<FLine> Lines;
	TArray<FStop> Stops;
	TArray<FPuppet> Puppets;
	TArray<FActive> Active;
	TArray<FHornSlot> HornSlots;
	int32 NextHorn = 0;
	TArray<FLetterSlot> LetterSlots;
	float LetterCheckS = 0.f;
	/** Rigid, articulated front and articulated rear bodies (cm, in the body's frame), section by section. */
	TArray<FProcMeshSection> BodyMeshes[3];
	/** After a knock-down the bike is left alone this long. */
	float ImmuneS = 0.f;
	/** The street traffic (AMFGrenobleTraffic), looked for every 2 s until found, and the cars and motorbikes it shows
	 *  round the buses this frame: points in metres and directions in the map frame. */
	TWeakObjectPtr<AActor> Traffic;
	double TrafficSearchS = 0.0;
	TArray<FMFStreetBody> TrafficBodies;
	bool bQA = false;
	float QALogS = 0.f;
	int32 HonksLogged = 0;
	/** QA "hit": the bike is put in the lane at this time. */
	double QAWarpAtS = -1.0;
	FTransform QAWarpTo;
};
