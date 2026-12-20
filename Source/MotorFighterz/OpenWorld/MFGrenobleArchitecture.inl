#pragma once

// Original Garage 38 architecture. Uses the loaded Grenoble survey walls/roof contours,
// never writes the survey file and never changes the collision or navigation geometry.
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"

namespace MFGrenobleArchitecture
{
	enum class EFinish : uint8
	{
		Plaster, Brick, Stucco, Slate, Terracotta, Zinc, Limestone, Iron, Glass, Warm, Count
	};
	inline constexpr const TCHAR* Finishes[] = {
		TEXT("craft_plaster"), TEXT("craft_brick"), TEXT("craft_stucco"), TEXT("craft_slate"),
		TEXT("craft_terracotta"), TEXT("craft_zinc"), TEXT("craft_limestone"), TEXT("craft_iron"),
		TEXT("craft_glass"), TEXT("story_warm_window")
	};

	struct FFront
	{
		FVector Base, Across, Outward;
		double Width, Height, Score;
		uint32 Seed;
	};
	struct FRoof
	{
		FVector Centre, Along, Across;
		double HalfLength, HalfWidth;
		uint32 Seed;
	};

	inline uint32 SeedAt(const FVector& Location)
	{
		const FIntVector Grid(FMath::FloorToInt(Location.X / 83.0),
			FMath::FloorToInt(Location.Y / 83.0), FMath::FloorToInt(Location.Z / 83.0));
		return GetTypeHash(Grid);
	}
	inline FIntPoint CellOf(const FVector& Location)
	{
		constexpr double CellCm = 24000.0;
		return FIntPoint(FMath::FloorToInt(Location.X / CellCm), FMath::FloorToInt(Location.Y / CellCm));
	}

	struct FParts
	{
		FProcMeshSection Sections[static_cast<int32>(EFinish::Count)];

		void Face(EFinish Finish, std::initializer_list<FVector> Points, const FVector& Outward)
		{
			const FVector* P = Points.begin();
			FVector Normal = FVector::CrossProduct(P[1] - P[0], P[2] - P[0]).GetSafeNormal();
			if (Normal.IsNearlyZero()) return;
			const bool bReverse = FVector::DotProduct(Normal, Outward) >= 0.0;
			if (!bReverse) Normal *= -1.0;
			FProcMeshSection& Section = Sections[static_cast<int32>(Finish)];
			const uint32 Start = static_cast<uint32>(Section.ProcVertexBuffer.Num());
			const FVector Tangent = FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			const FVector Bitangent = FVector::CrossProduct(Normal, Tangent);
			for (const FVector& Position : Points)
			{
				FProcMeshVertex& V = Section.ProcVertexBuffer.AddDefaulted_GetRef();
				V.Position = Position;
				V.Normal = Normal;
				V.Tangent = FProcMeshTangent(Tangent, false);
				V.UV0 = FVector2D(FVector::DotProduct(Position, Tangent), FVector::DotProduct(Position, Bitangent)) * 0.0025;
				V.Color = FColor::White;
				Section.SectionLocalBox += Position;
			}
			const auto Append = [&](uint32 A, uint32 B, uint32 C)
			{
				Section.ProcIndexBuffer.Add(Start + A);
				Section.ProcIndexBuffer.Add(Start + (bReverse ? C : B));
				Section.ProcIndexBuffer.Add(Start + (bReverse ? B : C));
			};
			Append(0, 1, 2);
			if (Points.size() == 4) Append(0, 2, 3);
			Section.bEnableCollision = false;
		}

		void Triangle(EFinish Finish, const FVector& A, const FVector& B, const FVector& C, const FVector& Outward)
		{
			Face(Finish, {A, B, C}, Outward);
		}

		void Quad(EFinish Finish, const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Outward)
		{
			Face(Finish, {A, B, C, D}, Outward);
		}
	};

	class FBuilder
	{
	public:
		TMap<FIntPoint, TArray<FFront>> Fronts;
		TMap<FIntPoint, TArray<FRoof>> Roofs;
		int32 RoofStyles[3] = {0, 0, 0};
		int32 FrontStyles[3] = {0, 0, 0};

		void CollectWalls(const FProcMeshSection& Section)
		{
			const auto& I = Section.ProcIndexBuffer;
			const auto& V = Section.ProcVertexBuffer;
			for (int32 K = 0; K + 2 < I.Num(); K += 3)
			{
				const FProcMeshVertex& First = V[I[K]];
				FVector A = First.Position, B = V[I[K + 1]].Position, C = V[I[K + 2]].Position;
				if (A.Z > B.Z) Swap(A, B);
				if (B.Z > C.Z) Swap(B, C);
				if (A.Z > B.Z) Swap(A, B);
				const double Height = C.Z - B.Z;
				const FVector Delta(B.X - A.X, B.Y - A.Y, 0.0);
				const double Span = Delta.Size();
				if (Height < 525.0 || Height > 3100.0 || B.Z - A.Z > 15.0 || Span < 620.0 || Span > 5600.0
					|| FMath::Abs(First.Normal.Z) > 0.04) continue;
				const FVector Centre = (A + B) * 0.5;
				const FVector Out = FVector(First.Normal.X, First.Normal.Y, 0.0).GetSafeNormal();
				if (Out.IsNearlyZero()) continue;
				const FVector Across = FVector::CrossProduct(FVector::UpVector, Out);
				const uint32 Seed = SeedAt(Centre);
				const double Score = FMath::Min(Span, 1650.0) + FMath::Min(Height, 1350.0) * 0.6 + (Seed % 503);
				Fronts.FindOrAdd(CellOf(Centre)).Add({ Centre, Across, Out, Span, Height, Score, Seed });
			}
		}

		void CollectRoofs(const FProcMeshSection& Section)
		{
			const auto& I = Section.ProcIndexBuffer;
			const auto& V = Section.ProcVertexBuffer;
			// Each source footprint has its own indices. Union triangles through shared indices, never through
			// equal XY positions where two neighboring buildings or a courtyard boundary may actually touch.
			TArray<int32> Parents;
			Parents.SetNumUninitialized(V.Num());
			for (int32 K = 0; K < V.Num(); ++K) Parents[K] = K;
			const auto Find = [&](int32 X)
			{
				while (Parents[X] != X) { Parents[X] = Parents[Parents[X]]; X = Parents[X]; }
				return X;
			};
			const auto Join = [&](int32 A, int32 B)
			{
				A = Find(A); B = Find(B);
				if (A != B) Parents[FMath::Max(A, B)] = FMath::Min(A, B);
			};
			for (int32 K = 0; K + 2 < I.Num(); K += 3) { Join(I[K], I[K + 1]); Join(I[K], I[K + 2]); }
			TArray<uint8> GroupSizes;
			GroupSizes.SetNumZeroed(V.Num());
			for (int32 K = 0; K < V.Num(); ++K)
			{
				uint8& GroupSize = GroupSizes[Find(K)];
				if (GroupSize != 255) ++GroupSize;
			}
			for (int32 K = 0; K + 3 < V.Num(); ++K)
			{
				if (GroupSizes[K] != 4 || Find(K + 1) != K || Find(K + 2) != K || Find(K + 3) != K) continue;
				const FVector A = V[K].Position, B = V[K + 1].Position, C = V[K + 2].Position, D = V[K + 3].Position;
				const FVector EdgeU = B - A, EdgeV = D - A;
				const double SpanU = EdgeU.Size(), SpanV = EdgeV.Size();
				if (FMath::Min(SpanU, SpanV) < 510.0 || FMath::Max(SpanU, SpanV) > 5650.0
					|| FMath::Max(SpanU, SpanV) / FMath::Min(SpanU, SpanV) > 4.0
					|| FMath::Abs(B.Z - A.Z) > 3.0 || FMath::Abs(C.Z - A.Z) > 3.0 || FMath::Abs(D.Z - A.Z) > 3.0
					|| FVector::Dist(C, B + D - A) > FMath::Min(SpanU, SpanV) * 0.046) continue;
				const FVector Along = (SpanU >= SpanV ? EdgeU : EdgeV).GetSafeNormal();
				const FVector Across = FVector::CrossProduct(FVector::UpVector, Along).GetSafeNormal();
				const FVector ShortEdge = SpanU >= SpanV ? EdgeV : EdgeU;
				if (FMath::Abs(FVector::DotProduct(Along, ShortEdge.GetSafeNormal())) > 0.065) continue;
				const FVector Centre = (A + B + C + D) * 0.25 + FVector(0.0, 0.0, 1.5);
				const uint32 Seed = SeedAt(Centre);
				// Strict orthogonality test and conservative shrink keep everything inside the original shell.
				Roofs.FindOrAdd(CellOf(Centre)).Add({ Centre, Along, Across,
					FMath::Max(SpanU, SpanV) * 0.455, FMath::Min(SpanU, SpanV) * 0.443, Seed });
			}
		}

		void BuildFront(FParts& Mesh, const FFront& F, bool bCore)
		{
			const int32 Style = static_cast<int32>((F.Seed >> 4) % 3);
			++FrontStyles[Style];
			const EFinish Body = Style == 0 ? EFinish::Plaster : Style == 1 ? EFinish::Brick : EFinish::Stucco;
			const EFinish Border = Style == 2 ? EFinish::Zinc : EFinish::Limestone;
			const double W = FMath::Min(F.Width * 0.94, bCore ? 2150.0 : 1510.0) * 0.5;
			const double H = FMath::Min(F.Height - 10.0, bCore ? 1470.0 : 1040.0);
			const auto P = [&](double X, double Z, double Relief) { return F.Base + F.Across * X + F.Outward * Relief + FVector(0.0, 0.0, Z); };
			const auto Panel = [&](EFinish Mat, double L, double R, double Low, double High, double Depth)
			{
				Mesh.Quad(Mat, P(L, Low, Depth), P(R, Low, Depth), P(R, High, Depth), P(L, High, Depth), F.Outward);
			};
			const auto Solid = [&](EFinish Mat, double L, double R, double Low, double High, double MinDepth, double MaxDepth)
			{
				Panel(Mat, L, R, Low, High, MaxDepth);
				Mesh.Quad(Mat, P(L, High, MinDepth), P(R, High, MinDepth), P(R, High, MaxDepth), P(L, High, MaxDepth), FVector::UpVector);
				Mesh.Quad(Mat, P(L, Low, MinDepth), P(R, Low, MinDepth), P(R, Low, MaxDepth), P(L, Low, MaxDepth), -FVector::UpVector);
				Mesh.Quad(Mat, P(L, Low, MinDepth), P(L, Low, MaxDepth), P(L, High, MaxDepth), P(L, High, MinDepth), -F.Across);
				Mesh.Quad(Mat, P(R, Low, MinDepth), P(R, Low, MaxDepth), P(R, High, MaxDepth), P(R, High, MinDepth), F.Across);
			};

			Panel(Body, -W, W, 0, H, 6.0);
			const bool bIndustry = Style == 2;
			const double ShopTop = bIndustry ? 338.0 : 295.0;
			const int32 Cols = FMath::Clamp(FMath::RoundToInt(2.0 * W / (bIndustry ? 305.0 : 261.0)), 2, 7);
			const double Col = W * 2.0 / Cols;
			Solid(Border, -W, W, ShopTop + 1, ShopTop + 18, 5, 23);
			Solid(Border, -W, W, 0, 24, 5, 17);
			Solid(Border, -W, W, H - 19, H, 5, bIndustry ? 29 : 38);
			for (double Edge : {-1.0, 1.0})
				Solid(Border, W * Edge - 10.0 - 4.0 * Edge, W * Edge + 10.0 - 4.0 * Edge, 20, H - 18, 5, 19);

			for (int32 Column = 0; Column < Cols; ++Column)
			{
				const double X = -W + Col * (Column + 0.5), ShopHalf = Col * (bIndustry ? 0.41 : 0.36);
				const double L = X - ShopHalf, R = X + ShopHalf;
				if (Style == 0)
				{
					// Segmented stone arch with sculpted jamb/sill and a visibly recessed storefront.
					const double Radius = ShopHalf - 9.0;
					const double Spring = 168.0, Rise = 65.0;
					Solid(Border, L, L + 10, 25, Spring, 6, 27);
					Solid(Border, R - 10, R, 25, Spring, 6, 27);
					Panel(EFinish::Glass, L + 10.0, R - 10.0, 31.0, Spring, 9.0);
					for (int32 S = 0; S < 8; ++S)
					{
						const double T0 = UE_PI * S / 8.0, T1 = UE_PI * (S + 1) / 8.0;
						const double X0 = FMath::Cos(T0), X1 = FMath::Cos(T1);
						const double Y0 = FMath::Sin(T0), Y1 = FMath::Sin(T1);
						Mesh.Quad(Border, P(X + Radius * X0, Spring + Rise * Y0, 28), P(X + Radius * X1, Spring + Rise * Y1, 28),
							P(X + ShopHalf * X1, Spring + (Rise + 12) * Y1, 28), P(X + ShopHalf * X0, Spring + (Rise + 12) * Y0, 28), F.Outward);
						Mesh.Quad(Border, P(X + Radius * X0, Spring + Rise * Y0, 9), P(X + Radius * X1, Spring + Rise * Y1, 9),
							P(X + Radius * X1, Spring + Rise * Y1, 28), P(X + Radius * X0, Spring + Rise * Y0, 28), -FVector::UpVector);
						Mesh.Triangle(EFinish::Glass, P(X, Spring, 9), P(X + Radius * X0, Spring + Rise * Y0, 9),
							P(X + Radius * X1, Spring + Rise * Y1, 9), F.Outward);
					}
					Solid(EFinish::Iron, X - 3.0, X + 3.0, 26, 221, 9, 17);
				}
				else
				{
					Solid(EFinish::Iron, L, R, 28, bIndustry ? 288 : 223, 6, 18);
					const bool bShutter = bIndustry && Column % 2 == 0;
					if (bShutter)
					{
						Panel(EFinish::Zinc, L + 9, R - 9, 36, 276, 19);
						for (int32 Slat = 1; Slat <= 9; ++Slat)
							Panel(EFinish::Iron, L + 9, R - 9, 36 + Slat * 24, 38 + Slat * 24, 20);
					}
					else
					{
						Panel(EFinish::Glass, L + 9, R - 9, 35, bIndustry ? 270 : 214, 19);
						for (double Offset : {-0.33, 0.33})
							Panel(EFinish::Iron, X + Offset * ShopHalf - 3, X + Offset * ShopHalf + 3, 37, bIndustry ? 269 : 213, 21);
					}
					if (Style == 1)
					{
						// Sloped awnings, not a row of cubes. Positional inset; never in a traffic lane.
						Mesh.Quad(EFinish::Terracotta, P(L - 9, 250, 7), P(R + 9, 250, 7), P(R, 230, 46), P(L, 230, 46), FVector::UpVector);
						Mesh.Quad(EFinish::Terracotta, P(L - 9, 249, 7), P(R + 9, 249, 7), P(R, 229, 46), P(L, 229, 46), -FVector::UpVector);
						Panel(EFinish::Terracotta, L, R, 219, 230, 46);
					}
				}

				for (int32 Level = 0; Level < 4; ++Level)
				{
					const double Low = ShopTop + 59.0 + Level * (bIndustry ? 268.0 : 257.0);
					const double Height = bIndustry ? 105.0 : 148.0;
					if (Low + Height + 41.0 >= H) break;
					const double Half = FMath::Clamp(Col * (bIndustry ? 0.37 : 0.25), 47.0, bIndustry ? 116.0 : 70.0);
					Solid(Border, X - Half - 9, X + Half + 9, Low - 13, Low + Height + 15, 6.0, 13.0);
					Panel(EFinish::Iron, X - Half - 2, X + Half + 2, Low - 4, Low + Height + 4, 14);
					const bool bLit = ((F.Seed >> 8) + Level * 13 + Column * 7) % 11 < 3;
					Panel(bLit ? EFinish::Warm : EFinish::Glass, X - Half + 4, X + Half - 4, Low + 3, Low + Height - 3, 15);
					Panel(EFinish::Iron, X - 2, X + 2, Low + 3, Low + Height - 3, 17);
					Panel(EFinish::Iron, X - Half + 5, X + Half - 5, Low + Height * 0.68, Low + Height * 0.68 + 3, 17);
					Solid(Border, X - Half - 11, X + Half + 11, Low - 12, Low - 4, 9, Style == 0 ? 34 : 23);
					if (Style == 1 && (Level == 0 || (Column + Level) % 3 == 0))
					{
						Solid(Border, X - Half - 20, X + Half + 20, Low - 22, Low - 13, 5, 46);
						const double Rail = Low + 22;
						Solid(EFinish::Iron, X - Half - 20, X + Half + 20, Rail, Rail + 5, 43, 48);
						for (int32 Bar = 0; Bar < 5; ++Bar)
						{
							const double BarX = X + (Bar - 2) * Half * 0.5;
							Panel(EFinish::Iron, BarX - 2, BarX + 2, Low - 13, Rail, 46);
						}
					}
				}
			}
		}

		void BuildRoof(FParts& Mesh, const FRoof& R)
		{
			const int32 Style = R.HalfLength > 1180.0 && R.HalfWidth > 425.0 && (R.Seed % 4 == 0) ?
				2 : static_cast<int32>((R.Seed >> 5) % 2);
			++RoofStyles[Style];
			const EFinish Finish = Style == 2 ? EFinish::Zinc : Style == 1 ? EFinish::Slate : EFinish::Terracotta;
			const auto P = [&](double X, double Y, double Z) { return R.Centre + R.Along * X + R.Across * Y + FVector(0.0, 0.0, Z); };
			const double L = R.HalfLength, W = R.HalfWidth;
			if (Style == 2)
			{
				// A factory-style sawtooth roof with three true pitched spans and dark clerestories.
				const double Rise = FMath::Clamp(W * 0.36, 125.0, 255.0);
				for (int32 S = 0; S < 3; ++S)
				{
					const double A = -W + 2.0 * W * S / 3.0, B = -W + 2.0 * W * (S + 1) / 3.0;
					Mesh.Quad(Finish, P(-L, A, 3), P(L, A, 3), P(L, B, Rise), P(-L, B, Rise), FVector::UpVector);
					Mesh.Quad(EFinish::Glass, P(-L, B, 3), P(L, B, 3), P(L, B, Rise), P(-L, B, Rise), R.Across);
					Mesh.Triangle(EFinish::Slate, P(-L, A, 3), P(-L, B, 3), P(-L, B, Rise), -R.Along);
					Mesh.Triangle(EFinish::Slate, P(L, A, 3), P(L, B, 3), P(L, B, Rise), R.Along);
					for (int32 Mullion = 1; Mullion < 9; ++Mullion)
					{
						const double X = -L + 2.0 * L * Mullion / 9.0;
						Mesh.Quad(EFinish::Iron, P(X - 5, B + 1, 3), P(X + 5, B + 1, 3),
							P(X + 5, B + 1, Rise), P(X - 5, B + 1, Rise), R.Across);
					}
				}
				return;
			}

			const double Rise = FMath::Clamp(W * (Style == 0 ? 0.53 : 0.68), 140.0, 465.0);
			const auto Ring = [&](double LowL, double LowW, double LowZ, double HiL, double HiW, double HiZ, EFinish Mat)
			{
				for (double S : {-1.0, 1.0})
				{
					Mesh.Quad(Mat, P(-LowL, S * LowW, LowZ), P(LowL, S * LowW, LowZ), P(HiL, S * HiW, HiZ), P(-HiL, S * HiW, HiZ), FVector::UpVector);
					if (HiW < 1.0)
						Mesh.Triangle(Mat, P(S * LowL, -LowW, LowZ), P(S * LowL, LowW, LowZ), P(S * HiL, 0.0, HiZ), FVector::UpVector);
					else
						Mesh.Quad(Mat, P(S * LowL, -LowW, LowZ), P(S * LowL, LowW, LowZ), P(S * HiL, HiW, HiZ), P(S * HiL, -HiW, HiZ), FVector::UpVector);
				}
			};
			if (Style == 0)
			{
				Ring(L, W, 0, FMath::Max(L - W * 0.65, L * 0.45), 0.0, Rise, Finish);
			}
			else
			{
				const double ShoulderL = L * 0.86, ShoulderW = W * 0.69;
				const double ShoulderZ = Rise * 0.72;
				Ring(L, W, 0, ShoulderL, ShoulderW, ShoulderZ, Finish);
				Ring(ShoulderL, ShoulderW, ShoulderZ, L * 0.73, W * 0.27, Rise, EFinish::Zinc);
				Mesh.Quad(EFinish::Zinc, P(-L * 0.73, -W * 0.27, Rise), P(L * 0.73, -W * 0.27, Rise),
					P(L * 0.73, W * 0.27, Rise), P(-L * 0.73, W * 0.27, Rise), FVector::UpVector);
			}
			// Two original little gabled dormers break up the roof and establish real depth at street level.
			if (W > 400.0 && L > 670.0)
			{
				for (double Offset : {-0.37, 0.37})
				{
					const double S = (R.Seed & 1) ? 1.0 : -1.0;
					const double X = L * Offset, Front = S * W * 0.89, Back = S * W * 0.61;
					const double Base = Rise * 0.04, Top = Rise * 0.62, Peak = Rise * 0.82;
					const FVector Facing = R.Across * S;
					Mesh.Quad(EFinish::Limestone, P(X - 58, Front, Base), P(X + 58, Front, Base), P(X + 58, Front, Top), P(X - 58, Front, Top), Facing);
					Mesh.Triangle(EFinish::Limestone, P(X - 58, Front, Top), P(X + 58, Front, Top), P(X, Front, Peak), Facing);
					Mesh.Quad(EFinish::Glass, P(X - 31, Front + S, Top * 0.34), P(X + 31, Front + S, Top * 0.34), P(X + 31, Front + S, Top * 0.82), P(X - 31, Front + S, Top * 0.82), Facing);
					for (double Side : {-1.0, 1.0})
					{
						Mesh.Quad(EFinish::Limestone, P(X + Side * 58, Front, Base), P(X + Side * 58, Back, Base), P(X + Side * 58, Back, Top), P(X + Side * 58, Front, Top), R.Along * Side);
						Mesh.Quad(Finish, P(X + Side * 64, Front + S * 8, Top), P(X + Side * 64, Back, Top),
							P(X, Back, Peak), P(X, Front + S * 8, Peak), FVector::UpVector);
					}
				}
			}
		}
	};
}

namespace MFGrenobleArchitecture
{
	template<class MaterialResolver>
	void Emit(AActor* Owner, USceneComponent* Parent, FBuilder& Buildings, const FVector& SpawnLocalCm,
		const TArray<FVector>& ExistingFabFronts, MaterialResolver Resolve)
	{
		int32 CustomCells = 0, CustomTriangles = 0, GarageFronts = 0, GarageRoofs = 0;
		const auto Publish = [&](const FParts& Parts, const FIntPoint& Cell, const TCHAR* Kind, float DrawDistance)
		{
			UProceduralMeshComponent* Piece = nullptr;
			int32 Index = 0;
			for (int32 FinishIndex = 0; FinishIndex < UE_ARRAY_COUNT(Finishes); ++FinishIndex)
			{
				const FProcMeshSection& Section = Parts.Sections[FinishIndex];
				if (Section.ProcIndexBuffer.IsEmpty()) continue;
				if (!Piece)
				{
					const FName MeshName(*FString::Printf(TEXT("GrenobleCraft%s_%d_%d"), Kind, Cell.X, Cell.Y));
					Piece = NewObject<UProceduralMeshComponent>(Owner, MeshName);
					Piece->SetupAttachment(Parent);
					Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Piece->SetGenerateOverlapEvents(false);
					Piece->SetCanEverAffectNavigation(false);
					Piece->SetCastShadow(false);
					Piece->bAffectDistanceFieldLighting = false;
					Piece->bAffectDynamicIndirectLighting = false;
					Piece->SetCullDistance(DrawDistance);
					// SetProcMeshSection normally asks Chaos to cook even with zero collision sections.
					// The separate survey wall and roof components still have their original physics.
					Piece->GetBodySetup()->bNeverNeedsCookedCollisionData = true;
				}
				Piece->SetProcMeshSection(Index, Section);
				Piece->SetMaterial(Index++, Resolve(Finishes[FinishIndex]));
				CustomTriangles += Section.ProcIndexBuffer.Num() / 3;
			}
			if (Piece)
			{
				Owner->AddInstanceComponent(Piece);
				Piece->RegisterComponent();
				++CustomCells;
			}
		};
		const auto IsCoreCell = [&](const FIntPoint& Cell)
		{
			const FVector Centre((Cell.X + 0.5) * 24000.0, (Cell.Y + 0.5) * 24000.0, 0.0);
			return FVector::DistSquared2D(Centre, SpawnLocalCm) < FMath::Square(34000.0)
				|| FVector::DistSquared2D(Centre, FVector(-34148.0, -25634.0, 0.0)) < FMath::Square(24000.0)
				|| FVector::DistSquared2D(Centre, FVector(-74847.0, -59522.0, 0.0)) < FMath::Square(24000.0);
		};
		for (auto& Pair : Buildings.Fronts)
		{
			Pair.Value.Sort([&](const FFront& A, const FFront& B)
			{
				const auto Rank = [&](const FFront& F)
				{
					const FVector ToStart = SpawnLocalCm - F.Base;
					const double D = ToStart.Size2D();
					const double StartBonus = D < 14000.0 && FVector::DotProduct(F.Outward, ToStart) > 160.0
						? (14000.0 - D) * 0.28 : 0.0;
					return F.Score + StartBonus;
				};
				return Rank(A) > Rank(B);
			});
			FParts Parts;
			const bool bCore = IsCoreCell(Pair.Key);
			TArray<FVector> Built;
			for (const FFront& Front : Pair.Value)
			{
				if (Built.Num() >= (bCore ? 5 : 2)) break;
				const auto Overlaps = [&](const FVector& Existing)
				{
					const FVector Delta = Existing - Front.Base;
					return FMath::Abs(FVector::DotProduct(Delta, Front.Outward)) < 290.0
						&& FMath::Abs(FVector::DotProduct(Delta, Front.Across)) < FMath::Min(Front.Width * 0.57, 1340.0);
				};
				if (ExistingFabFronts.ContainsByPredicate(Overlaps) || Built.ContainsByPredicate([&](const FVector& Existing)
				{
					return FVector::DistSquared2D(Existing, Front.Base) < FMath::Square(850.0);
				})) continue;
				Buildings.BuildFront(Parts, Front, bCore);
				Built.Add(Front.Base);
				if (FVector::DistSquared2D(Front.Base, SpawnLocalCm) < FMath::Square(15000.0)) ++GarageFronts;
			}
			Publish(Parts, Pair.Key, TEXT("Front"), 27000.f);
		}
		for (auto& Pair : Buildings.Roofs)
		{
			Pair.Value.Sort([&](const FRoof& A, const FRoof& B)
			{
				const auto Rank = [&](const FRoof& R)
				{
					const double D = FVector::Dist2D(R.Centre, SpawnLocalCm);
					return FMath::Min(R.HalfLength * R.HalfWidth, 1000000.0)
						+ static_cast<double>(R.Seed % 600003) + FMath::Max(0.0, 14000.0 - D) * 80.0;
				};
				return Rank(A) > Rank(B);
			});
			FParts Parts;
			for (int32 I = 0; I < FMath::Min(IsCoreCell(Pair.Key) ? 12 : 5, Pair.Value.Num()); ++I)
			{
				const FRoof& Roof = Pair.Value[I];
				Buildings.BuildRoof(Parts, Roof);
				if (FVector::DistSquared2D(Roof.Centre, SpawnLocalCm) < FMath::Square(15000.0)) ++GarageRoofs;
			}
			Publish(Parts, Pair.Key, TEXT("Roof"), 46500.f);
		}
		UE_LOG(LogTemp, Display, TEXT("GrenobleCraft: %d arcaded / %d balconied / %d workshop fronts, %d hipped / %d mansard / %d sawtooth roofs, %d fronts and %d roofs near spawn; %d batched components, %d visual-only triangles; common Grenoble art."),
			Buildings.FrontStyles[0], Buildings.FrontStyles[1], Buildings.FrontStyles[2],
			Buildings.RoofStyles[0], Buildings.RoofStyles[1], Buildings.RoofStyles[2],
			GarageFronts, GarageRoofs, CustomCells, CustomTriangles);
	}
}
