// MotorFighterz — outskirts of the open-world city: ring road, hills and dirt track, stunt park,
// beach, port and sea. Same conventions as MFCityGenerator.cpp: local metres, basic shapes 1 m
// across at scale 1, the city grid spans 0..SpanM() in X and 0..SpanYM() in Y.
//
//          hills + dirt track (north)                 hills
//   hills  [ west gate ] CITY [ east gate ] stunt park
//          coast road, beach (west) | port, piers (east), then the sea (south)
//   ...all inside a ring road with guard rails.

#include "MFCityGenerator.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"

namespace MFOutskirts
{
	constexpr float RingInsetM = 40.f;      // ring road centre line from the outer edge
	constexpr float RingChamferM = 70.f;
	constexpr float CoastRoadM = 45.f;      // south ring road, from the city's last road
	constexpr float CellM = 4.f;            // hills grid
	constexpr float TrackHalfWidthM = 5.f;
	constexpr float TrackGridM = 20.f;
	constexpr int32 TrackSamples = 800;
	constexpr int32 TrackJumps = 8;
	constexpr float SeaFloorZM = -2.2f;
	constexpr float SeaLevelZM = -0.48f;
	constexpr float PortStart = 0.55f;      // share of the city width where the port begins

	float SmoothStep(float Edge0, float Edge1, float X)
	{
		const float T = FMath::Clamp((X - Edge0) / (Edge1 - Edge0), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	float SegmentDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const float T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / FMath::Max(AB.SizeSquared(), 1e-4f), 0.f, 1.f);
		return FVector2D::Distance(P, A + AB * T);
	}

	/** Tabletop on the dirt track: metres along the track from its start -> metres up. */
	float Tabletop(float S, float Height)
	{
		constexpr float Up = 11.f;
		constexpr float Top = 10.f;
		constexpr float Down = 13.f;
		if (S < 0.f || S > Up + Top + Down) return 0.f;
		if (S < Up) return Height * S / Up;
		if (S < Up + Top) return Height;
		return Height * (1.f - (S - Up - Top) / Down);
	}

	/** Appends a triangle facing up (+Z): the winding is fixed from its own normal. */
	void AddUpTriangle(TArray<int32>& Tris, const TArray<FVector>& Verts, int32 A, int32 B, int32 C)
	{
		// Unreal draws the side where the corners turn clockwise: (B - A) x (C - A) points to the back.
		if (FVector::CrossProduct(Verts[B] - Verts[A], Verts[C] - Verts[A]).Z >= 0.f)
		{
			Tris.Append({ A, C, B });
		}
		else
		{
			Tris.Append({ A, B, C });
		}
	}
}

// --------------------------------------------------------------------------- layout

FBox2D AMFCityGenerator::GetWorldBoundsM() const
{
	if (!bOuterZones)
	{
		return FBox2D(FVector2D(-30.f, -30.f), FVector2D(SpanM() + 30.f, SpanYM() + 30.f));
	}
	return FBox2D(FVector2D(-OuterZoneM, -OuterZoneM), FVector2D(SpanM() + OuterZoneM, ShoreY() + 80.f));
}

void AMFCityGenerator::GetRingRoadM(TArray<FVector2D>& OutPoints) const
{
	using namespace MFOutskirts;
	OutPoints.Reset();
	if (!bOuterZones)
	{
		return;
	}
	const float W = -OuterZoneM + RingInsetM;
	const float E = SpanM() + OuterZoneM - RingInsetM;
	const float N = -OuterZoneM + RingInsetM;
	const float S = SpanYM() + CoastRoadM;
	const float C = RingChamferM;
	OutPoints = { FVector2D(W + C, N), FVector2D(E - C, N), FVector2D(E, N + C), FVector2D(E, S - C),
		FVector2D(E - C, S), FVector2D(W + C, S), FVector2D(W, S - C), FVector2D(W, N + C) };
}

void AMFCityGenerator::GetGateRoads(TArray<TPair<FVector2D, FVector2D>>& OutRoads) const
{
	OutRoads.Reset();
	TArray<FVector2D> Ring;
	GetRingRoadM(Ring);
	if (Ring.Num() < 8)
	{
		return;
	}
	const float GateX = Pitch() * (BlocksX / 2);
	const float GateY = Pitch() * (BlocksY / 2);
	OutRoads.Emplace(FVector2D(GateX, 0.f), FVector2D(GateX, Ring[0].Y));          // north
	OutRoads.Emplace(FVector2D(0.f, GateY), FVector2D(Ring[7].X, GateY));          // west
	OutRoads.Emplace(FVector2D(SpanM(), GateY), FVector2D(Ring[2].X, GateY));      // east, through the park
	OutRoads.Emplace(FVector2D(GateX, SpanYM()), FVector2D(GateX, Ring[4].Y));     // south, to the coast
}

void AMFCityGenerator::GetDirtTrackM(TArray<FVector2D>& OutPoints) const
{
	OutPoints = TrackPoints;
}

void AMFCityGenerator::GetDealerSites(TArray<FVector>& OutSites) const
{
	using namespace MFOutskirts;
	OutSites.Reset();
	if (!bOuterZones)
	{
		return;
	}
	// Each lot opens onto a road (the shop's open front is its +X): yaw -90 faces north, 180 faces west.
	const float GateX = Pitch() * (BlocksX / 2);
	const float GateY = Pitch() * (BlocksY / 2);
	const float Beach = SpanYM() + CoastRoadM + RingRoadWidthM * 0.5f + 1.f;
	const float Port = SpanM() * PortStart;
	// Docks: on the quay between the beach and the first pier, facing the coast road.
	OutSites.Add(FVector(Port + 32.f, Beach + 35.f, -90.f));
	// Stunt park: past the end of the lanes, south of the east gate road and facing it.
	OutSites.Add(FVector(SpanM() + 325.f, GateY + RoadWidthM * 0.5f + 1.f + 33.5f, -90.f));
	// Hills: east of the north gate road, facing it, on ground levelled for it.
	OutSites.Add(FVector(GateX + RoadWidthM * 0.5f + 1.f + 33.5f, -200.f, 180.f));
}

FBox2D AMFCityGenerator::DealerFootprintM(const FVector& Site)
{
	// AMFCityGarage's floor slab: x -27.5..33.5 (open front on +X), y -27..27, around the actor.
	const FVector2D Corners[] = { FVector2D(-27.5f, -27.f), FVector2D(33.5f, -27.f), FVector2D(33.5f, 27.f), FVector2D(-27.5f, 27.f) };
	const float Yaw = FMath::DegreesToRadians(Site.Z);
	const float C = FMath::Cos(Yaw);
	const float S = FMath::Sin(Yaw);
	FBox2D Box(ForceInit);
	for (const FVector2D& Corner : Corners)
	{
		Box += FVector2D(Site.X + Corner.X * C - Corner.Y * S, Site.Y + Corner.X * S + Corner.Y * C);
	}
	return Box;
}

float AMFCityGenerator::DealerSiteDistance(const FVector2D& PointM) const
{
	TArray<FVector> Sites;
	GetDealerSites(Sites);
	float Best = TNumericLimits<float>::Max();
	for (const FVector& Site : Sites)
	{
		Best = FMath::Min(Best, static_cast<float>(FMath::Sqrt(DealerFootprintM(Site).ComputeSquaredDistanceToPoint(PointM))));
	}
	return Best;
}

void AMFCityGenerator::GetMapZones(TArray<FBox2D>& OutBoxes, TArray<FLinearColor>& OutColours) const
{
	using namespace MFOutskirts;
	OutBoxes.Reset();
	OutColours.Reset();
	if (!bOuterZones)
	{
		return;
	}
	const float S = SpanM();
	const float SY = SpanYM();
	const float Z = OuterZoneM;
	const float Shore = ShoreY();
	const float Beach = SY + CoastRoadM + RingRoadWidthM * 0.5f + 1.f;
	const float Port = S * PortStart;
	const auto Add = [&](float X0, float Y0, float X1, float Y1, const FLinearColor& Colour)
	{
		OutBoxes.Add(FBox2D(FVector2D(X0, Y0), FVector2D(X1, Y1)));
		OutColours.Add(Colour);
	};
	const FLinearColor Hills(0.09f, 0.2f, 0.06f, 0.9f);
	Add(-Z, -Z, S + Z, 0.f, Hills);
	Add(-Z, 0.f, 0.f, Beach, Hills);
	Add(S, 0.f, S + Z, SY + CoastRoadM, FLinearColor(0.33f, 0.33f, 0.31f, 0.9f));   // stunt park
	Add(-Z, Beach, Port, Shore, FLinearColor(0.72f, 0.6f, 0.38f, 0.9f));            // beach
	Add(Port, Beach, S + Z, Shore, FLinearColor(0.4f, 0.4f, 0.42f, 0.9f));           // port
	Add(-Z, Shore, S + Z, Shore + 80.f, FLinearColor(0.05f, 0.28f, 0.42f, 0.9f));    // sea
}

// --------------------------------------------------------------------------- hills and dirt track

float AMFCityGenerator::OutskirtHeight(const FVector2D& P) const
{
	using namespace MFOutskirts;
	// Flat around the city, along the roads and at the outer edge; rolling hills everywhere else.
	const float DX = static_cast<float>(FMath::Max3(-10.0 - P.X, 0.0, P.X - (SpanM() + 10.0)));
	const float DY = static_cast<float>(FMath::Max3(-10.0 - P.Y, 0.0, P.Y - (SpanYM() + 10.0)));
	float Fade = SmoothStep(30.f, 120.f, FMath::Sqrt(DX * DX + DY * DY));

	const float W = -OuterZoneM + RingInsetM;
	const float E = SpanM() + OuterZoneM - RingInsetM;
	const float N = -OuterZoneM + RingInsetM;
	const float S = SpanYM() + CoastRoadM;
	const float C = RingChamferM;
	const FVector2D Ring[] = { FVector2D(W + C, N), FVector2D(E - C, N), FVector2D(E, N + C), FVector2D(E, S - C),
		FVector2D(E - C, S), FVector2D(W + C, S), FVector2D(W, S - C), FVector2D(W, N + C) };
	float RingDistance = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < 8; ++Index)
	{
		RingDistance = FMath::Min(RingDistance, SegmentDistance(P, Ring[Index], Ring[(Index + 1) % 8]));
	}
	Fade *= SmoothStep(RingRoadWidthM * 0.5f + 8.f, RingRoadWidthM * 0.5f + 70.f, RingDistance);
	const float GateX = Pitch() * (BlocksX / 2);
	const float GateY = Pitch() * (BlocksY / 2);
	const float GateDistance = FMath::Min(SegmentDistance(P, FVector2D(GateX, 0.f), FVector2D(GateX, N)),
		SegmentDistance(P, FVector2D(0.f, GateY), FVector2D(W, GateY)));
	Fade *= SmoothStep(RoadWidthM * 0.5f + 6.f, RoadWidthM * 0.5f + 55.f, GateDistance);
	// Level ground for the concession up in the hills.
	Fade *= SmoothStep(3.f, 40.f, DealerSiteDistance(P));

	float Height = 0.f;
	if (Fade > 0.f)
	{
		const float N1 = FMath::PerlinNoise2D(FVector2D(P.X / 230.f + Seed * 0.37f, P.Y / 230.f));
		const float N2 = FMath::PerlinNoise2D(FVector2D(P.X / 95.f + 17.3f, P.Y / 95.f - 4.1f));
		const float N3 = FMath::PerlinNoise2D(FVector2D(P.X / 37.f - 9.7f, P.Y / 37.f + 3.3f));
		// Noise mostly stays within +-0.4: stretch it so the tallest hills reach HillHeightM.
		const float Shape = FMath::Clamp(0.45f + 1.15f * (0.6f * N1 + 0.3f * N2 + 0.1f * N3), 0.f, 1.f);
		Height = HillHeightM * FMath::Pow(Shape, 1.5f) * Fade;
	}

	// The dirt track is carved into the hills with its own smoothed profile and jumps.
	if (TrackPoints.Num() > 0 && TrackHeights.Num() == TrackPoints.Num())
	{
		const FIntPoint Cell(FMath::FloorToInt(P.X / TrackGridM), FMath::FloorToInt(P.Y / TrackGridM));
		float Best = TNumericLimits<float>::Max();
		int32 BestIndex = INDEX_NONE;
		for (int32 OX = -1; OX <= 1; ++OX)
		{
			for (int32 OY = -1; OY <= 1; ++OY)
			{
				if (const TArray<int32>* Points = TrackGrid.Find(Cell + FIntPoint(OX, OY)))
				{
					for (const int32 Index : *Points)
					{
						const float D = FVector2D::DistSquared(P, TrackPoints[Index]);
						if (D < Best)
						{
							Best = D;
							BestIndex = Index;
						}
					}
				}
			}
		}
		if (BestIndex != INDEX_NONE)
		{
			const float Weight = 1.f - SmoothStep(TrackHalfWidthM + 0.5f, TrackHalfWidthM + 8.f, FMath::Sqrt(Best));
			Height = FMath::Lerp(Height, TrackHeights[BestIndex], Weight);
		}
	}
	return Height;
}

void AMFCityGenerator::ComputeTrack()
{
	using namespace MFOutskirts;
	TrackPoints.Reset();
	TrackHeights.Reset();
	TrackGrid.Reset();
	TArray<FVector2D> Ring;
	GetRingRoadM(Ring);
	if (Ring.Num() < 8)
	{
		return;
	}
	// A loop in the northern hills, between the west ring road and the north gate road.
	const float GateX = Pitch() * (BlocksX / 2);
	const float X0 = Ring[7].X + RingRoadWidthM * 0.5f + 45.f;
	const float X1 = GateX - RoadWidthM * 0.5f - 45.f;
	const float Y0 = Ring[0].Y + RingRoadWidthM * 0.5f + 40.f;
	const float Y1 = -60.f;
	if (X1 - X0 < 120.f || Y1 - Y0 < 80.f)
	{
		return;
	}
	const FVector2D Centre((X0 + X1) * 0.5f, (Y0 + Y1) * 0.5f);
	const float Ax = (X1 - X0) * 0.5f / 1.08f;
	const float Ay = (Y1 - Y0) * 0.5f / 1.15f;
	TArray<float> Along;
	TArray<float> Raw;
	for (int32 Index = 0; Index < TrackSamples; ++Index)
	{
		const float T = UE_TWO_PI * Index / TrackSamples;
		const FVector2D Point = Centre + FVector2D(Ax * FMath::Cos(T) * (1.f + 0.08f * FMath::Sin(3.f * T)),
			Ay * FMath::Sin(T) * (1.f + 0.15f * FMath::Cos(2.f * T)));
		Along.Add(Index == 0 ? 0.f : Along.Last() + FVector2D::Distance(Point, TrackPoints.Last()));
		TrackPoints.Add(Point);
		Raw.Add(OutskirtHeight(Point)); // no carving yet: TrackHeights is empty
	}
	const float Length = Along.Last() + FVector2D::Distance(TrackPoints.Last(), TrackPoints[0]);
	// Smooth the ground under the line so the track rolls instead of following every bump, then
	// add tabletops evenly along the loop, three sizes in turn.
	constexpr int32 Window = 14;
	const float Sizes[] = { 3.2f, 2.2f, 2.7f };
	TrackHeights.SetNum(TrackSamples);
	for (int32 Index = 0; Index < TrackSamples; ++Index)
	{
		float Sum = 0.f;
		for (int32 Offset = -Window; Offset <= Window; ++Offset)
		{
			Sum += Raw[(Index + Offset + TrackSamples) % TrackSamples];
		}
		float Jump = 0.f;
		for (int32 J = 0; J < TrackJumps; ++J)
		{
			Jump = FMath::Max(Jump, Tabletop(Along[Index] - Length * (J + 0.25f) / TrackJumps, Sizes[J % 3]));
		}
		TrackHeights[Index] = Sum / (2 * Window + 1) + Jump;
	}
	for (int32 Index = 0; Index < TrackSamples; ++Index)
	{
		const FVector2D& Point = TrackPoints[Index];
		TrackGrid.FindOrAdd(FIntPoint(FMath::FloorToInt(Point.X / TrackGridM), FMath::FloorToInt(Point.Y / TrackGridM))).Add(Index);
	}
}

void AMFCityGenerator::BuildTerrain()
{
	using namespace MFOutskirts;
	uint32 Hash = GetTypeHash(Seed);
	for (const float Value : { BlockSizeM, RoadWidthM, OuterZoneM, HillHeightM, RingRoadWidthM, CoastM })
	{
		Hash = HashCombine(Hash, GetTypeHash(Value));
	}
	Hash = HashCombine(HashCombine(Hash, GetTypeHash(BlocksX)), GetTypeHash(BlocksY));
	if (Hash == TerrainHash && Terrain->GetNumSections() > 0)
	{
		return; // unchanged: keep the cooked collision
	}
	TerrainHash = Hash;
	Terrain->ClearAllMeshSections();

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	const auto AddGrid = [&](float X0, int32 CountX, float Y0, int32 CountY)
	{
		const int32 Base = Verts.Num();
		const int32 RowLen = CountX + 1;
		TArray<float> Heights;
		Heights.SetNum(RowLen * (CountY + 1));
		for (int32 J = 0; J <= CountY; ++J)
		{
			for (int32 I = 0; I <= CountX; ++I)
			{
				Heights[J * RowLen + I] = OutskirtHeight(FVector2D(X0 + I * CellM, Y0 + J * CellM));
			}
		}
		for (int32 J = 0; J <= CountY; ++J)
		{
			for (int32 I = 0; I <= CountX; ++I)
			{
				const auto H = [&](int32 X, int32 Y) { return Heights[FMath::Clamp(Y, 0, CountY) * RowLen + FMath::Clamp(X, 0, CountX)]; };
				const FVector Normal(-(H(I + 1, J) - H(I - 1, J)) / (2.f * CellM), -(H(I, J + 1) - H(I, J - 1)) / (2.f * CellM), 1.f);
				const FVector2D P(X0 + I * CellM, Y0 + J * CellM);
				Verts.Add(FVector(P.X, P.Y, H(I, J)) * 100.f);
				Normals.Add(Normal.GetSafeNormal());
				UVs.Add(P / 8.f);
			}
		}
		for (int32 J = 0; J < CountY; ++J)
		{
			for (int32 I = 0; I < CountX; ++I)
			{
				const int32 A = Base + J * RowLen + I;
				AddUpTriangle(Tris, Verts, A, A + 1, A + RowLen);
				AddUpTriangle(Tris, Verts, A + 1, A + RowLen + 1, A + RowLen);
			}
		}
	};
	// North band across the whole width, then the west band down to the coast road. Both grids
	// start at the same corner, so their shared edge has the same vertices.
	const float MinX = -OuterZoneM;
	const float MinY = -OuterZoneM;
	const int32 ToCityX = FMath::RoundToInt((-12.f - MinX) / CellM);
	const int32 ToCityY = FMath::RoundToInt((-12.f - MinY) / CellM);
	const int32 Across = FMath::RoundToInt((SpanM() + 2.f * OuterZoneM) / CellM);
	const int32 Down = FMath::RoundToInt((SpanYM() + CoastRoadM - RingRoadWidthM * 0.5f - 4.f - (MinY + ToCityY * CellM)) / CellM);
	AddGrid(MinX, Across, MinY, ToCityY);
	AddGrid(MinX, ToCityX, MinY + ToCityY * CellM, FMath::Max(1, Down));
	Terrain->CreateMeshSection(0, Verts, Tris, Normals, UVs, TArray<FColor>(), TArray<FProcMeshTangent>(), true);

	// The dirt ribbon, a hand's breadth above the carved ground (no collision of its own).
	TArray<FVector> TrackVerts;
	TArray<int32> TrackTris;
	TArray<FVector> TrackNormals;
	TArray<FVector2D> TrackUVs;
	const int32 Count = TrackPoints.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector2D Tangent = (TrackPoints[(Index + 1) % Count] - TrackPoints[(Index + Count - 1) % Count]).GetSafeNormal();
		const FVector2D Side(-Tangent.Y, Tangent.X);
		for (const float Sign : { 1.f, -1.f })
		{
			const FVector2D P = TrackPoints[Index] + Side * Sign * (TrackHalfWidthM + 0.5f);
			TrackVerts.Add(FVector(P.X, P.Y, OutskirtHeight(P) + 0.08f) * 100.f);
			TrackNormals.Add(FVector::UpVector);
			TrackUVs.Add(P / 8.f);
		}
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const int32 A = Index * 2;
		const int32 B = ((Index + 1) % Count) * 2;
		AddUpTriangle(TrackTris, TrackVerts, A, B, A + 1);
		AddUpTriangle(TrackTris, TrackVerts, B, B + 1, A + 1);
	}
	if (Count > 0)
	{
		Terrain->CreateMeshSection(1, TrackVerts, TrackTris, TrackNormals, TrackUVs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	}
}

// --------------------------------------------------------------------------- building blocks

void AMFCityGenerator::AddRamp(UInstancedStaticMeshComponent* Target, const FVector2D& CentreM, float YawDeg,
	float LengthM, float WidthM, float HeightM, float BaseZM)
{
	// SM_MF_Wedge: 1 m, base centred on its origin, rising towards local +X.
	Target->AddInstance(FTransform(FRotator(0.f, YawDeg, 0.f), FVector(CentreM, BaseZM) * 100.f, FVector(LengthM, WidthM, HeightM)));
}

void AMFCityGenerator::AddSlab(UInstancedStaticMeshComponent* Target, const FVector2D& CentreM, const FVector2D& SizeM,
	float TopZM, float ThickM, float YawDeg)
{
	AddBox(Target, FVector(CentreM, TopZM - ThickM * 0.5f), FVector(SizeM, ThickM), YawDeg);
}

void AMFCityGenerator::AddJump(const FVector2D& StartM, float YawDeg, float HeightM, float KickerM, float GapM,
	float LandingM, float WidthM)
{
	// Kicker up to the lip, a gap, a short deck at lip height, then a long landing slope back down.
	constexpr float DeckM = 4.f;
	const FVector2D Dir(FMath::Cos(FMath::DegreesToRadians(YawDeg)), FMath::Sin(FMath::DegreesToRadians(YawDeg)));
	AddRamp(Ramps, StartM + Dir * (KickerM * 0.5f), YawDeg, KickerM, WidthM, HeightM);
	AddSlab(Decks, StartM + Dir * (KickerM + GapM + DeckM * 0.5f), FVector2D(DeckM, WidthM), HeightM, HeightM, YawDeg);
	AddRamp(Ramps, StartM + Dir * (KickerM + GapM + DeckM + LandingM * 0.5f), YawDeg + 180.f, LandingM, WidthM, HeightM);
}

void AMFCityGenerator::AddRoadStrip(const FVector2D& A, const FVector2D& B, float WidthM, bool bCentreLine)
{
	const FVector2D Delta = B - A;
	const float Length = Delta.Size();
	if (Length < 1.f)
	{
		return;
	}
	const FVector2D Dir = Delta / Length;
	const FVector2D Side(-Dir.Y, Dir.X);
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
	// Overlapping ends fill the corners where strips meet.
	AddSlab(Highway, (A + B) * 0.5f, FVector2D(Length + WidthM * 0.5f, WidthM), 0.07f, 0.12f, Yaw);
	for (const float Sign : { 1.f, -1.f })
	{
		AddBox(Markings, FVector((A + B) * 0.5f + Side * Sign * (WidthM * 0.5f - 0.6f), 0.08f), FVector(Length, 0.15f, 0.012f), Yaw);
	}
	if (bCentreLine)
	{
		for (float Along = WidthM; Along + 4.f < Length - WidthM * 0.5f; Along += 12.f)
		{
			AddBox(Markings, FVector(A + Dir * (Along + 2.f), 0.08f), FVector(4.f, 0.2f, 0.012f), Yaw);
		}
	}
}

// --------------------------------------------------------------------------- zones

void AMFCityGenerator::BuildRoads()
{
	TArray<FVector2D> Ring;
	GetRingRoadM(Ring);
	FVector2D Centroid = FVector2D::ZeroVector;
	for (const FVector2D& Point : Ring)
	{
		Centroid += Point / Ring.Num();
	}
	for (int32 Index = 0; Index < Ring.Num(); ++Index)
	{
		const FVector2D A = Ring[Index];
		const FVector2D B = Ring[(Index + 1) % Ring.Num()];
		AddRoadStrip(A, B, RingRoadWidthM, true);
		// Guard rail on the outside, except along the coast where the beach is open.
		if (FMath::IsNearlyEqual(A.Y, B.Y) && A.Y > SpanYM())
		{
			continue;
		}
		const FVector2D Dir = (B - A).GetSafeNormal();
		FVector2D Out(Dir.Y, -Dir.X);
		if (FVector2D::DotProduct(Out, (A + B) * 0.5f - Centroid) < 0.f)
		{
			Out = -Out;
		}
		AddBox(Rails, FVector((A + B) * 0.5f + Out * (RingRoadWidthM * 0.5f + 1.5f), 0.45f),
			FVector(FVector2D::Distance(A, B) + 6.f, 0.3f, 0.9f), FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)));
	}
	TArray<TPair<FVector2D, FVector2D>> Gates;
	GetGateRoads(Gates);
	for (const TPair<FVector2D, FVector2D>& Road : Gates)
	{
		AddRoadStrip(Road.Key, Road.Value, RoadWidthM, true);
	}
}

void AMFCityGenerator::BuildStuntPark()
{
	TArray<FVector2D> Ring;
	GetRingRoadM(Ring);
	const float X0 = SpanM() + 25.f;
	const float X1 = Ring[2].X - RingRoadWidthM * 0.5f - 8.f;
	const float Y0 = 25.f;
	const float Y1 = SpanYM() - 25.f;
	if (X1 - X0 < 200.f || Y1 - Y0 < 300.f)
	{
		return;
	}
	AddSlab(ParkPads, FVector2D((X0 + X1) * 0.5f, (Y0 + Y1) * 0.5f), FVector2D(X1 - X0, Y1 - Y0), 0.04f, 0.1f);

	// Lanes run east, away from the city gate, with room to get up to speed first. The east gate
	// road crosses the park in the middle: three lanes north of it, three south.
	const float GateY = Pitch() * (BlocksY / 2);
	const float L0 = X0 + 60.f;
	const float Lanes[] = { GateY - 335.f, GateY - 235.f, GateY - 125.f, GateY + 90.f, GateY + 200.f, GateY + 310.f };
	const auto Usable = [&](float Y) { return Y > Y0 + 15.f && Y < Y1 - 15.f; };

	if (Usable(Lanes[0]))
	{
		// Rollers: little humps to pump through.
		for (int32 Index = 0; Index < 10; ++Index)
		{
			const float X = L0 + Index * 16.f;
			AddRamp(Ramps, FVector2D(X + 1.5f, Lanes[0]), 0.f, 3.f, 6.f, 0.9f);
			AddRamp(Ramps, FVector2D(X + 4.5f, Lanes[0]), 180.f, 3.f, 6.f, 0.9f);
		}
	}
	if (Usable(Lanes[1]))
	{
		// Small jumps.
		for (int32 Index = 0; Index < 4; ++Index)
		{
			AddJump(FVector2D(L0 + Index * 65.f, Lanes[1]), 0.f, 1.4f, 4.5f, 9.f, 7.f, 6.f);
		}
	}
	if (Usable(Lanes[2]))
	{
		// Funbox, then a step-up onto a high platform.
		const float Y = Lanes[2];
		AddRamp(Ramps, FVector2D(L0 + 13.5f, Y), 0.f, 7.f, 10.f, 2.f);
		AddSlab(Decks, FVector2D(L0 + 23.f, Y), FVector2D(12.f, 10.f), 2.f, 2.f);
		AddRamp(Ramps, FVector2D(L0 + 33.5f, Y), 180.f, 9.f, 10.f, 2.f);
		AddRamp(Ramps, FVector2D(L0 + 115.5f, Y), 0.f, 7.f, 8.f, 2.2f);
		AddSlab(Decks, FVector2D(L0 + 137.f, Y), FVector2D(26.f, 10.f), 3.4f, 3.4f);
		AddRamp(Ramps, FVector2D(L0 + 157.f, Y), 180.f, 14.f, 10.f, 3.4f);
	}
	if (Usable(Lanes[3]))
	{
		// Big jumps.
		AddJump(FVector2D(L0 + 20.f, Lanes[3]), 0.f, 2.8f, 8.f, 18.f, 14.f, 8.f);
		AddJump(FVector2D(L0 + 140.f, Lanes[3]), 0.f, 2.8f, 8.f, 18.f, 14.f, 8.f);
	}
	if (Usable(Lanes[4]))
	{
		// The mega jump, over two stacked containers: about 65 km/h to clear the gap.
		const float Start = L0 + 90.f;
		AddJump(FVector2D(Start, Lanes[4]), 0.f, 5.f, 12.f, 30.f, 22.f, 10.f);
		for (const float Level : { 1.3f, 3.9f })
		{
			AddBox(Containers, FVector(Start + 12.f + 15.f, Lanes[4], Level), FVector(2.6f, 12.f, 2.6f));
		}
	}
	if (Usable(Lanes[5]))
	{
		// Tabletops in a row.
		const float Heights[] = { 2.f, 3.2f, 2.4f };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const float X = L0 + Index * 80.f;
			AddRamp(Ramps, FVector2D(X + 4.f, Lanes[5]), 0.f, 8.f, 9.f, Heights[Index]);
			AddSlab(Decks, FVector2D(X + 14.f, Lanes[5]), FVector2D(12.f, 9.f), Heights[Index], Heights[Index]);
			AddRamp(Ramps, FVector2D(X + 25.f, Lanes[5]), 180.f, 10.f, 9.f, Heights[Index]);
		}
	}

	// Floodlights round the pad, a stand along the far edge in the north part.
	for (float X = X0 + 10.f; X < X1; X += 50.f)
	{
		for (const float Y : { Y0 + 2.f, Y1 - 2.f })
		{
			AddBox(Poles, FVector(X, Y, 5.f), FVector(0.3f, 0.3f, 10.f));
			AddBox(Lamps, FVector(X, Y, 10.2f), FVector(1.6f, 0.6f, 0.4f));
		}
	}
	for (int32 Step = 0; Step < 3; ++Step)
	{
		const float Height = 1.f + Step;
		AddBox(Facades[1], FVector(X1 - 4.f + Step * 3.f, (Y0 + GateY) * 0.5f - 40.f, Height * 0.5f), FVector(3.f, 120.f, Height));
	}
}

void AMFCityGenerator::BuildCoast(FRandomStream& Rng)
{
	using namespace MFOutskirts;
	const float MinX = -OuterZoneM;
	const float MaxX = SpanM() + OuterZoneM;
	const float Shore = ShoreY();
	const float Beach = SpanYM() + CoastRoadM + RingRoadWidthM * 0.5f + 1.f;
	const float Port = SpanM() * PortStart;

	// Sand to the west, concrete quays to the east, both ending at the water line.
	AddSlab(Sand, FVector2D((MinX + Port) * 0.5f, (Beach + Shore) * 0.5f), FVector2D(Port - MinX, Shore - Beach), 0.04f, 0.1f);
	AddSlab(ParkPads, FVector2D((Port + MaxX) * 0.5f, (Beach + Shore) * 0.5f), FVector2D(MaxX - Port, Shore - Beach), 0.04f, 0.1f);
	AddSlab(ParkPads, FVector2D((Port + MaxX) * 0.5f, Shore - 0.75f), FVector2D(MaxX - Port, 1.5f), 0.04f, 0.04f - SeaFloorZM);
	// The beach slopes gently under the water; the quay drops straight in.
	AddRamp(SandSlopes, FVector2D((MinX + Port) * 0.5f, Shore + 20.f), -90.f, 40.f, Port - MinX, -SeaFloorZM, SeaFloorZM);
	AddSlab(SeaFloor, FVector2D((MinX + MaxX) * 0.5f, Shore + 300.f), FVector2D(MaxX - MinX + 600.f, 600.f), SeaFloorZM, 1.f);
	AddBox(Water, FVector((MinX + MaxX) * 0.5f, Shore + 300.f, SeaLevelZM - 0.02f), FVector(MaxX - MinX + 600.f, 600.f, 0.04f));

	// Three piers: a kicker off the end of the middle one, a lighthouse on the last.
	const float PierStep = (MaxX - 60.f - (Port + 70.f)) * 0.5f;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const float X = Port + 70.f + Index * PierStep;
		AddSlab(Piers, FVector2D(X, Shore + 70.f), FVector2D(10.f, 140.f), 0.f, 0.5f);
		for (float Along = 10.f; Along < 140.f; Along += 20.f)
		{
			for (const float Side : { -4.f, 4.f })
			{
				AddBox(Poles, FVector(X + Side, Shore + Along, (SeaFloorZM - 0.5f) * 0.5f), FVector(0.5f, 0.5f, -0.5f - SeaFloorZM));
			}
		}
		if (Index == 1)
		{
			AddRamp(Ramps, FVector2D(X, Shore + 136.5f), 90.f, 7.f, 8.f, 1.8f);
		}
		if (Index == 2)
		{
			AddBox(Poles, FVector(X, Shore + 134.f, 7.f), FVector(3.2f, 3.2f, 14.f));
			AddBox(Lamps, FVector(X, Shore + 134.f, 14.6f), FVector(2.2f, 2.2f, 1.2f));
		}
	}

	// Gantry cranes reaching over the water, container stacks with lanes between them.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const float X = Port + 140.f + Index * 150.f;
		if (X > MaxX - 60.f) break;
		for (const float LegY : { Shore - 6.f, Shore - 22.f })
		{
			for (const float Side : { -5.f, 5.f })
			{
				AddBox(Poles, FVector(X + Side, LegY, 10.f), FVector(0.9f, 0.9f, 20.f));
			}
		}
		AddBox(Containers, FVector(X, Shore - 6.f, 20.5f), FVector(11.f, 40.f, 1.2f));
	}
	for (int32 Row = 0; Row < 2; ++Row)
	{
		const float Y = Beach + 14.f + Row * 12.f;
		int32 Slot = 0;
		// The first stretch of quay is the docks concession's lot.
		for (float X = Port + 80.f; X < MaxX - 70.f; X += 16.f, ++Slot)
		{
			if (Slot % 5 == 0 || Rng.FRand() > 0.7f) continue;
			const int32 Levels = Rng.RandRange(1, 3);
			for (int32 Level = 0; Level < Levels; ++Level)
			{
				AddBox(Containers, FVector(X, Y, 1.3f + 2.6f * Level), FVector(12.f, 2.5f, 2.6f));
			}
		}
	}

	// Parasols on the beach.
	for (int32 Index = 0; Index < 24; ++Index)
	{
		const FVector2D Spot(Rng.FRandRange(MinX + 30.f, Port - 30.f), Rng.FRandRange(Beach + 15.f, Shore - 10.f));
		AddBox(Poles, FVector(Spot, 1.2f), FVector(0.1f, 0.1f, 2.4f));
		AddBox(Canopies, FVector(Spot, 2.4f), FVector(2.6f, 2.6f, 0.5f));
	}
}

void AMFCityGenerator::BuildOutskirts(FRandomStream& Rng)
{
	using namespace MFOutskirts;
	// Grass under everything outside the city, down to the water line.
	const float MinX = -OuterZoneM - 100.f;
	const float MaxX = SpanM() + OuterZoneM + 100.f;
	const float MinY = -OuterZoneM - 100.f;
	const float Shore = ShoreY();
	Countryside->SetVisibility(true);
	Countryside->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Countryside->SetRelativeLocation(FVector((MinX + MaxX) * 50.f, (MinY + Shore) * 50.f, -10.f));
	Countryside->SetRelativeScale3D(FVector(MaxX - MinX, Shore - MinY, 1.f));

	ComputeTrack();
	BuildRoads();
	BuildStuntPark();
	BuildCoast(Rng);
	BuildTerrain();

	// Trees on the hills, clear of the roads and the track.
	TArray<FVector2D> Ring;
	GetRingRoadM(Ring);
	TArray<TPair<FVector2D, FVector2D>> Gates;
	GetGateRoads(Gates);
	FRandomStream Trees(Seed * 7 + 3);
	int32 Planted = 0;
	for (int32 Try = 0; Try < 900 && Planted < 300; ++Try)
	{
		const bool bNorth = Trees.FRand() < 0.65f;
		const FVector2D Spot = bNorth
			? FVector2D(Trees.FRandRange(-OuterZoneM, SpanM() + OuterZoneM), Trees.FRandRange(-OuterZoneM, -30.f))
			: FVector2D(Trees.FRandRange(-OuterZoneM, -30.f), Trees.FRandRange(-30.f, SpanYM()));
		bool bClear = true;
		for (int32 Index = 0; Index < Ring.Num() && bClear; ++Index)
		{
			bClear = SegmentDistance(Spot, Ring[Index], Ring[(Index + 1) % Ring.Num()]) > RingRoadWidthM * 0.5f + 12.f;
		}
		for (const TPair<FVector2D, FVector2D>& Road : Gates)
		{
			bClear = bClear && SegmentDistance(Spot, Road.Key, Road.Value) > RoadWidthM * 0.5f + 10.f;
		}
		for (int32 Index = 0; Index < TrackPoints.Num() && bClear; Index += 2)
		{
			bClear = FVector2D::DistSquared(Spot, TrackPoints[Index]) > FMath::Square(TrackHalfWidthM + 10.f);
		}
		bClear = bClear && DealerSiteDistance(Spot) > 12.f;
		if (!bClear)
		{
			continue;
		}
		const float GroundZ = OutskirtHeight(Spot);
		const float Crown = Trees.FRandRange(3.5f, 6.f);
		AddBox(Trunks, FVector(Spot, GroundZ + 1.5f), FVector(0.4f, 0.4f, 3.f));
		AddBox(Canopies, FVector(Spot, GroundZ + 3.f + Crown * 0.4f), FVector(Crown, Crown, Crown * 0.85f));
		++Planted;
	}
}
