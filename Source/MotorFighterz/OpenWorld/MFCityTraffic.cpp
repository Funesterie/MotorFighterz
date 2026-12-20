#include "MFCityTraffic.h"

#include "MFCityGenerator.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "MFGarageSubsystem.h"
#include "MFBikeDefinition.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace MFTraffic
{
	// Shared sets: four body colours, dark trim, glass, tyres, two lamp sets, skin and helmets.
	constexpr int32 Trim = 4, Glass = 5, Wheels = 6, Headlights = 7, Heads = 8, Helmets = 9, TailLights = 10;
	constexpr TCHAR HeadlampPath[] = TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenHeadlamp.M_NossenHeadlamp");
	constexpr TCHAR TailLampPath[] = TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenTailLamp.M_NossenTailLamp");
	const FLinearColor Colours[] = {
		{ 0.04f, 0.30f, 0.58f }, { 0.62f, 0.07f, 0.04f },
		{ 0.76f, 0.59f, 0.09f }, { 0.54f, 0.58f, 0.58f },
		{ 0.035f, 0.04f, 0.05f }, { 0.035f, 0.075f, 0.11f },
		{ 0.018f, 0.018f, 0.02f }, { 0.95f, 0.91f, 0.65f },
		{ 0.48f, 0.29f, 0.18f }, { 0.14f, 0.16f, 0.19f }, { 0.62f, 0.07f, 0.04f }
	};
}

float FMFCityTrafficRoute::Length() const
{
	return 2.f * (FMath::Max(0.f, static_cast<float>(Max.X - Min.X)) + FMath::Max(0.f, static_cast<float>(Max.Y - Min.Y)));
}

void FMFCityTrafficRoute::Sample(float DistanceM, FVector2D& PositionM, float& HeadingDeg) const
{
	const float Width = FMath::Max(0.f, static_cast<float>(Max.X - Min.X));
	const float Height = FMath::Max(0.f, static_cast<float>(Max.Y - Min.Y));
	const float Total = Length();
	if (Total < KINDA_SMALL_NUMBER)
	{
		PositionM = Min;
		HeadingDeg = 0.f;
		return;
	}
	float Along = FMath::Fmod(DistanceM, Total);
	if (Along < 0.f) Along += Total;
	if (bReverse)
	{
		if (Along < Height) { PositionM = Min + FVector2D(0.f, Along); HeadingDeg = 90.f; }
		else if (Along < Height + Width) { PositionM = FVector2D(Min.X + Along - Height, Max.Y); HeadingDeg = 0.f; }
		else if (Along < 2.f * Height + Width) { PositionM = FVector2D(Max.X, Max.Y - (Along - Height - Width)); HeadingDeg = -90.f; }
		else { PositionM = FVector2D(Max.X - (Along - 2.f * Height - Width), Min.Y); HeadingDeg = 180.f; }
		return;
	}
	if (Along < Width) { PositionM = Min + FVector2D(Along, 0.f); HeadingDeg = 0.f; }
	else if (Along < Width + Height) { PositionM = FVector2D(Max.X, Min.Y + Along - Width); HeadingDeg = 90.f; }
	else if (Along < 2.f * Width + Height) { PositionM = FVector2D(Max.X - (Along - Width - Height), Max.Y); HeadingDeg = 180.f; }
	else { PositionM = FVector2D(Min.X, Max.Y - (Along - 2.f * Width - Height)); HeadingDeg = -90.f; }
}

AMFCityTraffic::AMFCityTraffic()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 1.f / 30.f;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Headlamp(MFTraffic::HeadlampPath);
	static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> TailLamp(MFTraffic::TailLampPath);
	HeadlampMaterial = Headlamp.Get();
	TailLampMaterial = TailLamp.Get();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(MFTraffic::Colours); ++Index)
	{
		UInstancedStaticMeshComponent* Set = CreateDefaultSubobject<UInstancedStaticMeshComponent>(*FString::Printf(TEXT("TrafficSet%d"), Index));
		Set->SetupAttachment(Root);
		Set->SetMobility(EComponentMobility::Movable);
		const bool bRound = Index == MFTraffic::Heads || Index == MFTraffic::Helmets;
		Set->SetStaticMesh(Index == MFTraffic::Wheels ? Cylinder.Object : (bRound ? Sphere.Object : Cube.Object));
		if (Index == MFTraffic::Headlights || Index == MFTraffic::TailLights)
		{
			Set->SetCastShadow(false);
		}
		// Ambient actors yield visually, with no impacts, ragdolls or physics cost.
		Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Set->SetCanEverAffectNavigation(false);
		Set->SetCullDistances(40000, 60000);
		Sets.Add(Set);
	}
}

void AMFCityTraffic::BeginPlay()
{
	Super::BeginPlay();
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (Base)
	{
		for (int32 Index = 0; Index < Sets.Num(); ++Index)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
			Material->SetVectorParameterValue(TEXT("Color"), MFTraffic::Colours[Index]);
			Material->SetScalarParameterValue(TEXT("Roughness"), Index == MFTraffic::Glass ? 0.1f : 0.6f);
			Sets[Index]->SetMaterial(0, Material);
		}
	}
	if (TActorIterator<AMFCityGenerator> City(GetWorld()); City)
	{
		SetActorTransform(City->GetActorTransform());
		BuildTraffic(**City);
		UpdateVisuals();
	}
}

void AMFCityTraffic::EnableNossenVehicleLights()
{
	if (bNossenVehicleLightsEnabled || !Sets.IsValidIndex(MFTraffic::TailLights)) return;
	// The fallback also covers assets generated while the editor is already open.
	if (!HeadlampMaterial) HeadlampMaterial = LoadObject<UMaterialInterface>(nullptr, MFTraffic::HeadlampPath);
	if (!TailLampMaterial) TailLampMaterial = LoadObject<UMaterialInterface>(nullptr, MFTraffic::TailLampPath);
	if (!HeadlampMaterial || !TailLampMaterial)
	{
		UE_LOG(LogTemp, Warning, TEXT("NossenTrafficLights: missing emissive material; retaining ambient vehicle colours."));
		return;
	}
	Sets[MFTraffic::Headlights]->SetMaterial(0, HeadlampMaterial);
	Sets[MFTraffic::TailLights]->SetMaterial(0, TailLampMaterial);
	bNossenVehicleLightsEnabled = true;
	UE_LOG(LogTemp, Display, TEXT("NossenTrafficLights: enabled %d front and %d rear ambient vehicle lamps."),
		Sets[MFTraffic::Headlights]->GetInstanceCount(), Sets[MFTraffic::TailLights]->GetInstanceCount());
}

void AMFCityTraffic::GetTrafficCounts(int32& Cars, int32& Bikes, int32& Pedestrians) const
{
	Cars = Bikes = Pedestrians = 0;
	for (const FTraveller& Traveller : Travellers)
	{
		if (Traveller.Kind == 0) ++Cars;
		else if (Traveller.Kind == 1) ++Bikes;
		else ++Pedestrians;
	}
}

void AMFCityTraffic::BuildTraffic(const AMFCityGenerator& City)
{
	RoadPitchM = City.BlockSizeM + City.RoadWidthM;
	FRandomStream Random(City.Seed + 7301);
	const int32 Cars = FMath::Clamp(CarCount, 0, 40);
	const int32 Bikes = FMath::Clamp(BikeCount, 0, 24);
	const int32 People = FMath::Clamp(PedestrianCount, 0, 80);
	const int32 CountX = FMath::Max(1, City.BlocksX), CountY = FMath::Max(1, City.BlocksY);
	Travellers.Reserve(Cars + Bikes + People);
	// Use definitions only: this does not read or change the player's collection or save.
	const TArray<TObjectPtr<UMFBikeDefinition>> GarageLooks = Bikes > 0
		? UMFGarageSubsystem::MakeCollection(this) : TArray<TObjectPtr<UMFBikeDefinition>>();
	const FName VariantIds[] = { TEXT("beta-rr-80"), TEXT("mbk-stunt-38"), TEXT("booster-post04-orange"), TEXT("suzuki-rm-1991") };
	const FMFBikeLook* VariantLooks[UE_ARRAY_COUNT(VariantIds)] = {};
	for (const UMFBikeDefinition* Definition : GarageLooks)
	{
		if (!Definition) continue;
		for (int32 Variant = 0; Variant < UE_ARRAY_COUNT(VariantIds); ++Variant)
		{
			if (Definition->BikeId == VariantIds[Variant]) VariantLooks[Variant] = &Definition->Look;
		}
	}
	int32 DetailedCount = 0;
	uint32 VariantMask = 0;
	for (int32 Index = 0; Index < Cars + Bikes + People; ++Index)
	{
		FTraveller Traveller;
		Traveller.Kind = Index < Cars ? 0 : Index < Cars + Bikes ? 1 : 2;
		const bool bPedestrian = Traveller.Kind == 2;
		const int32 SpanX = bPedestrian ? 1 : Random.RandRange(FMath::Min(2, CountX), FMath::Min(4, CountX));
		const int32 SpanY = bPedestrian ? 1 : Random.RandRange(FMath::Min(2, CountY), FMath::Min(4, CountY));
		int32 Left = Random.RandRange(0, CountX - SpanX);
		int32 Bottom = Random.RandRange(0, CountY - SpanY);
		// A few travellers near the starting district keep the first ride lively.
		if (Index < 3 || (bPedestrian && Index < Cars + Bikes + 8))
		{
			Left = FMath::Min(Index % 3, CountX - SpanX);
			Bottom = FMath::Min((Index / 3) % 2, CountY - SpanY);
		}
		Traveller.Route.bReverse = Index % 2 != 0;
		float Inset = City.RoadWidthM * 0.25f;
		if (bPedestrian) Inset = City.RoadWidthM * 0.5f + City.SidewalkWidthM * 0.60f;
		else if (Traveller.Route.bReverse) Inset = -Inset;
		Traveller.Route.Min = FVector2D(Left * RoadPitchM + Inset, Bottom * RoadPitchM + Inset);
		Traveller.Route.Max = FVector2D((Left + SpanX) * RoadPitchM - Inset, (Bottom + SpanY) * RoadPitchM - Inset);
		Traveller.DistanceM = Random.FRand() * Traveller.Route.Length();
		Traveller.SpeedMps = bPedestrian ? Random.FRandRange(1.0f, 1.5f) : Random.FRandRange(8.f, Traveller.Kind == 0 ? 12.f : 13.f);
		Traveller.Route.Sample(Traveller.DistanceM, Traveller.PositionM, Traveller.HeadingDeg);
		Traveller.VisualHeadingDeg = Traveller.HeadingDeg;
		Travellers.Add(Traveller);
		if (Traveller.Kind == 0) AddCar(Index, Index % 4);
		else if (Traveller.Kind == 1)
		{
			const int32 Variant = (Index - Cars) % UE_ARRAY_COUNT(VariantIds);
			AddMotorcycle(Index, Index % 4, VariantLooks[Variant], Variant);
			if (Travellers[Index].MotorcycleRig.IsValid())
			{
				++DetailedCount;
				VariantMask |= 1u << Variant;
			}
		}
		else AddPedestrian(Index, Index % 4);
	}
	if (Bikes > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("NossenTrafficRiders: %d/%d authored bike-and-rider rigs, variant mask 0x%X."),
			DetailedCount, Bikes, VariantMask);
	}
}

void AMFCityTraffic::AddPart(int32 Traveller, int32 Set, const FVector& OffsetM, const FVector& Scale, const FRotator& Rotation, float LegPhase)
{
	FPart Part;
	Part.Traveller = Traveller;
	Part.Set = Set;
	Part.Local = FTransform(Rotation, OffsetM * 100.f, Scale);
	Part.Instance = Sets[Set]->AddInstance(Part.Local);
	Part.LegPhase = LegPhase;
	Parts.Add(Part);
}

void AMFCityTraffic::AddCar(int32 Index, int32 Colour)
{
	using namespace MFTraffic;
	AddPart(Index, Colour, FVector(0, 0, 0.75f), FVector(4.15f, 1.8f, 0.65f));
	AddPart(Index, Glass, FVector(-0.1f, 0, 1.3f), FVector(2.0f, 1.6f, 0.65f));
	AddPart(Index, Colour, FVector(-0.1f, 0, 1.64f), FVector(2.05f, 1.65f, 0.12f));
	for (float Side : { -1.f, 1.f })
	{
		AddPart(Index, Wheels, FVector(-1.3f, Side * 0.87f, 0.38f), FVector(0.75f, 0.75f, 0.25f), FRotator(0, 0, 90));
		AddPart(Index, Wheels, FVector(1.3f, Side * 0.87f, 0.38f), FVector(0.75f, 0.75f, 0.25f), FRotator(0, 0, 90));
		AddPart(Index, Headlights, FVector(2.08f, Side * 0.59f, 0.9f), FVector(0.05f, 0.42f, 0.21f));
		AddPart(Index, TailLights, FVector(-2.08f, Side * 0.59f, 0.9f), FVector(0.05f, 0.42f, 0.21f));
	}
}

bool AMFCityTraffic::AddDetailedMotorcycle(int32 Index, const FMFBikeLook& Look, int32 Variant)
{
	UStaticMesh* BodyMesh = Look.BodyMesh.LoadSynchronous();
	UStaticMesh* RearMesh = Look.RearWheelMesh.LoadSynchronous();
	UStaticMesh* FrontMesh = Look.FrontWheelMesh.LoadSynchronous();
	UStaticMesh* RiderMesh = Look.RiderMesh.LoadSynchronous();
	if (!BodyMesh || !RearMesh || !FrontMesh || !RiderMesh) return false;

	// The garage bodies are authored with the rear tyre touching x=0 on the ground.
	// Centre the wheelbase on the existing traffic path; the original lane positions do not move.
	const FVector RearOrigin(-0.5f * Look.WheelbaseCm, 0.f, 0.f);
	USceneComponent* Rig = NewObject<USceneComponent>(this);
	AddInstanceComponent(Rig);
	Rig->SetupAttachment(Root);
	Rig->SetMobility(EComponentMobility::Movable);
	Rig->RegisterComponent();
	auto AddMesh = [&](UStaticMesh* Mesh, const FVector& Position, float Scale)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
		AddInstanceComponent(Part);
		Part->SetupAttachment(Rig);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetStaticMesh(Mesh); // retain every imported material slot, helmet and clothing trim
		Part->SetRelativeLocation(Position);
		Part->SetRelativeScale3D(FVector(Scale));
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(false);
		Part->SetCullDistance(60000.f);
		Part->RegisterComponent();
	};
	AddMesh(BodyMesh, RearOrigin, 1.f);
	AddMesh(RearMesh, RearOrigin + FVector(0.f, 0.f, Look.RearWheelRadiusCm), 1.f);
	AddMesh(FrontMesh, RearOrigin + FVector(Look.WheelbaseCm, 0.f, Look.FrontWheelRadiusCm), Look.FrontWheelScale);
	AddMesh(RiderMesh, RearOrigin + Look.RiderOffset, 1.f);
	Travellers[Index].MotorcycleRig = Rig;

	// Outward exterior lens positions in authored body (rear axle) space, in cm.
	// The cross bike gets a slim auxiliary lamp below its number plate, not a headlight over the plate.
	constexpr int32 Variants = 4;
	check(Variant >= 0 && Variant < Variants);
	const FVector FrontLenses[Variants] = { {119.f, 0.f, 87.8f}, {104.f, 0.f, 70.5f}, {101.f, 0.f, 84.5f}, {130.f, 0.f, 86.f} };
	const FVector RearLenses[Variants] = { {-44.15f, 0.f, 89.2f}, {-36.4f, 0.f, 57.5f}, {-36.4f, 0.f, 60.5f}, {-50.f, 0.f, 99.0f} };
	const FVector FrontSizes[Variants] = { {0.016f, .14f, .055f}, {.016f, .068f, .030f}, {.016f, .13f, .036f}, {.020f, .10f, .030f} };
	if (Variant == 1)
	{
		for (float Side : {-1.f, 1.f})
		{
			const FVector Offset = FrontLenses[Variant] + FVector(0.f, Side * 5.3f, 0.f);
			AddPart(Index, MFTraffic::Headlights, (RearOrigin + Offset) * 0.01f, FrontSizes[Variant]);
		}
	}
	else AddPart(Index, MFTraffic::Headlights, (RearOrigin + FrontLenses[Variant]) * 0.01f, FrontSizes[Variant]);
	AddPart(Index, MFTraffic::TailLights, (RearOrigin + RearLenses[Variant]) * 0.01f, FVector(.022f, .112f, .026f));
	return true;
}

void AMFCityTraffic::AddMotorcycle(int32 Index, int32 Colour, const FMFBikeLook* DetailedLook, int32 Variant)
{
	if (DetailedLook && AddDetailedMotorcycle(Index, *DetailedLook, Variant)) return;
	using namespace MFTraffic;
	AddPart(Index, Colour, FVector(0, 0, 0.75f), FVector(1.3f, 0.4f, 0.45f));
	AddPart(Index, Trim, FVector(-0.35f, 0, 1.02f), FVector(0.7f, 0.4f, 0.13f));
	for (float Side : { -1.f, 1.f })
	{
		AddPart(Index, Wheels, FVector(Side * 0.76f, 0, 0.34f), FVector(0.68f, 0.68f, 0.18f), FRotator(0, 0, 90));
		AddPart(Index, Trim, FVector(-0.2f, Side * 0.24f, 0.89f), FVector(0.22f, 0.17f, 0.55f), FRotator(25, 0, 0));
	}
	AddPart(Index, Trim, FVector(0.66f, 0, 1.14f), FVector(0.14f, 0.7f, 0.12f));
	AddPart(Index, Headlights, FVector(0.88f, 0, 1.0f), FVector(0.09f, 0.27f, 0.24f));
	AddPart(Index, TailLights, FVector(-0.74f, 0, 1.02f), FVector(0.10f, 0.28f, 0.16f));
	AddPart(Index, Colour, FVector(-0.06f, 0, 1.37f), FVector(0.46f, 0.48f, 0.66f), FRotator(16, 0, 0));
	AddPart(Index, Helmets, FVector(0.07f, 0, 1.85f), FVector(0.36f));
}

void AMFCityTraffic::AddPedestrian(int32 Index, int32 Colour)
{
	using namespace MFTraffic;
	AddPart(Index, Colour, FVector(0, 0, 1.16f), FVector(0.31f, 0.48f, 0.66f));
	AddPart(Index, Heads, FVector(0, 0, 1.67f), FVector(0.30f, 0.28f, 0.34f));
	for (float Side : { -1.f, 1.f })
	{
		AddPart(Index, Trim, FVector(0, Side * 0.14f, 0.44f), FVector(0.17f, 0.18f, 0.8f), FRotator::ZeroRotator, Side);
		AddPart(Index, Colour, FVector(0, Side * 0.32f, 1.15f), FVector(0.14f, 0.14f, 0.58f), FRotator::ZeroRotator, -Side * 0.5f);
	}
}

bool AMFCityTraffic::MustYield(int32 Index, const FVector2D& PlayerPositionM, bool bHasPlayer) const
{
	const FTraveller& Traveller = Travellers[Index];
	const float Radians = FMath::DegreesToRadians(Traveller.HeadingDeg);
	const FVector2D Forward(FMath::Cos(Radians), FMath::Sin(Radians));
	auto IsAhead = [&](const FVector2D& Point, float Distance)
	{
		const FVector2D Offset = Point - Traveller.PositionM;
		const float Along = FVector2D::DotProduct(Offset, Forward);
		const float Side = FMath::Abs(Offset.X * Forward.Y - Offset.Y * Forward.X);
		return Along > -0.8f && Along < Distance && Side < 1.9f;
	};
	if (bHasPlayer && IsAhead(PlayerPositionM, 9.f)) return true;
	for (int32 Other = 0; Other < Travellers.Num(); ++Other)
	{
		if (Other == Index || Travellers[Other].Kind == 2) continue;
		if (FMath::Abs(FMath::FindDeltaAngleDegrees(Traveller.HeadingDeg, Travellers[Other].HeadingDeg)) < 30.f
			&& IsAhead(Travellers[Other].PositionM, 7.f)) return true;
	}
	// Alternate horizontal/vertical junction priority, with a one-second clearance phase.
	const bool bHorizontal = FMath::Abs(Forward.X) > 0.5f;
	const float Coordinate = bHorizontal ? Traveller.PositionM.X : Traveller.PositionM.Y;
	const float Direction = bHorizontal ? Forward.X : Forward.Y;
	const float NextJunction = Direction > 0.f ? (FMath::FloorToFloat(Coordinate / RoadPitchM) + 1.f) * RoadPitchM
		: (FMath::CeilToFloat(Coordinate / RoadPitchM) - 1.f) * RoadPitchM;
	const float Ahead = (NextJunction - Coordinate) * Direction;
	const float Phase = FMath::Fmod(ElapsedSeconds, 14.f);
	const bool bGreen = bHorizontal ? Phase < 6.f : Phase >= 7.f && Phase < 13.f;
	return !bGreen && Ahead > 7.5f && Ahead < 10.f;
}

void AMFCityTraffic::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Step = FMath::Min(DeltaSeconds, 0.1f);
	ElapsedSeconds += Step;
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const FVector LocalPlayer = Player ? GetActorTransform().InverseTransformPosition(Player->GetActorLocation()) / 100.f : FVector::ZeroVector;
	for (int32 Index = 0; Index < Travellers.Num(); ++Index)
	{
		FTraveller& Traveller = Travellers[Index];
		if (Traveller.Kind == 2 || !MustYield(Index, FVector2D(LocalPlayer), Player != nullptr))
		{
			Traveller.DistanceM = FMath::Fmod(Traveller.DistanceM + Traveller.SpeedMps * Step, Traveller.Route.Length());
			Traveller.Route.Sample(Traveller.DistanceM, Traveller.PositionM, Traveller.HeadingDeg);
		}
		Traveller.VisualHeadingDeg = FMath::FixedTurn(Traveller.VisualHeadingDeg, Traveller.HeadingDeg, Step * 150.f);
	}
	UpdateVisuals();
}

void AMFCityTraffic::UpdateVisuals()
{
	for (const FTraveller& Traveller : Travellers)
	{
		if (USceneComponent* Rig = Traveller.MotorcycleRig.Get())
		{
			Rig->SetRelativeLocationAndRotation(FVector(Traveller.PositionM, 0.f) * 100.f, FRotator(0, Traveller.VisualHeadingDeg, 0));
		}
	}
	for (const FPart& Part : Parts)
	{
		const FTraveller& Traveller = Travellers[Part.Traveller];
		FTransform Local = Part.Local;
		if (Part.LegPhase != 0.f)
		{
			Local.SetRotation(FRotator(FMath::Sin(Traveller.DistanceM * 5.f) * 23.f * Part.LegPhase, 0, 0).Quaternion());
		}
		const FTransform Pose(FRotator(0, Traveller.VisualHeadingDeg, 0), FVector(Traveller.PositionM, 0.f) * 100.f);
		Sets[Part.Set]->UpdateInstanceTransform(Part.Instance, Local * Pose, false, false, true);
	}
	for (UInstancedStaticMeshComponent* Set : Sets) Set->MarkRenderStateDirty();
}
