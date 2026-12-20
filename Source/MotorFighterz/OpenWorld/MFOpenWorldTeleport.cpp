// Grenoble teleport arrivals are checked against the live road and the same Pawn collision used by driving.

#include "MFOpenWorldBike.h"

#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "MFDragRider.h"
#include "MFCityGenerator.h"
#include "MFGrenobleMap.h"
#include "MFGrenobleTraffic.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"

namespace
{
	bool IsGrenoblePavement(const FHitResult& Ground)
	{
		UProceduralMeshComponent* Mesh = Cast<UProceduralMeshComponent>(Ground.GetComponent());
		if (!Mesh || Ground.FaceIndex < 0) return false;
		int32 Face = Ground.FaceIndex;
		// The procedural collision feed omits sections with collision disabled (such as water),
		// so map the triangle with that same order rather than the render section index alone.
		for (int32 Index = 0; Index < Mesh->GetNumSections(); ++Index)
		{
			const FProcMeshSection* Section = Mesh->GetProcMeshSection(Index);
			if (!Section || !Section->bEnableCollision) continue;
			const int32 Count = Section->ProcIndexBuffer.Num() / 3;
			if (Face < Count)
				return Mesh->ComponentHasTag(FName(*FString::Printf(TEXT("GrenobleRoadSection_%d"), Index)));
			Face -= Count;
		}
		return false;
	}
}

#if !UE_BUILD_SHIPPING
bool AMFOpenWorldBike::SelectTeleportPlaceForQA(int32 PlaceIndex, bool bStation)
{
	if (!bTeleportMenu) return false;
	const int32 Tab = bStation ? 1 : 0;
	if (TeleportTab != Tab) TeleportSwitchTab(1);
	TeleportIndex = TeleportEntries.Find(PlaceIndex);
	return TeleportIndex != INDEX_NONE;
}
#endif

bool AMFOpenWorldBike::ProbeCityArrival(const FTransform& Candidate, FTransform& Out, FString* Obstruction, bool bRequirePavement) const
{
	if (Obstruction) Obstruction->Reset();
	if (!Collision || !GetWorld()) return false;
	const auto Reject = [Obstruction](const TCHAR* Reason, const UPrimitiveComponent* Component = nullptr)
	{
		if (Obstruction) *Obstruction = Component ? FString(Reason) + TEXT(":") + Component->GetName() : FString(Reason);
		return false;
	};

	FCollisionQueryParams Query(SCENE_QUERY_STAT(MFTeleportClearance), false, this);
	Query.bReturnFaceIndex = bRequirePavement;
	if (Visual) Query.AddIgnoredActor(Visual);
	const FVector Origin = Candidate.GetLocation();
	const FQuat Rotation = Candidate.GetRotation();
	const FVector Along = Rotation.GetForwardVector();
	const FVector Right = Rotation.GetRightVector();
	const FVector Extent = Collision->GetScaledBoxExtent();
	// Include a little steering clearance. Keep the actual height of the leading box and the riding height.
	const FCollisionShape Body = FCollisionShape::MakeBox(Extent + FVector(12., 22., 2.));
	const FVector Lift(0., 0., Extent.Z + 15.);
	const FName Profile = Collision->GetCollisionProfileName();
	const auto FloorAt = [&](const FVector& Hint, float Above, float Below, FHitResult& Hit)
	{
		return GetWorld()->LineTraceSingleByChannel(Hit, Hint + FVector(0., 0., Above), Hint - FVector(0., 0., Below),
			ECC_Visibility, Query) && Hit.GetComponent()
			&& Hit.GetComponent()->ComponentHasTag(AMFCityGenerator::RideableTag()) && Hit.ImpactNormal.Z >= .88f;
	};

	FHitResult Surface;
	if (!FloorAt(Origin, 165.f, 195.f, Surface)) return Reject(TEXT("ground"), Surface.GetComponent());
	if (FMath::Abs(Surface.ImpactPoint.Z - Origin.Z) > 160.) return Reject(TEXT("level"), Surface.GetComponent());
	if (bRequirePavement && !IsGrenoblePavement(Surface)) return Reject(TEXT("not-pavement"), Surface.GetComponent());
	const FVector Foot = Surface.ImpactPoint;
	const FVector Centre = Foot + Lift;
	const auto RideableOverhangAt = [&](const FVector& Ground, FHitResult& Top)
	{
		// FollowGround treats an upper tagged deck/roof in this vertical envelope as a ledge,
		// even when its mesh explicitly ignores Pawn sweeps. Do not trap a bike under one.
		return GetWorld()->LineTraceSingleByChannel(Top, Ground + FVector(0., 0., 600.), Ground, ECC_Visibility, Query)
			&& Top.GetComponent() && Top.GetComponent()->ComponentHasTag(AMFCityGenerator::RideableTag())
			&& Top.ImpactPoint.Z > Ground.Z + 38.;
	};
	FHitResult Overhead;
	if (RideableOverhangAt(Foot, Overhead)) return Reject(TEXT("rideable-overhang"), Overhead.GetComponent());
	if (GetWorld()->OverlapBlockingTestByProfile(Centre, Rotation, Profile, Body, Query))
	{
		if (!Obstruction) return false;
		TArray<FOverlapResult> Hits;
		GetWorld()->OverlapMultiByProfile(Hits, Centre, Rotation, Profile, Body, Query);
		for (const FOverlapResult& Hit : Hits)
		{
			if (Hit.bBlockingHit && Hit.GetComponent()) return Reject(TEXT("body"), Hit.GetComponent());
		}
		return Reject(TEXT("body"));
	}

	// Continuous, padded swept boxes from the starting hull to 8 m down the lane. Probe each metre
	// at the live ground height so a slope does not cause a floating box to miss a low obstacle.
	// Sample lateral support and the rear of the initial hull too (decks and pavement don't block Pawns).
	for (const FVector& At : {Foot - Along * Extent.X, Foot + Right * Extent.Y, Foot - Right * Extent.Y})
	{
		FHitResult Ground;
		if (!FloorAt(At, 110.f, 95.f, Ground) || FMath::Abs(Ground.ImpactPoint.Z - Foot.Z) > 25.)
			return Reject(TEXT("footprint"), Ground.GetComponent());
	}
	FVector Previous = Foot;
	for (int32 Metre = 1; Metre <= 8; ++Metre)
	{
		FVector Hint = Foot + Along * (Metre * 100.);
		Hint.Z = Previous.Z;
		FHitResult Ground;
		if (!FloorAt(Hint, 130.f, 105.f, Ground) || FMath::Abs(Ground.ImpactPoint.Z - Previous.Z) > 30.)
			return Reject(TEXT("exit-ground"), Ground.GetComponent());
		if (bRequirePavement && !IsGrenoblePavement(Ground)) return Reject(TEXT("exit-not-pavement"), Ground.GetComponent());
		if (RideableOverhangAt(Ground.ImpactPoint, Overhead)) return Reject(TEXT("exit-overhang"), Overhead.GetComponent());
		FHitResult Block;
		if (GetWorld()->SweepSingleByProfile(Block, Previous + Lift, Ground.ImpactPoint + Lift, Rotation, Profile, Body, Query))
			return Reject(TEXT("exit"), Block.GetComponent());
		Previous = Ground.ImpactPoint;
	}
	Out = FTransform(Rotation, Foot);
	return true;
}

bool AMFOpenWorldBike::FindCityArrival(const AMFGrenobleMap& City, const FMFGrenoblePlace& Place, FTransform& Out) const
{
	const FTransform Anchor = City.GetRoadTransform(Place);
	const FVector Along = Anchor.GetRotation().GetForwardVector();
	const FVector Right = Anchor.GetRotation().GetRightVector();
	const double Width = FMath::Clamp(static_cast<double>(Place.RoadWidthM), 4.0, 20.0) * 100.;
	// Along the same road, favour its original orientation and move inward before trying the kerb.
	// Limit the correction to roughly one lane and at most 25 m from this address.
	const double SideSteps[] = {0., -FMath::Min(85., Width * .13), -FMath::Min(195., Width * .22),
		FMath::Min(65., Width * .10)};
	const double LongSteps[] = {0., -350., 350., -700., 700., -1150., 1150., -1700., 1700., -2400., 2400.};
	for (double Facing : {0., -8., 8., -15., 15.})
	{
		const FQuat Rotation = FRotator(0., Anchor.Rotator().Yaw + Facing, 0.).Quaternion();
		for (double Long : LongSteps)
		{
			for (double Side : SideSteps)
			{
				const double ExitSide = Side + FMath::Sin(FMath::DegreesToRadians(Facing)) * 550.;
				if (ExitSide < -(Width * .25) || ExitSide > Width * .22) continue;
				const FVector At = Anchor.GetLocation() + Along * Long + Right * Side;
				FTransform Candidate;
				if (!ProbeCityArrival(FTransform(Rotation, At), Candidate, nullptr, true)) continue;
				float WaterZ = 0.f;
				if (City.GetWaterSurfaceZ(Candidate.GetLocation(), WaterZ) && Candidate.GetLocation().Z < WaterZ) continue;
				Out = Candidate;
				return true;
			}
		}
	}
	// The street may bend sharply, the marker may be on a dead connector, or a shelter may cover its lane.
	// Only then consider nearby directional traffic lanes, not arbitrary headings or the next city block.
	if (TActorIterator<AMFGrenobleTraffic> Traffic(GetWorld()); Traffic)
	{
		TArray<FTransform> LaneOptions;
		const double LimitM = Place.Kind == EMFGrenoblePlaceKind::Station ? 34. : 17.;
		Traffic->FindLocalTeleportLanes(Anchor, LimitM, LaneOptions);
		for (const FTransform& Lane : LaneOptions)
		{
			FTransform Candidate;
			if (!ProbeCityArrival(Lane, Candidate, nullptr, true)) continue;
			float WaterZ = 0.f;
			if (City.GetWaterSurfaceZ(Candidate.GetLocation(), WaterZ) && Candidate.GetLocation().Z < WaterZ) continue;
			Out = Candidate;
			return true;
		}
	}
	return false;
}


void AMFGrenobleTraffic::FindLocalTeleportLanes(const FTransform& Address, double RadiusM, TArray<FTransform>& Out) const
{
	struct FOption
	{
		double Score;
		FTransform Transform;
	};
	const FVector Near = ToMetres(Address.GetLocation());
	const FVector Forward = Address.GetRotation().GetForwardVector();
	const double RadiusSq = FMath::Square(RadiusM);
	TArray<FOption> Options;
	for (int32 I = 0; I < Net.Lanes.Num(); ++I)
	{
		const FMFTrafficNetwork::FLane& Lane = Net.Lanes[I];
		// Avoid fast roads and short intersection connectors as alternative arrivals.
		if (Lane.Rank >= 7 || Lane.LengthM < 13.f) continue;
		double Best = FMath::Square(RadiusM + 4.);
		float BestS = -1.f;
		for (int32 P = Lane.FirstPoint + 1; P < Lane.FirstPoint + Lane.PointCount; ++P)
		{
			const FVector A = Net.Points[P - 1], B = Net.Points[P];
			const FVector Delta = B - A;
			const double LengthSq = Delta.SizeSquared2D();
			if (LengthSq < UE_SMALL_NUMBER) continue;
			const FVector AN = Near - A;
			const double T = FMath::Clamp((AN.X * Delta.X + AN.Y * Delta.Y) / LengthSq, 0., 1.);
			const double DistanceSq = FVector::DistSquared2D(Near, A + Delta * T);
			if (DistanceSq < Best)
			{
				Best = DistanceSq;
				BestS = FMath::Lerp(Net.AlongM[P - 1], Net.AlongM[P], static_cast<float>(T));
			}
		}
		if (BestS < 0.f) continue;
		for (float Offset : {0.f, -4.f, 4.f, -8.f, 8.f, -14.f, 14.f})
		{
			const float Along = FMath::Clamp(BestS + Offset, 2.f, Lane.LengthM - 9.f);
			FVector Direction;
			const FVector At = Net.Sample(I, Along, &Direction);
			const double DistanceSq = FVector::DistSquared2D(At, Near);
			if (DistanceSq > RadiusSq || FMath::Abs(At.Z - Near.Z) > 1.65) continue;
			const FVector World = ToWorld(At);
			const FVector Heading = ToWorldVector(Direction).GetSafeNormal2D();
			if (Heading.IsNearlyZero()) continue;
			if (Options.ContainsByPredicate([&](const FOption& O)
				{
					return FVector::DistSquared2D(O.Transform.GetLocation(), World) < FMath::Square(150.)
						&& O.Transform.GetRotation().GetForwardVector().Dot(Heading) > .95;
				})) continue;
			// Distance dominates, then prefer a direction broadly comparable to the supplied approach.
			const double Score = FMath::Sqrt(DistanceSq) + 2.5 * (1. - Forward.Dot(Heading));
			Options.Add({Score, FTransform(Heading.Rotation(), World)});
		}
	}
	Options.Sort([](const FOption& A, const FOption& B) { return A.Score < B.Score; });
	Out.Reset();
	for (int32 I = 0; I < FMath::Min(Options.Num(), 36); ++I) Out.Add(Options[I].Transform);
}
