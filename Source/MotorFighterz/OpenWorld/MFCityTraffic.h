// Lightweight ambient street life. Routes use metres; rendering uses Unreal centimetres.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFCityTraffic.generated.h"

class AMFCityGenerator;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
struct FMFBikeLook;

/** A closed rectangular route, reusable by traffic and pedestrians. */
struct MOTORFIGHTERZ_API FMFCityTrafficRoute
{
	FVector2D Min = FVector2D::ZeroVector;
	FVector2D Max = FVector2D(1.f, 1.f);
	bool bReverse = false;
	float Length() const;
	void Sample(float DistanceM, FVector2D& PositionM, float& HeadingDeg) const;
};

UCLASS()
class MOTORFIGHTERZ_API AMFCityTraffic : public AActor
{
	GENERATED_BODY()
public:
	AMFCityTraffic();
	virtual void Tick(float DeltaSeconds) override;

	/** Applies the Echo night look to the existing ambient vehicle lamp geometry. */
	void EnableNossenVehicleLights();

	UFUNCTION(BlueprintPure, Category = "City|Traffic")
	void GetTrafficCounts(int32& Cars, int32& Bikes, int32& Pedestrians) const;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City|Traffic", meta = (ClampMin = "0", ClampMax = "40"))
	int32 CarCount = 24;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City|Traffic", meta = (ClampMin = "0", ClampMax = "24"))
	int32 BikeCount = 12;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "City|Traffic", meta = (ClampMin = "0", ClampMax = "80"))
	int32 PedestrianCount = 48;

protected:
	virtual void BeginPlay() override;

private:
	struct FTraveller
	{
		FMFCityTrafficRoute Route;
		float DistanceM = 0.f;
		float SpeedMps = 0.f;
		FVector2D PositionM = FVector2D::ZeroVector;
		float HeadingDeg = 0.f;
		float VisualHeadingDeg = 0.f;
		uint8 Kind = 0; // 0 car, 1 motorcycle, 2 pedestrian
		TWeakObjectPtr<USceneComponent> MotorcycleRig; // Render only; no physics or movement authority.
	};
	struct FPart
	{
		int32 Traveller = 0;
		int32 Set = 0;
		int32 Instance = 0;
		FTransform Local;
		float LegPhase = 0.f;
	};
	void BuildTraffic(const AMFCityGenerator& City);
	void AddPart(int32 Traveller, int32 Set, const FVector& OffsetM, const FVector& Scale,
		const FRotator& Rotation = FRotator::ZeroRotator, float LegPhase = 0.f);
	void AddCar(int32 Index, int32 Colour);
	void AddMotorcycle(int32 Index, int32 Colour, const FMFBikeLook* DetailedLook, int32 Variant);
	bool AddDetailedMotorcycle(int32 Index, const FMFBikeLook& Look, int32 Variant);
	void AddPedestrian(int32 Index, int32 Colour);
	void UpdateVisuals();
	bool MustYield(int32 Index, const FVector2D& PlayerPositionM, bool bHasPlayer) const;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Sets;
	// Hard references make the two one-material ISM sets available in cooked builds.
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> HeadlampMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> TailLampMaterial;
	bool bNossenVehicleLightsEnabled = false;
	TArray<FTraveller> Travellers;
	TArray<FPart> Parts;
	float RoadPitchM = 86.f;
	float ElapsedSeconds = 0.f;
};
