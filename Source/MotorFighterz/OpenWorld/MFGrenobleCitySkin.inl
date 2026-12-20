#pragma once

// Grenoble's data emits four dedicated vertices for each flat wall edge. Reuse those
// vertices and the original wall component: only paint coordinates and vertex colors change.
#include "ProceduralMeshComponent.h"

namespace MFGrenobleCitySkin
{
	struct FCoverage
	{
		int32 Faces = 0;
		int32 Painted = 0;
		int32 Variants[6] = {};
		double Area = 0.0;
		double PaintedArea = 0.0;

		void Paint(FProcMeshSection& Section)
		{
			auto& Vertices = Section.ProcVertexBuffer;
			for (FProcMeshVertex& V : Vertices) V.Color = FColor(0, 0, 0, 0); // conservative fallback for unknown topology
			uint32 RingSeed = 0;
			for (int32 I = 0; I + 3 < Vertices.Num(); I += 4)
			{
				FProcMeshVertex& A = Vertices[I];
				FProcMeshVertex& B = Vertices[I + 1];
				FProcMeshVertex& C = Vertices[I + 2];
				FProcMeshVertex& D = Vertices[I + 3];
				// Map data guarantees dedicated wall corner ordering; validate and skip any future unrecognized version.
				const double Height = D.Position.Z - A.Position.Z;
				const double Width = FVector::Dist2D(A.Position, B.Position);
				if (Width < 1.0 || Height < 1.0 || FMath::Abs(B.Position.Z - A.Position.Z) > 3.0
					|| FMath::Abs(C.Position.Z - D.Position.Z) > 3.0 || FMath::Abs(A.Normal.Z) > 0.04
					|| FVector::DistSquared2D(A.Position, D.Position) > 9.0 || FVector::DistSquared2D(B.Position, C.Position) > 9.0) continue;
				++Faces;
				Area += Width * Height;
				const auto Hash = [](const FVector& P)
				{
					return GetTypeHash(FIntVector(FMath::FloorToInt(P.X / 50.0),
						FMath::FloorToInt(P.Y / 50.0), FMath::FloorToInt(P.Z / 25.0)));
				};
				// The perimeter U starts at zero at the beginning of each independent building ring.
				if (!RingSeed || FMath::Abs(A.UV0.X) <= 0.0001) RingSeed = Hash(A.Position);
				if (Width < 145.0 || Height < 270.0) continue;
				const bool bIndustrial = Height < 475.0 || (Width > 3200.0 && Height < 1250.0);
				const int32 Variant = bIndustrial ? 5 : Height > 2400.0 ? 4 : static_cast<int32>((RingSeed >> 9) % 4);
				const double FloorPitch = bIndustrial ? 355.0 : Variant == 4 ? 315.0 : 295.0;
				const double BayPitch = bIndustrial ? 360.0 : Variant == 4 ? 221.0 : Variant == 1 ? 206.0 : 229.0;
				const int32 Floors = FMath::Clamp(FMath::RoundToInt(Height / FloorPitch), 1, 96);
				const int32 Bays = FMath::Clamp(FMath::RoundToInt(Width / BayPitch), 1, 96);
				const uint32 EdgeSeed = Hash((A.Position + B.Position) * 0.5);
				const uint8 Shade = static_cast<uint8>(47 + RingSeed % 161);
				const uint8 Pattern = static_cast<uint8>((EdgeSeed >> 11) & 255);
				const uint8 Material = static_cast<uint8>((Variant + 1) * 32);
				A.UV0 = FVector2D(0.0, 0.0);
				B.UV0 = FVector2D(Bays, 0.0);
				C.UV0 = FVector2D(Bays, Floors);
				D.UV0 = FVector2D(0.0, Floors);
				A.Color = B.Color = FColor(Material, Shade, Pattern, 0);
				C.Color = D.Color = FColor(Material, Shade, Pattern, 255);
				++Painted;
				++Variants[Variant];
				PaintedArea += Width * Height;
			}
		}

		void Log(bool bMaterialLoaded) const
		{
			UE_LOG(LogTemp, Display, TEXT("GrenobleCitySkin: material=%s, %d/%d survey wall faces (%0.1f%% of measured area); stone=%d, brick=%d, cream=%d, alpine=%d, offices=%d, workshops=%d; no extra geometry or collision."),
				bMaterialLoaded ? TEXT("loaded") : TEXT("fallback"), Painted, Faces, Area > 0.0 ? PaintedArea * 100.0 / Area : 0.0,
				Variants[0], Variants[1], Variants[2], Variants[3], Variants[4], Variants[5]);
		}
	};
}
