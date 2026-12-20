// MotorFighterz — procedural city for the open world (first prototype).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFCityGenerator.generated.h"

class UInstancedStaticMeshComponent;
class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;
class UPostProcessComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;


/**
 * A grid of city blocks rebuilt from a seed every time the actor is constructed: roads with centre
 * dashes, flush sidewalks, buildings taller towards the centre with glazed floor bands and roof caps,
 * street lights, parks with trees and a perimeter wall. Everything is instanced basic shapes painted
 * with BasicShapeMaterial, so the city costs a handful of draw calls. Buildings, poles, trunks and
 * the wall block the bike; the ground answers traces.
 *
 * Outskirts (bOuterZones, MFCityOutskirts.cpp): gates in the wall lead to a ring road around
 * everything; hills with a dirt track and its jumps to the north and west, a stunt park with
 * ramps to the east, a beach, a port with piers and the sea to the south. Ramps, decks, piers
 * and hills are "rideable": they answer the bike's ground traces but not its collision box, and
 * the bike treats their sides as walls (RideableTag).
 */
UCLASS()
class MOTORFIGHTERZ_API AMFCityGenerator : public AActor
{
	GENERATED_BODY()

public:
	AMFCityGenerator();

	/** Where a rider should start: on the right-hand lane of a road, facing along it. */
	UFUNCTION(BlueprintPure, Category = "City")
	FTransform GetSpawnTransform() const;

	UFUNCTION(CallInEditor, Category = "City")
	void Regenerate();

	/** Upgrade the shipped 6 x 6 map while preserving deliberately customised grid sizes. */
	UFUNCTION(BlueprintCallable, Category = "City")
	void EnsureExpandedLayout();

	/** Optional visual pass, applied after the procedural city has built. */
	void ApplyNossenLook();

	UFUNCTION(BlueprintPure, Category = "City")
	FString GetDistrictNameAt(const FVector& WorldLocation) const;

	/** Tag of the surfaces the bike rides on top of (ramps, decks, piers, hills); their sides stop it. */
	static FName RideableTag() { return TEXT("MFRideable"); }
	/** The whole playable area in local metres (city, outskirts, beach, a strip of sea), for maps. */
	FBox2D GetWorldBoundsM() const;
	/** Outskirt zones for the minimap, in local metres, with their colours. */
	void GetMapZones(TArray<FBox2D>& OutBoxes, TArray<FLinearColor>& OutColours) const;
	/** Ring road centre line (closed loop), local metres; empty without outskirts. */
	void GetRingRoadM(TArray<FVector2D>& OutPoints) const;
	/** Dirt track centre line in the hills (closed loop), local metres. */
	void GetDirtTrackM(TArray<FVector2D>& OutPoints) const;
	/**
	 * Flat, clear lots for the concessions outside the city, one per tier in tier order (port, stunt
	 * park, hills): X, Y = lot centre in local metres, Z = facing (yaw, degrees). Empty without outskirts.
	 */
	void GetDealerSites(TArray<FVector>& OutSites) const;
	/** Footprint of a concession lot (local metres), the same box AMFCityGarage builds on. */
	static FBox2D DealerFootprintM(const FVector& Site);

	/** Hills, stunt park, beach, port, sea and ring road around the city. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Outskirts")
	bool bOuterZones = true;
	/** Depth of the outskirts beyond the city wall to the north, west and east (metres). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Outskirts", meta = (ClampMin = "200", ClampMax = "1200"))
	float OuterZoneM = 420.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Outskirts", meta = (ClampMin = "12"))
	float RingRoadWidthM = 24.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Outskirts", meta = (ClampMin = "0", ClampMax = "80"))
	float HillHeightM = 26.f;
	/** From the south wall to the water line: coast road, beach, port quays (metres). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Outskirts", meta = (ClampMin = "100"))
	float CoastM = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	int32 Seed = 38;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "1", ClampMax = "40"))
	int32 BlocksX = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "1", ClampMax = "40"))
	int32 BlocksY = 10;

	/** Block edge, sidewalks included (metres). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "20"))
	float BlockSizeM = 72.f;

	/** Kerb to kerb (metres). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "6"))
	float RoadWidthM = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "1"))
	float SidewalkWidthM = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "0", ClampMax = "1"))
	float ParkChance = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "3"))
	float MinBuildingHeightM = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City", meta = (ClampMin = "3"))
	float MaxBuildingHeightM = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City")
	float ExposureBias = -0.8f;

	/**
	 * Minutes the sunset takes to slide into deep dusk (blue hour). 0 keeps the fixed sunset.
	 * The night never goes fully dark, and the street lamps always stay lit: they are not part of this cycle.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Nossen Look", meta = (ClampMin = "0", ClampMax = "120"))
	float DuskMinutes = 12.f;

	/** 0 = sunset, 1 = deep dusk. Set it to jump to a moment of the evening. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Nossen Look", meta = (ClampMin = "0", ClampMax = "1"))
	float DuskPhase = 0.f;

	/** Applies the sky, sun, fog and exposure for the current DuskPhase. Street lamps are untouched. */
	UFUNCTION(BlueprintCallable, Category = "Nossen Look")
	void UpdateNossenDusk();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	static constexpr int32 FacadeColours = 5;

	float Pitch() const { return BlockSizeM + RoadWidthM; }
	void Build();
	void PaintAll();
	void AddNossenStreetLighting();
	bool bNossenStreetLightingApplied = false;

	// Dusk cycle (MFCityNossenLook.cpp): what ApplyNossenLook found or spawned, and the sunset it started from.
	TWeakObjectPtr<ADirectionalLight> DuskSun;
	TWeakObjectPtr<ASkyLight> DuskSky;
	TWeakObjectPtr<AExponentialHeightFog> DuskFog;
	FRotator DuskSunSunsetRotation = FRotator::ZeroRotator;
	void AddBox(UInstancedStaticMeshComponent* Target, const FVector& CentreM, const FVector& SizeM, float YawDeg = 0.f);
	void AddBuilding(FRandomStream& Rng, const FVector2D& CentreM, const FVector2D& SizeM, float HeightM);
	void AddPark(FRandomStream& Rng, const FVector2D& CornerM, float SizeM);
	void AddStreetLights(const FVector2D& CornerM);
	void AddRoadMarkings();
	void AddPerimeter();
	int32 DistrictForBlock(int32 X, int32 Y) const;
	void AddIndustrialBlock(FRandomStream& Rng, const FVector2D& CornerM, float SizeM);
	void AddDockBlock(FRandomStream& Rng, const FVector2D& CornerM, float SizeM);

	// Outskirts (MFCityOutskirts.cpp).
	float SpanM() const { return BlocksX * Pitch(); }
	float SpanYM() const { return BlocksY * Pitch(); }
	float ShoreY() const { return SpanYM() + CoastM; }
	/** Centre line of the road leaving each wall gate, as gate -> ring road segments. */
	void GetGateRoads(TArray<TPair<FVector2D, FVector2D>>& OutRoads) const;
	void ComputeTrack();
	void BuildOutskirts(FRandomStream& Rng);
	void BuildTerrain();
	void BuildStuntPark();
	void BuildCoast(FRandomStream& Rng);
	void BuildRoads();
	/** Hill height (metres) at a point: noise, flattened near the city, roads and edges, carved for the dirt track. */
	float OutskirtHeight(const FVector2D& PointM) const;
	/** Metres from PointM to the nearest concession lot (0 inside one). */
	float DealerSiteDistance(const FVector2D& PointM) const;
	float TrackHeightAt(float DistanceM) const;
	/** Wedge (SM_MF_Wedge) rising towards YawDeg: base centre, length up the slope, width, height. */
	void AddRamp(UInstancedStaticMeshComponent* Target, const FVector2D& CentreM, float YawDeg, float LengthM, float WidthM, float HeightM, float BaseZM = 0.f);
	/** Box with its top at TopZM. */
	void AddSlab(UInstancedStaticMeshComponent* Target, const FVector2D& CentreM, const FVector2D& SizeM, float TopZM, float ThickM, float YawDeg = 0.f);
	/** Kicker, gap and landing (deck + down slope) in a line along YawDeg, starting at StartM. */
	void AddJump(const FVector2D& StartM, float YawDeg, float HeightM, float KickerM, float GapM, float LandingM, float WidthM);
	void AddRoadStrip(const FVector2D& A, const FVector2D& B, float WidthM, bool bCentreLine);

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UPostProcessComponent> Exposure;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Ground;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Sidewalks;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Grass;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Facades;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Windows;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Roofs;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Markings;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Poles;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Lamps;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Trunks;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Canopies;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Walls;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Water;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Containers;

	// Outskirts.
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Countryside;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UProceduralMeshComponent> Terrain;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Highway;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Ramps;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Decks;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> ParkPads;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Sand;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> SandSlopes;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> SeaFloor;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Piers;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Rails;

	/** Dirt track centre line and its carved height (metres), rebuilt with the outskirts. */
	TArray<FVector2D> TrackPoints;
	TArray<float> TrackHeights;
	/** Track sample indices by 20 m cell, for nearest-point queries. */
	TMap<FIntPoint, TArray<int32>> TrackGrid;
	uint32 TerrainHash = 0;
};
