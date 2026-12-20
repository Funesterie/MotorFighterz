// MotorFighterz — city race events (drag, sprint, circuit): definitions and engine-free logic.

#include "MFRaceEvents.h"

#include "Algo/BinarySearch.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MFRaceEventsLocal
{
	constexpr float DragLengthM = 402.f; // a quarter mile, like the drag strip
	constexpr float GravityMps2 = 9.81f;
	constexpr float CornerAngleDeg = 20.f; // a direction change above this is a corner the rival brakes for
	constexpr float CornerChordM = 12.f;   // real streets: the turn is measured between chords this long
	constexpr float MinCornerSpeedMps = 5.f; // hairpins (Bastille): never slower than 18 km/h
	constexpr float DuelCheckpointM = 300.f;
}

// ---------------------------------------------------------------------------------------------
// FMFRaceEventDef

FVector2D FMFRaceEventDef::StartDirection() const
{
	if (HasRoute())
	{
		// Along the street: towards the first point of the line 5 m or more away.
		for (int32 i = 1; i < RouteM.Num(); ++i)
		{
			if (FVector2D::Distance(RouteM[0], RouteM[i]) >= 5.f)
			{
				return (RouteM[i] - RouteM[0]).GetSafeNormal();
			}
		}
		return (RouteM.Last() - RouteM[0]).GetSafeNormal();
	}
	return PointsM.Num() >= 2 ? (PointsM[1] - PointsM[0]).GetSafeNormal() : FVector2D(1.f, 0.f);
}

float FMFRaceEventDef::LapLengthM() const
{
	if (HasRoute())
	{
		return RouteCumulativeM.Num() == RouteM.Num() ? RouteCumulativeM.Last() : MFRaceEvents::PolylineLengthM(RouteM);
	}
	const int32 LapCount = Kind == EMFRaceKind::Circuit ? FMath::Max(1, Laps) : 1;
	return MFRaceEvents::PolylineLengthM(FlattenPath()) / LapCount;
}

float FMFRaceEventDef::RouteZAt(float S) const
{
	if (!HasRoute() || RouteZCm.Num() != RouteM.Num())
	{
		return 0.f;
	}
	const TArray<float> Computed = RouteCumulativeM.Num() == RouteM.Num() ? TArray<float>() : MFRaceEvents::Cumulative(RouteM);
	const TArray<float>& Cum = Computed.Num() ? Computed : RouteCumulativeM;
	const float Lap = Cum.Last();
	float Folded = FMath::Max(S, 0.f);
	if (Kind == EMFRaceKind::Circuit && Lap > 1.f && Folded > Lap)
	{
		Folded = FMath::Fmod(Folded, Lap);
	}
	return MFRaceEvents::SampleValue(Cum, RouteZCm, Folded);
}

TArray<FVector2D> FMFRaceEventDef::FlattenCheckpoints() const
{
	TArray<FVector2D> Out;
	if (PointsM.Num() < 2)
	{
		return Out;
	}
	if (Kind == EMFRaceKind::Circuit)
	{
		for (int32 Lap = 0; Lap < FMath::Max(1, Laps); ++Lap)
		{
			for (int32 i = 1; i < PointsM.Num(); ++i)
			{
				Out.Add(PointsM[i]);
			}
			Out.Add(PointsM[0]); // the lap line
		}
		return Out;
	}
	for (int32 i = 1; i < PointsM.Num(); ++i)
	{
		Out.Add(PointsM[i]);
	}
	return Out;
}

TArray<FVector2D> FMFRaceEventDef::FlattenPath() const
{
	TArray<FVector2D> Out;
	if (HasRoute())
	{
		// The street line; a circuit's lap ends on its first point, so the next lap goes on from the second.
		Out = RouteM;
		if (Kind == EMFRaceKind::Circuit)
		{
			for (int32 Lap = 1; Lap < FMath::Max(1, Laps); ++Lap)
			{
				for (int32 i = 1; i < RouteM.Num(); ++i)
				{
					Out.Add(RouteM[i]);
				}
			}
		}
		return Out;
	}
	if (PointsM.Num() > 0)
	{
		Out.Add(PointsM[0]);
	}
	Out.Append(FlattenCheckpoints());
	return Out;
}

float FMFRaceEventDef::RouteLengthM() const
{
	if (HasRoute())
	{
		return LapLengthM() * (Kind == EMFRaceKind::Circuit ? FMath::Max(1, Laps) : 1);
	}
	return MFRaceEvents::PolylineLengthM(FlattenPath());
}

FString FMFRaceEventDef::KindLabel() const
{
	switch (Kind)
	{
	case EMFRaceKind::Drag: return TEXT("DRAG");
	case EMFRaceKind::Circuit: return TEXT("CIRCUIT");
	default: return TEXT("SPRINT");
	}
}

// ---------------------------------------------------------------------------------------------
// Events of the prototype city

TArray<FMFRaceEventDef> MFRaceEvents::MakeCityEvents(float P, int32 BlocksX, int32 BlocksY)
{
	TArray<FMFRaceEventDef> Events;
	if (!FMath::IsFinite(P) || P <= 0.f || BlocksX < 6 || BlocksY < 6)
	{
		return Events; // the routes below need the 6×6 city
	}

	// Drag: a quarter mile down the central avenue (grid line y = 3), heading +X.
	{
		FMFRaceEventDef Drag;
		Drag.Id = TEXT("drag-ligne-38");
		Drag.Name = TEXT("La ligne droite du 38");
		Drag.Kind = EMFRaceKind::Drag;
		Drag.PointsM = { FVector2D(20.f, 3.f * P), FVector2D(20.f + MFRaceEventsLocal::DragLengthM, 3.f * P) };
		Events.Add(Drag);
	}

	// Sprint: from the spawn street across town, three turns, to the east side.
	{
		FMFRaceEventDef Sprint;
		Sprint.Id = TEXT("sprint-traversee");
		Sprint.Name = TEXT("La traversée");
		Sprint.Kind = EMFRaceKind::Sprint;
		Sprint.Difficulty = TEXT("DÉCOUVERTE");
		Sprint.PaceMultiplier = 0.93f;
		Sprint.PointsM = {
			FVector2D(P, 20.f),
			FVector2D(P, 3.f * P),
			FVector2D(4.f * P, 3.f * P),
			FVector2D(4.f * P, 5.f * P),
			FVector2D(5.f * P + 50.f, 5.f * P),
		};
		Events.Add(Sprint);
	}

	// Circuit: two laps around the four downtown blocks.
	{
		FMFRaceEventDef Circuit;
		Circuit.Id = TEXT("circuit-centre");
		Circuit.Name = TEXT("Le tour du centre");
		Circuit.Kind = EMFRaceKind::Circuit;
		Circuit.Laps = 2;
		Circuit.WinReward = 500;
		Circuit.FinishReward = 120;
		Circuit.PointsM = {
			FVector2D(3.f * P, 2.f * P),
			FVector2D(4.f * P, 2.f * P),
			FVector2D(4.f * P, 4.f * P),
			FVector2D(2.f * P, 4.f * P),
			FVector2D(2.f * P, 2.f * P),
		};
		Events.Add(Circuit);
	}
	if (BlocksX >= 10 && BlocksY >= 10)
	{
		const auto Add = [&](const TCHAR* Id, const TCHAR* Name, EMFRaceKind Kind,
			TArray<FVector2D> Points, int32 Laps, int32 Reward, float Pace, const TCHAR* Difficulty)
		{
			FMFRaceEventDef Event;
			Event.Id = Id; Event.Name = Name; Event.Kind = Kind; Event.PointsM = MoveTemp(Points);
			Event.Laps = Laps; Event.WinReward = Reward; Event.FinishReward = Reward / 4;
			Event.PaceMultiplier = Pace; Event.Difficulty = Difficulty;
			Events.Add(MoveTemp(Event));
		};
		Add(TEXT("sprint-entrepots"), TEXT("Les entrepôts"), EMFRaceKind::Sprint,
			{ {8*P, P+25}, {8*P, 4*P}, {9*P, 4*P}, {9*P, 7*P}, {7*P, 7*P}, {7*P, 9*P} },
			1, 650, 0.97f, TEXT("SPORT"));
		Add(TEXT("circuit-jardins"), TEXT("La boucle des jardins"), EMFRaceKind::Circuit,
			{ {P, 6*P+25}, {P, 9*P}, {3*P, 9*P}, {3*P, 6*P}, {P, 6*P} },
			2, 750, 0.94f, TEXT("STREET"));
		Add(TEXT("sprint-quais"), TEXT("La course des quais"), EMFRaceKind::Sprint,
			{ {5*P, 9*P-25}, {5*P, 9*P}, {9*P, 9*P}, {9*P, 5*P} },
			1, 500, 0.95f, TEXT("STREET"));
		Add(TEXT("circuit-boulevards"), TEXT("Les grands boulevards"), EMFRaceKind::Circuit,
			{ {6*P, 2*P}, {9*P, 2*P}, {9*P, 6*P}, {6*P, 6*P} },
			2, 1100, 1.04f, TEXT("ÉLITE"));
		Add(TEXT("circuit-endurance"), TEXT("Le grand tour du 38"), EMFRaceKind::Circuit,
			{ {2*P, P}, {9*P, P}, {9*P, 9*P}, {P, 9*P}, {P, P} },
			2, 1800, 1.02f, TEXT("ENDURANCE"));
	}
	return Events;
}

float MFRaceEvents::PolylineLengthM(const TArray<FVector2D>& Points)
{
	float Length = 0.f;
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		Length += FVector2D::Distance(Points[i - 1], Points[i]);
	}
	return Length;
}

void MFRaceEvents::SampleAt(const TArray<FVector2D>& Points, float S, FVector2D& OutPos, FVector2D& OutDir)
{
	OutPos = Points.Num() > 0 ? Points[0] : FVector2D::ZeroVector;
	OutDir = FVector2D(1.f, 0.f);
	if (Points.Num() < 2)
	{
		return;
	}
	float Remaining = FMath::Max(S, 0.f);
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		const FVector2D Segment = Points[i] - Points[i - 1];
		const float Length = Segment.Size();
		if (Length <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		OutDir = Segment / Length;
		if (Remaining <= Length || i == Points.Num() - 1)
		{
			OutPos = Points[i - 1] + OutDir * FMath::Min(Remaining, Length);
			return;
		}
		Remaining -= Length;
	}
}

TArray<float> MFRaceEvents::Cumulative(const TArray<FVector2D>& Points)
{
	TArray<float> Out;
	Out.Reserve(Points.Num());
	float Distance = 0.f;
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		Distance += i > 0 ? FVector2D::Distance(Points[i - 1], Points[i]) : 0.f;
		Out.Add(Distance);
	}
	return Out;
}

void MFRaceEvents::SampleDense(const TArray<FVector2D>& Points, const TArray<float>& CumulativeM, float S,
	FVector2D& OutPos, FVector2D& OutDir)
{
	const int32 N = Points.Num();
	if (N < 2 || CumulativeM.Num() != N)
	{
		SampleAt(Points, S, OutPos, OutDir);
		return;
	}
	S = FMath::Clamp(S, 0.f, CumulativeM.Last());
	// Segment (j - 1, j) holding S, past any repeated point.
	int32 j = FMath::Clamp(static_cast<int32>(Algo::UpperBound(CumulativeM, S)), 1, N - 1);
	while (j < N - 1 && CumulativeM[j] - CumulativeM[j - 1] <= KINDA_SMALL_NUMBER)
	{
		++j;
	}
	const float Length = CumulativeM[j] - CumulativeM[j - 1];
	if (Length <= KINDA_SMALL_NUMBER)
	{
		OutPos = Points[j];
		OutDir = FVector2D(1.f, 0.f);
		return;
	}
	OutDir = (Points[j] - Points[j - 1]) / Length;
	OutPos = Points[j - 1] + OutDir * FMath::Clamp(S - CumulativeM[j - 1], 0.f, Length);
}

float MFRaceEvents::SampleValue(const TArray<float>& CumulativeM, const TArray<float>& Values, float S)
{
	const int32 N = Values.Num();
	if (N == 0 || CumulativeM.Num() != N)
	{
		return 0.f;
	}
	if (N == 1)
	{
		return Values[0];
	}
	S = FMath::Clamp(S, 0.f, CumulativeM.Last());
	const int32 j = FMath::Clamp(static_cast<int32>(Algo::UpperBound(CumulativeM, S)), 1, N - 1);
	const float Span = CumulativeM[j] - CumulativeM[j - 1];
	const float T = Span > KINDA_SMALL_NUMBER ? FMath::Clamp((S - CumulativeM[j - 1]) / Span, 0.f, 1.f) : 1.f;
	return FMath::Lerp(Values[j - 1], Values[j], T);
}

float MFRaceEvents::ProjectDense(const TArray<FVector2D>& Points, const TArray<float>& CumulativeM,
	const FVector2D& P, float MinS, float MaxS)
{
	const int32 N = Points.Num();
	if (N < 2 || CumulativeM.Num() != N)
	{
		return 0.f;
	}
	MinS = FMath::Max(MinS, 0.f);
	MaxS = FMath::Min(MaxS, CumulativeM.Last());
	if (MaxS < MinS)
	{
		MaxS = MinS;
	}
	const int32 First = FMath::Clamp(static_cast<int32>(Algo::UpperBound(CumulativeM, MinS)) - 1, 0, N - 2);
	const int32 Last = FMath::Clamp(static_cast<int32>(Algo::LowerBound(CumulativeM, MaxS)), First + 1, N - 1);
	float BestSq = TNumericLimits<float>::Max();
	float BestS = MinS;
	for (int32 i = First; i < Last; ++i)
	{
		const FVector2D A = Points[i];
		const FVector2D AB = Points[i + 1] - A;
		const float LengthSq = AB.SizeSquared();
		const float T = LengthSq > KINDA_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.f, 1.f) : 0.f;
		const float DistanceSq = FVector2D::DistSquared(P, A + AB * T);
		if (DistanceSq < BestSq)
		{
			BestSq = DistanceSq;
			BestS = FMath::Lerp(CumulativeM[i], CumulativeM[i + 1], T);
		}
	}
	return FMath::Clamp(BestS, MinS, MaxS);
}

TArray<float> MFRaceEvents::CornerSpeeds(const TArray<FVector2D>& Points, const TArray<float>& CumulativeM,
	bool bClosed, float MaxSpeedMps, float BrakingMps2)
{
	const int32 N = Points.Num();
	TArray<float> Out;
	Out.Init(MaxSpeedMps, N);
	if (N < 3 || CumulativeM.Num() != N || CumulativeM.Last() <= MFRaceEventsLocal::CornerChordM)
	{
		return Out;
	}
	const float Total = CumulativeM.Last();
	const float Chord = MFRaceEventsLocal::CornerChordM;
	const auto PointAt = [&](float S)
	{
		if (bClosed)
		{
			S = FMath::Fmod(S, Total);
			S = S < 0.f ? S + Total : S;
		}
		FVector2D Pos, Dir;
		SampleDense(Points, CumulativeM, S, Pos, Dir);
		return Pos;
	};
	for (int32 i = 0; i < N; ++i)
	{
		const float S = CumulativeM[i];
		if (!bClosed && (S < Chord || S > Total - Chord))
		{
			continue; // the ends of an open line: no corner can be measured
		}
		// Heading change between the chords before and after the point, over Chord metres: v = sqrt(grip / curvature).
		const FVector2D In = (Points[i] - PointAt(S - Chord)).GetSafeNormal();
		const FVector2D Away = (PointAt(S + Chord) - Points[i]).GetSafeNormal();
		const float TurnRad = FMath::Acos(FMath::Clamp(FVector2D::DotProduct(In, Away), -1.f, 1.f));
		const float Curvature = TurnRad / Chord;
		if (Curvature > KINDA_SMALL_NUMBER)
		{
			Out[i] = FMath::Clamp(FMath::Sqrt(CornerGripMps2 / Curvature), MFRaceEventsLocal::MinCornerSpeedMps, MaxSpeedMps);
		}
	}
	// Brake in time: going backwards, no point may be faster than braking down to the next one allows. A loop runs
	// it twice, its last point being its first, so the brake before the first corner reaches the end of the lap.
	for (int32 Pass = 0; Pass < (bClosed ? 2 : 1); ++Pass)
	{
		for (int32 i = N - 2; i >= 0; --i)
		{
			const float Gap = FMath::Max(CumulativeM[i + 1] - CumulativeM[i], 0.f);
			Out[i] = FMath::Min(Out[i], FMath::Sqrt(FMath::Square(Out[i + 1]) + 2.f * BrakingMps2 * Gap));
		}
		if (bClosed)
		{
			Out[N - 1] = FMath::Min(Out[N - 1], Out[0]);
		}
	}
	if (bClosed)
	{
		Out[0] = FMath::Min(Out[0], Out[N - 1]);
	}
	return Out;
}

bool MFRaceEvents::ParseGrenobleCourses(const FString& Json, TArray<FMFRaceEventDef>& OutEvents,
	TArray<FMFStreetLoop>& OutLoops, FString& OutError)
{
	OutEvents.Reset();
	OutLoops.Reset();
	TSharedPtr<FJsonObject> Document;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	FString Format;
	if (!FJsonSerializer::Deserialize(Reader, Document) || !Document.IsValid()
		|| !Document->TryGetStringField(TEXT("format"), Format) || !Format.StartsWith(TEXT("NOSSEN Grenoble courses")))
	{
		OutError = TEXT("not a NOSSEN Grenoble courses file");
		return false;
	}
	// [east, north, up] in metres -> map frame metres (X east, Y south) and centimetres up.
	const auto ReadRoute = [](const FJsonObject& Item, TArray<FVector2D>& OutM, TArray<float>& OutZ)
	{
		const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
		if (!Item.TryGetArrayField(TEXT("route"), Points) || !Points || Points->Num() < 2)
		{
			return false;
		}
		OutM.Reset(Points->Num());
		OutZ.Reset(Points->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Points)
		{
			const TArray<TSharedPtr<FJsonValue>>* Point = nullptr;
			if (!Value.IsValid() || !Value->TryGetArray(Point) || !Point || Point->Num() < 3)
			{
				return false;
			}
			OutM.Add(FVector2D((*Point)[0]->AsNumber(), -(*Point)[1]->AsNumber()));
			OutZ.Add(static_cast<float>((*Point)[2]->AsNumber() * 100.0));
		}
		return true;
	};

	const TArray<TSharedPtr<FJsonValue>>* Courses = nullptr;
	if (Document->TryGetArrayField(TEXT("courses"), Courses) && Courses)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Courses)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				continue;
			}
			const FJsonObject& Item = **Object;
			FMFRaceEventDef Event;
			FString Id, Kind;
			if (!Item.TryGetStringField(TEXT("id"), Id) || !Item.TryGetStringField(TEXT("name"), Event.Name)
				|| !Item.TryGetStringField(TEXT("kind"), Kind) || !ReadRoute(Item, Event.RouteM, Event.RouteZCm))
			{
				continue;
			}
			Event.Id = FName(*Id);
			Event.Kind = Kind == TEXT("drag") ? EMFRaceKind::Drag : Kind == TEXT("circuit") ? EMFRaceKind::Circuit : EMFRaceKind::Sprint;
			double Number = 0.0;
			Event.Laps = Item.TryGetNumberField(TEXT("laps"), Number) ? FMath::Max(1, static_cast<int32>(Number)) : 1;
			Event.WinReward = Item.TryGetNumberField(TEXT("reward"), Number) ? static_cast<int32>(Number) : 350;
			Event.FinishReward = Item.TryGetNumberField(TEXT("finishReward"), Number) ? static_cast<int32>(Number) : 90;
			Event.PaceMultiplier = Item.TryGetNumberField(TEXT("pace"), Number) ? static_cast<float>(Number) : 1.f;
			Item.TryGetStringField(TEXT("difficulty"), Event.Difficulty);
			const float WidthM = Item.TryGetNumberField(TEXT("startWidth"), Number) ? static_cast<float>(Number) : 14.f;
			Event.LaneOffsetM = FMath::Clamp(WidthM / 4.f, 1.5f, 3.5f);
			Event.RouteCumulativeM = Cumulative(Event.RouteM);
			const float LapM = Event.RouteCumulativeM.Last();

			const TArray<TSharedPtr<FJsonValue>>* Marks = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Streets = nullptr;
			if (Event.Kind != EMFRaceKind::Drag && Item.TryGetArrayField(TEXT("checkpoints"), Marks) && Marks)
			{
				Item.TryGetArrayField(TEXT("streets"), Streets);
				float Previous = 0.f;
				for (int32 i = 0; i < Marks->Num(); ++i)
				{
					const float S = FMath::Min(static_cast<float>((*Marks)[i]->AsNumber()), LapM);
					if (S <= Previous + 1.f)
					{
						continue; // in order, never two at the same place
					}
					Previous = S;
					Event.CheckpointS.Add(S);
					Event.CheckpointStreets.Add(Streets && Streets->IsValidIndex(i) ? (*Streets)[i]->AsString() : FString());
				}
			}
			// The last checkpoint is the finish (a circuit's lap line): at the very end of the line.
			if (Event.CheckpointS.IsEmpty() || Event.CheckpointS.Last() < LapM - 2.f)
			{
				Event.CheckpointS.Add(LapM);
				Event.CheckpointStreets.Add(FString());
			}
			Event.CheckpointS.Last() = LapM;
			Event.PointsM.Add(Event.RouteM[0]);
			const int32 Marked = Event.Kind == EMFRaceKind::Circuit ? Event.CheckpointS.Num() - 1 : Event.CheckpointS.Num();
			for (int32 i = 0; i < Marked; ++i)
			{
				FVector2D Pos, Dir;
				SampleDense(Event.RouteM, Event.RouteCumulativeM, Event.CheckpointS[i], Pos, Dir);
				Event.PointsM.Add(Pos);
			}
			if (Event.PointsM.Num() < 2)
			{
				continue;
			}
			OutEvents.Add(MoveTemp(Event));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Loops = nullptr;
	if (Document->TryGetArrayField(TEXT("loops"), Loops) && Loops)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Loops)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				continue;
			}
			FMFStreetLoop Loop;
			FString Id;
			if (!(*Object)->TryGetStringField(TEXT("id"), Id) || !ReadRoute(**Object, Loop.RouteM, Loop.RouteZCm) || Loop.RouteM.Num() < 4)
			{
				continue;
			}
			Loop.Id = FName(*Id);
			(*Object)->TryGetStringField(TEXT("name"), Loop.Name);
			Loop.Prepare(17.f);
			if (Loop.LengthM() > 200.f)
			{
				OutLoops.Add(MoveTemp(Loop));
			}
		}
	}
	if (OutEvents.IsEmpty() && OutLoops.IsEmpty())
	{
		OutError = TEXT("no course and no loop in the file");
		return false;
	}
	return true;
}

FMFRaceEventDef MFRaceEvents::MakeDuel(const FMFStreetLoop& Loop, float StartS, float LengthM, FName Id, const FString& Name)
{
	FMFRaceEventDef Event;
	Event.Id = Id;
	Event.Name = Name;
	Event.Kind = EMFRaceKind::Sprint;
	Event.Difficulty = TEXT("RUE");
	Event.LaneOffsetM = 2.f;
	const float LoopM = Loop.LengthM();
	const int32 Period = Loop.RouteM.Num() - 1; // the last point repeats the first
	if (LoopM <= 1.f || Period < 2 || Loop.CumulativeM.Num() != Loop.RouteM.Num() || Loop.RouteZCm.Num() != Loop.RouteM.Num())
	{
		return Event;
	}
	LengthM = FMath::Clamp(LengthM, 200.f, LoopM * 0.95f);
	float S0 = FMath::Fmod(StartS, LoopM);
	S0 = S0 < 0.f ? S0 + LoopM : S0;
	FVector2D Pos, Dir;
	float Z = 0.f;
	Loop.Sample(S0, Pos, Dir, Z);
	Event.RouteM.Add(Pos);
	Event.RouteZCm.Add(Z);
	// The loop's own points after the start, round past its end if need be, up to the finish.
	const float EndS = S0 + LengthM;
	for (int32 Abs = static_cast<int32>(Algo::UpperBound(Loop.CumulativeM, S0)); ; ++Abs)
	{
		const int32 Index = Abs % Period;
		const float S = static_cast<float>(Abs / Period) * LoopM + Loop.CumulativeM[Index];
		if (S >= EndS - 0.05f)
		{
			break;
		}
		if (S > S0 + 0.05f)
		{
			Event.RouteM.Add(Loop.RouteM[Index]);
			Event.RouteZCm.Add(Loop.RouteZCm[Index]);
		}
	}
	Loop.Sample(EndS, Pos, Dir, Z);
	Event.RouteM.Add(Pos);
	Event.RouteZCm.Add(Z);
	Event.RouteCumulativeM = Cumulative(Event.RouteM);
	const float Total = Event.RouteCumulativeM.Last();
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Total / MFRaceEventsLocal::DuelCheckpointM));
	Event.PointsM.Add(Event.RouteM[0]);
	for (int32 k = 1; k <= Count; ++k)
	{
		const float S = k == Count ? Total : Total * k / Count;
		Event.CheckpointS.Add(S);
		Event.CheckpointStreets.Add(FString());
		SampleDense(Event.RouteM, Event.RouteCumulativeM, S, Pos, Dir);
		Event.PointsM.Add(Pos);
	}
	return Event;
}

// ---------------------------------------------------------------------------------------------
// FMFStreetLoop

void FMFStreetLoop::Prepare(float CruiseMps)
{
	if (RouteZCm.Num() != RouteM.Num())
	{
		RouteZCm.Init(0.f, RouteM.Num());
	}
	if (RouteM.Num() >= 2 && !RouteM[0].Equals(RouteM.Last(), 0.05f))
	{
		RouteM.Add(RouteM[0]);
		RouteZCm.Add(RouteZCm[0]);
	}
	CumulativeM = MFRaceEvents::Cumulative(RouteM);
	// Riders in town brake gently.
	SpeedLimitMps = MFRaceEvents::CornerSpeeds(RouteM, CumulativeM, true, CruiseMps, 4.f);
}

void FMFStreetLoop::Sample(float S, FVector2D& OutPos, FVector2D& OutDir, float& OutZCm) const
{
	const float Length = LengthM();
	if (Length > 0.f)
	{
		S = FMath::Fmod(S, Length);
		S = S < 0.f ? S + Length : S;
	}
	MFRaceEvents::SampleDense(RouteM, CumulativeM, S, OutPos, OutDir);
	OutZCm = MFRaceEvents::SampleValue(CumulativeM, RouteZCm, S);
}

float FMFStreetLoop::SpeedLimitAt(float S) const
{
	const float Length = LengthM();
	if (Length > 0.f)
	{
		S = FMath::Fmod(S, Length);
		S = S < 0.f ? S + Length : S;
	}
	return MFRaceEvents::SampleValue(CumulativeM, SpeedLimitMps, S);
}

float FMFStreetLoop::Project(const FVector2D& P) const
{
	return MFRaceEvents::ProjectDense(RouteM, CumulativeM, P, 0.f, LengthM());
}

// ---------------------------------------------------------------------------------------------
// FMFRaceProgress

void FMFRaceProgress::Begin(const FMFRaceEventDef& Event, float CheckpointRadiusM)
{
	Checkpoints = Event.FlattenCheckpoints();
	StartM = Event.PointsM.Num() > 0 ? Event.PointsM[0] : FVector2D::ZeroVector;
	RadiusM = CheckpointRadiusM;
	Laps = Event.Kind == EMFRaceKind::Circuit ? FMath::Max(1, Event.Laps) : 1;
	PerLap = FMath::Max(1, Checkpoints.Num() / Laps);
	ElapsedS = 0.f;
	NextIndex = 0;
	bFinished = Checkpoints.Num() == 0;

	CumulativeM.Reset();
	Streets.Reset();
	Lap.Reset();
	LapCumulativeM.Reset();
	LapM = 0.f;
	// Real streets: the distances along the street line, lap after lap.
	if (Event.HasRoute() && Event.CheckpointS.Num() * Laps == Checkpoints.Num())
	{
		Lap = Event.RouteM;
		LapCumulativeM = MFRaceEvents::Cumulative(Lap);
		LapM = LapCumulativeM.Last();
		for (int32 L = 0; L < Laps; ++L)
		{
			for (int32 i = 0; i < Event.CheckpointS.Num(); ++i)
			{
				CumulativeM.Add(L * LapM + Event.CheckpointS[i]);
				Streets.Add(Event.CheckpointStreets.IsValidIndex(i) ? Event.CheckpointStreets[i] : FString());
			}
		}
		return;
	}
	float Distance = 0.f;
	FVector2D Previous = StartM;
	for (const FVector2D& Point : Checkpoints)
	{
		Distance += FVector2D::Distance(Previous, Point);
		CumulativeM.Add(Distance);
		Previous = Point;
	}
}

FString FMFRaceProgress::GetNextStreet() const
{
	return Streets.IsValidIndex(NextIndex) ? Streets[NextIndex] : FString();
}

bool FMFRaceProgress::Update(const FVector2D& PositionM, float DeltaS)
{
	if (bFinished)
	{
		return false;
	}
	ElapsedS += DeltaS;
	if (FVector2D::Distance(PositionM, Checkpoints[NextIndex]) > RadiusM)
	{
		return false;
	}
	++NextIndex;
	bFinished = NextIndex >= Checkpoints.Num();
	return true;
}

FVector2D FMFRaceProgress::GetNextCheckpoint() const
{
	return Checkpoints.IsValidIndex(NextIndex) ? Checkpoints[NextIndex] : (Checkpoints.Num() ? Checkpoints.Last() : StartM);
}

int32 FMFRaceProgress::GetLap() const
{
	return FMath::Clamp(NextIndex / PerLap + 1, 1, Laps);
}

float FMFRaceProgress::GetDistanceDoneM(const FVector2D& PositionM) const
{
	if (bFinished || Checkpoints.Num() == 0)
	{
		return CumulativeM.Num() ? CumulativeM.Last() : 0.f;
	}
	const float AtPrevious = NextIndex > 0 ? CumulativeM[NextIndex - 1] : 0.f;
	if (LapM > 1.f && LapCumulativeM.Num() == Lap.Num())
	{
		// Where the rider is along the street line, between the last checkpoint and the next (30 m of slack).
		return FMath::Clamp(GetProjectedDistanceM(PositionM), AtPrevious, CumulativeM[NextIndex]);
	}
	const float SegmentM = CumulativeM[NextIndex] - AtPrevious;
	const float LeftM = FVector2D::Distance(PositionM, Checkpoints[NextIndex]);
	return AtPrevious + FMath::Clamp(SegmentM - LeftM, 0.f, SegmentM);
}

float FMFRaceProgress::GetProjectedDistanceM(const FVector2D& PositionM) const
{
	if (bFinished || LapM <= 1.f || LapCumulativeM.Num() != Lap.Num())
	{
		return GetNextDistanceM();
	}
	const float Previous = GetPreviousDistanceM();
	const float LapStart = FMath::FloorToFloat((Previous + 0.01f) / LapM) * LapM;
	return LapStart + MFRaceEvents::ProjectDense(Lap, LapCumulativeM, PositionM,
		Previous - LapStart - 30.f, GetNextDistanceM() - LapStart + 30.f);
}

bool FMFRaceProgress::IsPastMissedCheckpoint(const FVector2D& PositionM) const
{
	return !bFinished && Checkpoints.IsValidIndex(NextIndex) && LapM > 1.f
		&& GetProjectedDistanceM(PositionM) >= GetNextDistanceM() - 0.1f
		&& FVector2D::DistSquared(PositionM, GetNextCheckpoint()) > FMath::Square(RadiusM);
}

// ---------------------------------------------------------------------------------------------
// FMFRivalRunner

void FMFRivalRunner::ResetOnStreets(const TArray<FVector2D>& PathM, const FMFBikeStats& Stats, float InPace)
{
	Reset(PathM, Stats, InPace);
	SpeedLimitMps = MFRaceEvents::CornerSpeeds(Path, CumulativeM, false, 200.f, BrakingDecel);
}

void FMFRivalRunner::Reset(const TArray<FVector2D>& PathM, const FMFBikeStats& Stats, float InPace)
{
	SpeedLimitMps.Reset();
	Path = PathM;
	Pace = FMath::Clamp(InPace, 0.3f, 1.f);
	Dynamics.Reset(Stats);
	CumulativeM.Reset();
	float Distance = 0.f;
	for (int32 i = 0; i < Path.Num(); ++i)
	{
		Distance += i > 0 ? FVector2D::Distance(Path[i - 1], Path[i]) : 0.f;
		CumulativeM.Add(Distance);
	}
	TotalM = Distance;
	DistanceM = 0.f;
	ElapsedS = 0.f;
	FinishTimeS = -1.f;
	LeanDeg = 0.f;
	FVector2D Direction;
	MFRaceEvents::SampleAt(Path, 0.f, PositionM, Direction);
	HeadingDeg = FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
}

float FMFRivalRunner::DistanceToNextCornerM() const
{
	// Vertices strictly between the ends where the line turns more than CornerAngleDeg.
	for (int32 i = 1; i + 1 < Path.Num(); ++i)
	{
		if (CumulativeM[i] <= DistanceM)
		{
			continue;
		}
		const FVector2D In = (Path[i] - Path[i - 1]).GetSafeNormal();
		const FVector2D Out = (Path[i + 1] - Path[i]).GetSafeNormal();
		const float TurnDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector2D::DotProduct(In, Out), -1.f, 1.f)));
		if (TurnDeg > MFRaceEventsLocal::CornerAngleDeg)
		{
			return CumulativeM[i] - DistanceM;
		}
	}
	return TNumericLimits<float>::Max();
}

float FMFRivalRunner::TargetSpeedMps() const
{
	if (SpeedLimitMps.Num() == Path.Num() && Path.Num() >= 2)
	{
		// The street line's own speeds, looking 4 m ahead for the reaction of the controller.
		return FMath::Min(MFRaceEvents::SampleValue(CumulativeM, SpeedLimitMps, DistanceM),
			MFRaceEvents::SampleValue(CumulativeM, SpeedLimitMps, DistanceM + 4.f));
	}
	const float ToCornerM = DistanceToNextCornerM();
	if (ToCornerM == TNumericLimits<float>::Max())
	{
		return TNumericLimits<float>::Max();
	}
	// v^2 = vc^2 + 2 a d, minus a few metres of margin for the reaction of the controller.
	return FMath::Sqrt(FMath::Square(CornerSpeedMps) + 2.f * BrakingDecel * FMath::Max(ToCornerM - 4.f, 0.f));
}

void FMFRivalRunner::Step(float DeltaS)
{
	if (IsFinished() || DeltaS <= 0.f)
	{
		return;
	}
	ElapsedS += DeltaS;

	const float Target = TargetSpeedMps();
	const float Speed = Dynamics.GetSpeedMps();
	FMFFreeRideInput Input;
	if (Speed > Target + 0.5f)
	{
		Input.Brake = FMath::Clamp((Speed - Target) / 3.f, 0.25f, 1.f);
	}
	else
	{
		Input.Throttle = Pace;
	}
	Dynamics.Step(Input, DeltaS);

	const float Before = DistanceM;
	DistanceM = FMath::Min(DistanceM + FMath::Max(Dynamics.GetSpeedMps(), 0.f) * DeltaS, TotalM);
	if (FinishTimeS < 0.f && DistanceM >= TotalM)
	{
		// Interpolate the crossing inside the step for a fair photo finish.
		const float Moved = FMath::Max(DistanceM - Before, KINDA_SMALL_NUMBER);
		FinishTimeS = ElapsedS - DeltaS * (1.f - (TotalM - Before) / Moved);
	}

	FVector2D Direction;
	if (SpeedLimitMps.Num())
	{
		MFRaceEvents::SampleDense(Path, CumulativeM, DistanceM, PositionM, Direction);
	}
	else
	{
		MFRaceEvents::SampleAt(Path, DistanceM, PositionM, Direction);
	}
	const float WantedDeg = FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	const float PreviousDeg = HeadingDeg;
	HeadingDeg = FMath::UnwindDegrees(HeadingDeg + FMath::Clamp(FMath::FindDeltaAngleDegrees(HeadingDeg, WantedDeg), -240.f * DeltaS, 240.f * DeltaS));
	const float YawRateRad = FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(PreviousDeg, HeadingDeg)) / DeltaS;
	const float WantedLean = FMath::RadiansToDegrees(FMath::Atan(Dynamics.GetSpeedMps() * YawRateRad / MFRaceEventsLocal::GravityMps2));
	LeanDeg = FMath::FInterpTo(LeanDeg, FMath::Clamp(WantedLean, -45.f, 45.f), DeltaS, 6.f);
}
