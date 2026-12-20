// MotorFighterz — the real Grenoble, built from map data at load time.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFGrenobleMap.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;
class UInstancedStaticMeshComponent;
class UPostProcessComponent;
class UProceduralMeshComponent;
class UMaterialInterface;
class USpotLightComponent;
class UStaticMesh;

enum class EMFGrenoblePlaceKind : uint8
{
	/** A brand dealer: Team Yamaha Menduni, Moto Labo (Suzuki)... */
	Dealer,
	/** The Garage 38, at the start. */
	Garage,
	/** The parts shop. */
	Parts,
	Station,
	/** Where taxi clients wait and where they go. */
	Taxi,
	/** An imaginary sweet or tea shop in a real street: where sugar and herbal tea are delivered. */
	Delivery,
	/** An imaginary warehouse where the deliveries are loaded. */
	Supplier,
	/** The police headquarters, boulevard Maréchal-Leclerc: Opération Donut. */
	Police,
	Count
};

/**
 * A real place of Grenoble the game uses, written by Tools/Grenoble/build_grenoble_lieux.py: positions from
 * Overture Maps, set on the nearest road of the map. Metres east, north and up from place Victor-Hugo.
 */
struct FMFGrenoblePlace
{
	EMFGrenoblePlaceKind Kind = EMFGrenoblePlaceKind::Taxi;
	FString Id;
	FString Name;
	/** The make a dealer sells, or a station's brand; empty for the rest. */
	FString Brand;
	FString Address;
	/** What a delivery shop takes or a warehouse loads: "sugar", "tea" or "both". */
	FString Goods;
	/** Made up for the game (the delivery shops and warehouses), in a real street. */
	bool bFictional = false;
	/** In the lane on the place's side of the road: where a bike stops, arrives or is sent. */
	FVector RoadM = FVector::ZeroVector;
	/** Unreal yaw of the traffic in that lane: the place is on the right. */
	float RoadYawDeg = 0.f;
	/** On the pavement in front of the place, clear of the buildings: where its sign stands. */
	FVector StandM = FVector::ZeroVector;
	/** From the pavement towards the road. */
	float StandYawDeg = 0.f;
	float RoadWidthM = 8.f;
};

/**
 * Grenoble from open data: relief (Copernicus DEM GLO-30), streets, bridges, rivers and buildings
 * (OpenStreetMap contributors, ODbL, via Overture Maps). Tools/Grenoble/build_grenoble.py writes
 * Content/NossenData/Grenoble/grenoble.mfgeo; this actor reads it and builds two procedural meshes per
 * 1 km tile: the ground the bike rides on (relief, roads, roofs, plus water without collision) and the
 * walls that stop it. Origin: place Victor-Hugo. X = east, Y = south, Z = altitude above the origin.
 *
 * Street lamps share the day/night clock. All lamp heads glow citywide at night and the existing nearby
 * projector pool lights the road without creating a separate real light for every lamp.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFGrenobleMap : public AActor
{
	GENERATED_BODY()

public:
	AMFGrenobleMap();

	virtual void Tick(float DeltaSeconds) override;

	int32 GetLampCount() const { return Lamps.Num(); }
	/** Current Grenoble time, from simulation time only. Fractions represent minutes; wraps at 24. */
	float GetGameHour() const;
	float GetNightLightingStrength() const { return NightLightingStrength; }

	/** Reads the map file and builds every tile. False (with the reason in the log) if it is missing or damaged. */
	bool LoadMap();
	bool IsLoaded() const { return bLoaded; }

	/** Start of the ride: the main street nearest to place Victor-Hugo, facing along it. Collision arrives in the
	 *  background a moment after LoadMap: wait until a trace finds the road there before letting the bike go. */
	FTransform GetSpawnTransform() const;

	/** World position of a point given in metres east, north and up from place Victor-Hugo. */
	FVector ToWorld(double EastM, double NorthM, double UpM) const;
	/** The map's frame (centimetres; X east, Y south, Z up from place Victor-Hugo): the race routes live in it. */
	FTransform GetFrameTransform() const;

	/** World Z of the river surface under this location, if it is over water. */
	bool GetWaterSurfaceZ(const FVector& WorldLocation, float& OutZ) const;

	/** Own the lighting scene and start the Grenoble game clock. */
	void ApplyGrenobleLook();

	/** Reads the real places (dealers, shops, petrol stations, taxi stops) and puts up the stations' signs. After
	 *  LoadMap. False when the file is missing or empty: the city is then ridden without them. */
	bool LoadPlaces();
	const TArray<FMFGrenoblePlace>& GetPlaces() const { return Places; }
	const FMFGrenoblePlace* FindPlace(const FString& Id) const;
	/** On the road, facing the traffic: where a bike is put down at this place. */
	FTransform GetRoadTransform(const FMFGrenoblePlace& Place) const;
	/** On the pavement, facing the road (+X). */
	FTransform GetStandTransform(const FMFGrenoblePlace& Place) const;
	/** The colour a make or a petrol brand is known by: signs, markers, the radar. */
	static FLinearColor BrandColor(const FString& Brand);
	/** What its signs read: "YAMAHA", "BMW", "TotalEnergies"... */
	static FString BrandLabel(const FString& Brand);
	/** A place's colour on signs and the radar: its brand's, or pink for sugar, green for tea, amber for both,
	 *  wood for the warehouses, blue for the police. */
	static FLinearColor PlaceColor(const FMFGrenoblePlace& Place);
	/** Capitals that keep their accents: FString::ToUpper only knows ASCII ("Léa" would read "LéA"). */
	static FString Upper(const FString& Text) { return FText::FromString(Text).ToUpper().ToString(); }

	/** Relative to the project's Content folder. */
	UPROPERTY(EditAnywhere, Category = "Grenoble")
	FString MapFile = TEXT("NossenData/Grenoble/grenoble.mfgeo");

	/** Relative to the project's Content folder: Tools/Grenoble/build_grenoble_lieux.py writes it. */
	UPROPERTY(EditAnywhere, Category = "Grenoble")
	FString PlacesFile = TEXT("NossenData/Grenoble/grenoble_lieux.json");

	/** Lifts the whole valley: the bike treats anything under Z = -0.8 m as the sea, and parts of
	 *  Grenoble lie lower than place Victor-Hugo. */
	UPROPERTY(EditAnywhere, Category = "Grenoble", meta = (ClampMin = 0))
	float HeightOffsetCm = 6000.f;

	/** Turn every triangle the other way, if the faces ever show inside out. */
	UPROPERTY(EditAnywhere, Category = "Grenoble")
	bool bFlipWinding = false;

	/** Unpaused minutes for a complete in-game day. */
	UPROPERTY(EditAnywhere, Category = "Grenoble Look", meta = (ClampMin = 2, ClampMax = 180))
	float DayLengthMinutes = 24.f;

	/** The first ride opens near golden hour; not tied to local or Internet time. */
	UPROPERTY(EditAnywhere, Category = "Grenoble Look", meta = (ClampMin = 0, ClampMax = 23.99))
	float StartGameHour = 17.5f;
	/** Spot lights that light the roadway under the lamps nearest the camera. The lamp heads themselves glow
	 *  everywhere, whatever this number. */
	UPROPERTY(EditAnywhere, Category = "Grenoble Lamps", meta = (ClampMin = 0, ClampMax = 512))
	int32 LampLightCount = 96;

	/** Pole/arm mesh distance: the night lens remains visible citywide and keeps its original no-cull policy. */
	UPROPERTY(EditAnywhere, Category = "Grenoble Lamps", meta = (ClampMin = 0))
	float LampPoleDrawDistanceCm = 120000.f;

private:
	struct FWaterTriangle
	{
		FVector2f A, B, C;
		float Z = 0.f;
	};

	struct FLamp
	{
		/** Where its spot light hangs, in the valley's frame: just under the glowing head. */
		FVector LightLocal = FVector::ZeroVector;
		int32 Light = INDEX_NONE;
		uint32 Wanted = 0;
	};

	UMaterialInterface* MaterialFor(const FString& Name);
	/** Applies the verified visual overlay without changing the surveyed road geometry or collision. */
	void LoadRoadPaint();
	UProceduralMeshComponent* MakeTile(const TCHAR* Kind, const FIntPoint& Tile, bool bRideable);
	static FIntPoint WaterCellOf(const FVector2f& LocalCm);
	static FIntPoint LampCellOf(const FVector& LocalCm);
	UInstancedStaticMeshComponent* MakeLampSet(const TCHAR* Name, UStaticMesh* Mesh, const FString& Material, bool bBlocks);
	void BuildLamps(const float* Records, int32 Count);
	void UpdateLampLights();
	void UpdateDayNight();
	void UpdateCycleLights(float Strength);
	void UpdateCycleProof(float Hour, float Elevation);
	/** A price totem in front of every petrol station: a pole, a panel in the brand's colour, its name on both faces.
	 *  The delivery shops, the warehouses and the police headquarters get a hanging sign the same way. */
	void BuildStationSigns();

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	/** Holds every tile, lifted by HeightOffsetCm. */
	UPROPERTY()
	TObjectPtr<USceneComponent> Valley;

	UPROPERTY()
	TObjectPtr<UPostProcessComponent> Grading;

	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> CycleSun;

	UPROPERTY(Transient)
	TObjectPtr<ADirectionalLight> CycleMoon;

	UPROPERTY(Transient)
	TObjectPtr<ASkyLight> CycleSky;

	UPROPERTY(Transient)
	TObjectPtr<AExponentialHeightFog> CycleFog;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> LampHeadSet;

	double CycleEpochSeconds = 0.0;
	double CycleDurationSeconds = 1440.0;
	float NightLightingStrength = 0.f;
	float LastLampOutput = -1.f;
	bool bCycleReady = false;
	bool bLampHeadsLit = false;
	uint8 CycleProofDone = 0;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> TileMeshes;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInterface>> Materials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> LampSets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USpotLightComponent>> LampLights;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> StationSigns;

	TArray<FMFGrenoblePlace> Places;
	bool bPlacesRead = false;

	TArray<FLamp> Lamps;
	TMap<FIntPoint, TArray<int32>> LampsByCell;
	TArray<int32> LightLamp;
	uint32 LampPass = 0;
	bool bLampLightsReported = false;

	TMap<FIntPoint, TArray<FWaterTriangle>> WaterByCell;
	FVector SpawnLocalCm = FVector::ZeroVector;
	float SpawnYawDeg = 0.f;
	double OriginLatitude = 0.0;
	double OriginLongitude = 0.0;
	double OriginAltitudeM = 0.0;
	bool bLoaded = false;
};
