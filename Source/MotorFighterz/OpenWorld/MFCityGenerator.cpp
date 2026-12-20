// MotorFighterz — procedural city for the open world (first prototype).

#include "MFCityGenerator.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace MFCity
{
	// Basic shapes are 1 m across at scale 1, so every size below is in metres.
	const FLinearColor Asphalt(0.03f, 0.03f, 0.033f);
	const FLinearColor Pavement(0.22f, 0.22f, 0.21f);
	const FLinearColor Lawn(0.06f, 0.12f, 0.04f);
	const FLinearColor FacadeTones[] = {
		FLinearColor(0.45f, 0.40f, 0.34f), // sand
		FLinearColor(0.30f, 0.30f, 0.32f), // concrete
		FLinearColor(0.42f, 0.22f, 0.15f), // brick
		FLinearColor(0.15f, 0.17f, 0.20f), // dark cladding
		FLinearColor(0.55f, 0.52f, 0.47f), // light stone
	};
	const FLinearColor Glass(0.02f, 0.03f, 0.045f);
	const FLinearColor Roof(0.12f, 0.12f, 0.12f);
	const FLinearColor Paint(0.80f, 0.80f, 0.75f);
	const FLinearColor Steel(0.20f, 0.20f, 0.22f);
	const FLinearColor LampGlow(0.90f, 0.85f, 0.60f);
	const FLinearColor Bark(0.10f, 0.06f, 0.03f);
	const FLinearColor Leaves(0.05f, 0.14f, 0.04f);
	const FLinearColor Concrete(0.30f, 0.30f, 0.28f);

	constexpr float FloorHeightM = 3.4f;
	constexpr float LotMarginM = 2.5f;
	constexpr float LightSpacingM = 24.f;

	void PaintPart(UStaticMeshComponent* Part, const FLinearColor& Color, float Roughness)
	{
		// Start from BasicShapeMaterial every time: saved or duplicated instances may carry stale MIDs.
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (Part && Base)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Part);
			Mid->SetVectorParameterValue(TEXT("Color"), Color);
			Mid->SetScalarParameterValue(TEXT("Roughness"), Roughness);
			Part->SetMaterial(0, Mid);
		}
	}
}

AMFCityGenerator::AMFCityGenerator()
{
	// Only ticks for the dusk cycle, and only once ApplyNossenLook has enabled it.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickInterval = 0.1f;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// Same fixed exposure as the drag strip: auto exposure washes out every dark colour.
	Exposure = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Exposure"));
	Exposure->SetupAttachment(Root);
	Exposure->bUnbound = true;
	Exposure->Settings.bOverride_AutoExposureMethod = true;
	Exposure->Settings.AutoExposureMethod = AEM_Manual;
	Exposure->Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Exposure->Settings.AutoExposureApplyPhysicalCameraExposure = false;
	Exposure->Settings.bOverride_AutoExposureBias = true;

	Ground = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ground"));
	Ground->SetupAttachment(Root);
	Ground->SetStaticMesh(PlaneMesh.Object);
	Ground->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);

	auto MakeSet = [this](const TCHAR* Name, UStaticMesh* Mesh, bool bBlocks)
	{
		UInstancedStaticMeshComponent* Set = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Set->SetupAttachment(Root);
		Set->SetStaticMesh(Mesh);
		if (bBlocks)
		{
			Set->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		}
		else
		{
			Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Set->SetCastShadow(false);
		}
		return Set;
	};

	Sidewalks = MakeSet(TEXT("Sidewalks"), CubeMesh.Object, false);
	Grass = MakeSet(TEXT("Grass"), CubeMesh.Object, false);
	for (int32 Index = 0; Index < FacadeColours; ++Index)
	{
		Facades.Add(MakeSet(*FString::Printf(TEXT("Facade%d"), Index), CubeMesh.Object, true));
		Facades.Last()->SetCastShadow(true);
	}
	Windows = MakeSet(TEXT("Windows"), CubeMesh.Object, false);
	Roofs = MakeSet(TEXT("Roofs"), CubeMesh.Object, false);
	Roofs->SetCastShadow(true);
	Markings = MakeSet(TEXT("Markings"), CubeMesh.Object, false);
	Poles = MakeSet(TEXT("Poles"), CylinderMesh.Object, true);
	Lamps = MakeSet(TEXT("Lamps"), CubeMesh.Object, false);
	Trunks = MakeSet(TEXT("Trunks"), CylinderMesh.Object, true);
	Canopies = MakeSet(TEXT("Canopies"), SphereMesh.Object, false);
	Canopies->SetCastShadow(true);
	Walls = MakeSet(TEXT("Walls"), CubeMesh.Object, true);
	Water = MakeSet(TEXT("DockWater"), CubeMesh.Object, false);
	Containers = MakeSet(TEXT("Containers"), CubeMesh.Object, true);

	// Outskirts: grass under everything, then surfaces the bike rides on top of. They answer ground
	// traces and the camera, not the bike's collision box; the bike stops at their sides itself.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> WedgeMesh(TEXT("/Game/MotorFighterz/Art/Park/SM_MF_Wedge.SM_MF_Wedge"));
	Countryside = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Countryside"));
	Countryside->SetupAttachment(Root);
	Countryside->SetStaticMesh(PlaneMesh.Object);
	Countryside->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	const auto MakeRideable = [this](UPrimitiveComponent* Part)
	{
		Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Part->SetCollisionObjectType(ECC_WorldStatic);
		Part->SetCollisionResponseToAllChannels(ECR_Ignore);
		Part->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Part->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		Part->ComponentTags.Add(RideableTag());
	};
	const auto MakeSurface = [this, &MakeRideable](const TCHAR* Name, UStaticMesh* Mesh, bool bShadow)
	{
		UInstancedStaticMeshComponent* Set = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Set->SetupAttachment(Root);
		Set->SetStaticMesh(Mesh);
		MakeRideable(Set);
		Set->SetCastShadow(bShadow);
		return Set;
	};
	Highway = MakeSurface(TEXT("Highway"), CubeMesh.Object, false);
	Ramps = MakeSurface(TEXT("Ramps"), WedgeMesh.Object, true);
	Decks = MakeSurface(TEXT("Decks"), CubeMesh.Object, true);
	ParkPads = MakeSurface(TEXT("ParkPads"), CubeMesh.Object, false);
	Sand = MakeSurface(TEXT("Sand"), CubeMesh.Object, false);
	SandSlopes = MakeSurface(TEXT("SandSlopes"), WedgeMesh.Object, false);
	SeaFloor = MakeSurface(TEXT("SeaFloor"), CubeMesh.Object, false);
	Piers = MakeSurface(TEXT("Piers"), CubeMesh.Object, true);
	Rails = MakeSet(TEXT("Rails"), CubeMesh.Object, true);
	Terrain = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Terrain"));
	Terrain->SetupAttachment(Root);
	Terrain->bUseAsyncCooking = true;
	MakeRideable(Terrain);
	Terrain->SetCastShadow(true);
}

void AMFCityGenerator::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Build();
	PaintAll();
}

void AMFCityGenerator::BeginPlay()
{
	Super::BeginPlay();
	EnsureExpandedLayout();
	// Saved maps carry their old instances: rebuild so the reserved workshop lot exists in PIE too.
	Build();
	// Dynamic materials made in the editor do not survive into PIE copies: paint again.
	PaintAll();
}

void AMFCityGenerator::Regenerate()
{
	TerrainHash = 0; // rebuild the hills too
	Build();
	PaintAll();
}

void AMFCityGenerator::EnsureExpandedLayout()
{
	if (BlocksX == 6 && BlocksY == 6)
	{
		BlocksX = 10;
		BlocksY = 10;
		Regenerate();
	}
}

int32 AMFCityGenerator::DistrictForBlock(int32 X, int32 Y) const
{
	if (Y >= FMath::Max(1, BlocksY - 2)) return 4; // docks and water basins
	if (X >= FMath::Max(1, BlocksX * 7 / 10)) return 3; // low industrial sheds
	if (X < FMath::Max(1, BlocksX * 3 / 10) && Y >= 3) return 1; // gardens
	if (Y < 2) return 0; // workshops and low-rise homes
	return 2; // downtown
}

FString AMFCityGenerator::GetDistrictNameAt(const FVector& WorldLocation) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(WorldLocation) / 100.f;
	if (bOuterZones && (Local.X < -10.f || Local.Y < -10.f || Local.X > SpanM() + 10.f || Local.Y > SpanYM() + 10.f))
	{
		TArray<FVector2D> Ring;
		GetRingRoadM(Ring);
		const FVector2D P(Local.X, Local.Y);
		for (int32 Index = 0; Index < Ring.Num(); ++Index)
		{
			const FVector2D A = Ring[Index];
			const FVector2D AB = Ring[(Index + 1) % Ring.Num()] - A;
			const float T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / FMath::Max(AB.SizeSquared(), 1.f), 0.f, 1.f);
			if (FVector2D::Distance(P, A + AB * T) < RingRoadWidthM * 0.5f + 3.f)
			{
				return TEXT("PÉRIPHÉRIQUE");
			}
		}
		if (Local.Y > SpanYM()) return Local.X > SpanM() * 0.55f ? TEXT("LE PORT") : TEXT("LA PLAGE");
		if (Local.Y < 0.f || Local.X < 0.f) return TEXT("LES COLLINES");
		return TEXT("STUNT PARK");
	}
	const int32 X = FMath::Clamp(FMath::FloorToInt(Local.X / Pitch()), 0, BlocksX - 1);
	const int32 Y = FMath::Clamp(FMath::FloorToInt(Local.Y / Pitch()), 0, BlocksY - 1);
	static const TCHAR* Names[] = { TEXT("ATELIERS"), TEXT("LES JARDINS"), TEXT("CENTRE"), TEXT("INDUSTRIE"), TEXT("LES DOCKS") };
	return Names[DistrictForBlock(X, Y)];
}

void AMFCityGenerator::PaintAll()
{
	using namespace MFCity;
	Exposure->Settings.AutoExposureBias = ExposureBias;
	PaintPart(Ground, Asphalt, 0.9f);
	PaintPart(Sidewalks, Pavement, 0.9f);
	PaintPart(Grass, Lawn, 0.95f);
	for (int32 Index = 0; Index < Facades.Num(); ++Index)
	{
		PaintPart(Facades[Index], FacadeTones[Index % static_cast<int32>(UE_ARRAY_COUNT(FacadeTones))], 0.8f);
	}
	PaintPart(Windows, Glass, 0.08f);
	PaintPart(Roofs, Roof, 0.85f);
	PaintPart(Markings, Paint, 0.6f);
	PaintPart(Poles, Steel, 0.4f);
	PaintPart(Lamps, LampGlow, 0.3f);
	PaintPart(Trunks, Bark, 0.9f);
	PaintPart(Canopies, Leaves, 0.9f);
	PaintPart(Walls, Concrete, 0.9f);
	PaintPart(Water, FLinearColor(0.015f, 0.17f, 0.24f), 0.14f);
	PaintPart(Containers, FLinearColor(0.64f, 0.20f, 0.055f), 0.65f);

	// Outskirts.
	const FLinearColor Meadow(0.075f, 0.14f, 0.045f);
	const FLinearColor SandTone(0.62f, 0.52f, 0.34f);
	PaintPart(Countryside, Meadow, 0.95f);
	PaintPart(Highway, FLinearColor(0.045f, 0.045f, 0.05f), 0.85f);
	PaintPart(Ramps, FLinearColor(0.85f, 0.42f, 0.05f), 0.6f);
	PaintPart(Decks, FLinearColor(0.34f, 0.34f, 0.37f), 0.8f);
	PaintPart(ParkPads, FLinearColor(0.30f, 0.30f, 0.28f), 0.9f);
	PaintPart(Sand, SandTone, 0.95f);
	PaintPart(SandSlopes, SandTone, 0.95f);
	PaintPart(SeaFloor, FLinearColor(0.22f, 0.19f, 0.12f), 0.95f);
	PaintPart(Piers, FLinearColor(0.30f, 0.19f, 0.10f), 0.85f);
	PaintPart(Rails, FLinearColor(0.55f, 0.56f, 0.58f), 0.35f);
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		// Section 0: grass on the hills; section 1: the dirt track.
		const FLinearColor Tones[] = { FLinearColor(0.085f, 0.15f, 0.05f), FLinearColor(0.26f, 0.15f, 0.07f) };
		for (int32 Section = 0; Section < 2; ++Section)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Terrain);
			Mid->SetVectorParameterValue(TEXT("Color"), Tones[Section]);
			Mid->SetScalarParameterValue(TEXT("Roughness"), 0.95f);
			Terrain->SetMaterial(Section, Mid);
		}
	}
}

void AMFCityGenerator::AddBox(UInstancedStaticMeshComponent* Target, const FVector& CentreM, const FVector& SizeM, float YawDeg)
{
	Target->AddInstance(FTransform(FRotator(0.f, YawDeg, 0.f), CentreM * 100.f, SizeM));
}

void AMFCityGenerator::Build()
{
	for (UInstancedStaticMeshComponent* Set : { Sidewalks.Get(), Grass.Get(), Windows.Get(), Roofs.Get(), Markings.Get(),
		Poles.Get(), Lamps.Get(), Trunks.Get(), Canopies.Get(), Walls.Get(), Water.Get(), Containers.Get(),
		Highway.Get(), Ramps.Get(), Decks.Get(), ParkPads.Get(), Sand.Get(), SandSlopes.Get(), SeaFloor.Get(),
		Piers.Get(), Rails.Get() })
	{
		Set->ClearInstances();
	}
	for (UInstancedStaticMeshComponent* Set : Facades)
	{
		Set->ClearInstances();
	}

	const float SpanX = BlocksX * Pitch();
	const float SpanY = BlocksY * Pitch();
	// With outskirts the asphalt stops just past the wall: grass, hills and beach take over.
	const float GroundMargin = bOuterZones ? 10.f : 100.f;
	Ground->SetRelativeLocation(FVector(SpanX * 50.f, SpanY * 50.f, 0.f));
	Ground->SetRelativeScale3D(FVector(SpanX + 2.f * GroundMargin, SpanY + 2.f * GroundMargin, 1.f));

	FRandomStream Rng(Seed);
	const FVector2D CityCentre(SpanX * 0.5f, SpanY * 0.5f);
	const float HalfDiagonal = CityCentre.Size();
	const float Inner = BlockSizeM - 2.f * SidewalkWidthM;

	for (int32 Bx = 0; Bx < BlocksX; ++Bx)
	{
		for (int32 By = 0; By < BlocksY; ++By)
		{
			// Road centrelines run along x = i * Pitch and y = j * Pitch; blocks sit between them.
			const FVector2D Corner(Bx * Pitch() + RoadWidthM * 0.5f, By * Pitch() + RoadWidthM * 0.5f);
			const FVector2D Centre = Corner + FVector2D(BlockSizeM * 0.5f);
			AddBox(Sidewalks, FVector(Centre, 0.015f), FVector(BlockSizeM, BlockSizeM, 0.03f));
			AddStreetLights(Corner);
			// These lots are occupied by the garage, parts shop and motorcycle dealership.
			if ((Bx == 0 && By == 0) || (Bx == 7 && By == 1) || (Bx == 2 && By == 2)) { continue; }
			const int32 District = DistrictForBlock(Bx, By);
			if (District == 3)
			{
				AddIndustrialBlock(Rng, Corner + FVector2D(SidewalkWidthM), Inner);
				continue;
			}
			if (District == 4)
			{
				AddDockBlock(Rng, Corner + FVector2D(SidewalkWidthM), Inner);
				continue;
			}

			if ((District == 1 && (Bx + By) % 2 == 0) || Rng.FRand() < ParkChance)
			{
				AddPark(Rng, Corner + FVector2D(SidewalkWidthM), Inner);
				continue;
			}

			// Taller towards the centre, like a downtown.
			const float Downtown = 1.f - FMath::Clamp(FVector2D::Distance(Centre, CityCentre) / HalfDiagonal, 0.f, 1.f);
			const int32 LotsX = Rng.RandRange(1, 2);
			const int32 LotsY = Rng.RandRange(1, 2);
			const FVector2D Lot(Inner / LotsX, Inner / LotsY);
			for (int32 Lx = 0; Lx < LotsX; ++Lx)
			{
				for (int32 Ly = 0; Ly < LotsY; ++Ly)
				{
					const FVector2D LotCentre = Corner + FVector2D(SidewalkWidthM) + FVector2D((Lx + 0.5f) * Lot.X, (Ly + 0.5f) * Lot.Y);
					const FVector2D Footprint(FMath::Max(8.f, Lot.X - 2.f * MFCity::LotMarginM - Rng.FRandRange(0.f, 4.f)),
						FMath::Max(8.f, Lot.Y - 2.f * MFCity::LotMarginM - Rng.FRandRange(0.f, 4.f)));
					float Height = FMath::Max(MinBuildingHeightM,
						FMath::Lerp(MinBuildingHeightM, MaxBuildingHeightM, FMath::Pow(Downtown, 1.6f)) * Rng.FRandRange(0.55f, 1.25f));
					if (District == 0 || District == 1) Height = FMath::Min(Height, Rng.FRandRange(10.f, 19.f));
					AddBuilding(Rng, LotCentre, Footprint, Height);
				}
			}
		}
	}
	AddRoadMarkings();
	AddPerimeter();
	if (bOuterZones)
	{
		BuildOutskirts(Rng);
	}
	else
	{
		Countryside->SetVisibility(false);
		Countryside->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Terrain->ClearAllMeshSections();
		TerrainHash = 0;
		TrackPoints.Reset();
		TrackHeights.Reset();
		TrackGrid.Reset();
	}
}

void AMFCityGenerator::AddIndustrialBlock(FRandomStream& Rng, const FVector2D& CornerM, float SizeM)
{
	// Wide, low sheds and orange loading containers make this district recognisable at road level.
	for (int32 Shed = 0; Shed < 2; ++Shed)
	{
		const FVector2D Centre = CornerM + FVector2D(SizeM * 0.5f, SizeM * (0.27f + Shed * 0.46f));
		const float Height = Rng.FRandRange(7.f, 12.f);
		AddBox(Facades[3], FVector(Centre, Height * 0.5f), FVector(SizeM * 0.72f, SizeM * 0.32f, Height));
		AddBox(Roofs, FVector(Centre, Height + 0.2f), FVector(SizeM * 0.75f, SizeM * 0.35f, 0.4f));
		for (int32 Door = 0; Door < 3; ++Door)
		{
			AddBox(Windows, FVector(Centre.X + (Door - 1) * 10.f, Centre.Y - SizeM * 0.161f, 2.2f), FVector(5.f, 0.15f, 4.2f));
		}
	}
	for (int32 Box = 0; Box < 3; ++Box)
	{
		AddBox(Containers, FVector(CornerM.X + 4.f, CornerM.Y + 10.f + Box * 15.f, 1.3f), FVector(3.f, 9.f, 2.6f));
	}
}

void AMFCityGenerator::AddDockBlock(FRandomStream& Rng, const FVector2D& CornerM, float SizeM)
{
	const FVector2D Basin = CornerM + FVector2D(SizeM * 0.5f, SizeM * 0.62f);
	const FVector2D BasinSize(SizeM * 0.72f, SizeM * 0.52f);
	AddBox(Water, FVector(Basin, 0.08f), FVector(BasinSize, 0.08f));
	// Low barriers keep the decorative water separate from the rideable road network.
	for (float Side : { -1.f, 1.f })
	{
		AddBox(Walls, FVector(Basin.X + Side * BasinSize.X * 0.5f, Basin.Y, 0.4f), FVector(0.5f, BasinSize.Y, 0.8f));
		AddBox(Walls, FVector(Basin.X, Basin.Y + Side * BasinSize.Y * 0.5f, 0.4f), FVector(BasinSize.X, 0.5f, 0.8f));
	}
	for (int32 Box = 0; Box < 4; ++Box)
	{
		const FVector2D Pos = CornerM + FVector2D(9.f + Box * 12.f, SizeM * 0.18f);
		AddBox(Containers, FVector(Pos, 1.3f), FVector(9.f, 3.f, 2.6f));
		if (Box % 2 == 0) AddBox(Containers, FVector(Pos, 3.9f), FVector(9.f, 3.f, 2.6f));
	}
	// A tall gantry is visible above the sheds, without placing anything across a street.
	const float CraneX = CornerM.X + SizeM * 0.86f;
	AddBox(Poles, FVector(CraneX, Basin.Y, 9.f), FVector(0.8f, 0.8f, 18.f));
	AddBox(Containers, FVector(CraneX - 8.f, Basin.Y, 18.f), FVector(20.f, 0.7f, 0.7f));
	AddBox(Poles, FVector(CraneX - 16.f, Basin.Y, 15.f), FVector(0.12f, 0.12f, 6.f));
}

void AMFCityGenerator::AddBuilding(FRandomStream& Rng, const FVector2D& CentreM, const FVector2D& SizeM, float HeightM)
{
	using namespace MFCity;
	AddBox(Facades[Rng.RandRange(0, Facades.Num() - 1)], FVector(CentreM, HeightM * 0.5f), FVector(SizeM, HeightM));

	// Shop front, then one glazed band per floor wrapping the four facades.
	AddBox(Windows, FVector(CentreM, 1.6f), FVector(SizeM + FVector2D(0.12f), 2.2f));
	for (float Z = 3.2f + FloorHeightM; Z < HeightM - 1.5f; Z += FloorHeightM)
	{
		AddBox(Windows, FVector(CentreM, Z), FVector(SizeM + FVector2D(0.12f), 1.3f));
	}

	AddBox(Roofs, FVector(CentreM, HeightM + 0.2f), FVector(SizeM + FVector2D(0.4f), 0.4f));
	if (Rng.FRand() < 0.5f)
	{
		const FVector2D Offset(Rng.FRandRange(-0.25f, 0.25f) * SizeM.X, Rng.FRandRange(-0.25f, 0.25f) * SizeM.Y);
		AddBox(Roofs, FVector(CentreM + Offset, HeightM + 1.4f), FVector(3.f, 3.f, 2.f)); // plant room
	}
}

void AMFCityGenerator::AddPark(FRandomStream& Rng, const FVector2D& CornerM, float SizeM)
{
	AddBox(Grass, FVector(CornerM + FVector2D(SizeM * 0.5f), 0.04f), FVector(SizeM, SizeM, 0.04f));
	const int32 Trees = Rng.RandRange(8, 14);
	for (int32 Index = 0; Index < Trees; ++Index)
	{
		const FVector2D Spot = CornerM + FVector2D(Rng.FRandRange(4.f, SizeM - 4.f), Rng.FRandRange(4.f, SizeM - 4.f));
		const float Crown = Rng.FRandRange(3.5f, 5.5f);
		AddBox(Trunks, FVector(Spot, 1.5f), FVector(0.35f, 0.35f, 3.f));
		AddBox(Canopies, FVector(Spot, 3.f + Crown * 0.4f), FVector(Crown, Crown, Crown * 0.85f));
	}
}

void AMFCityGenerator::AddStreetLights(const FVector2D& CornerM)
{
	// Poles along the four kerbs of the block, heads leaning over the road.
	const float Inset = 0.8f;
	for (float Along = 6.f; Along < BlockSizeM - 5.f; Along += MFCity::LightSpacingM)
	{
		const FVector2D Spots[] = {
			{ CornerM.X + Along, CornerM.Y + Inset }, { CornerM.X + Along, CornerM.Y + BlockSizeM - Inset },
			{ CornerM.X + Inset, CornerM.Y + Along }, { CornerM.X + BlockSizeM - Inset, CornerM.Y + Along },
		};
		const FVector2D Outward[] = { { 0.f, -1.f }, { 0.f, 1.f }, { -1.f, 0.f }, { 1.f, 0.f } };
		for (int32 Side = 0; Side < 4; ++Side)
		{
			AddBox(Poles, FVector(Spots[Side], 3.5f), FVector(0.18f, 0.18f, 7.f));
			const FVector2D Head = Spots[Side] + Outward[Side] * 0.7f;
			AddBox(Lamps, FVector(Head, 7.f), Outward[Side].X != 0.f ? FVector(1.2f, 0.35f, 0.2f) : FVector(0.35f, 1.2f, 0.2f));
		}
	}
}

void AMFCityGenerator::AddRoadMarkings()
{
	// Centre dashes, 3 m on / 6 m off, stopping short of every junction.
	const float Dash = 3.f;
	const float Gap = 6.f;
	const float Clear = RoadWidthM * 0.5f + 2.f;
	for (int32 Line = 0; Line <= BlocksX; ++Line)
	{
		for (int32 Block = 0; Block < BlocksY; ++Block)
		{
			for (float Y = Block * Pitch() + Clear; Y + Dash < (Block + 1) * Pitch() - Clear; Y += Dash + Gap)
			{
				AddBox(Markings, FVector(Line * Pitch(), Y + Dash * 0.5f, 0.01f), FVector(0.15f, Dash, 0.01f));
			}
		}
	}
	for (int32 Line = 0; Line <= BlocksY; ++Line)
	{
		for (int32 Block = 0; Block < BlocksX; ++Block)
		{
			for (float X = Block * Pitch() + Clear; X + Dash < (Block + 1) * Pitch() - Clear; X += Dash + Gap)
			{
				AddBox(Markings, FVector(X + Dash * 0.5f, Line * Pitch(), 0.01f), FVector(Dash, 0.15f, 0.01f));
			}
		}
	}
}

void AMFCityGenerator::AddPerimeter()
{
	const float SpanX = BlocksX * Pitch();
	const float SpanY = BlocksY * Pitch();
	const float Edge = RoadWidthM * 0.5f + 1.f;
	const float Height = 3.f;
	// With outskirts, each side opens on its middle road: the gates lead to the ring road.
	const float Gap = bOuterZones ? RoadWidthM + 6.f : 0.f;
	const float GateX = Pitch() * (BlocksX / 2);
	const float GateY = Pitch() * (BlocksY / 2);
	const auto Wall = [this, Gap, Height](bool bAlongX, float Fixed, float From, float To, float GateAt)
	{
		const auto Piece = [&](float A, float B)
		{
			if (B - A < 0.5f) return;
			const float Mid = (A + B) * 0.5f;
			AddBox(Walls, bAlongX ? FVector(Mid, Fixed, Height * 0.5f) : FVector(Fixed, Mid, Height * 0.5f),
				bAlongX ? FVector(B - A, 1.f, Height) : FVector(1.f, B - A, Height));
		};
		if (Gap <= 0.f)
		{
			Piece(From, To);
			return;
		}
		Piece(From, GateAt - Gap * 0.5f);
		Piece(GateAt + Gap * 0.5f, To);
	};
	Wall(false, -Edge, -Edge, SpanY + Edge, GateY);
	Wall(false, SpanX + Edge, -Edge, SpanY + Edge, GateY);
	Wall(true, -Edge, -Edge, SpanX + Edge, GateX);
	Wall(true, SpanY + Edge, -Edge, SpanX + Edge, GateX);
}

FTransform AMFCityGenerator::GetSpawnTransform() const
{
	// On the road x = Pitch, halfway along the first block, facing +Y. Facing +Y the right-hand
	// lane lies towards -X.
	const FVector LocalCm(Pitch() * 100.f - RoadWidthM * 25.f, Pitch() * 50.f, 0.f);
	return FTransform(FRotator(0.f, 90.f, 0.f), LocalCm) * GetActorTransform();
}
