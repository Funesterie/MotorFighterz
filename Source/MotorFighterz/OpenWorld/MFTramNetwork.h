// MotorFighterz — the trams of Grenoble: lines A to E on their real tracks, their platforms, and the trams that run them,
// ring their bell at a bike in their way and never brake for it.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HAL/ThreadSafeCounter.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "MFTramNetwork.generated.h"

class AMFGrenobleMap;
class AMFOpenWorldBike;
class UAudioComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class USpotLightComponent;
class UStaticMesh;
class UTextRenderComponent;

/** A line on the map measured along its length: metres east, north and up from place Victor-Hugo. A tram line's path is
 *  a loop (out, then back), so distances wrap round it. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTramPath
{
	TArray<FVector> Points;
	/** How far along the line each point is (m). */
	TArray<double> AlongM;

	void Build(TArray<FVector> InPoints);
	double GetLengthM() const { return AlongM.IsEmpty() ? 0.0 : AlongM.Last(); }
	/** A distance brought into the loop: [0, length). */
	double Wrap(double DistanceM) const;
	/** The point this far along (wrapped), and the direction of travel there (flat, unit). */
	FVector Sample(double DistanceM, FVector* OutDirection = nullptr) const;
};

/** Something a tram does on its loop: stop with its head here and wait. At a terminus it then comes back the other way,
 *  its tail now its head: JumpM (its own length) further along the loop. */
struct FMFTramHalt
{
	double AtM = 0.0;
	float WaitS = 0.f;
	float JumpM = 0.f;
	FString Name;
};

/** A line's timetable: from halt to halt the trams speed up, cruise and brake, then wait, round and round the loop. The
 *  same model as Tools/Grenoble/build_grenoble_tram.py, which counts the trams from it. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTramTimetable
{
	float TopMps = 13.9f;
	float AccelMps2 = 1.1f;
	float BrakeMps2 = 1.2f;

	/** Time to drive this far, from a standstill to a standstill. */
	float DriveS(double GapM) const;
	/** How far a tram has gone TimeS after leaving a halt GapM before the next one, and how fast it goes then. */
	double DrivenM(double GapM, double TimeS, float* OutSpeedMps = nullptr) const;
	/** As many trams as keep this interval between them over the loop, one at least. */
	static int32 TramsFor(double LoopS, double HeadwayS);

	/** Lays the loop out, the halts in order; false without any. The loop starts as the last halt leaves the head. */
	bool Build(double LoopM, TArray<FMFTramHalt> Halts);
	double GetLoopS() const { return LoopS; }
	double GetLoopM() const { return LoopM; }
	/** Where a tram's head is (m along the loop) this far into its loop (any time: it wraps), how fast it goes, and the
	 *  halt it drives to or waits at. */
	double HeadAt(double TimeS, float* OutSpeedMps = nullptr, int32* OutHalt = nullptr) const;
	/** The time into the loop at which a head reaches this halt. */
	double ArrivalS(int32 Halt) const;
	int32 GetHaltCount() const { return Legs.Num(); }
	const FMFTramHalt& GetHalt(int32 Index) const { return Legs[Index].Halt; }

private:
	struct FLeg
	{
		double StartS = 0.0;
		double FromM = 0.0;
		double GapM = 0.0;
		float DriveS = 0.f;
		FMFTramHalt Halt;
	};
	double WrapM(double DistanceM) const;

	TArray<FLeg> Legs;
	double LoopM = 0.0;
	double LoopS = 0.0;
};

/** A Grenoble Citadis, five bodies long, laid out from its head back. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTramConsist
{
	static constexpr int32 BodyCount = 5;
	static constexpr float BodyM = 8.2f;
	static constexpr float GapM = 0.5f;
	static constexpr float LengthM = BodyCount * BodyM + (BodyCount - 1) * GapM;
	static constexpr float WidthM = 2.4f;
	/** Body Index (0 at the head) runs from this far behind the head... */
	static float FrontOf(int32 Index) { return Index * (BodyM + GapM); }
	/** ...to this far. */
	static float BackOf(int32 Index) { return FrontOf(Index) + BodyM; }
};

/** What a tram does about a bike: the bell, and the bumper. No UObject: unit-tested. */
struct MOTORFIGHTERZ_API FMFTramHazard
{
	/** The bell rings for a bike up to this far ahead of a moving tram's head, plus 1.5 s at its speed... */
	static constexpr float BellAheadM = 40.f;
	/** ...this close to the track's axis. */
	static constexpr float BellHalfWidthM = 2.4f;
	/** A body hits the bike when the bike's centre comes this close to it: the bike's own half length and half width. */
	static constexpr float ReachAlongM = 0.8f;
	static constexpr float ReachAcrossM = 0.34f;

	/** The bike (metres, like the head) is in the moving tram's way, close enough for the bell. */
	static bool InBellCorridor(const FVector& HeadM, const FVector& DirectionM, const FVector& BikeM, float SpeedMps);
	/** The bike, in a body's own frame (metres: X along the track from the body's middle, Y across, Z up from the rails),
	 *  touches the body or the gangway either side of it. */
	static bool Touches(const FVector& LocalM);
};

/** The tram's gong: two quick strikes, generated as they play. */
UCLASS()
class MOTORFIGHTERZ_API UMFTramBellWave : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	UMFTramBellWave(const FObjectInitializer& ObjectInitializer);

	static constexpr int32 RateHz = 22050;
	static constexpr float PitchHz = 740.f;
	/** Between two strikes, and how long one rings. */
	static constexpr float StrikeGapS = 0.24f;
	static constexpr float RingS = 1.1f;

	/** The next sound played strikes the gong this many times (game thread, before Play). */
	void Strike(int32 Count) { Requested.Set(Count); }
	/** How long Count strikes ring, to the end of the last one. */
	static float LengthS(int32 Count) { return StrikeGapS * FMath::Max(Count - 1, 0) + RingS; }

	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

private:
	FThreadSafeCounter Requested;
	/** Audio render thread only. */
	double TimeS = 100.0;
	int32 Strikes = 0;
};

/** A tram as the radar shows it. */
struct FMFTramView
{
	FVector HeadWorld = FVector::ZeroVector;
	FVector TailWorld = FVector::ZeroVector;
	FLinearColor Color = FLinearColor::White;
	FString Ref;
};

/** What the other vehicles of the street see of a tram, a bus or a car: a point on its axis, every few metres from its
 *  front to its back, the way it goes there, how far its side is from it, and how fast it goes. */
struct FMFStreetBody
{
	enum class EKind : uint8 { Tram, Bus, Car, Moto };

	FVector PointWorld = FVector::ZeroVector;
	/** Flat, unit. */
	FVector DirectionWorld = FVector::ForwardVector;
	float HalfWidthM = 1.f;
	float SpeedMps = 0.f;
	EKind Kind = EKind::Car;
};

/**
 * The five tram lines of Grenoble (A to E), from Tools/Grenoble/build_grenoble_tram.py: the tracks and stops of
 * OpenStreetMap (via Overture Maps), each line's loop out and back with its stops, terminus turn-backs, tunnels and level
 * crossings. This actor lays the rails in the streets, puts up a platform with its shelter and sign at every stop, and runs
 * the trams on a timetable: as many per line as keep its real interval, all the time. The trams within ShowRangeM of the
 * camera are drawn. A tram rings its bell at a bike in its way and at the level crossings near it, and never brakes: one
 * that hits the bike knocks it over. Standing at a stop, it is a wall.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFTramNetwork : public AActor
{
	GENERATED_BODY()

public:
	AMFTramNetwork();

	virtual void Tick(float DeltaSeconds) override;

	/** Reads the network and builds it on the map. False (with the reason in the log) when the file is missing or
	 *  damaged: the city is ridden without trams then. */
	bool Setup(AMFGrenobleMap& Map);

	/** Relative to the project's Content folder: Tools/Grenoble/build_grenoble_tram.py writes it. */
	UPROPERTY(EditAnywhere, Category = "Trams")
	FString NetworkFile = TEXT("NossenData/Grenoble/grenoble_tram.json");

	/** Trams closer to the camera than this (m) are drawn, as many as the pool holds. */
	static constexpr float ShowRangeM = 700.f;
	static constexpr int32 PoolSize = 16;

	int32 GetLineCount() const { return Lines.Num(); }
	int32 GetTramCount() const;
	/** The tracks as the radar draws them: world polylines. */
	const TArray<TArray<FVector>>& GetRadarTracks() const { return RadarTracks; }
	/** The trams out of the tunnels within RangeM of this point. */
	void GetTramViews(const FVector& NearWorld, float RangeM, TArray<FMFTramView>& Out) const;
	/** The same trams as the street traffic sees them: points every 3 m along them (added to Out). */
	void GetStreetBodies(const FVector& NearWorld, float RangeM, TArray<FMFStreetBody>& Out) const;

	/** QA (-GrenobleTramQA): the bike waits on a line A platform near it and a tram pulls in 12 s later, filmed from the
	 *  end of the platform ("view": from the rider's camera; "aerial": from above it; "sign": the stop's sign from across
	 *  the track). "hit": the bike stands on the
	 *  track in front of a tram at full speed, which reaches it 8.5 s later, filmed from the side. */
	void StartQA(const FString& Mode);

protected:
	virtual void BeginPlay() override;

private:
	struct FLine
	{
		FString Ref;
		FLinearColor Color = FLinearColor::White;
		/** Where the outbound run starts [0] and ends [1]: the headsign reads [1] on the way out, [0] on the way back. */
		FString Termini[2];
		double SplitM = 0.0;
		double HeadwayS = 300.0;
		FMFTramPath Path;
		FMFTramTimetable Timetable;
		/** Tunnels, from and to (m along the loop): the trams are not drawn there. */
		TArray<FVector2D> Hidden;
		/** The level crossings (m along the loop), in order. */
		TArray<double> Crossings;
		int32 TramCount = 1;
		/** Added to the clock for this line: spreads the lines apart; QA sets it. */
		double ClockOffsetS = 0.0;
		/** Per tram: the bell's rest before it rings again for a bike, and for a crossing. */
		TArray<float> BellRestS;
		TArray<float> CrossingRestS;
	};

	struct FStation
	{
		FString Name;
		FString Lines;
		FVector CentreM = FVector::ZeroVector;
		FVector2D Direction = FVector2D(1.0, 0.0);
		FVector2D Out = FVector2D(0.0, 1.0);
		double LengthM = 45.0;
	};

	/** Where one body of a tram is: its middle and its axis (metres, map frame). */
	struct FBodyPose
	{
		FVector CentreM = FVector::ZeroVector;
		FVector AxisM = FVector::ForwardVector;
		bool bHidden = false;
	};

	/** A drawn tram: five bodies, the destination and line letter at each end, a headlight beam. */
	struct FPuppet
	{
		int32 Line = INDEX_NONE;
		int32 Tram = INDEX_NONE;
		int32 ShownLine = INDEX_NONE;
		int32 ShownTerminus = INDEX_NONE;
		bool bShown = false;
		bool bBodyShown[FMFTramConsist::BodyCount] = {};
	};

	/** A gong ringing out from a tram's head. */
	struct FBellSlot
	{
		int32 Line = INDEX_NONE;
		int32 Tram = INDEX_NONE;
		float LeftS = 0.f;
	};

	bool Load(const FString& Path, TArray<TArray<FVector>>& OutTracks, TArray<TArray<FVector>>& OutDecks);
	void BuildMaterials();
	void BuildRails(const TArray<TArray<FVector>>& Pieces);
	void BuildDecks(const TArray<TArray<FVector>>& Pieces);
	void BuildStations();
	void BuildPuppets();
	UInstancedStaticMeshComponent* MakeSet(const TCHAR* Name, UMaterialInterface* Material, bool bRideable, bool bShadow);
	UTextRenderComponent* MakeText(USceneComponent* Parent, const FString& Words, float SizeCm, const FTransform& Where);
	UMaterialInterface* Paint(const FLinearColor& Colour, float Roughness) const;
	UMaterialInterface* Glow(const FLinearColor& Colour) const;

	/** Where tram Tram of line Line has its head now, and how fast it goes. */
	double TramHead(int32 Line, int32 Tram, double Now, float* OutSpeedMps = nullptr) const;
	FBodyPose GetBodyPose(const FLine& Line, double HeadM, int32 Body) const;
	static bool IsHidden(const FLine& Line, double AtM);
	static bool InCity(const FVector& PointM, double HalfM);

	void UpdatePuppets(double Now, const FVector& EyeM);
	void UpdateHazards(double Now, float DeltaS, AMFOpenWorldBike& Bike);
	void Ring(int32 Line, int32 Tram, int32 Strikes, double HeadM, const TCHAR* Why);
	void Hit(const FLine& Line, int32 Tram, const FBodyPose& Pose, const FVector& LocalM, float SpeedMps, AMFOpenWorldBike& Bike);

	/** Map frame: metres (east, north, up) to this actor's centimetres (X east, Y south, Z up), and back from the world. */
	static FVector ToLocal(const FVector& M) { return FVector(M.X * 100.0, -M.Y * 100.0, M.Z * 100.0); }
	static FVector ToLocalDirection(const FVector& M) { return FVector(M.X, -M.Y, M.Z); }
	FVector ToWorld(const FVector& M) const { return GetActorTransform().TransformPosition(ToLocal(M)); }
	FVector ToWorldVector(const FVector& M) const { return GetActorTransform().TransformVector(ToLocal(M)); }
	FVector ToMetres(const FVector& World) const;

	UPROPERTY(VisibleAnywhere, Category = "Trams")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> RailTiles;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Sets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> Signs;

	/** The stops' glowing name banners and line squares on their dark cores, a section each: generated, not instanced,
	 *  because the engine's emissive material is not built for instanced meshes (in game they would fall back to its grey
	 *  default). That material is additive, hence the opaque cores. */
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> SignPanels;

	/** PoolSize x 5 bodies. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> Bodies;

	/** Per puppet: destination at the head and at the tail, then the line letter at each. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> Headsigns;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USpotLightComponent>> Beams;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Bells;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMFTramBellWave>> BellWaves;

	/** Body paint, windows, dark parts, windscreen, destination panel, white and red lamps. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> TramMaterials;

	/** Per line: the band along the bodies, and the glowing square behind the line letter. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> LineBands;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> LineSquares;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> Cube;

	TArray<FLine> Lines;
	TArray<FStation> Stations;
	TArray<FPuppet> Puppets;
	TArray<FBellSlot> BellSlots;
	int32 NextBell = 0;
	TArray<TArray<FVector>> RadarTracks;
	/** Head, middle and tail bodies (cm, in the body's frame), section by section. */
	TArray<FProcMeshSection> BodyMeshes[3];
	/** After a knock-down the bike is left alone this long. */
	float ImmuneS = 0.f;
	bool bQA = false;
	float QALogS = 0.f;
	int32 RingsLogged = 0;
};
