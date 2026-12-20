// Grenoble longitudinal road paint. Existing road surface shapes and collision are untouched.
#include "MFGrenobleMap.h"

#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/MemoryReader.h"

void AMFGrenobleMap::LoadRoadPaint()
{
	const FString Path = FPaths::ProjectContentDir() / TEXT("NossenData/Grenoble/grenoble_marquages.mfrm");
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		UE_LOG(LogTemp, Warning, TEXT("GrenobleRoadPaint: missing atlas, original roads retained."));
		return;
	}
	const auto Invalid = []()
	{
		UE_LOG(LogTemp, Warning, TEXT("GrenobleRoadPaint: invalid atlas, original roads retained."));
	};
	if (Bytes.Num() < 24 || Bytes.Num() > 12 * 1024 * 1024 || FMemory::Memcmp(Bytes.GetData(), "MFRM", 4) != 0)
	{
		Invalid();
		return;
	}
	FMemoryReader In(Bytes);
	In.Seek(4);
	uint32 Version = 0, TileCount = 0, Dashes = 0, Solid = 0, Ribbons = 0;
	In << Version << TileCount << Dashes << Solid << Ribbons;
	if (Version != 1 || TileCount == 0 || TileCount > 600)
	{
		Invalid();
		return;
	}
	struct FTile
	{
		int32 X = 0, Y = 0;
		uint32 Vertices = 0, Indices = 0;
		int64 VertexOffset = 0, IndexOffset = 0;
	};
	TArray<FTile> Tiles;
	TSet<FIntPoint> Seen;
	int32 TriangleCount = 0;
	Tiles.Reserve(static_cast<int32>(TileCount));
	for (uint32 I = 0; I < TileCount; ++I)
	{
		FTile& T = Tiles.AddDefaulted_GetRef();
		In << T.X << T.Y << T.Vertices << T.Indices;
		T.VertexOffset = In.Tell();
		T.IndexOffset = T.VertexOffset + static_cast<int64>(T.Vertices) * 12;
		const int64 End = T.IndexOffset + static_cast<int64>(T.Indices) * 4;
		const FIntPoint Grid(T.X,T.Y);
		if (In.IsError() || FMath::Abs(static_cast<int64>(T.X)) > 20 || FMath::Abs(static_cast<int64>(T.Y)) > 20 || Seen.Contains(Grid)
			|| T.Vertices < 3 || T.Vertices > 75000 || T.Indices < 3 || T.Indices > 270000 || T.Indices % 3 || End > In.TotalSize())
		{
			Invalid();
			return;
		}
		Seen.Add(Grid);
		for (uint32 V = 0; V < T.Vertices; ++V)
		{
			float Pt[3];
			FMemory::Memcpy(Pt, Bytes.GetData() + T.VertexOffset + static_cast<int64>(V) * 12, 12);
			if (!FMath::IsFinite(Pt[0]) || !FMath::IsFinite(Pt[1]) || !FMath::IsFinite(Pt[2])
				|| FMath::Abs(Pt[0]) > 380000.f || FMath::Abs(Pt[1]) > 380000.f || FMath::Abs(Pt[2]) > 200000.f)
			{
				Invalid();
				return;
			}
		}
		for (uint32 N = 0; N < T.Indices; ++N)
		{
			uint32 V;
			FMemory::Memcpy(&V, Bytes.GetData() + T.IndexOffset + static_cast<int64>(N) * 4, 4);
			if (V >= T.Vertices)
			{
				Invalid();
				return;
			}
		}
		TriangleCount += static_cast<int32>(T.Indices / 3);
		In.Seek(End);
	}
	if (In.Tell() != In.TotalSize())
	{
		Invalid();
		return;
	}
	UMaterialInterface* Paint = MaterialFor(TEXT("road_paint"));
	if (!Paint) return;

	for (const FTile& T : Tiles)
	{
		FProcMeshSection PaintSurface;
		PaintSurface.bEnableCollision = false;
		PaintSurface.ProcVertexBuffer.Reserve(static_cast<int32>(T.Vertices));
		for (uint32 V = 0; V < T.Vertices; ++V)
		{
			float Pt[3];
			FMemory::Memcpy(Pt, Bytes.GetData() + T.VertexOffset + static_cast<int64>(V) * 12, 12);
			FProcMeshVertex& Out = PaintSurface.ProcVertexBuffer.AddDefaulted_GetRef();
			Out.Position = FVector(Pt[0], Pt[1], Pt[2]);
			Out.Normal = FVector::UpVector;
			Out.Tangent = FProcMeshTangent(FVector::ForwardVector, false);
			Out.Color = FColor::White;
			Out.UV0 = FVector2D(0.5, 0.5);
			PaintSurface.SectionLocalBox += Out.Position;
		}
		PaintSurface.ProcIndexBuffer.SetNumUninitialized(static_cast<int32>(T.Indices));
		FMemory::Memcpy(PaintSurface.ProcIndexBuffer.GetData(), Bytes.GetData() + T.IndexOffset, static_cast<int64>(T.Indices) * 4);
		const FName MeshName(*FString::Printf(TEXT("GrenobleRoadPaint_%d_%d"), T.X, T.Y));
		UProceduralMeshComponent* Overlay = NewObject<UProceduralMeshComponent>(this, MeshName);
		Overlay->SetupAttachment(Valley);
		Overlay->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Overlay->SetGenerateOverlapEvents(false);
		Overlay->SetCanEverAffectNavigation(false);
		Overlay->SetCastShadow(false);
		Overlay->bAffectDistanceFieldLighting = false;
		Overlay->bAffectDynamicIndirectLighting = false;
		Overlay->SetCullDistance(60000.f);
		Overlay->GetBodySetup()->bNeverNeedsCookedCollisionData = true;
		Overlay->SetProcMeshSection(0, PaintSurface);
		Overlay->SetMaterial(0, Paint);
		AddInstanceComponent(Overlay);
		Overlay->RegisterComponent();
	}
	UE_LOG(LogTemp, Display, TEXT("GrenobleRoadPaint: %d visual-only tiles, %d triangles, %u dashes, %u solid intervals, %u road ribbons; no collision."),
		Tiles.Num(), TriangleCount, Dashes, Solid, Ribbons);
}
