// MotorFighterz — the real Grenoble, built from map data at load time.

#include "MFGrenobleMap.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MFCityGenerator.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "MFGrenobleArchitecture.inl"
#include "MFGrenobleCitySkin.inl"
#include "MFGrenobleCycle.inl"
#include "UnrealClient.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MFGrenoble
{
	constexpr float WaterCellCm = 10000.f;
	constexpr float LampCellCm = 5000.f;
	/** Lamps further than this from the camera's focus never get a spot light. */
	constexpr float LampLightSearchCm = 40000.f;
	/** The pool follows a point this far ahead of the camera, so the street in front is lit first. */
	constexpr float LampLightLeadCm = 3500.f;
	constexpr int32 LampRecordFloats = 5;  // base x, y, z (cm), height (cm), yaw (deg)

	/** Instance transform that fits a basic shape into a box of this size, centred here and turned by Rotation. */
	FTransform FitBox(const UStaticMesh* Mesh, const FVector& Size, const FVector& Centre, const FRotator& Rotation)
	{
		const FBoxSphereBounds Bounds = Mesh->GetBounds();
		const FVector Extent = Bounds.BoxExtent.ComponentMax(FVector(0.01));
		const FVector Scale = Size / (2.0 * Extent);
		const FQuat Turn = Rotation.Quaternion();
		return FTransform(Turn, Centre - Turn.RotateVector(Bounds.Origin * Scale), Scale);
	}

	struct FGarageFacadeFoot
	{
		FVector Base;
		FVector Outward;
		double SpanCm;
		double HeightCm;
		double DistanceSquared;
	};

	void CollectGarageFacadeFeet(const FProcMeshSection& Section, const FVector& Origin,
		TArray<FGarageFacadeFoot>& Out)
	{
		constexpr double RadiusCm = 15000.0;
		const FBox& Bounds = Section.SectionLocalBox;
		if (Bounds.Min.X > Origin.X + RadiusCm || Bounds.Max.X < Origin.X - RadiusCm
			|| Bounds.Min.Y > Origin.Y + RadiusCm || Bounds.Max.Y < Origin.Y - RadiusCm) return;

		const TArray<uint32>& Indices = Section.ProcIndexBuffer;
		const TArray<FProcMeshVertex>& Vertices = Section.ProcVertexBuffer;
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
		{
			const FProcMeshVertex& VA = Vertices[Indices[I]];
			FVector A = VA.Position, B = Vertices[Indices[I + 1]].Position, C = Vertices[Indices[I + 2]].Position;
			if (A.Z > B.Z) Swap(A, B);
			if (B.Z > C.Z) Swap(B, C);
			if (A.Z > B.Z) Swap(A, B);
			// A face's two bottom vertices provide a real straight frontage, not a road or a roof.
			if (B.Z - A.Z > 18.0 || C.Z - B.Z < 320.0) continue;
			const FVector FlatEdge(B.X - A.X, B.Y - A.Y, 0.0);
			const double WidthCm = FlatEdge.Size();
			if (WidthCm < 380.0 || WidthCm > 6500.0) continue;
			const FVector Base = (A + B) * 0.5;
			const double Distance2 = FVector::DistSquared2D(Base, Origin);
			if (Distance2 > FMath::Square(RadiusCm) || FMath::Abs(Base.Z - Origin.Z) > 220.0) continue;
			FVector Outward = FVector::CrossProduct(FlatEdge, FVector::UpVector).GetSafeNormal();
			if (Outward.Dot(VA.Normal) < 0.0) Outward *= -1.0;
			if ((Origin - Base).Dot(Outward) < 420.0) continue; // facing the rider's starting street, not a rear court
			Out.Add({Base, Outward, WidthCm, C.Z - B.Z, Distance2});
		}
	}

	struct FStoryWindow
	{
		FVector Location;
		FVector Outward;
		double DistanceSquared;
		bool bCyan;
	};

	void CollectStoryWindows(const FProcMeshSection& Section, const FVector& Origin, TArray<FStoryWindow>& Out)
	{
		constexpr double RadiusCm = 37000.0;
		const FBox& Bounds = Section.SectionLocalBox;
		if (Bounds.Min.X > Origin.X + RadiusCm || Bounds.Max.X < Origin.X - RadiusCm
			|| Bounds.Min.Y > Origin.Y + RadiusCm || Bounds.Max.Y < Origin.Y - RadiusCm) return;

		const TArray<uint32>& Indices = Section.ProcIndexBuffer;
		const TArray<FProcMeshVertex>& Vertices = Section.ProcVertexBuffer;
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
		{
			const FProcMeshVertex& VA = Vertices[Indices[I]];
			const FVector A = VA.Position, B = Vertices[Indices[I + 1]].Position, C = Vertices[Indices[I + 2]].Position;
			if (FVector::DistSquared2D(Origin, (A + B + C) / 3.0) > FMath::Square(RadiusCm + 3000.0)) continue;
			FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
			if (Normal.IsNearlyZero() || FMath::Abs(Normal.Z) > 0.02) continue;
			if (Normal.Dot(VA.Normal) < 0.0) Normal *= -1.0; // the map supplies outward facade normals
			const FVector Side = FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal();
			const FVector Up = FVector::CrossProduct(Normal, Side);
			const FVector2D EdgeB((B - A).Dot(Side), (B - A).Dot(Up));
			const FVector2D EdgeC((C - A).Dot(Side), (C - A).Dot(Up));
			const double Area = EdgeB.X * EdgeC.Y - EdgeB.Y * EdgeC.X;
			if (FMath::Abs(Area) < 25000.0) continue;
			const auto Inside = [&](const FVector2D& P)
			{
				const double U = (P.X * EdgeC.Y - P.Y * EdgeC.X) / Area;
				const double V = (EdgeB.X * P.Y - EdgeB.Y * P.X) / Area;
				return U >= 0.006 && V >= 0.006 && U + V <= 0.994;
			};
			const double MinX = FMath::Min3(0.0, EdgeB.X, EdgeC.X);
			const double MaxX = FMath::Max3(0.0, EdgeB.X, EdgeC.X);
			const double MinY = FMath::Min3(0.0, EdgeB.Y, EdgeC.Y);
			const double MaxY = FMath::Max3(0.0, EdgeB.Y, EdgeC.Y);
			if (MaxX - MinX < 200.0 || MaxY - MinY < 320.0 || MaxX - MinX > 12000.0 || MaxY - MinY > 16000.0) continue;
			// A deterministic frontage grid; all four corners stay inset in an actual facade triangle.
			for (double Y = MinY + 205.0; Y + 61.0 < MaxY && Y < MinY + 2750.0; Y += 305.0)
			{
				for (double X = MinX + 157.0; X + 47.0 < MaxX; X += 253.0)
				{
					if (!Inside(FVector2D(X - 47.0, Y - 61.0)) || !Inside(FVector2D(X + 47.0, Y - 61.0))
						|| !Inside(FVector2D(X - 47.0, Y + 61.0)) || !Inside(FVector2D(X + 47.0, Y + 61.0))) continue;
					const FVector Centre = A + Side * X + Up * Y;
					const double D2 = FVector::DistSquared2D(Origin, Centre);
					if (D2 > FMath::Square(RadiusCm)) continue;
					const uint32 Pattern = GetTypeHash(FIntVector(FMath::FloorToInt(Centre.X / 115.0),
						FMath::FloorToInt(Centre.Y / 115.0), FMath::FloorToInt(Centre.Z / 115.0)));
					if (Pattern % 100 >= 56) continue; // dark units make the lit ones readable
					Out.Add({ Centre + Normal * 3.5, Normal, D2, Pattern % 7 == 0 });
				}
			}
		}
	}

	/** Little-endian reader that stops, and stays stopped, at the first read past the end of the file. */
	struct FReader
	{
		const TArray<uint8>& Bytes;
		int64 At = 0;
		bool bOk = true;

		explicit FReader(const TArray<uint8>& InBytes) : Bytes(InBytes) {}

		const uint8* Take(int64 Count)
		{
			if (!bOk || Count < 0 || At + Count > static_cast<int64>(Bytes.Num()))
			{
				bOk = false;
				return nullptr;
			}
			const uint8* Data = Bytes.GetData() + At;
			At += Count;
			return Data;
		}

		template <typename T>
		T Read()
		{
			T Value{};
			if (const uint8* Data = Take(sizeof(T)))
			{
				FMemory::Memcpy(&Value, Data, sizeof(T));
			}
			return Value;
		}
	};

	struct FPendingSection
	{
		FString Material;
		FProcMeshSection Section;
		bool bCollides = false;
	};
}

AMFGrenobleMap::AMFGrenobleMap()
{
	// Only to move the lamp light pool along with the camera, five times a second.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickInterval = 0.2f;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Valley = CreateDefaultSubobject<USceneComponent>(TEXT("Valley"));
	Valley->SetupAttachment(Root);
	Grading = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Grading"));
	Grading->SetupAttachment(Root);
	Grading->bUnbound = true;
	Grading->Priority = 30.f;
}

FIntPoint AMFGrenobleMap::WaterCellOf(const FVector2f& LocalCm)
{
	return FIntPoint(FMath::FloorToInt32(LocalCm.X / MFGrenoble::WaterCellCm), FMath::FloorToInt32(LocalCm.Y / MFGrenoble::WaterCellCm));
}

UMaterialInterface* AMFGrenobleMap::MaterialFor(const FString& Name)
{
	if (const TObjectPtr<UMaterialInterface>* Found = Materials.Find(Name))
	{
		return *Found;
	}
	const auto Nossen = [](const TCHAR* Asset)
	{
		return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/MotorFighterz/Art/NossenLook/%s.%s"), Asset, Asset));
	};
	// The NOSSEN wet asphalt and black-glass river; plain tinted shapes for the rest.
	UMaterialInterface* Result = nullptr;
	if (Name == TEXT("road"))
	{
		Result = Nossen(TEXT("M_Garage38FabWetRoad"));
		UE_LOG(LogTemp, Display, TEXT("Garage38FabRoad: %s."), Result ? TEXT("Quixel wet variant") : TEXT("original wet fallback"));
		if (!Result) Result = Nossen(TEXT("M_NossenWetRoad"));
	}
	else if (Name == TEXT("water"))
	{
		Result = Nossen(TEXT("M_NossenBlackGlass"));
	}
	else if (Name == TEXT("story_warm_window"))
	{
		Result = Nossen(TEXT("M_NossenNeonWindow"));
	}
	else if (Name == TEXT("story_cyan_window"))
	{
		Result = Nossen(TEXT("M_NossenNeonCyan"));
	}
	else if (Name == TEXT("lamp_head"))
	{
		Result = Nossen(TEXT("M_NossenStreetlamp"));  // emissive: the lamps are always on
	}
	if (!Result)
	{
		FLinearColor Colour(0.3f, 0.3f, 0.3f);
		float Roughness = 0.9f;
		if (Name == TEXT("terrain"))    { Colour = FLinearColor(0.075f, 0.115f, 0.05f); Roughness = 0.95f; }
		else if (Name == TEXT("lamp_pole")) { Colour = FLinearColor(0.035f, 0.037f, 0.042f); Roughness = 0.45f; }
		else if (Name == TEXT("lamp_head")) { Colour = FLinearColor(1.0f, 0.8f, 0.55f); Roughness = 0.3f; }
		else if (Name == TEXT("lamp_head_day")) { Colour = FLinearColor(0.39f, 0.41f, 0.43f); Roughness = 0.43f; }
		else if (Name == TEXT("road"))  { Colour = FLinearColor(0.045f, 0.045f, 0.05f); Roughness = 0.85f; }
		else if (Name == TEXT("road_paint")) { Colour = FLinearColor(0.83f, 0.84f, 0.80f); Roughness = 0.76f; }
		else if (Name == TEXT("wall"))  { Colour = FLinearColor(0.25f, 0.215f, 0.19f); Roughness = 0.8f; }  // ochre and grey render
		else if (Name == TEXT("roof"))  { Colour = FLinearColor(0.13f, 0.10f, 0.10f); Roughness = 0.7f; }
		else if (Name == TEXT("craft_plaster"))   { Colour = FLinearColor(0.43f, 0.35f, 0.25f); Roughness = 0.88f; }
		else if (Name == TEXT("craft_brick"))     { Colour = FLinearColor(0.35f, 0.15f, 0.095f); Roughness = 0.87f; }
		else if (Name == TEXT("craft_stucco"))   { Colour = FLinearColor(0.24f, 0.29f, 0.28f); Roughness = 0.78f; }
		else if (Name == TEXT("craft_slate"))    { Colour = FLinearColor(0.15f, 0.18f, 0.23f); Roughness = 0.73f; }
		else if (Name == TEXT("craft_terracotta")) { Colour = FLinearColor(0.29f, 0.125f, 0.075f); Roughness = 0.75f; }
		else if (Name == TEXT("craft_zinc"))     { Colour = FLinearColor(0.25f, 0.30f, 0.33f); Roughness = 0.43f; }
		else if (Name == TEXT("craft_limestone")) { Colour = FLinearColor(0.52f, 0.44f, 0.34f); Roughness = 0.80f; }
		else if (Name == TEXT("craft_iron"))     { Colour = FLinearColor(0.045f, 0.048f, 0.052f); Roughness = 0.48f; }
		else if (Name == TEXT("craft_glass"))    { Colour = FLinearColor(0.021f, 0.043f, 0.057f); Roughness = 0.18f; }
		else if (Name == TEXT("story_stone_trim")) { Colour = FLinearColor(0.34f, 0.29f, 0.24f); Roughness = 0.77f; }
		else if (Name == TEXT("water")) { Colour = FLinearColor(0.02f, 0.05f, 0.07f); Roughness = 0.08f; }
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, this);
			Mid->SetVectorParameterValue(TEXT("Color"), Colour);
			Mid->SetScalarParameterValue(TEXT("Roughness"), Roughness);
			Result = Mid;
		}
	}
	Materials.Add(Name, Result);
	return Result;
}

UProceduralMeshComponent* AMFGrenobleMap::MakeTile(const TCHAR* Kind, const FIntPoint& Tile, bool bRideable)
{
	const FName Name(*FString::Printf(TEXT("Grenoble%s_%d_%d"), Kind, Tile.X, Tile.Y));
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, Name);
	Mesh->SetupAttachment(Valley);
	// Always in the background. Since Unreal 5.9 a synchronous procedural-mesh cook goes through the derived data
	// cache under a key that no longer depends on the triangles (UBodySetup::InvalidatePhysicsData), so every tile
	// would get the collision of whichever mesh was cooked first. The async cook reads the triangles directly.
	Mesh->bUseAsyncCooking = true;
	Mesh->bUseComplexAsSimpleCollision = true;
	if (bRideable)
	{
		// Like the city's hills and decks: they answer ground traces and the camera, not the bike's box,
		// and the bike stops at whatever side of them is taller than a step.
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Mesh->SetCollisionObjectType(ECC_WorldStatic);
		Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		Mesh->ComponentTags.Add(AMFCityGenerator::RideableTag());
	}
	else
	{
		Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	}
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetCastShadow(true);
	AddInstanceComponent(Mesh);
	Mesh->RegisterComponent();
	TileMeshes.Add(Mesh);
	return Mesh;
}

bool AMFGrenobleMap::LoadMap()
{
	if (bLoaded)
	{
		return true;
	}
	const double StartS = FPlatformTime::Seconds();
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / MapFile);
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		UE_LOG(LogTemp, Error, TEXT("Grenoble: no map file at %s (build it with Tools/Grenoble/build_grenoble.py)"), *Path);
		return false;
	}

	MFGrenoble::FReader In(Bytes);
	const uint8* Magic = In.Take(4);
	const uint32 Version = In.Read<uint32>();
	if (!Magic || FMemory::Memcmp(Magic, "MFGM", 4) != 0 || Version < 1 || Version > 2)
	{
		UE_LOG(LogTemp, Error, TEXT("Grenoble: %s is not a version 1 or 2 map file"), *Path);
		return false;
	}
	OriginLatitude = In.Read<double>();
	OriginLongitude = In.Read<double>();
	OriginAltitudeM = In.Read<double>();
	const float SpawnX = In.Read<float>();
	const float SpawnY = In.Read<float>();
	const float SpawnZ = In.Read<float>();
	SpawnYawDeg = In.Read<float>();
	// The file puts the start 60 cm above the road: set the wheels just on it.
	SpawnLocalCm = FVector(SpawnX, SpawnY, SpawnZ - 58.f);

	const uint32 MaterialCount = In.Read<uint32>();
	TArray<FString> MaterialNames;
	TArray<bool> MaterialCollides;
	for (uint32 Index = 0; Index < MaterialCount && In.bOk; ++Index)
	{
		const uint8 Length = In.Read<uint8>();
		const uint8* Chars = In.Take(Length);
		const bool bCollides = In.Read<uint8>() != 0;
		FString Name;
		for (int32 Char = 0; Chars && Char < Length; ++Char)
		{
			Name.AppendChar(static_cast<TCHAR>(Chars[Char]));
		}
		MaterialNames.Add(Name);
		MaterialCollides.Add(bCollides);
	}

	Valley->SetRelativeLocation(FVector(0.0, 0.0, HeightOffsetCm));

	TArray<MFGrenoble::FPendingSection> Ground;
	TArray<MFGrenoble::FPendingSection> Walls;
	FIntPoint CurrentTile(MAX_int32, MAX_int32);
	int64 VertexTotal = 0;
	int64 TriangleTotal = 0;

	// Resolve once; procedural UVs only apply when the matching city shader is present.
	UMaterialInterface* const CitySkin = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/MotorFighterz/Art/NossenLook/M_GrenobleCitySkin.M_GrenobleCitySkin"), nullptr, LOAD_Quiet | LOAD_NoWarn);
	MFGrenobleCitySkin::FCoverage SkinCoverage;
	const auto BuildTile = [this, CitySkin](const TCHAR* Kind, const FIntPoint& Tile, TArray<MFGrenoble::FPendingSection>& Parts, bool bRideable)
	{
		if (Parts.IsEmpty())
		{
			return;
		}
		UProceduralMeshComponent* Mesh = MakeTile(Kind, Tile, bRideable);
		bool bAnyCollision = false;
		for (int32 Index = 0; Index < Parts.Num(); ++Index)
		{
			Parts[Index].Section.bEnableCollision = false;  // cooked once below, every section together
			Mesh->SetProcMeshSection(Index, Parts[Index].Section);
			Mesh->SetMaterial(Index, CitySkin && Parts[Index].Material == TEXT("wall") ? CitySkin : MaterialFor(Parts[Index].Material));
			if (Parts[Index].Material == TEXT("road"))
				Mesh->ComponentTags.Add(FName(*FString::Printf(TEXT("GrenobleRoadSection_%d"), Index)));
			bAnyCollision |= Parts[Index].bCollides;
		}
		if (!bAnyCollision)
		{
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			return;
		}
		for (int32 Index = 0; Index < Parts.Num(); ++Index)
		{
			if (Parts[Index].bCollides)
			{
				Mesh->GetProcMeshSection(Index)->bEnableCollision = true;
			}
		}
		Mesh->ClearCollisionConvexMeshes();  // rebuilds the collision from the sections, once
	};
	const auto Flush = [&]()
	{
		BuildTile(TEXT("Ground"), CurrentTile, Ground, true);
		BuildTile(TEXT("Walls"), CurrentTile, Walls, false);
		Ground.Reset();
		Walls.Reset();
	};
	const auto Fail = [this, &Path](const TCHAR* Why)
	{
		UE_LOG(LogTemp, Error, TEXT("Grenoble: %s is damaged (%s)"), *Path, Why);
		for (UProceduralMeshComponent* Mesh : TileMeshes)
		{
			if (Mesh) Mesh->DestroyComponent();
		}
		TileMeshes.Reset();
		WaterByCell.Reset();
		return false;
	};

	// Both Grenoble launch modes share this architecture; story keeps its installed Fab accents.
	MFGrenobleArchitecture::FBuilder CustomBuildings;
	TArray<FVector> ExistingFabFronts;
	TArray<MFGrenoble::FStoryWindow> StoryWindows;
	TArray<MFGrenoble::FGarageFacadeFoot> GarageFacadeFeet;
	// Survey coordinates of the opening checkpoints in grenoble_courses.json, converted to X east/Y south cm.
	const FVector SprintStarts[] = { FVector(-34148.0, -25634.0, -140.0), FVector(-74847.0, -59522.0, -498.0) };
	TArray<MFGrenoble::FGarageFacadeFoot> SprintFacadeFeet[UE_ARRAY_COUNT(SprintStarts)];
	const uint32 SectionCount = In.Read<uint32>();
	for (uint32 SectionIndex = 0; SectionIndex < SectionCount; ++SectionIndex)
	{
		const int32 TileX = In.Read<int32>();
		const int32 TileY = In.Read<int32>();
		const uint32 MaterialIndex = In.Read<uint32>();
		const uint32 VertexCount = In.Read<uint32>();
		const uint8* Positions = In.Take(static_cast<int64>(VertexCount) * 12);
		const uint8* Normals = In.Take(static_cast<int64>(VertexCount) * 3);
		const uint8* UVs = In.Take(static_cast<int64>(VertexCount) * 8);
		const uint32 IndexCount = In.Read<uint32>();
		const uint8* Indices = In.Take(static_cast<int64>(IndexCount) * 4);
		if (!In.bOk || MaterialIndex >= static_cast<uint32>(MaterialNames.Num()) || IndexCount % 3 != 0 || VertexCount > MAX_int32)
		{
			return Fail(TEXT("truncated or inconsistent section"));
		}

		const FIntPoint Tile(TileX, TileY);
		if (Tile != CurrentTile)
		{
			Flush();
			CurrentTile = Tile;
		}
		const FString& MaterialName = MaterialNames[MaterialIndex];
		MFGrenoble::FPendingSection& Pending = (MaterialName == TEXT("wall") ? Walls : Ground).AddDefaulted_GetRef();
		Pending.Material = MaterialName;
		Pending.bCollides = MaterialCollides[MaterialIndex];
		FProcMeshSection& Section = Pending.Section;

		Section.ProcVertexBuffer.SetNum(static_cast<int32>(VertexCount));
		for (uint32 V = 0; V < VertexCount; ++V)
		{
			float P[3];
			float T[2];
			FMemory::Memcpy(P, Positions + static_cast<int64>(V) * 12, sizeof(P));
			FMemory::Memcpy(T, UVs + static_cast<int64>(V) * 8, sizeof(T));
			const int8* N = reinterpret_cast<const int8*>(Normals + static_cast<int64>(V) * 3);
			FProcMeshVertex& Out = Section.ProcVertexBuffer[V];
			Out.Position = FVector(P[0], P[1], P[2]);
			Out.Normal = FVector(static_cast<float>(N[0]), static_cast<float>(N[1]), static_cast<float>(N[2])).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			const FVector Side(-Out.Normal.Y, Out.Normal.X, 0.0);
			Out.Tangent = FProcMeshTangent(Side.SizeSquared() > 1.e-4 ? Side.GetUnsafeNormal() : FVector::ForwardVector, false);
			Out.Color = FColor::White;
			Out.UV0 = FVector2D(T[0], T[1]);
			Section.SectionLocalBox += Out.Position;
		}

		Section.ProcIndexBuffer.SetNumUninitialized(static_cast<int32>(IndexCount));
		FMemory::Memcpy(Section.ProcIndexBuffer.GetData(), Indices, static_cast<int64>(IndexCount) * 4);
		for (int32 Index = 0; Index < Section.ProcIndexBuffer.Num(); Index += 3)
		{
			uint32* Triangle = Section.ProcIndexBuffer.GetData() + Index;
			if (Triangle[0] >= VertexCount || Triangle[1] >= VertexCount || Triangle[2] >= VertexCount)
			{
				return Fail(TEXT("index out of range"));
			}
			if (bFlipWinding)
			{
				Swap(Triangle[1], Triangle[2]);
			}
		}

		if (MaterialName == TEXT("wall")) CustomBuildings.CollectWalls(Section);
		if (MaterialName == TEXT("roof")) CustomBuildings.CollectRoofs(Section);
		if (MaterialName == TEXT("wall"))
		{
			if (!CitySkin) MFGrenoble::CollectStoryWindows(Section, SpawnLocalCm, StoryWindows); // shader owns aligned window lighting
			MFGrenoble::CollectGarageFacadeFeet(Section, SpawnLocalCm, GarageFacadeFeet);
			for (int32 Sprint = 0; Sprint < UE_ARRAY_COUNT(SprintStarts); ++Sprint)
			{
				MFGrenoble::CollectGarageFacadeFeet(Section, SprintStarts[Sprint], SprintFacadeFeet[Sprint]);
			}
		}
		if (CitySkin && MaterialName == TEXT("wall")) SkinCoverage.Paint(Section);
		if (MaterialName == TEXT("water"))
		{
			// Kept on the CPU for the "in the river" test; a 100 m grid finds the triangles under the bike.
			for (int32 Index = 0; Index < Section.ProcIndexBuffer.Num(); Index += 3)
			{
				const FVector& A = Section.ProcVertexBuffer[Section.ProcIndexBuffer[Index]].Position;
				const FVector& B = Section.ProcVertexBuffer[Section.ProcIndexBuffer[Index + 1]].Position;
				const FVector& C = Section.ProcVertexBuffer[Section.ProcIndexBuffer[Index + 2]].Position;
				FWaterTriangle Water;
				Water.A = FVector2f(static_cast<float>(A.X), static_cast<float>(A.Y));
				Water.B = FVector2f(static_cast<float>(B.X), static_cast<float>(B.Y));
				Water.C = FVector2f(static_cast<float>(C.X), static_cast<float>(C.Y));
				Water.Z = static_cast<float>((A.Z + B.Z + C.Z) / 3.0);
				const FIntPoint Low = WaterCellOf(FVector2f(FMath::Min3(Water.A.X, Water.B.X, Water.C.X), FMath::Min3(Water.A.Y, Water.B.Y, Water.C.Y)));
				const FIntPoint High = WaterCellOf(FVector2f(FMath::Max3(Water.A.X, Water.B.X, Water.C.X), FMath::Max3(Water.A.Y, Water.B.Y, Water.C.Y)));
				for (int32 X = Low.X; X <= High.X; ++X)
				{
					for (int32 Y = Low.Y; Y <= High.Y; ++Y)
					{
						WaterByCell.FindOrAdd(FIntPoint(X, Y)).Add(Water);
					}
				}
			}
		}
		VertexTotal += VertexCount;
		TriangleTotal += IndexCount / 3;
	}
	Flush();

	if (Version >= 2)
	{
		const uint32 LampCount = In.Read<uint32>();
		const uint8* Records = In.Take(static_cast<int64>(LampCount) * MFGrenoble::LampRecordFloats * sizeof(float));
		if (!In.bOk || LampCount > static_cast<uint32>(MAX_int32 / MFGrenoble::LampRecordFloats))
		{
			return Fail(TEXT("truncated street lamps"));
		}
		TArray<float> Floats;
		Floats.SetNumUninitialized(static_cast<int32>(LampCount) * MFGrenoble::LampRecordFloats);
		FMemory::Memcpy(Floats.GetData(), Records, static_cast<int64>(Floats.Num()) * sizeof(float));
		BuildLamps(Floats.GetData(), static_cast<int32>(LampCount));
	}
	if (In.At != Bytes.Num())
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble: %lld unread bytes at the end of %s"), static_cast<long long>(Bytes.Num() - In.At), *Path);
	}

	if (!StoryWindows.IsEmpty())
	{
		constexpr int32 MaxStoryWindows = 1100;
		using namespace MFGrenoble;
		StoryWindows.StableSort([](const FStoryWindow& A, const FStoryWindow& B) { return A.DistanceSquared < B.DistanceSquared; });
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			UInstancedStaticMeshComponent* Warm = MakeLampSet(TEXT("Garage38WarmFacadeWindows"), Cube, TEXT("story_warm_window"), false);
			UInstancedStaticMeshComponent* Cyan = MakeLampSet(TEXT("Garage38CyanFacadeWindows"), Cube, TEXT("story_cyan_window"), false);
			Warm->SetCullDistances(27500, 38000);
			Cyan->SetCullDistances(27500, 38000);
			TArray<FTransform> WarmInstances, CyanInstances;
			for (int32 I = 0; I < FMath::Min(MaxStoryWindows, StoryWindows.Num()); ++I)
			{
				const FStoryWindow& Window = StoryWindows[I];
				(Window.bCyan ? CyanInstances : WarmInstances).Add(
					FitBox(Cube, FVector(3.0, 77.0, 100.0), Window.Location, Window.Outward.Rotation()));
			}
			if (!WarmInstances.IsEmpty()) Warm->AddInstances(WarmInstances, false, false, false);
			if (!CyanInstances.IsEmpty()) Cyan->AddInstances(CyanInstances, false, false, false);
			UE_LOG(LogTemp, Display, TEXT("Garage38GrenobleLook: %d amber and %d cyan facade windows."),
				WarmInstances.Num(), CyanInstances.Num());
		}
	}
	{
		// Fab City Sample Buildings: actual wall and entrance modules on the existing Grenoble shell.
		// Keep regular mesh components for the original material/Nanite configuration without changing assets.
		const TCHAR* DoorPaths[] = {
			TEXT("/Game/CitySampleBuildings/Building/NY/A/Kit_PROP_NYA/Mesh/SM_PROP_NYA_A_Door_01_N1.SM_PROP_NYA_A_Door_01_N1"),
			TEXT("/Game/CitySampleBuildings/Building/NY/A/Kit_PROP_NYA/Mesh/SM_PROP_NYA_A_Door_04_N1.SM_PROP_NYA_A_Door_04_N1")
		};
		using namespace MFGrenoble;
		GarageFacadeFeet.StableSort([](const FGarageFacadeFoot& A, const FGarageFacadeFoot& B)
		{
			return A.DistanceSquared < B.DistanceSquared;
		});

		const TCHAR* BayPaths[] = {
			TEXT("/Game/CitySampleBuildings/Building/CH/F/Kit_Bldg_CHF_L1_A/Mesh/SM_BLDG_CHF_L01_A_Wall_01_N1.SM_BLDG_CHF_L01_A_Wall_01_N1"),
			TEXT("/Game/CitySampleBuildings/Building/CH/D/Kit_Bldg_CHD_L1_A/Mesh/SM_BLDG_CHD_L1_A_Wall_01_N1.SM_BLDG_CHD_L1_A_Wall_01_N1"),
			TEXT("/Game/CitySampleBuildings/Building/SF/D/Kit_Bldg_SFD_L1_A/Mesh/SM_BLDG_SFD_L01_A_Entrance_01_N1.SM_BLDG_SFD_L01_A_Entrance_01_N1")
		};
		TArray<UStaticMesh*> BayMeshes;
		for (const TCHAR* AssetPath : BayPaths)
		{
			if (UStaticMesh* Asset = LoadObject<UStaticMesh>(nullptr, AssetPath, nullptr, LOAD_Quiet | LOAD_NoWarn))
			{
				const FVector Size = Asset->GetBounds().BoxExtent * 2.0;
				if (Size.Z >= 100.0 && FMath::Max(Size.X, Size.Y) >= 140.0 && FMath::Min(Size.X, Size.Y) > 0.1)
				{
					BayMeshes.Add(Asset);
				}
			}
		}
		TArray<FVector> InstalledFrontages;
		int32 BayCount = 0;
		if (!BayMeshes.IsEmpty())
		{
			for (const FGarageFacadeFoot& Foot : GarageFacadeFeet)
			{
				if (InstalledFrontages.Num() >= 16) break;
				if (Foot.SpanCm < 710.0 || Foot.HeightCm < 465.0) continue;
				if (InstalledFrontages.ContainsByPredicate([&](const FVector& Existing)
				{
					return FVector::DistSquared2D(Existing, Foot.Base) < FMath::Square(1330.0);
				})) continue;
				const FVector Side = FVector::CrossProduct(FVector::UpVector, Foot.Outward).GetSafeNormal();
				const double Height = FMath::Min(370.0, Foot.HeightCm - 26.0);
				const double UsableSpan = FMath::Min(1280.0, Foot.SpanCm * 0.78);
				const int32 BaysHere = UsableSpan >= 990.0 ? 3 : 2;
				const double Width = UsableSpan / BaysHere;
				for (int32 Bay = 0; Bay < BaysHere; ++Bay)
				{
					UStaticMesh* Asset = BayMeshes[(InstalledFrontages.Num() + Bay) % BayMeshes.Num()];
					const FVector NativeSize = Asset->GetBounds().BoxExtent * 2.0;
					const bool bXIsDepth = NativeSize.X <= NativeSize.Y;
					const double Depth = FMath::Clamp(FMath::Min(NativeSize.X, NativeSize.Y), 12.0, 62.0);
					const FVector FitSize = bXIsDepth ? FVector(Depth, Width - 3.0, Height) : FVector(Width - 3.0, Depth, Height);
					FRotator Yaw = Foot.Outward.Rotation();
					if (!bXIsDepth) Yaw.Yaw -= 90.0;
					const double SideOffset = (static_cast<double>(Bay) - (BaysHere - 1) * 0.5) * Width;
					// Keep the full bay on the existing survey wall and cap outward relief at 65 cm.
					const FVector Centre = Foot.Base + Side * SideOffset + FVector(0.0, 0.0, 6.0 + Height * 0.5)
						+ Foot.Outward * (Depth * 0.5 + 2.0);
					UStaticMeshComponent* Detail = NewObject<UStaticMeshComponent>(this);
					Detail->SetupAttachment(Valley);
					Detail->SetStaticMesh(Asset);
					Detail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Detail->SetCanEverAffectNavigation(false);
					Detail->SetGenerateOverlapEvents(false);
					Detail->SetCastShadow(false);
					Detail->SetCullDistance(23000.f);
					Detail->SetRelativeTransform(FitBox(Asset, FitSize, Centre, Yaw));
					AddInstanceComponent(Detail);
					Detail->RegisterComponent();
					++BayCount;
				}
				InstalledFrontages.Add(Foot.Base);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Garage38CitySampleBays: %d full bays on %d Grenoble street frontages; %d native Fab modules loaded."),
			BayCount, InstalledFrontages.Num(), BayMeshes.Num());

		// Add complete upper stories, continuous sill bands, paired pilasters and a projecting crown.
		// Detailed finish only: no replacement of the actual surveyed wall, roof or collision.
		const TCHAR* UpperPaths[] = {
			TEXT("/Game/CitySampleBuildings/Building/CH/F/Kit_Bldg_CHF_L2_A/Mesh/SM_BLDG_CHF_L02_A_Wall_01_N1.SM_BLDG_CHF_L02_A_Wall_01_N1"),
			TEXT("/Game/CitySampleBuildings/Building/CH/F/Kit_Bldg_CHF_L3_A/Mesh/SM_BLDG_CHF_L03_A_Wall_01_N1.SM_BLDG_CHF_L03_A_Wall_01_N1")
		};
		struct FUpperSet
		{
			UStaticMesh* Mesh = nullptr;
			TArray<FTransform> Instances;
		};
		TArray<FUpperSet> UpperSets;
		for (const TCHAR* AssetPath : UpperPaths)
		{
			if (UStaticMesh* Module = LoadObject<UStaticMesh>(nullptr, AssetPath, nullptr, LOAD_Quiet | LOAD_NoWarn))
			{
				const FVector Size = Module->GetBounds().BoxExtent * 2.0;
				if (Size.Z > 160.0 && FMath::Max(Size.X, Size.Y) > 160.0 && FMath::Min(Size.X, Size.Y) > 0.1)
				{
					UpperSets.AddDefaulted_GetRef().Mesh = Module;
				}
			}
		}
		TArray<FTransform> StoneBands;
		TArray<FVector> UpperFrontages;
		int32 DistrictCounts[3] = {0, 0, 0};
		UStaticMesh* TrimCube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		const auto AddUpperDistrict = [&](TArray<FGarageFacadeFoot>& Feet, int32 District, int32 Limit)
		{
			Feet.StableSort([](const FGarageFacadeFoot& A, const FGarageFacadeFoot& B)
			{
				return A.DistanceSquared < B.DistanceSquared;
			});
			for (const FGarageFacadeFoot& Foot : Feet)
			{
				if (DistrictCounts[District] >= Limit) break;
				if (Foot.SpanCm < 700.0 || Foot.HeightCm < 800.0) continue;
				if (UpperFrontages.ContainsByPredicate([&](const FVector& Existing)
				{
					return FVector::DistSquared2D(Existing, Foot.Base) < FMath::Square(1030.0);
				})) continue;
				const FVector Along = FVector::CrossProduct(FVector::UpVector, Foot.Outward).GetSafeNormal();
				const FRotator Facing = Foot.Outward.Rotation();
				const double Span = FMath::Min(1550.0, Foot.SpanCm * 0.80);
				const int32 Columns = Span >= 1150.0 ? 3 : 2;
				const double ColumnWidth = Span / Columns;
				const double PlinthHeight = 382.0;
				const int32 Floors = FMath::Clamp(FMath::FloorToInt32((Foot.HeightCm - PlinthHeight - 22.0) / 270.0), 1, 4);
				const double FloorH = FMath::Clamp((Foot.HeightCm - PlinthHeight - 22.0) / Floors, 264.0, 326.0);
				const double Top = PlinthHeight + Floors * FloorH;
				const auto AddStone = [&](double Level, double Lateral, const FVector& Size, double Relief)
				{
					if (!TrimCube) return;
					StoneBands.Add(FitBox(TrimCube, Size, Foot.Base + Along * Lateral
						+ FVector(0.0, 0.0, Level) + Foot.Outward * Relief, Facing));
				};

				for (int32 Floor = 0; Floor < Floors; ++Floor)
				{
					const double Sill = PlinthHeight + Floor * FloorH;
					if (!UpperSets.IsEmpty())
					{
						FUpperSet& Set = UpperSets[(Floor + District) % UpperSets.Num()];
						const FVector Native = Set.Mesh->GetBounds().BoxExtent * 2.0;
						const bool bXIsDepth = Native.X <= Native.Y;
						const double Depth = FMath::Clamp(FMath::Min(Native.X, Native.Y), 11.0, 34.0);
						FRotator Yaw = Facing;
						if (!bXIsDepth) Yaw.Yaw -= 90.0;
						for (int32 Col = 0; Col < Columns; ++Col)
						{
							const double Offset = (static_cast<double>(Col) - (Columns - 1) * 0.5) * ColumnWidth;
							const FVector Size = bXIsDepth ? FVector(Depth, ColumnWidth - 7.0, FloorH - 12.0)
								: FVector(ColumnWidth - 7.0, Depth, FloorH - 12.0);
							const FVector Centre = Foot.Base + Along * Offset + Foot.Outward * (Depth * 0.5 + 6.0)
								+ FVector(0.0, 0.0, Sill + FloorH * 0.5);
							Set.Instances.Add(FitBox(Set.Mesh, Size, Centre, Yaw));
						}
					}
					AddStone(Sill, 0.0, FVector(45.0, Span + 35.0, Floor == 0 ? 23.0 : 13.0), 21.0);
				}
				for (double Side : {-1.0, 1.0})
				{
					AddStone((Top + PlinthHeight) * 0.5, Side * Span * 0.5,
						FVector(31.0, 26.0, Top - PlinthHeight), 16.0);
				}
				// Follow the real roof height when these courses reach it; otherwise cap the visible coursing.
				const double Crown = (Foot.HeightCm - Top < 100.0) ? Foot.HeightCm - 12.0 : Top;
				AddStone(Crown - 14.0, 0.0, FVector(49.0, Span + 44.0, 14.0), 23.0);
				AddStone(Crown, 0.0, FVector(62.0, Span + 57.0, 17.0), 28.0);
				UpperFrontages.Add(Foot.Base);
				++DistrictCounts[District];
			}
		};
		AddUpperDistrict(GarageFacadeFeet, 0, 12);
		AddUpperDistrict(SprintFacadeFeet[0], 1, 7);
		AddUpperDistrict(SprintFacadeFeet[1], 2, 7);

		int32 UpperTotal = 0, BatchedMeshes = 0;
		for (const FUpperSet& Batch : UpperSets)
		{
			if (Batch.Instances.IsEmpty()) continue;
			const auto& MaterialsUsed = Batch.Mesh->GetStaticMaterials();
			const bool bInstanceCompatible = !MaterialsUsed.ContainsByPredicate([](const FStaticMaterial& Slot)
			{
				const UMaterialInterface* Material = Slot.MaterialInterface;
				return Material && !Material->GetUsageByFlag(MATUSAGE_InstancedStaticMeshes);
			});
			if (bInstanceCompatible)
			{
				UInstancedStaticMeshComponent* Instances = MakeLampSet(*FString::Printf(TEXT("Garage38UpperFacade%d"), BatchedMeshes),
					Batch.Mesh, TEXT("story_stone_trim"), false);
				// Use the original first slot as well as all remaining native material slots.
				Instances->SetMaterial(0, Batch.Mesh->GetMaterial(0));
				Instances->SetCullDistances(31500, 38000);
				Instances->AddInstances(Batch.Instances, false, false, false);
				++BatchedMeshes;
			}
			else
			{
				// Unmarked Fab materials are rendered normally rather than recompiled/mutated for instancing.
				for (const FTransform& Pose : Batch.Instances)
				{
					UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this);
					Piece->SetupAttachment(Valley);
					Piece->SetStaticMesh(Batch.Mesh);
					Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Piece->SetCanEverAffectNavigation(false);
					Piece->SetGenerateOverlapEvents(false);
					Piece->SetCastShadow(false);
					Piece->bAffectDynamicIndirectLighting = false;
					Piece->bAffectDistanceFieldLighting = false;
					Piece->SetCullDistance(38000.f);
					Piece->SetRelativeTransform(Pose);
					AddInstanceComponent(Piece);
					Piece->RegisterComponent();
				}
			}
			UpperTotal += Batch.Instances.Num();
		}
		if (TrimCube && !StoneBands.IsEmpty())
		{
			UInstancedStaticMeshComponent* Trim = MakeLampSet(TEXT("Garage38FacadeStoneBands"), TrimCube, TEXT("story_stone_trim"), false);
			Trim->SetCullDistances(31500, 38000);
			Trim->AddInstances(StoneBands, false, false, false);
		}
		ExistingFabFronts.Append(InstalledFrontages);
		ExistingFabFronts.Append(UpperFrontages);
		UE_LOG(LogTemp, Display, TEXT("Garage38Architecture: %d upper bays, %d stone courses; fronts garage=%d grands-cours=%d quais=%d; %d batched Fab modules."),
			UpperTotal, StoneBands.Num(), DistrictCounts[0], DistrictCounts[1], DistrictCounts[2], BatchedMeshes);

		TArray<UStaticMesh*> FacadeMeshes;
		for (const TCHAR* AssetPath : DoorPaths)
		{
			if (UStaticMesh* Asset = LoadObject<UStaticMesh>(nullptr, AssetPath, nullptr, LOAD_Quiet | LOAD_NoWarn))
			{
				const FVector Size = Asset->GetBounds().BoxExtent * 2.0;
				if (Size.Z > 50.0 && FMath::Max(Size.X, Size.Y) > 40.0 && FMath::Min(Size.X, Size.Y) > 0.5)
				{
					FacadeMeshes.Add(Asset);
				}
			}
		}
		if (!FacadeMeshes.IsEmpty())
		{
			TArray<FVector> Installed = InstalledFrontages;
			for (const FGarageFacadeFoot& Foot : GarageFacadeFeet)
			{
				if (Installed.Num() - InstalledFrontages.Num() >= 18) break;
				if (Installed.ContainsByPredicate([&](const FVector& Existing)
				{
					return FVector::DistSquared2D(Existing, Foot.Base) < FMath::Square(1550.0);
				})) continue;
				UStaticMesh* Asset = FacadeMeshes[Installed.Num() % FacadeMeshes.Num()];
				const FVector SourceSize = Asset->GetBounds().BoxExtent * 2.0;
				const bool bXIsDepth = SourceSize.X <= SourceSize.Y;
				const double SourceW = bXIsDepth ? SourceSize.Y : SourceSize.X;
				const double Height = FMath::Clamp(SourceSize.Z, 205.0, 285.0);
				const double Width = FMath::Clamp(SourceW * Height / SourceSize.Z, 95.0,
					FMath::Min(238.0, Foot.SpanCm * 0.62));
				const double Depth = FMath::Clamp(FMath::Min(SourceSize.X, SourceSize.Y), 8.0, 30.0);
				const FVector FitSize = bXIsDepth ? FVector(Depth, Width, Height) : FVector(Width, Depth, Height);
				FRotator Turn = Foot.Outward.Rotation();
				if (!bXIsDepth) Turn.Yaw -= 90.0; // the slim local axis is always the facade normal
				const FVector Centre = Foot.Base + FVector(0.0, 0.0, Height * 0.5 + 6.0)
					+ Foot.Outward * (Depth * 0.5 + 2.0);

				UStaticMeshComponent* Detail = NewObject<UStaticMeshComponent>(this);
				Detail->SetupAttachment(Valley);
				Detail->SetStaticMesh(Asset);
				Detail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Detail->SetCanEverAffectNavigation(false);
				Detail->SetGenerateOverlapEvents(false);
				Detail->SetCastShadow(false);
				Detail->SetCullDistance(23000.f);
				Detail->SetRelativeTransform(FitBox(Asset, FitSize, Centre, Turn));
				AddInstanceComponent(Detail);
				Detail->RegisterComponent();
				Installed.Add(Foot.Base);
			}
			ExistingFabFronts.Append(Installed);
			UE_LOG(LogTemp, Display, TEXT("Garage38CitySample: %d fitted street-level details from %d Fab models (%d eligible facades)."),
				Installed.Num() - InstalledFrontages.Num(), FacadeMeshes.Num(), GarageFacadeFeet.Num());
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("Garage38CitySample: optional facade assets unavailable; original Grenoble walls retained."));
		}
	}
	SkinCoverage.Log(CitySkin != nullptr);
	LoadRoadPaint();
	MFGrenobleArchitecture::Emit(this, Valley, CustomBuildings, SpawnLocalCm, ExistingFabFronts,
		[this](const TCHAR* Finish) { return MaterialFor(Finish); });
	bLoaded = true;
	UE_LOG(LogTemp, Display, TEXT("Grenoble: %u sections, %lld vertices, %lld triangles in %d meshes, %d street lamps on the city clock, %.2f s (collision cooking in the background); origin %.5f, %.5f at %.1f m"),
		SectionCount, static_cast<long long>(VertexTotal), static_cast<long long>(TriangleTotal), TileMeshes.Num(), Lamps.Num(),
		FPlatformTime::Seconds() - StartS, OriginLatitude, OriginLongitude, OriginAltitudeM);
	return true;
}

FIntPoint AMFGrenobleMap::LampCellOf(const FVector& LocalCm)
{
	return FIntPoint(FMath::FloorToInt32(LocalCm.X / MFGrenoble::LampCellCm), FMath::FloorToInt32(LocalCm.Y / MFGrenoble::LampCellCm));
}

UInstancedStaticMeshComponent* AMFGrenobleMap::MakeLampSet(const TCHAR* Name, UStaticMesh* Mesh, const FString& Material, bool bBlocks)
{
	UInstancedStaticMeshComponent* Set = NewObject<UInstancedStaticMeshComponent>(this, Name);
	Set->SetupAttachment(Valley);
	Set->SetStaticMesh(Mesh);
	Set->SetMaterial(0, MaterialFor(Material));
	if (bBlocks)
	{
		// The bike crashes into a pole like into a wall; the chase camera slides past them instead of jumping.
		Set->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Set->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}
	else
	{
		Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Set->SetCastShadow(false);
	}
	Set->SetGenerateOverlapEvents(false);
	Set->SetCanEverAffectNavigation(false);
	// Kept out of Lumen. Spread over 7 km, these tens of thousands of instances cannot be merged, and Lumen would
	// keep surface-cache cards for each one: about 7 ms a frame, half the frame rate (measured, 160 -> 73 fps).
	// The spot pool lights the street instead; without cards, ray traced hits on them would come out black.
	Set->bAffectDynamicIndirectLighting = false;
	Set->bAffectDistanceFieldLighting = false;
	Set->SetVisibleInRayTracing(false);
	AddInstanceComponent(Set);
	Set->RegisterComponent();
	LampSets.Add(Set);
	return Set;
}

void AMFGrenobleMap::BuildLamps(const float* Records, int32 Count)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!Cube || !Cylinder || Count <= 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble: %d street lamps in the file, but no basic shapes to draw them"), Count);
		return;
	}

	TArray<FTransform> Poles, Arms, Heads;
	Poles.Reserve(Count);
	Arms.Reserve(Count);
	Heads.Reserve(Count);
	Lamps.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float* R = Records + static_cast<int64>(Index) * MFGrenoble::LampRecordFloats;
		const FVector Base(R[0], R[1], R[2]);
		const float Height = FMath::Clamp(R[3], 300.f, 2000.f);
		const FRotator Facing(0.f, R[4], 0.f);
		const FVector Out = Facing.Vector();  // towards the middle of the street
		// A dark pole, an arm over the kerb and a glowing head at its end.
		Poles.Add(MFGrenoble::FitBox(Cylinder, FVector(16.0, 16.0, Height), Base + FVector(0.0, 0.0, Height * 0.5), Facing));
		Arms.Add(MFGrenoble::FitBox(Cube, FVector(175.0, 8.0, 8.0), Base + Out * 87.5 + FVector(0.0, 0.0, Height - 12.0), Facing));
		const FVector Head = Base + Out * 165.0 + FVector(0.0, 0.0, Height - 20.0);
		Heads.Add(MFGrenoble::FitBox(Cube, FVector(72.0, 30.0, 14.0), Head, Facing));

		FLamp& Lamp = Lamps.AddDefaulted_GetRef();
		Lamp.LightLocal = Head - FVector(0.0, 0.0, 13.0);
		LampsByCell.FindOrAdd(LampCellOf(Lamp.LightLocal)).Add(Index);
	}

	bool bPoleShadows = true;
#if !UE_BUILD_SHIPPING
	// Test switches for timing runs: -GrenobleLampLights=N, -GrenobleLampShadows=0.
	FParse::Value(FCommandLine::Get(), TEXT("GrenobleLampLights="), LampLightCount);
	FParse::Bool(FCommandLine::Get(), TEXT("GrenobleLampShadows="), bPoleShadows);
#endif
	UInstancedStaticMeshComponent* PoleSet = MakeLampSet(TEXT("GrenobleLampPoles"), Cylinder, TEXT("lamp_pole"), true);
	PoleSet->SetCastShadow(bPoleShadows);
	UInstancedStaticMeshComponent* ArmSet = MakeLampSet(TEXT("GrenobleLampArms"), Cube, TEXT("lamp_pole"), false);
	LampHeadSet = MakeLampSet(TEXT("GrenobleLampHeads"), Cube, TEXT("lamp_head_day"), false);
	LampHeadSet->SetCullDistances(0, 0); // never distance-cull the citywide emissive lenses at night
	PoleSet->SetCullDistances(FMath::RoundToInt32(LampPoleDrawDistanceCm * 0.85f), FMath::RoundToInt32(LampPoleDrawDistanceCm));
	ArmSet->SetCullDistances(FMath::RoundToInt32(LampPoleDrawDistanceCm * 0.85f), FMath::RoundToInt32(LampPoleDrawDistanceCm));
	PoleSet->AddInstances(Poles, false, false, false);
	ArmSet->AddInstances(Arms, false, false, false);
	LampHeadSet->AddInstances(Heads, false, false, false);

	// Same spot as each lamp of the original city, shadowless and short-ranged; only their number is limited.
	const int32 LightCount = FMath::Clamp(LampLightCount, 0, Lamps.Num());
	LightLamp.Init(INDEX_NONE, LightCount);
	for (int32 Index = 0; Index < LightCount; ++Index)
	{
		USpotLightComponent* Projector = NewObject<USpotLightComponent>(this, *FString::Printf(TEXT("GrenobleLampLight_%d"), Index));
		Projector->SetupAttachment(Valley);
		Projector->SetMobility(EComponentMobility::Movable);
		Projector->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		Projector->SetCastShadows(false);
		Projector->SetIntensityUnits(ELightUnits::Lumens);
		Projector->SetIntensity(5800.0f);
		Projector->SetAttenuationRadius(1320.0f);
		Projector->SetInnerConeAngle(28.0f);
		Projector->SetOuterConeAngle(51.0f);
		Projector->SetLightColor(FLinearColor(1.0f, 0.79f, 0.59f));
		Projector->SetVolumetricScatteringIntensity(0.0f);
		Projector->SetMaxDrawDistance(0.f);
		Projector->SetVisibility(false);  // until the first pass gives it a lamp
		AddInstanceComponent(Projector);
		Projector->RegisterComponent();
		LampLights.Add(Projector);
	}
}

void AMFGrenobleMap::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateDayNight();
	if (NightLightingStrength > 0.005f) UpdateLampLights();
}

void AMFGrenobleMap::UpdateLampLights()
{
	UWorld* World = GetWorld();
	if (LampLights.IsEmpty() || !Valley || !World)
	{
		return;
	}
	FVector Eye;
	FRotator Look;
	APlayerController* Player = World->GetFirstPlayerController();
	if (Player && Player->PlayerCameraManager)
	{
		Eye = Player->PlayerCameraManager->GetCameraLocation();
		Look = Player->PlayerCameraManager->GetCameraRotation();
	}
	else if (APawn* Pawn = Player ? Player->GetPawn() : nullptr)
	{
		Eye = Pawn->GetActorLocation();
		Look = Pawn->GetActorRotation();
	}
	else
	{
		return;
	}

	// The lamps nearest a point a little ahead of the camera, on the map; a lamp that already has a light keeps it
	// unless it falls clearly behind the others, so lights are not handed back and forth at the edge of the pool.
	const FTransform Frame = Valley->GetComponentTransform();
	const FVector Ahead = FRotator(0.f, Look.Yaw, 0.f).Vector() * MFGrenoble::LampLightLeadCm;
	const FVector Focus = Frame.InverseTransformPosition(Eye + Ahead);
	const FIntPoint Low = LampCellOf(Focus - FVector(MFGrenoble::LampLightSearchCm));
	const FIntPoint High = LampCellOf(Focus + FVector(MFGrenoble::LampLightSearchCm));
	TArray<TPair<float, int32>, TInlineAllocator<2048>> Near;
	for (int32 X = Low.X; X <= High.X; ++X)
	{
		for (int32 Y = Low.Y; Y <= High.Y; ++Y)
		{
			if (const TArray<int32>* Cell = LampsByCell.Find(FIntPoint(X, Y)))
			{
				for (const int32 Index : *Cell)
				{
					float Distance = static_cast<float>(FVector::DistSquared2D(Lamps[Index].LightLocal, Focus));
					if (Distance > FMath::Square(MFGrenoble::LampLightSearchCm)) continue;
					if (Lamps[Index].Light != INDEX_NONE) Distance *= 0.8f;
					Near.Emplace(Distance, Index);
				}
			}
		}
	}
	Near.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });

	const int32 Wanted = FMath::Min(Near.Num(), LampLights.Num());
	if (++LampPass == 0) ++LampPass;
	for (int32 Rank = 0; Rank < Wanted; ++Rank)
	{
		Lamps[Near[Rank].Value].Wanted = LampPass;
	}
	TArray<int32, TInlineAllocator<512>> Free;
	for (int32 Light = 0; Light < LampLights.Num(); ++Light)
	{
		const int32 Lamp = LightLamp[Light];
		if (Lamp != INDEX_NONE && Lamps[Lamp].Wanted == LampPass) continue;
		if (Lamp != INDEX_NONE) Lamps[Lamp].Light = INDEX_NONE;
		LightLamp[Light] = INDEX_NONE;
		Free.Add(Light);
	}
	int32 NextFree = 0;
	for (int32 Rank = 0; Rank < Wanted && NextFree < Free.Num(); ++Rank)
	{
		FLamp& Lamp = Lamps[Near[Rank].Value];
		if (Lamp.Light != INDEX_NONE) continue;
		const int32 Light = Free[NextFree++];
		Lamp.Light = Light;
		LightLamp[Light] = Near[Rank].Value;
		LampLights[Light]->SetRelativeLocation(Lamp.LightLocal);
		LampLights[Light]->SetVisibility(true);
	}
	for (; NextFree < Free.Num(); ++NextFree)
	{
		LampLights[Free[NextFree]]->SetVisibility(false);  // nothing near enough for it to light
	}

	if (!bLampLightsReported && Wanted > 0)
	{
		bLampLightsReported = true;
		UE_LOG(LogTemp, Display, TEXT("Grenoble lamps: %d light pools around the camera, nearest lamp %.0f m away (%d lamps glowing across the city)"),
			Wanted, FMath::Sqrt(Near[0].Key) / 100.f, Lamps.Num());
	}
}

FTransform AMFGrenobleMap::GetSpawnTransform() const
{
	const FTransform Frame = Valley ? Valley->GetComponentTransform() : GetActorTransform();
	return FTransform(FRotator(0.0, Frame.Rotator().Yaw + SpawnYawDeg, 0.0), Frame.TransformPosition(SpawnLocalCm));
}

FTransform AMFGrenobleMap::GetFrameTransform() const
{
	return Valley ? Valley->GetComponentTransform() : GetActorTransform();
}

FVector AMFGrenobleMap::ToWorld(double EastM, double NorthM, double UpM) const
{
	const FTransform Frame = Valley ? Valley->GetComponentTransform() : GetActorTransform();
	return Frame.TransformPosition(FVector(EastM * 100.0, -NorthM * 100.0, UpM * 100.0));
}

bool AMFGrenobleMap::GetWaterSurfaceZ(const FVector& WorldLocation, float& OutZ) const
{
	if (!Valley || WaterByCell.IsEmpty())
	{
		return false;
	}
	const FTransform Frame = Valley->GetComponentTransform();
	const FVector Local = Frame.InverseTransformPosition(WorldLocation);
	const FVector2f P(static_cast<float>(Local.X), static_cast<float>(Local.Y));
	const TArray<FWaterTriangle>* Cell = WaterByCell.Find(WaterCellOf(P));
	if (!Cell)
	{
		return false;
	}
	const auto Side = [](const FVector2f& A, const FVector2f& B, const FVector2f& Q)
	{
		return (B.X - A.X) * (Q.Y - A.Y) - (B.Y - A.Y) * (Q.X - A.X);
	};
	for (const FWaterTriangle& Water : *Cell)
	{
		const float D1 = Side(Water.A, Water.B, P);
		const float D2 = Side(Water.B, Water.C, P);
		const float D3 = Side(Water.C, Water.A, P);
		const bool bHasNegative = D1 < 0.f || D2 < 0.f || D3 < 0.f;
		const bool bHasPositive = D1 > 0.f || D2 > 0.f || D3 > 0.f;
		if (!(bHasNegative && bHasPositive))
		{
			OutZ = static_cast<float>(Frame.TransformPosition(FVector(Local.X, Local.Y, Water.Z)).Z);
			return true;
		}
	}
	return false;
}

float AMFGrenobleMap::GetGameHour() const
{
	const UWorld* World = GetWorld();
	const double Elapsed = World && bCycleReady ? FMath::Max(0.0, World->GetTimeSeconds() - CycleEpochSeconds) : 0.0;
	return MFGrenobleCycle::WrapHour(StartGameHour + Elapsed * 24.0 / CycleDurationSeconds);
}

void AMFGrenobleMap::ApplyGrenobleLook()
{
	UWorld* World = GetWorld();
	if (!World || bCycleReady) return;
	CycleEpochSeconds = World->GetTimeSeconds();
	CycleDurationSeconds = 60.0 * FMath::Clamp(DayLengthMinutes, 2.f, 180.f);
#if !UE_BUILD_SHIPPING
	// Only the isolated in-game capture may accelerate the clock. Ordinary launches use game time.
	if (FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Param(FCommandLine::Get(), TEXT("GrenobleCycleProof")))
	{
		StartGameHour = 10.5f;
		CycleDurationSeconds = 22.0;
	}
#endif
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (!CycleSun) CycleSun = *It;
		else It->GetLightComponent()->SetIntensity(0.0f);
	}
	if (!CycleSun) CycleSun = World->SpawnActor<ADirectionalLight>();
	CycleMoon = World->SpawnActor<ADirectionalLight>();
	if (CycleSun)
	{
		auto* SunLight = CastChecked<UDirectionalLightComponent>(CycleSun->GetLightComponent());
		SunLight->SetMobility(EComponentMobility::Movable);
		SunLight->SetAtmosphereSunLight(true);
		SunLight->SetAtmosphereSunLightIndex(0);
		// The engine drops zero-intensity lights, so the moon takes over at night.
		SunLight->SetForwardShadingPriority(2);
		SunLight->SetLightSourceAngle(1.0f);
	}
	if (CycleMoon)
	{
		auto* MoonLight = CastChecked<UDirectionalLightComponent>(CycleMoon->GetLightComponent());
		MoonLight->SetMobility(EComponentMobility::Movable);
		MoonLight->SetAtmosphereSunLight(true);
		MoonLight->SetAtmosphereSunLightIndex(1);
		// Pick a unique fallback during the solar/lunar overlap, not by brightness.
		MoonLight->SetForwardShadingPriority(1);
		MoonLight->SetLightSourceAngle(1.25f);
		MoonLight->SetCastShadows(false);
		MoonLight->SetLightColor(FLinearColor(0.56f, 0.69f, 1.f));
	}
	if (!TActorIterator<ASkyAtmosphere>(World)) World->SpawnActor<ASkyAtmosphere>();

	if (TActorIterator<ASkyLight> It(World); It) CycleSky = *It;
	if (!CycleSky) CycleSky = World->SpawnActor<ASkyLight>();
	if (CycleSky)
	{
		auto* Sky = CycleSky->GetLightComponent();
		Sky->SetMobility(EComponentMobility::Movable);
		Sky->SetRealTimeCaptureEnabled(true); // engine time-slicing, no manual recapture per tick
	}

	if (TActorIterator<AExponentialHeightFog> It(World); It) CycleFog = *It;
	if (!CycleFog) CycleFog = World->SpawnActor<AExponentialHeightFog>();
	if (CycleFog)
	{
		CycleFog->SetActorLocation(Valley->GetComponentLocation());
		auto* Fog = CycleFog->GetComponent();
		Fog->SetFogHeightFalloff(0.12f);
		Fog->SetFogMaxOpacity(0.65f);
		Fog->SetDirectionalInscatteringStartDistance(2100.f);
		Fog->SetVolumetricFog(false);
	}

	FPostProcessSettings& PP = Grading->Settings;
	PP.bOverride_AutoExposureBias = true;
	PP.bOverride_BloomIntensity = true;
	PP.bOverride_BloomThreshold = true;
	PP.BloomThreshold = 0.93f;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.16f;
	PP.bOverride_ColorGainShadows = true;
	PP.bOverride_ColorGainHighlights = true;

	bCycleReady = true;
	UpdateDayNight();
	UE_LOG(LogTemp, Display, TEXT("Grenoble cycle: active, starts %.2f game hour, %.0f s/day, simulation time only."), StartGameHour, CycleDurationSeconds);
}

void AMFGrenobleMap::UpdateDayNight()
{
	if (!bCycleReady) return;
	const float Hour = GetGameHour();
	const MFGrenobleCycle::FLight L = MFGrenobleCycle::Sample(Hour);
	if (CycleSun)
	{
		// Compass bearings run east -> south -> west above the horizon, not a spin on the same spot.
		CycleSun->SetActorRotation(FRotator(-L.Elevation, L.Bearing + 90.f, 0.f));
		auto* Sun = CycleSun->GetLightComponent();
		Sun->SetIntensity(FMath::Lerp(0.0f, 9.0f, L.Day));
		Sun->SetLightColor(FMath::Lerp(FLinearColor(1.f, 0.59f, 0.32f), FLinearColor(1.0f, 0.96f, 0.88f),
			1.f - L.Twilight * 0.79f));
	}
	if (CycleMoon)
	{
		CycleMoon->SetActorRotation(FRotator(-FMath::Clamp(12.f - L.Elevation * 0.66f, 8.f, 55.f), L.Bearing + 250.f, 0.f));
		CycleMoon->GetLightComponent()->SetIntensity((1.f - L.Day) * 0.38f);
	}
	if (CycleSky)
	{
		auto* Sky = CycleSky->GetLightComponent();
		Sky->SetIntensity(FMath::Lerp(0.96f, 1.40f, L.Day));
		Sky->SetLightColor(FMath::Lerp(FLinearColor(0.56f, 0.67f, 1.0f), FLinearColor(0.82f, 0.90f, 1.0f), L.Day));
	}
	if (CycleFog)
	{
		auto* Fog = CycleFog->GetComponent();
		Fog->SetFogDensity(FMath::Lerp(0.0105f, 0.0065f, L.Day) + 0.0025f * L.Twilight);
		Fog->SetFogInscatteringColor(FMath::Lerp(
			FMath::Lerp(FLinearColor(0.045f, 0.056f, 0.100f), FLinearColor(0.29f, 0.172f, 0.115f), L.Day), 
			FLinearColor(0.20f, 0.088f, 0.124f), L.Twilight * 0.73f));
		Fog->SetDirectionalInscatteringColor(FMath::Lerp(FLinearColor(0.089f, 0.112f, 0.168f),
			FLinearColor(0.48f, 0.31f, 0.18f), L.Day));
	}
	FPostProcessSettings& PP = Grading->Settings;
	PP.AutoExposureBias = FMath::Lerp(0.22f, -0.10f, L.Day);
	PP.BloomIntensity = FMath::Lerp(0.73f, 0.40f, L.Day);
	PP.ColorGainShadows = FMath::Lerp(FVector4(0.83, 0.92, 1.19, 1.0), FVector4(0.96, 0.99, 1.04, 1.0), L.Day);
	PP.ColorGainHighlights = FMath::Lerp(FVector4(1.04, 1.01, 0.99, 1.0), FVector4(1.025, 1.0, 0.96, 1.0), L.Day);
	UpdateCycleLights(L.Lamps);
	UpdateCycleProof(Hour, L.Elevation);
}

void AMFGrenobleMap::UpdateCycleLights(float Strength)
{
	NightLightingStrength = Strength;
	const bool bShowHeads = Strength >= 0.075f;
	if (LampHeadSet && bShowHeads != bLampHeadsLit)
	{
		bLampHeadsLit = bShowHeads;
		LampHeadSet->SetMaterial(0, MaterialFor(bShowHeads ? TEXT("lamp_head") : TEXT("lamp_head_day")));
		if (bShowHeads) bLampLightsReported = false;
	}
	const float Output = FMath::RoundToFloat(Strength * 32.f) / 32.f;
	if (!FMath::IsNearlyEqual(Output, LastLampOutput))
	{
		if (Output <= 0.0f)
		{
			for (int32 I = 0; I < LampLights.Num(); ++I)
			{
				if (LightLamp[I] != INDEX_NONE) Lamps[LightLamp[I]].Light = INDEX_NONE;
				LightLamp[I] = INDEX_NONE;
				LampLights[I]->SetVisibility(false);
			}
		}
		for (USpotLightComponent* Light : LampLights) Light->SetIntensity(5800.f * Output);
		LastLampOutput = Output;
	}

	// Headlight lenses (players, AI, buses, trams) and rear braking remain unchanged.
	// Only the two authored player projectors use a daytime running setting; the full beam is on all night.
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (const APawn* Rider = PC ? PC->GetPawn() : nullptr)
	{
		TInlineComponentArray<USpotLightComponent*, 8> VehicleLights;
		Rider->GetComponents(VehicleLights);
		for (USpotLightComponent* Light : VehicleLights)
		{
			const bool bStunt = Light->GetFName() == TEXT("StuntHeadBeam");
			if (!bStunt && Light->GetFName() != TEXT("NossenBetaHeadBeam")) continue;
			const float Lumens = FMath::Lerp(230.f, bStunt ? 2600.f : 3550.f, Output);
			if (!FMath::IsNearlyEqual(Light->Intensity, Lumens, 1.f)) Light->SetIntensity(Lumens);
		}
	}
}

void AMFGrenobleMap::UpdateCycleProof(float Hour, float Elevation)
{
#if !UE_BUILD_SHIPPING
	static const bool bProof = FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Param(FCommandLine::Get(), TEXT("GrenobleCycleProof"));
	if (!bProof || FScreenshotRequest::IsScreenshotRequested()) return;
	const int32 Phase = Hour >= 12.f && Hour < 16.f && Elevation > 35.f ? 0
		: Hour >= 17.4f && Hour < 18.1f ? 1
		: Hour >= 22.f && Hour < 23.8f ? 2 : Hour >= 5.9f && Hour < 7.3f ? 3 : INDEX_NONE;
	if (Phase == INDEX_NONE || (CycleProofDone & (1 << Phase)) != 0) return;
	CycleProofDone |= (1 << Phase);
	static const TCHAR* Names[] = { TEXT("GrenobleCycle-01-Day.png"), TEXT("GrenobleCycle-02-Dusk.png"),
		TEXT("GrenobleCycle-03-Night.png"), TEXT("GrenobleCycle-04-Dawn.png") };
	UE_LOG(LogTemp, Display, TEXT("Grenoble cycle proof %s hour=%.3f sun=%.2f lamp output=%.3f all heads glowing=%d of %d"),
		Names[Phase], Hour, Elevation, LastLampOutput, bLampHeadsLit && LampHeadSet ? LampHeadSet->GetInstanceCount() : 0, Lamps.Num());
	FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir() / Names[Phase], false, false);
#else
	(void)Hour;
	(void)Elevation;
#endif
}

bool AMFGrenobleMap::LoadPlaces()
{
	if (bPlacesRead)
	{
		return Places.Num() > 0;
	}
	bPlacesRead = true;
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / PlacesFile);
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble: no places file at %s (build it with Tools/Grenoble/build_grenoble_lieux.py): no dealers, stations or taxi"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Document;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!FJsonSerializer::Deserialize(Reader, Document) || !Document.IsValid() || !Document->TryGetArrayField(TEXT("places"), Items) || !Items)
	{
		UE_LOG(LogTemp, Error, TEXT("Grenoble: %s is not a places file"), *Path);
		return false;
	}

	const auto ReadPoint = [](const FJsonObject& Item, const TCHAR* Field, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Item.TryGetArrayField(Field, Values) || !Values || Values->Num() != 3)
		{
			return false;
		}
		Out = FVector((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber());
		return true;
	};
	constexpr int32 KindCount = static_cast<int32>(EMFGrenoblePlaceKind::Count);
	static const TCHAR* const Kinds[KindCount] = {
		TEXT("dealer"), TEXT("garage"), TEXT("parts"), TEXT("station"), TEXT("taxi"), TEXT("delivery"), TEXT("supplier"), TEXT("police")
	};
	const auto KindOf = [](const FString& Name)
	{
		for (int32 Index = 0; Index < KindCount; ++Index)
		{
			if (Name.Equals(Kinds[Index], ESearchCase::CaseSensitive))
			{
				return Index;
			}
		}
		return static_cast<int32>(INDEX_NONE);
	};
	int32 Counts[KindCount] = {};
	int32 Skipped = 0;
	for (const TSharedPtr<FJsonValue>& Value : *Items)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			++Skipped;
			continue;
		}
		const FJsonObject& Item = **Object;
		FMFGrenoblePlace Place;
		FString Kind;
		double Yaw = 0.0;
		double StandYaw = 0.0;
		double Width = 8.0;
		const int32 KindIndex = Item.TryGetStringField(TEXT("kind"), Kind) ? KindOf(Kind) : static_cast<int32>(INDEX_NONE);
		if (KindIndex == INDEX_NONE || !Item.TryGetStringField(TEXT("id"), Place.Id) || !Item.TryGetStringField(TEXT("name"), Place.Name)
			|| !ReadPoint(Item, TEXT("road"), Place.RoadM) || !ReadPoint(Item, TEXT("stand"), Place.StandM)
			|| !Item.TryGetNumberField(TEXT("yaw"), Yaw) || !Item.TryGetNumberField(TEXT("standYaw"), StandYaw))
		{
			++Skipped;
			continue;
		}
		Place.Kind = static_cast<EMFGrenoblePlaceKind>(KindIndex);
		Item.TryGetStringField(TEXT("brand"), Place.Brand);
		Item.TryGetStringField(TEXT("address"), Place.Address);
		Item.TryGetStringField(TEXT("goods"), Place.Goods);
		Item.TryGetBoolField(TEXT("fictional"), Place.bFictional);
		Item.TryGetNumberField(TEXT("roadWidth"), Width);
		Place.RoadYawDeg = static_cast<float>(Yaw);
		Place.StandYawDeg = static_cast<float>(StandYaw);
		Place.RoadWidthM = static_cast<float>(Width);
		++Counts[KindIndex];
		Places.Add(MoveTemp(Place));
	}
	BuildStationSigns();
	UE_LOG(LogTemp, Display, TEXT("Grenoble places: %d dealers, %d garage, %d parts shop, %d petrol stations, %d taxi stops, %d delivery shops, %d warehouses, %d police (%d skipped) from %s"),
		Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], Counts[5], Counts[6], Counts[7], Skipped, *Path);
	return Places.Num() > 0;
}

const FMFGrenoblePlace* AMFGrenobleMap::FindPlace(const FString& Id) const
{
	return Places.FindByPredicate([&Id](const FMFGrenoblePlace& Place) { return Place.Id == Id; });
}

FTransform AMFGrenobleMap::GetRoadTransform(const FMFGrenoblePlace& Place) const
{
	const FTransform Frame = Valley ? Valley->GetComponentTransform() : GetActorTransform();
	return FTransform(FRotator(0.0, Frame.Rotator().Yaw + Place.RoadYawDeg, 0.0), ToWorld(Place.RoadM.X, Place.RoadM.Y, Place.RoadM.Z));
}

FTransform AMFGrenobleMap::GetStandTransform(const FMFGrenoblePlace& Place) const
{
	const FTransform Frame = Valley ? Valley->GetComponentTransform() : GetActorTransform();
	return FTransform(FRotator(0.0, Frame.Rotator().Yaw + Place.StandYawDeg, 0.0), ToWorld(Place.StandM.X, Place.StandM.Y, Place.StandM.Z));
}

FLinearColor AMFGrenobleMap::BrandColor(const FString& Brand)
{
	// Makes.
	if (Brand == TEXT("Yamaha"))        return FLinearColor(0.03f, 0.16f, 0.9f);
	if (Brand == TEXT("Suzuki"))        return FLinearColor(1.f, 0.78f, 0.02f);
	if (Brand == TEXT("Honda"))         return FLinearColor(0.9f, 0.03f, 0.04f);
	if (Brand == TEXT("Kawasaki"))      return FLinearColor(0.32f, 0.86f, 0.04f);
	if (Brand == TEXT("KTM"))           return FLinearColor(1.f, 0.36f, 0.02f);
	if (Brand == TEXT("Ducati"))        return FLinearColor(0.82f, 0.02f, 0.03f);
	if (Brand == TEXT("Triumph"))       return FLinearColor(0.86f, 0.87f, 0.9f);
	if (Brand == TEXT("BMW Motorrad"))  return FLinearColor(0.08f, 0.45f, 0.95f);
	// Petrol.
	if (Brand == TEXT("Esso"))          return FLinearColor(0.86f, 0.04f, 0.07f);
	if (Brand == TEXT("Eni"))           return FLinearColor(1.f, 0.8f, 0.02f);
	if (Brand == TEXT("TotalEnergies")) return FLinearColor(0.96f, 0.3f, 0.04f);
	if (Brand == TEXT("Intermarché"))   return FLinearColor(0.86f, 0.05f, 0.05f);
	if (Brand == TEXT("Carrefour"))     return FLinearColor(0.04f, 0.28f, 0.78f);
	return FLinearColor(0.05f, 0.85f, 0.9f);
}

FString AMFGrenobleMap::BrandLabel(const FString& Brand)
{
	if (Brand == TEXT("BMW Motorrad"))  return TEXT("BMW");
	if (Brand == TEXT("Eni"))           return TEXT("ENILIVE");
	if (Brand == TEXT("TotalEnergies")) return TEXT("TotalEnergies");
	if (Brand == TEXT("Intermarché"))   return TEXT("INTERMARCHÉ");
	return Upper(Brand);
}

void AMFGrenobleMap::BuildStationSigns()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	if (!Cube || !Cylinder || !Plain)
	{
		return;
	}
	// Ghosts: the bike rides through them, ground traces never see them, and they stay out of the shadows.
	const auto AddPiece = [this](UStaticMesh* Mesh, UMaterialInterface* Base, const FLinearColor& Colour, const FTransform& Frame,
		const FVector& CentreM, const FVector& SizeM)
	{
		UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this);
		Piece->SetupAttachment(Root);
		Piece->SetStaticMesh(Mesh);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetCanEverAffectNavigation(false);
		Piece->SetCastShadow(false);
		Piece->bAffectDistanceFieldLighting = false;
		if (Base)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, this);
			Mid->SetVectorParameterValue(TEXT("Color"), Colour);
			Piece->SetMaterial(0, Mid);
		}
		AddInstanceComponent(Piece);
		Piece->RegisterComponent();
		Piece->SetWorldTransform(MFGrenoble::FitBox(Mesh, SizeM * 100.0, CentreM * 100.0, FRotator::ZeroRotator) * Frame);
		StationSigns.Add(Piece);
	};
	const auto AddText = [this](const FString& Words, const FLinearColor& Colour, float SizeCm, const FTransform& Frame, const FVector& AtM, float YawDeg)
	{
		UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this);
		Label->SetupAttachment(Root);
		Label->SetText(FText::FromString(Words));
		Label->SetHorizontalAlignment(EHTA_Center);
		Label->SetVerticalAlignment(EVRTA_TextCenter);
		Label->SetWorldSize(SizeCm);
		Label->SetTextRenderColor(Colour.ToFColor(true));
		Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Label->SetCastShadow(false);
		AddInstanceComponent(Label);
		Label->RegisterComponent();
		Label->SetWorldTransform(FTransform(FRotator(0.f, YawDeg, 0.f), AtM * 100.0) * Frame);
		StationSigns.Add(Label);
	};

	int32 Count = 0;
	for (const FMFGrenoblePlace& Place : Places)
	{
		if (Place.Kind != EMFGrenoblePlaceKind::Station)
		{
			continue;
		}
		// X points from the pavement to the road: the panel stands across the pavement, so riders read it coming
		// either way along the street.
		const FTransform Frame = GetStandTransform(Place);
		const FLinearColor Colour = BrandColor(Place.Brand);
		// Black letters on the glowing panel: lit white text goes dark at dusk.
		const FLinearColor Ink(0.012f, 0.012f, 0.016f);
		AddPiece(Cylinder, Plain, FLinearColor(0.03f, 0.032f, 0.036f), Frame, FVector(0.0, 0.0, 2.0), FVector(0.2, 0.2, 4.0));
		AddPiece(Cube, Glow ? Glow : Plain, Colour, Frame, FVector(0.0, 0.0, 4.45), FVector(2.0, 0.3, 1.1));
		AddPiece(Cube, Plain, FLinearColor(0.02f, 0.022f, 0.026f), Frame, FVector(0.0, 0.0, 3.82), FVector(2.04, 0.34, 0.16));
		for (const float Side : { 1.f, -1.f })
		{
			AddText(BrandLabel(Place.Brand), Ink, 36.f, Frame, FVector(0.0, Side * 0.16, 4.55), Side * 90.f);
			AddText(TEXT("STATION · TP"), Ink, 15.f, Frame, FVector(0.0, Side * 0.16, 4.17), Side * 90.f);
		}
		++Count;
	}

	// The delivery shops, the warehouses and the police: a hanging sign over the pavement, across it like the
	// totems, its name and what it is about on both faces.
	int32 Shops = 0;
	for (const FMFGrenoblePlace& Place : Places)
	{
		if (Place.Kind != EMFGrenoblePlaceKind::Delivery && Place.Kind != EMFGrenoblePlaceKind::Supplier && Place.Kind != EMFGrenoblePlaceKind::Police)
		{
			continue;
		}
		// 2.4 m along the pavement: the stand itself is where a warehouse's worker waits with the order.
		const FTransform Frame = FTransform(FVector(0.0, 240.0, 0.0)) * GetStandTransform(Place);
		const FLinearColor Colour = PlaceColor(Place);
		const FLinearColor Ink(0.012f, 0.012f, 0.016f);
		const bool bPolice = Place.Kind == EMFGrenoblePlaceKind::Police;
		const FString Title = bPolice ? Upper(Place.Name) : Place.Name;
		const float TitleCm = bPolice ? 24.f : 17.f;
		const double Width = FMath::Clamp(Title.Len() * TitleCm * 0.0055 + 0.4, 2.2, 3.6);
		FString Line;
		switch (Place.Kind)
		{
		case EMFGrenoblePlaceKind::Supplier: Line = TEXT("ENTREPÔT · CHARGEMENT"); break;
		case EMFGrenoblePlaceKind::Police:
		{
			FString Street = Place.Address;
			Street.RemoveFromEnd(TEXT(", Grenoble"));
			Line = Street.IsEmpty() ? FString(TEXT("POLICE")) : Upper(Street);
			break;
		}
		default:
			Line = Place.Goods == TEXT("sugar") ? FString(TEXT("SUCRE · LIVRAISONS"))
				: Place.Goods == TEXT("tea") ? FString(TEXT("TISANES · LIVRAISONS"))
				: FString(TEXT("SUCRE & TISANES · LIVRAISONS"));
			break;
		}
		AddPiece(Cylinder, Plain, FLinearColor(0.03f, 0.032f, 0.036f), Frame, FVector(0.0, 0.0, 1.6), FVector(0.16, 0.16, 3.2));
		AddPiece(Cube, Glow ? Glow : Plain, Colour, Frame, FVector(0.0, 0.0, 3.62), FVector(Width, 0.24, 0.9));
		AddPiece(Cube, Plain, FLinearColor(0.02f, 0.022f, 0.026f), Frame, FVector(0.0, 0.0, 4.11), FVector(Width + 0.04, 0.28, 0.08));
		for (const float Side : { 1.f, -1.f })
		{
			AddText(Title, Ink, TitleCm, Frame, FVector(0.0, Side * 0.13, 3.76), Side * 90.f);
			AddText(Line, Ink, 12.f, Frame, FVector(0.0, Side * 0.13, 3.4), Side * 90.f);
		}
		++Shops;
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble: %d petrol station signs, %d shop, warehouse and police signs"), Count, Shops);
}

FLinearColor AMFGrenobleMap::PlaceColor(const FMFGrenoblePlace& Place)
{
	switch (Place.Kind)
	{
	case EMFGrenoblePlaceKind::Delivery:
		return Place.Goods == TEXT("sugar") ? FLinearColor(1.f, 0.42f, 0.66f)
			: Place.Goods == TEXT("tea") ? FLinearColor(0.32f, 0.85f, 0.38f)
			: FLinearColor(1.f, 0.7f, 0.22f);
	case EMFGrenoblePlaceKind::Supplier: return FLinearColor(0.85f, 0.5f, 0.18f);
	case EMFGrenoblePlaceKind::Police: return FLinearColor(0.15f, 0.38f, 1.f);
	default: return BrandColor(Place.Brand);
	}
}
