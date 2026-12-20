// MotorFighterz — city race events (drag, sprint, circuit): definitions and engine-free logic.
//
// Everything here works in local metres, so it can be tested without a world: on the road grid of
// AMFCityGenerator (road centrelines every Pitch metres), or in the frame of the real Grenoble (X east,
// Y south, from place Victor-Hugo) where the routes follow the street centrelines of grenoble_courses.json.
// AMFRaceDirector turns it into markers, gates, a rival and a race flow.

#pragma once

#include "CoreMinimal.h"
#include "MFBikeTypes.h"
#include "MFFreeRideDynamics.h"

enum class EMFRaceKind : uint8
{
	Drag,
	Sprint,
	Circuit,
};

struct MOTORFIGHTERZ_API FMFRaceEventDef
{
	FName Id;
	FString Name;
	EMFRaceKind Kind = EMFRaceKind::Sprint;
	/** Road centreline points in city metres: [0] is the start, the others are checkpoints in order.
	 *  A circuit loops back to [0] at the end of every lap. */
	TArray<FVector2D> PointsM;
	int32 Laps = 1;
	int32 WinReward = 350;
	int32 FinishReward = 90;
	/** Scales the director's pace: novice routes leave more margin. */
	float PaceMultiplier = 1.f;
	FString Difficulty = TEXT("STREET");

	/** Real streets (Grenoble): the centreline of one lap, a point every 6 m at most, in the same metres as
	 *  PointsM; the road height under each point (centimetres in the map's frame); the route distance of each
	 *  checkpoint PointsM[1..] (a circuit's lap line is the length of the lap) and the street it stands in.
	 *  Empty on the grid city, where the routes are the straight lines between the points. */
	TArray<FVector2D> RouteM;
	TArray<float> RouteZCm;
	/** Distance along RouteM at each of its points (MFRaceEvents::Cumulative). */
	TArray<float> RouteCumulativeM;
	/** One lap: a sprint's checkpoints, or a circuit's plus its lap line (the length of the lap). */
	TArray<float> CheckpointS;
	TArray<FString> CheckpointStreets;
	/** Centre of a lane: the player starts that far right of the centreline, the rival as far left. */
	float LaneOffsetM = 3.5f;

	bool HasRoute() const { return RouteM.Num() >= 2; }
	/** Unit direction from the start towards the first checkpoint (along the street on a real route). */
	FVector2D StartDirection() const;
	/** Checkpoints to pass, in order, laps included (the start itself is not one, except as a circuit's lap line). */
	TArray<FVector2D> FlattenCheckpoints() const;
	/** Start followed by every checkpoint, or the street centreline lap after lap: the line the rival rides. */
	TArray<FVector2D> FlattenPath() const;
	float RouteLengthM() const;
	/** Length of one lap of a real route (the whole route for a sprint). */
	float LapLengthM() const;
	/** Road height (cm, map frame) at a distance along a real route, laps folded; 0 without one. */
	float RouteZAt(float S) const;
	FString KindLabel() const;
};

/** A loop the riders of the city ride round and round (Grenoble), closed: the last point repeats the first. */
struct MOTORFIGHTERZ_API FMFStreetLoop
{
	FName Id;
	FString Name;
	TArray<FVector2D> RouteM;
	TArray<float> RouteZCm;
	/** Distance along the loop at each point: the last entry, on the repeated first point, is the length. */
	TArray<float> CumulativeM;
	/** Speed a rider can carry at each point (corners and the braking before them), m/s. */
	TArray<float> SpeedLimitMps;

	float LengthM() const { return CumulativeM.Num() ? CumulativeM.Last() : 0.f; }
	/** Builds CumulativeM and SpeedLimitMps for riders who never go faster than CruiseMps. */
	void Prepare(float CruiseMps);
	/** Position, unit direction and road height (cm) at a distance along the loop, wrapped. */
	void Sample(float S, FVector2D& OutPos, FVector2D& OutDir, float& OutZCm) const;
	float SpeedLimitAt(float S) const;
	/** Distance along the loop of the point nearest to P. */
	float Project(const FVector2D& P) const;
};

namespace MFRaceEvents
{
	/** Original routes stay available; a 10x10 city adds five district events. */
	MOTORFIGHTERZ_API TArray<FMFRaceEventDef> MakeCityEvents(float PitchM, int32 BlocksX, int32 BlocksY);

	/** Length of a polyline in metres. */
	MOTORFIGHTERZ_API float PolylineLengthM(const TArray<FVector2D>& Points);

	/** Point and unit direction at distance S along a polyline (clamped to its ends). */
	MOTORFIGHTERZ_API void SampleAt(const TArray<FVector2D>& Points, float S, FVector2D& OutPos, FVector2D& OutDir);

	/** Distance along a polyline at each of its points. */
	MOTORFIGHTERZ_API TArray<float> Cumulative(const TArray<FVector2D>& Points);
	/** Same as SampleAt, by bisection on the distances of Cumulative(): for long, dense street lines. */
	MOTORFIGHTERZ_API void SampleDense(const TArray<FVector2D>& Points, const TArray<float>& CumulativeM, float S,
		FVector2D& OutPos, FVector2D& OutDir);
	/** Linear interpolation of per-point values at distance S (clamped). */
	MOTORFIGHTERZ_API float SampleValue(const TArray<float>& CumulativeM, const TArray<float>& Values, float S);
	/** Distance along the polyline of the point nearest to P, searching the segments between MinS and MaxS. */
	MOTORFIGHTERZ_API float ProjectDense(const TArray<FVector2D>& Points, const TArray<float>& CumulativeM,
		const FVector2D& P, float MinS, float MaxS);

	/** Lateral grip the riders of the city corner with, m/s^2 (about 1 g, like the grid rival's street corners). */
	constexpr float CornerGripMps2 = 10.f;
	/** Speed a rider can carry at each point of a dense street line: v = sqrt(grip / curvature), the curvature
	 *  measured over 12 m, then lowered so that braking at BrakingMps2 reaches every corner in time. A closed
	 *  line wraps (the brake before the first corner of the next lap). */
	MOTORFIGHTERZ_API TArray<float> CornerSpeeds(const TArray<FVector2D>& Points, const TArray<float>& CumulativeM,
		bool bClosed, float MaxSpeedMps, float BrakingMps2);

	/**
	 * Reads Content/NossenData/Grenoble/grenoble_courses.json (Tools/Grenoble/build_grenoble_courses.py): the races
	 * on the real streets and the loops the city's riders follow. Metres east / north become the map frame's
	 * metres (X east, Y south); heights become centimetres. False with the reason when the text is no courses file.
	 */
	MOTORFIGHTERZ_API bool ParseGrenobleCourses(const FString& Json, TArray<FMFRaceEventDef>& OutEvents,
		TArray<FMFStreetLoop>& OutLoops, FString& OutError);

	/** A street duel: a sprint of LengthM along a loop from StartS (wrapping past its end), a checkpoint every
	 *  ~300 m, raced with lanes LaneOffsetM either side of the centreline. */
	MOTORFIGHTERZ_API FMFRaceEventDef MakeDuel(const FMFStreetLoop& Loop, float StartS, float LengthM, FName Id,
		const FString& Name);
}

/** The player's progress through the checkpoints of one event. */
class MOTORFIGHTERZ_API FMFRaceProgress
{
public:
	void Begin(const FMFRaceEventDef& Event, float CheckpointRadiusM);
	/** Advances the clock; returns true when this position passes the next checkpoint. */
	bool Update(const FVector2D& PositionM, float DeltaS);

	bool IsFinished() const { return bFinished; }
	float GetElapsedS() const { return ElapsedS; }
	int32 GetNextIndex() const { return NextIndex; }
	int32 GetCheckpointCount() const { return Checkpoints.Num(); }
	const TArray<FVector2D>& GetCheckpoints() const { return Checkpoints; }
	FVector2D GetNextCheckpoint() const;
	/** 1-based lap the rider is on (circuits); 1 for the other kinds. */
	int32 GetLap() const;
	int32 GetLaps() const { return Laps; }
	/** Distance done along the route, from the checkpoints passed and the distance to the next one (on a real
	 *  route: where the rider is along the street line). */
	float GetDistanceDoneM(const FVector2D& PositionM) const;
	/** Keep the signed projection near the active leg for missed-gate guidance, not ranking. */
	float GetProjectedDistanceM(const FVector2D& PositionM) const;
	float GetPreviousDistanceM() const { return NextIndex > 0 && CumulativeM.IsValidIndex(NextIndex - 1) ? CumulativeM[NextIndex - 1] : 0.f; }
	bool IsPastMissedCheckpoint(const FVector2D& PositionM) const;
	/** The street the next checkpoint stands in (real routes), empty otherwise. */
	FString GetNextStreet() const;
	/** Route distance of the next checkpoint from the start (laps included). */
	float GetNextDistanceM() const { return CumulativeM.IsValidIndex(NextIndex) ? CumulativeM[NextIndex] : (CumulativeM.Num() ? CumulativeM.Last() : 0.f); }

private:
	TArray<FVector2D> Checkpoints;
	TArray<float> CumulativeM; // route distance at each checkpoint
	TArray<FString> Streets;   // street of each checkpoint (real routes)
	TArray<FVector2D> Lap;     // real route: one lap of the street line
	TArray<float> LapCumulativeM;
	float LapM = 0.f;
	FVector2D StartM = FVector2D::ZeroVector;
	float RadiusM = 9.f;
	float ElapsedS = 0.f;
	int32 NextIndex = 0;
	int32 Laps = 1;
	int32 PerLap = 1;
	bool bFinished = false;
};

/**
 * The rival: rides the event line with the same free-ride model as the player, full throttle on the
 * straights, braking in time to take each corner at CornerSpeedMps. Pace below 1 makes it beatable.
 */
class MOTORFIGHTERZ_API FMFRivalRunner
{
public:
	static constexpr float CornerSpeedMps = 12.f;   // ~43 km/h through a 90° street corner
	static constexpr float BrakingDecel = 6.f;      // m/s^2 it plans with (below the bike's real 8.5)

	void Reset(const TArray<FVector2D>& PathM, const FMFBikeStats& Stats, float Pace);
	/** A dense street line (real routes): the speed at each point comes from its curvature
	 *  (MFRaceEvents::CornerSpeeds) instead of the sharp corners of the grid. */
	void ResetOnStreets(const TArray<FVector2D>& PathM, const FMFBikeStats& Stats, float Pace);
	void Step(float DeltaS);

	bool IsFinished() const { return DistanceM >= TotalM; }
	float GetDistanceM() const { return DistanceM; }
	float GetTotalM() const { return TotalM; }
	float GetElapsedS() const { return ElapsedS; }
	float GetFinishTimeS() const { return FinishTimeS; }
	float GetSpeedMps() const { return Dynamics.GetSpeedMps(); }
	FVector2D GetPositionM() const { return PositionM; }
	float GetHeadingDeg() const { return HeadingDeg; }
	/** Lean for the puppet, degrees, positive = right. */
	float GetLeanDeg() const { return LeanDeg; }
	bool IsShifting() const { return Dynamics.IsShifting(); }
	/** Speed allowed here so the next corner can still be taken. */
	float TargetSpeedMps() const;

private:
	float DistanceToNextCornerM() const;

	TArray<FVector2D> Path;
	TArray<float> CumulativeM;
	/** Real routes: speed allowed at each point of Path (empty on the grid). */
	TArray<float> SpeedLimitMps;
	FMFFreeRideDynamics Dynamics;
	float Pace = 1.f;
	float TotalM = 0.f;
	float DistanceM = 0.f;
	float ElapsedS = 0.f;
	float FinishTimeS = -1.f;
	float HeadingDeg = 0.f;
	float LeanDeg = 0.f;
	FVector2D PositionM = FVector2D::ZeroVector;
};
