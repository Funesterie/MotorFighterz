// MotorFighterz — the traffic of Grenoble.

#include "MFGrenobleTraffic.h"
#include "MFGrenoblePilotMount.h"
#include "MFRoadContact.h"
#include "MFPoliceChase.h"

#include "Algo/BinarySearch.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MFBikeDefinition.h"
#include "MFBusNetwork.h"
#include "MFGarageSubsystem.h"
#include "MFGrenobleMap.h"
#include "MFOpenWorldBike.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MFRoads
{
	/** The detailed city (m either side of place Victor-Hugo). */
	constexpr double CityHalfM = 3600.0;
	/** Once back up after a knock-down, the bike is left alone this long. */
	constexpr float ImmuneAfterS = 1.f;
	/** Between two honks of a car; after running into the bike, a car stands this long. */
	constexpr float HornRestS = 6.f;
	constexpr float HoldAfterHitS = 3.f;
	/** A car stands this far short of its stop line (m), and asks for its turn this close to it. */
	constexpr float StopShortM = 0.5f;
	constexpr float DemandM = 60.f;
	/** At a red, a car stops when it can at this deceleration (m/s²); closer than that it goes through. */
	constexpr float AmberMps2 = 4.f;
	/** The cars' own lamps: the Vehicle Variety Pack's emissive masks, off (0) as imported. */
	constexpr float CarLampGlow = 2.5f;
	/** The chance a car comes in on a street of each rank (1 a living street ... 8 a motorway). */
	constexpr float RankShare[9] = { 0.f, 0.08f, 0.2f, 0.3f, 0.45f, 0.6f, 0.75f, 0.85f, 0.95f };
	constexpr TCHAR HeadlampPath[] = TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenHeadlamp.M_NossenHeadlamp");
	constexpr TCHAR TailLampPath[] = TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenTailLamp.M_NossenTailLamp");
	constexpr TCHAR ParkedMotoPath[] = TEXT("/Game/Fab/Moto_EleG/SM_Moto_EleG.SM_Moto_EleG");
	constexpr TCHAR ParkedScooterPath[] = TEXT("/Game/Electrocar/Meshes/SM_Electrocar.SM_Electrocar");
	/** A car's horn: higher than a bus's. */
	constexpr float HornLowHz = 415.f;
	constexpr float HornHighHz = 523.f;
	const FLinearColor Alarm(1.f, 0.32f, 0.08f);

	int32 CellOf(double X, double Y, int32 PerSide, double CellM)
	{
		const int32 IX = FMath::FloorToInt32((X + CityHalfM) / CellM);
		const int32 IY = FMath::FloorToInt32((Y + CityHalfM) / CellM);
		return IX >= 0 && IY >= 0 && IX < PerSide && IY < PerSide ? IY * PerSide + IX : INDEX_NONE;
	}

	FVector Bezier(const FVector* C, double T)
	{
		const double U = 1.0 - T;
		return C[0] * (U * U * U) + C[1] * (3.0 * U * U * T) + C[2] * (3.0 * U * T * T) + C[3] * (T * T * T);
	}

	FVector BezierTangent(const FVector* C, double T)
	{
		const double U = 1.0 - T;
		return (C[1] - C[0]) * (3.0 * U * U) + (C[2] - C[1]) * (6.0 * U * T) + (C[3] - C[2]) * (3.0 * T * T);
	}
}

// ------------------------------------------------------------------------------------------------ driving

float FMFTrafficDriver::Accel(float SpeedMps, float DesiredMps, float GapM, float LeaderMps, float StandOverrideM) const
{
	const float V = FMath::Max(SpeedMps, 0.f);
	const float Wanted = FMath::Max(DesiredMps, 0.1f);
	float Acc = AccelMps2 * (1.f - FMath::Pow(FMath::Min(V / Wanted, 3.f), 4.f));
	if (GapM >= 0.f)
	{
		const float Stand = StandOverrideM >= 0.f ? StandOverrideM : StandM;
		const float Keep = Stand + FMath::Max(0.f, V * HeadwayS + V * (V - LeaderMps) / (2.f * FMath::Sqrt(AccelMps2 * ComfortMps2)));
		Acc -= AccelMps2 * FMath::Square(Keep / FMath::Max(GapM, 0.05f));
	}
	return FMath::Clamp(Acc, -MaxBrakeMps2, AccelMps2);
}

float FMFTrafficDriver::Approach(float LimitMps, float DistanceM) const
{
	return FMath::Sqrt(FMath::Square(FMath::Max(LimitMps, 0.f)) + 2.f * ComfortMps2 * FMath::Max(DistanceM, 0.f));
}

float FMFTrafficDriver::BendMps(float RadiusM)
{
	return FMath::Sqrt(BendMps2 * FMath::Max(RadiusM, 0.f));
}

void FMFTrafficSignal::Update(int32 GroupCount, uint32 Demand, bool bInside, float DeltaS)
{
	PhaseS += DeltaS;
	if (Next != INDEX_NONE)
	{
		// All red until the junction is clear.
		if ((PhaseS >= ClearS && !bInside) || PhaseS >= ClearMaxS)
		{
			Green = Next;
			Next = INDEX_NONE;
			PhaseS = 0.f;
		}
		return;
	}
	if (GroupCount < 2)
	{
		return;
	}
	// The next group with cars waiting, after the green one.
	int32 Other = INDEX_NONE;
	for (int32 Step = 1; Step < GroupCount; ++Step)
	{
		const int32 Group = (Green + Step) % GroupCount;
		if (Demand & (1u << Group))
		{
			Other = Group;
			break;
		}
	}
	if (Other == INDEX_NONE)
	{
		return;     // nobody else: the green stays
	}
	const bool bUsed = (Demand & (1u << Green)) != 0;
	const float Longest = Green == 0 ? MainGreenS : SideGreenS;
	if ((!bUsed && PhaseS >= UnusedS) || PhaseS >= Longest)
	{
		Next = Other;
		PhaseS = 0.f;
	}
}

void FMFTrafficCurve::Build(const FVector& From, const FVector& FromDirection, const FVector& To, const FVector& ToDirection)
{
	const FVector A = FromDirection.GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	const FVector B = ToDirection.GetSafeNormal2D(UE_SMALL_NUMBER, A);
	const double Chord = FVector::Dist(From, To);
	const double Dot = FVector::DotProduct(A, B);
	double Handle = FMath::Clamp(Chord * 0.42, 0.3, 14.0);
	if (Dot < -0.3)
	{
		Handle = FMath::Max(Handle, 3.5);       // a U-turn swings out
	}
	Controls[0] = From;
	Controls[1] = From + A * Handle;
	Controls[2] = To - B * Handle;
	Controls[3] = To;
	AlongM[0] = 0.f;
	FVector Previous = From;
	for (int32 k = 1; k <= Segments; ++k)
	{
		const FVector Point = MFRoads::Bezier(Controls, static_cast<double>(k) / Segments);
		AlongM[k] = AlongM[k - 1] + static_cast<float>(FVector::Dist(Previous, Point));
		Previous = Point;
	}
	const double Turn = FMath::Acos(FMath::Clamp(Dot, -1.0, 1.0));
	RadiusM = Turn > 0.05 ? FMath::Max(0.5f, GetLengthM() / static_cast<float>(Turn)) : 1.0e6f;
}

FVector FMFTrafficCurve::Sample(float AtM, FVector* OutDirection) const
{
	const float At = FMath::Clamp(AtM, 0.f, GetLengthM());
	int32 k = 0;
	while (k < Segments - 1 && AlongM[k + 1] < At)
	{
		++k;
	}
	const float Span = AlongM[k + 1] - AlongM[k];
	const double T = (k + (Span > 1e-5f ? FMath::Clamp((At - AlongM[k]) / Span, 0.f, 1.f) : 0.f)) / Segments;
	if (OutDirection)
	{
		*OutDirection = MFRoads::BezierTangent(Controls, T).GetSafeNormal2D(UE_SMALL_NUMBER, (Controls[3] - Controls[0]).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector));
	}
	return MFRoads::Bezier(Controls, T);
}

float FMFTrafficLookAhead::GapTo(const FVector& PointM, float HalfWidthM) const
{
	// Along the way, the first time it comes within reach of the point, down to where it passes closest.
	float Best = -1.f;
	double BestDistance = HalfWidthM;
	for (int32 k = 0; k + 1 < Count; ++k)
	{
		const FVector A = Points[k];
		const FVector AB = Points[k + 1] - A;
		const double Length2 = AB.X * AB.X + AB.Y * AB.Y;
		const double Raw = Length2 > UE_SMALL_NUMBER ? ((PointM.X - A.X) * AB.X + (PointM.Y - A.Y) * AB.Y) / Length2 : 0.0;
		if (k == 0 && Raw < 0.0)
		{
			continue;       // behind the front wheels
		}
		const double T = FMath::Clamp(Raw, 0.0, 1.0);
		const FVector Near = A + AB * T;
		const double Distance = FVector::Dist2D(Near, PointM);
		if (Distance < BestDistance && FMath::Abs(PointM.Z - Near.Z) < 3.0)
		{
			BestDistance = Distance;
			Best = static_cast<float>((k + T) * StepM);
		}
		else if (Best >= 0.f)
		{
			break;
		}
	}
	return Best;
}

FMFTrafficYield::EWay FMFTrafficYield::Judge(const FVector2D& Direction, const FVector2D& OtherDirection, float OtherMps, float GapM, float OwnMps, bool bPriority, bool bOtherPriority)
{
	const double Dot = FVector2D::DotProduct(Direction, OtherDirection);
	if (Dot > 0.5)
	{
		return EWay::Follow;
	}
	if (Dot < -0.85)
	{
		return EWay::Ignore;
	}
	// Heading off to this car's left: it comes from the right, and goes first.
	if (bOtherPriority || (!bPriority && FVector2D::CrossProduct(Direction, OtherDirection) > 0.0))
	{
		return EWay::Wait;
	}
	// From the left it gives way; but one already crossing within this car's stopping distance is not run into, nor one
	// standing in the way.
	const float Stopping = CloseM + OwnMps * OwnMps / (2.f * CloseBrakeMps2);
	return GapM < Stopping || (OtherMps < 1.f && GapM < 10.f) ? EWay::Wait : EWay::Ignore;
}

// ------------------------------------------------------------------------------------------------ the streets

void FMFTrafficNetwork::Reset()
{
	Lanes.Reset();
	Points.Reset();
	AlongM.Reset();
	PointMps.Reset();
	Next.Reset();
	Junctions.Reset();
	Parked.Reset();
}

bool FMFTrafficNetwork::Parse(const FString& Text, FString& OutError)
{
	Reset();
	TSharedPtr<FJsonObject> Document;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	const TArray<TSharedPtr<FJsonValue>>* LaneItems = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* NextItems = nullptr;
	FString Format;
	if (!FJsonSerializer::Deserialize(Reader, Document) || !Document.IsValid() || !Document->TryGetStringField(TEXT("format"), Format)
		|| !Format.StartsWith(TEXT("NOSSEN Grenoble circulation")) || !Document->TryGetArrayField(TEXT("lanes"), LaneItems) || !LaneItems
		|| !Document->TryGetArrayField(TEXT("next"), NextItems) || !NextItems || NextItems->Num() != LaneItems->Num())
	{
		OutError = TEXT("not a traffic file");
		return false;
	}
	// [speed km/h, rank, junction or -1, stop line back from the end (dm), street width (dm), one way, [x, y, z (dm)...]]
	Lanes.Reserve(LaneItems->Num());
	for (const TSharedPtr<FJsonValue>& Value : *LaneItems)
	{
		const TArray<TSharedPtr<FJsonValue>>* Item = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Coords = nullptr;
		if (!Value.IsValid() || !Value->TryGetArray(Item) || !Item || Item->Num() < 7 || !(*Item)[6].IsValid() || !(*Item)[6]->TryGetArray(Coords)
			|| !Coords || Coords->Num() < 6 || Coords->Num() % 3 != 0)
		{
			OutError = FString::Printf(TEXT("lane %d is damaged"), Lanes.Num());
			Reset();
			return false;
		}
		FLane& Lane = Lanes.AddDefaulted_GetRef();
		Lane.SpeedMps = FMath::Max(5.f, static_cast<float>((*Item)[0]->AsNumber()) / 3.6f);
		Lane.Rank = static_cast<uint8>(FMath::Clamp(static_cast<int32>((*Item)[1]->AsNumber()), 1, 8));
		Lane.Junction = static_cast<int32>((*Item)[2]->AsNumber());
		Lane.StopM = static_cast<float>((*Item)[3]->AsNumber()) * 0.1f;
		Lane.WidthM = FMath::Max(3.f, static_cast<float>((*Item)[4]->AsNumber()) * 0.1f);
		Lane.bOneWay = (*Item)[5]->AsNumber() > 0.5;
		Lane.FirstPoint = Points.Num();
		Lane.PointCount = Coords->Num() / 3;
		float Along = 0.f;
		for (int32 k = 0; k < Lane.PointCount; ++k)
		{
			const FVector P((*Coords)[3 * k]->AsNumber() * 0.1, (*Coords)[3 * k + 1]->AsNumber() * 0.1, (*Coords)[3 * k + 2]->AsNumber() * 0.1);
			if (k > 0)
			{
				Along += static_cast<float>(FVector::Dist(P, Points.Last()));
			}
			Points.Add(P);
			AlongM.Add(Along);
		}
		Lane.LengthM = FMath::Max(Along, 0.1f);
	}
	for (int32 LaneIndex = 0; LaneIndex < NextItems->Num(); ++LaneIndex)
	{
		FLane& Lane = Lanes[LaneIndex];
		Lane.FirstNext = Next.Num();
		const TArray<TSharedPtr<FJsonValue>>* Item = nullptr;
		if ((*NextItems)[LaneIndex].IsValid() && (*NextItems)[LaneIndex]->TryGetArray(Item) && Item)
		{
			for (const TSharedPtr<FJsonValue>& To : *Item)
			{
				const int32 Target = To.IsValid() ? static_cast<int32>(To->AsNumber()) : INDEX_NONE;
				if (Lanes.IsValidIndex(Target))
				{
					Next.Add(Target);
				}
			}
		}
		Lane.NextCount = Next.Num() - Lane.FirstNext;
	}
	// [x, y, radius (dm), [[the lanes going together]...]]: a lane goes with its group.
	const TArray<TSharedPtr<FJsonValue>>* JunctionItems = nullptr;
	if (Document->TryGetArrayField(TEXT("junctions"), JunctionItems) && JunctionItems)
	{
		Junctions.Reserve(JunctionItems->Num());
		for (const TSharedPtr<FJsonValue>& Value : *JunctionItems)
		{
			const int32 JunctionIndex = Junctions.Num();
			FJunction& Junction = Junctions.AddDefaulted_GetRef();
			const TArray<TSharedPtr<FJsonValue>>* Item = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Groups = nullptr;
			if (!Value.IsValid() || !Value->TryGetArray(Item) || !Item || Item->Num() < 4 || !(*Item)[3].IsValid() || !(*Item)[3]->TryGetArray(Groups) || !Groups)
			{
				continue;
			}
			Junction.CentreM = FVector2D((*Item)[0]->AsNumber() * 0.1, (*Item)[1]->AsNumber() * 0.1);
			Junction.RadiusM = FMath::Max(3.f, static_cast<float>((*Item)[2]->AsNumber()) * 0.1f);
			Junction.GroupCount = FMath::Min(Groups->Num(), 31);
			for (int32 Group = 0; Group < Junction.GroupCount; ++Group)
			{
				const TArray<TSharedPtr<FJsonValue>>* Members = nullptr;
				if (!(*Groups)[Group].IsValid() || !(*Groups)[Group]->TryGetArray(Members) || !Members)
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& Member : *Members)
				{
					const int32 LaneIndex = Member.IsValid() ? static_cast<int32>(Member->AsNumber()) : INDEX_NONE;
					if (Lanes.IsValidIndex(LaneIndex) && Lanes[LaneIndex].Junction == JunctionIndex)
					{
						Lanes[LaneIndex].Group = Group;
					}
				}
			}
		}
	}
	for (FLane& Lane : Lanes)
	{
		if (!Junctions.IsValidIndex(Lane.Junction) || Lane.Group == INDEX_NONE || Junctions[Lane.Junction].GroupCount < 2)
		{
			Lane.Junction = INDEX_NONE;
			Lane.Group = INDEX_NONE;
		}
	}
	// [x, y, z (dm), heading (degrees x 10), 0 motorbike / 1 scooter]
	bOffRoadParking = false;
	Document->TryGetBoolField(TEXT("off_road_parking"), bOffRoadParking);
	const TArray<TSharedPtr<FJsonValue>>* ParkedItems = nullptr;
	if (Document->TryGetArrayField(TEXT("parking"), ParkedItems) && ParkedItems)
	{
		Parked.Reserve(ParkedItems->Num());
		for (const TSharedPtr<FJsonValue>& Value : *ParkedItems)
		{
			const TArray<TSharedPtr<FJsonValue>>* Item = nullptr;
			if (Value.IsValid() && Value->TryGetArray(Item) && Item && Item->Num() >= 5)
			{
				FParked& Spot = Parked.AddDefaulted_GetRef();
				Spot.PositionM = FVector((*Item)[0]->AsNumber() * 0.1, (*Item)[1]->AsNumber() * 0.1, (*Item)[2]->AsNumber() * 0.1);
				Spot.YawDeg = static_cast<float>((*Item)[3]->AsNumber()) * 0.1f;
				Spot.Kind = (*Item)[4]->AsNumber() > 0.5 ? 1 : 0;
			}
		}
	}
	// How fast each point is driven past: the circle through it and its neighbours.
	PointMps.SetNumUninitialized(Points.Num());
	for (const FLane& Lane : Lanes)
	{
		for (int32 k = 0; k < Lane.PointCount; ++k)
		{
			const int32 Index = Lane.FirstPoint + k;
			float Limit = Lane.SpeedMps;
			if (k > 0 && k + 1 < Lane.PointCount)
			{
				const FVector2D A(Points[Index - 1].X, Points[Index - 1].Y);
				const FVector2D B(Points[Index].X, Points[Index].Y);
				const FVector2D C(Points[Index + 1].X, Points[Index + 1].Y);
				const double TwiceArea = FMath::Abs(FVector2D::CrossProduct(B - A, C - A));
				if (TwiceArea > 1e-6)
				{
					const double Radius = FVector2D::Distance(A, B) * FVector2D::Distance(B, C) * FVector2D::Distance(C, A) / (2.0 * TwiceArea);
					Limit = FMath::Min(Limit, FMFTrafficDriver::BendMps(static_cast<float>(Radius)));
				}
			}
			PointMps[Index] = FMath::Max(Limit, 3.f);
		}
	}
	if (Lanes.IsEmpty())
	{
		OutError = TEXT("no lane");
		return false;
	}
	return true;
}

FVector FMFTrafficNetwork::Sample(int32 Lane, float AtM, FVector* OutDirection) const
{
	const FLane& L = Lanes[Lane];
	const int32 First = L.FirstPoint;
	const int32 Last = First + L.PointCount - 1;
	const float At = FMath::Clamp(AtM, 0.f, L.LengthM);
	const int32 Index = FMath::Clamp(First + static_cast<int32>(Algo::UpperBound(TConstArrayView<float>(AlongM.GetData() + First, L.PointCount), At)) - 1,
		First, Last - 1);
	const FVector& A = Points[Index];
	const FVector& B = Points[Index + 1];
	const float Span = AlongM[Index + 1] - AlongM[Index];
	const float T = Span > 1e-4f ? FMath::Clamp((At - AlongM[Index]) / Span, 0.f, 1.f) : 0.f;
	if (OutDirection)
	{
		*OutDirection = (B - A).GetSafeNormal2D(UE_SMALL_NUMBER, (Points[Last] - Points[First]).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector));
	}
	return FMath::Lerp(A, B, T);
}

void FMFTrafficNetwork::Ends(int32 From, int32 To, float& OutLeaveM, float& OutJoinM) const
{
	// The corner cut: about half the other street's width, never more than a third of a lane.
	const FLane& A = Lanes[From];
	const FLane& B = Lanes[To];
	OutLeaveM = A.LengthM - FMath::Min(FMath::Clamp(B.WidthM * 0.45f, 2.5f, 9.f), A.LengthM * 0.35f);
	OutJoinM = FMath::Min(FMath::Clamp(A.WidthM * 0.45f, 2.5f, 9.f), B.LengthM * 0.35f);
}

FMFTrafficCurve FMFTrafficNetwork::Connector(int32 From, int32 To) const
{
	float Leave = 0.f;
	float Join = 0.f;
	Ends(From, To, Leave, Join);
	FVector FromDirection;
	FVector ToDirection;
	const FVector A = Sample(From, Leave, &FromDirection);
	const FVector B = Sample(To, Join, &ToDirection);
	FMFTrafficCurve Curve;
	Curve.Build(A, FromDirection, B, ToDirection);
	return Curve;
}

float FMFTrafficNetwork::StopAt(int32 Lane, int32 To) const
{
	const FLane& L = Lanes[Lane];
	float Leave = L.LengthM;
	float Join = 0.f;
	if (To != INDEX_NONE)
	{
		Ends(Lane, To, Leave, Join);
	}
	return FMath::Max(0.f, FMath::Min(L.LengthM - L.StopM, Leave));
}

int32 FMFTrafficNetwork::PointAfter(int32 Lane, float AtM) const
{
	const FLane& L = Lanes[Lane];
	return L.FirstPoint + static_cast<int32>(Algo::UpperBound(TConstArrayView<float>(AlongM.GetData() + L.FirstPoint, L.PointCount), AtM));
}

// ------------------------------------------------------------------------------------------------ the traffic

AMFGrenobleTraffic::AMFGrenobleTraffic()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

FVector AMFGrenobleTraffic::ToMetres(const FVector& World) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(World);
	return FVector(Local.X / 100.0, -Local.Y / 100.0, Local.Z / 100.0);
}

FVector AMFGrenobleTraffic::ToMetresDirection(const FVector& World) const
{
	const FVector Local = GetActorTransform().InverseTransformVector(World);
	return FVector(Local.X, -Local.Y, Local.Z).GetSafeNormal();
}

FVector AMFGrenobleTraffic::DirectionOf(const FVehicle& V)
{
	return (V.FrontM - V.RearM).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
}

FVector AMFGrenobleTraffic::CentreOf(const FVehicle& V)
{
	return (V.FrontM + V.RearM) * 0.5;
}

AMFGrenobleTraffic::FVehicle* AMFGrenobleTraffic::FindVehicle(uint32 Id)
{
	return Vehicles.FindByPredicate([Id](const FVehicle& V) { return V.Id == Id; });
}

int32 AMFGrenobleTraffic::GetCarCount() const
{
	int32 Count = 0;
	for (const FVehicle& V : Vehicles)
	{
		Count += V.bMoto ? 0 : 1;
	}
	return Count;
}

int32 AMFGrenobleTraffic::GetMotoCount() const
{
	return Vehicles.Num() - GetCarCount();
}

bool AMFGrenobleTraffic::Setup(AMFGrenobleMap& Map)
{
	const double StartS = FPlatformTime::Seconds();
	SetActorTransform(Map.GetFrameTransform());
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TrafficFile);
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic: no street file at %s (build it with Tools/Grenoble/build_grenoble_circulation.py): no traffic"), *Path);
		return false;
	}
	FString Error;
	if (!Net.Parse(Text, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("Grenoble traffic: %s: %s: no traffic"), *Path, *Error);
		return false;
	}
	// Older circulation files placed props on the asphalt. Keep their traffic, skip unsafe parking.
	if (!Net.bOffRoadParking) Net.Parked.Reset();
	const double ParsedS = FPlatformTime::Seconds();
	Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!LoadCars())
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic: none of the Vehicle Variety Pack's cars in Content/VehicleVarietyPack: no traffic"));
		Net.Reset();
		return false;
	}
	LoadMotos();
	Signals.SetNum(Net.Junctions.Num());
	BuildIndex();
	BuildParked();
	BuildHorns();
	BuildSirens();
	Random.Initialize(19561);
	double LengthM = 0.0;
	int32 OneWay = 0;
	for (const FMFTrafficNetwork::FLane& Lane : Net.Lanes)
	{
		LengthM += Lane.LengthM;
		OneWay += Lane.bOneWay ? 1 : 0;
	}
	int32 CarModelsFound = 0;
	for (const bool bFound : bCarModel)
	{
		CarModelsFound += bFound ? 1 : 0;
	}
	const int32 ParkedMotoCount = Net.Parked.FilterByPredicate([](const FMFTrafficNetwork::FParked& P) { return P.Kind == 0; }).Num();
	UE_LOG(LogTemp, Display, TEXT("Grenoble traffic: %d lanes (%.0f km, %d one way), %d junctions taking turns, %d parked two-wheelers (%d motorbikes%s, %d scooters%s); %d car models, %d motorbike looks; read in %.2f s, ready in %.2f s"),
		Net.Lanes.Num(), LengthM / 1000.0, OneWay, Net.Junctions.Num(), Net.Parked.Num(), ParkedMotoCount, ParkedMotos ? TEXT("") : TEXT(" not drawn"),
		Net.Parked.Num() - ParkedMotoCount, ParkedScooters ? TEXT("") : TEXT(" not drawn"), CarModelsFound, MotoLooks.Num(),
		ParsedS - StartS, FPlatformTime::Seconds() - StartS);
	return true;
}

bool AMFGrenobleTraffic::LoadCars()
{
	using namespace MFRoads;
	// Length, half width, height, wheelbase (m) as a fallback; how often each is met.
	CarModels[Hatchback] = { TEXT("/Game/VehicleVarietyPack/Meshes/SM_Hatchback.SM_Hatchback"), 3.94f, 0.88f, 1.24f, 2.45f, 0.32f };
	CarModels[Pickup] = { TEXT("/Game/VehicleVarietyPack/Meshes/SM_Pickup.SM_Pickup"), 4.29f, 0.92f, 1.42f, 2.75f, 0.12f };
	CarModels[SportsCar] = { TEXT("/Game/VehicleVarietyPack/Meshes/SM_SportsCar.SM_SportsCar"), 4.36f, 0.98f, 1.13f, 2.6f, 0.12f };
	CarModels[Suv] = { TEXT("/Game/VehicleVarietyPack/Meshes/SM_SUV.SM_SUV"), 4.21f, 0.94f, 1.69f, 2.62f, 0.26f };
	CarModels[BoxTruck] = { TEXT("/Game/VehicleVarietyPack/Meshes/SM_Truck_Box.SM_Truck_Box"), 7.32f, 1.22f, 3.19f, 4.3f, 0.08f };
	CarMeshes.SetNum(CarModelCount);
	int32 Found = 0;
	for (int32 Model = 0; Model < CarModelCount; ++Model)
	{
		FCarModel& M = CarModels[Model];
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, M.Path);
		CarMeshes[Model] = Mesh;
		bCarModel[Model] = Mesh != nullptr;
		CarMaterialFirst[Model] = CarMaterials.Num();
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic: no car model %s"), M.Path);
			continue;
		}
		++Found;
		// Its size from its mesh (the mirrors left out of its width).
		const FBox Box = Mesh->GetBoundingBox();
		if (Box.IsValid && Box.GetSize().X > 100.0)
		{
			const float Length = static_cast<float>(Box.GetSize().X) / 100.f;
			M.WheelbaseM *= Length / M.LengthM;
			M.LengthM = Length;
			M.HalfWidthM = FMath::Min(static_cast<float>(Box.GetSize().Y) / 200.f * 0.93f, 1.25f);
			M.HeightM = static_cast<float>(Box.Max.Z) / 100.f;
		}
		// Its own materials, the lamps of its body lit (they are dark as imported).
		for (const FStaticMaterial& Slot : Mesh->GetStaticMaterials())
		{
			UMaterialInterface* Material = Slot.MaterialInterface;
			if (Material)
			{
				TArray<FMaterialParameterInfo> Infos;
				TArray<FGuid> Ids;
				Material->GetAllScalarParameterInfo(Infos, Ids);
				if (const FMaterialParameterInfo* Glow = Infos.FindByPredicate([](const FMaterialParameterInfo& Info)
				{
					return Info.Name.ToString().StartsWith(TEXT("Emissive Intensity"));
				}))
				{
					UMaterialInstanceDynamic* Lit = UMaterialInstanceDynamic::Create(Material, this);
					Lit->SetScalarParameterValue(Glow->Name, CarLampGlow);
					Material = Lit;
				}
			}
			CarMaterials.Add(Material);
		}
		CarMaterialCount[Model] = CarMaterials.Num() - CarMaterialFirst[Model];
	}
	return Found > 0;
}

void AMFGrenobleTraffic::LoadMotos()
{
	using namespace MFRoads;
	LampMaterials.Reset();
	LampMaterials.Add(LoadObject<UMaterialInterface>(nullptr, HeadlampPath));
	LampMaterials.Add(LoadObject<UMaterialInterface>(nullptr, TailLampPath));
	// The garage's street bikes, with their lamps where the old city traffic had them (cm, from the rear wheel's foot).
	struct FVariant
	{
		const TCHAR* Id;
		FVector Head;
		FVector HeadSize;
		FVector Tail;
	};
	const FVariant Variants[] = {
		{ TEXT("beta-rr-80"), FVector(119.f, 0.f, 87.8f), FVector(0.016f, 0.14f, 0.055f), FVector(-44.15f, 0.f, 89.2f) },
		{ TEXT("mbk-stunt-38"), FVector(104.f, 0.f, 70.5f), FVector(0.016f, 0.15f, 0.03f), FVector(-36.4f, 0.f, 57.5f) },
		{ TEXT("booster-post04-orange"), FVector(101.f, 0.f, 84.5f), FVector(0.016f, 0.13f, 0.036f), FVector(-36.4f, 0.f, 60.5f) },
		{ TEXT("suzuki-rm-1991"), FVector(130.f, 0.f, 86.f), FVector(0.02f, 0.1f, 0.03f), FVector(-50.f, 0.f, 99.f) },
	};
	const TArray<TObjectPtr<UMFBikeDefinition>> Garage = UMFGarageSubsystem::MakeCollection(this);
	for (const FVariant& Variant : Variants)
	{
		const FName Id(Variant.Id);
		const TObjectPtr<UMFBikeDefinition>* Found = Garage.FindByPredicate([&Id](const TObjectPtr<UMFBikeDefinition>& Bike) { return Bike && Bike->BikeId == Id; });
		if (!Found)
		{
			continue;
		}
		const FMFBikeLook& Look = (*Found)->Look;
		UStaticMesh* Body = Look.BodyMesh.LoadSynchronous();
		UStaticMesh* RearWheel = Look.RearWheelMesh.LoadSynchronous();
		UStaticMesh* FrontWheel = Look.FrontWheelMesh.LoadSynchronous();
		UStaticMesh* Rider = Look.RiderMesh.LoadSynchronous();
		if (!Body || !RearWheel || !FrontWheel || !Rider)
		{
			continue;
		}
		MotoMeshes.Add(Body);
		MotoMeshes.Add(RearWheel);
		MotoMeshes.Add(FrontWheel);
		MotoMeshes.Add(Rider);
		FMotoLook& Moto = MotoLooks.AddDefaulted_GetRef();
		if (Id == MFEmergency::PoliceMotoBikeId)
		{
			PoliceMotoLook = MotoLooks.Num() - 1;
		}
		Moto.Look = Look;
		Moto.HeadLamp = Variant.Head;
		Moto.HeadLampSize = Variant.HeadSize;
		Moto.TailLamp = Variant.Tail;
	}
}

void AMFGrenobleTraffic::BuildIndex()
{
	CellsPerSide = FMath::CeilToInt32(2.0 * MFRoads::CityHalfM / CellM);
	LaneCells.Reset();
	LaneCells.SetNum(CellsPerSide * CellsPerSide);
	// The lanes a car can come in on: long enough, and leading somewhere.
	for (int32 LaneIndex = 0; LaneIndex < Net.Lanes.Num(); ++LaneIndex)
	{
		const FMFTrafficNetwork::FLane& Lane = Net.Lanes[LaneIndex];
		// Include short and terminal lanes for the speedometer. Spawning filters them below.
		int32 Last = INDEX_NONE;
		for (float At = 0.f; At <= Lane.LengthM + 19.9f; At += 20.f)
		{
			const FVector P = Net.Sample(LaneIndex, At);
			const int32 Cell = MFRoads::CellOf(P.X, P.Y, CellsPerSide, CellM);
			if (Cell != INDEX_NONE && Cell != Last)
			{
				LaneCells[Cell].AddUnique(LaneIndex);
				Last = Cell;
			}
		}
	}
}

void AMFGrenobleTraffic::BuildParked()
{
	using namespace MFRoads;
	ParkedCells.Reset();
	ParkedCells.SetNum(CellsPerSide * CellsPerSide);
	for (int32 Index = 0; Index < Net.Parked.Num(); ++Index)
	{
		const int32 Cell = CellOf(Net.Parked[Index].PositionM.X, Net.Parked[Index].PositionM.Y, CellsPerSide, CellM);
		if (Cell != INDEX_NONE)
		{
			ParkedCells[Cell].Add(Index);
		}
	}
	const auto MakeSet = [this](const TCHAR* Name, const TCHAR* MeshPath) -> UInstancedStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic: no parked model %s"), MeshPath);
			return nullptr;
		}
		UInstancedStaticMeshComponent* Set = NewObject<UInstancedStaticMeshComponent>(this, Name);
		Set->SetupAttachment(Root);
		Set->SetStaticMesh(Mesh);
		// Ridden through like the rest of the street furniture.
		Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Set->SetGenerateOverlapEvents(false);
		Set->SetCanEverAffectNavigation(false);
		Set->SetCastShadow(true);
		Set->bAffectDynamicIndirectLighting = false;
		Set->bAffectDistanceFieldLighting = false;
		Set->SetCullDistances(0, static_cast<int32>(ParkedRangeM * 110.f));
		AddInstanceComponent(Set);
		Set->RegisterComponent();
		return Set;
	};
	if (!Net.Parked.IsEmpty())
	{
		ParkedMotos = MakeSet(TEXT("ParkedMotos"), ParkedMotoPath);
		ParkedScooters = MakeSet(TEXT("ParkedScooters"), ParkedScooterPath);
	}
}

void AMFGrenobleTraffic::BuildHorns()
{
	// Four horns, passed round the cars that sound them.
	for (int32 Index = 0; Index < 4; ++Index)
	{
		UMFBusHornWave* Wave = NewObject<UMFBusHornWave>(this);
		Wave->SetTones(MFRoads::HornLowHz, MFRoads::HornHighHz);
		UAudioComponent* Horn = NewObject<UAudioComponent>(this);
		Horn->SetupAttachment(Root);
		Horn->bAutoActivate = false;
		Horn->bAllowSpatialization = true;
		Horn->bOverrideAttenuation = true;
		Horn->AttenuationOverrides.bAttenuate = true;
		Horn->AttenuationOverrides.bSpatialize = true;
		Horn->AttenuationOverrides.AttenuationShapeExtents = FVector(300.f, 0.f, 0.f);
		Horn->AttenuationOverrides.FalloffDistance = 5000.f;
		Horn->SetVolumeMultiplier(0.6f);
		Horn->SetSound(Wave);
		AddInstanceComponent(Horn);
		Horn->RegisterComponent();
		Horns.Add(Horn);
		HornWaves.Add(Wave);
	}
	HornSlots.SetNum(Horns.Num());
}

void AMFGrenobleTraffic::GetStreetBodies(const FVector& NearWorld, float RangeM, TArray<FMFStreetBody>& Out) const
{
	const FVector Near = ToMetres(NearWorld);
	for (const FVehicle& V : Vehicles)
	{
		const FVector Centre = DrawnCentreOf(V);
		if (FVector::Dist2D(Centre, Near) > RangeM + V.LengthM)
		{
			continue;
		}
		const FVector Direction = DirectionOf(V);
		const FVector Flat = FVector(Direction.X, Direction.Y, 0.0).GetSafeNormal();
		const int32 Count = V.LengthM > 6.f ? 4 : 3;
		for (int32 k = 0; k < Count; ++k)
		{
			const float Along = V.LengthM * (0.5f - static_cast<float>(k) / (Count - 1));
			FMFStreetBody& Body = Out.AddDefaulted_GetRef();
			Body.PointWorld = ToWorld(Centre + Direction * Along);
			Body.DirectionWorld = ToWorldVector(Flat).GetSafeNormal2D();
			Body.HalfWidthM = V.HalfWidthM;
			Body.SpeedMps = V.HoldS > 0.f ? 0.f : V.SpeedMps;
			Body.Kind = V.bMoto ? FMFStreetBody::EKind::Moto : FMFStreetBody::EKind::Car;
		}
	}
}

// ------------------------------------------------------------------------------------------------ the way ahead

int32 AMFGrenobleTraffic::ChooseNext(int32 Lane, FRandomStream& Stream) const
{
	const TConstArrayView<int32> Options = Net.NextOf(Lane);
	if (Options.IsEmpty())
	{
		return INDEX_NONE;
	}
	if (Options.Num() == 1)
	{
		return Options[0];
	}
	// Mostly straight on, and onto the bigger streets; rarely back the way it came.
	FVector Out;
	Net.Sample(Lane, Net.Lanes[Lane].LengthM, &Out);
	constexpr int32 MaxOptions = 16;
	float Weights[MaxOptions] = {};
	float Total = 0.f;
	const int32 Count = FMath::Min(Options.Num(), MaxOptions);
	for (int32 k = 0; k < Count; ++k)
	{
		FVector In;
		Net.Sample(Options[k], 0.f, &In);
		const double Turn = FVector::DotProduct(Out, In);
		float Weight = Turn > 0.7 ? 3.f : Turn > -0.3 ? 1.2f : 0.15f;
		Weight *= 0.5f + Net.Lanes[Options[k]].Rank / 8.f;
		Weights[k] = Weight;
		Total += Weight;
	}
	float Pick = Stream.FRand() * Total;
	for (int32 k = 0; k < Count; ++k)
	{
		Pick -= Weights[k];
		if (Pick <= 0.f)
		{
			return Options[k];
		}
	}
	return Options[Count - 1];
}

void AMFGrenobleTraffic::ExtendRoute(FVehicle& V, FRandomStream& Stream) const
{
	// Lanes enough ahead for the look-ahead and the stop lines: 130 m (the look-ahead goes 100 m), sixteen lanes at most.
	float Ahead = Net.Lanes[V.Route[0]].LengthM - V.S;
	for (int32 k = 1; k < V.Route.Num(); ++k)
	{
		Ahead += Net.Lanes[V.Route[k]].LengthM;
	}
	while (Ahead < 130.f && V.Route.Num() < 16)
	{
		const int32 Next = ChooseNext(V.Route.Last(), Stream);
		if (Next == INDEX_NONE)
		{
			break;
		}
		V.Route.Add(Next);
		Ahead += Net.Lanes[Next].LengthM;
	}
}

FVector AMFGrenobleTraffic::Walk(const FVehicle& V, FWalk& W, float StepM, FPlan* OutPlan) const
{
	float Left = StepM;
	for (int32 Guard = 0; Guard < 16; ++Guard)
	{
		if (!W.bConn)
		{
			const int32 Lane = V.Route[W.Index];
			const FMFTrafficNetwork::FLane& L = Net.Lanes[Lane];
			const bool bNext = W.Index + 1 < V.Route.Num();
			float Leave = L.LengthM;
			float Join = 0.f;
			if (bNext)
			{
				Net.Ends(Lane, V.Route[W.Index + 1], Leave, Join);
			}
			const float To = FMath::Max(W.At, FMath::Min(W.At + Left, Leave));
			if (OutPlan)
			{
				// The bends passed, slowed for in time.
				const int32 End = L.FirstPoint + L.PointCount;
				while (W.Vertex < End && Net.AlongM[W.Vertex] <= To)
				{
					if (Net.AlongM[W.Vertex] >= W.At)
					{
						OutPlan->AllowedMps = FMath::Min(OutPlan->AllowedMps, V.Driver.Approach(Net.PointMps[W.Vertex] * KeenOf(V), W.WalkedM + Net.AlongM[W.Vertex] - W.At));
					}
					++W.Vertex;
				}
				// The lane's stop line, at a junction that takes turns.
				if (L.Junction != INDEX_NONE && OutPlan->StopCount < 2)
				{
					const float Stop = Net.StopAt(Lane, bNext ? V.Route[W.Index + 1] : INDEX_NONE);
					if (Stop >= W.At && Stop <= To)
					{
						OutPlan->Stops[OutPlan->StopCount++] = { L.Junction, L.Group, W.WalkedM + (Stop - W.At) };
					}
				}
			}
			W.WalkedM += To - W.At;
			Left -= To - W.At;
			W.At = To;
			if (Left <= 1e-4f || !bNext)
			{
				W.bEnd = !bNext && Left > 1e-4f;
				return Net.Sample(Lane, W.At);
			}
			// Into the connector to the next lane.
			W.Curve = Net.Connector(Lane, V.Route[W.Index + 1]);
			W.bConn = true;
			W.At = 0.f;
			if (OutPlan)
			{
				OutPlan->AllowedMps = FMath::Min(OutPlan->AllowedMps, V.Driver.Approach(FMFTrafficDriver::BendMps(W.Curve.RadiusM) * KeenOf(V), W.WalkedM));
			}
		}
		else
		{
			const float Length = W.Curve.GetLengthM();
			const float To = FMath::Min(W.At + Left, Length);
			W.WalkedM += To - W.At;
			Left -= To - W.At;
			W.At = To;
			if (Left <= 1e-4f)
			{
				return W.Curve.Sample(W.At);
			}
			// Onto the next lane, at its limit.
			const int32 From = V.Route[W.Index];
			++W.Index;
			const int32 Lane = V.Route[W.Index];
			float Leave = 0.f;
			float Join = 0.f;
			Net.Ends(From, Lane, Leave, Join);
			W.bConn = false;
			W.At = Join;
			W.Vertex = Net.PointAfter(Lane, Join);
			if (OutPlan)
			{
				OutPlan->AllowedMps = FMath::Min(OutPlan->AllowedMps, V.Driver.Approach(Net.Lanes[Lane].SpeedMps * KeenOf(V), W.WalkedM));
			}
		}
	}
	return W.bConn ? W.Curve.Sample(W.At) : Net.Sample(V.Route[W.Index], W.At);
}

void AMFGrenobleTraffic::Plan(const FVehicle& V, FPlan& Out) const
{
	FWalk W;
	W.bConn = V.ConnU >= 0.f && V.Route.Num() > 1;
	W.At = W.bConn ? V.ConnU : V.S;
	if (W.bConn)
	{
		W.Curve = V.Conn;
	}
	else
	{
		W.Vertex = Net.PointAfter(V.Route[0], V.S);
	}
	Out.AllowedMps = Net.Lanes[V.Route[W.bConn ? 1 : 0]].SpeedMps * KeenOf(V);
	if (W.bConn)
	{
		Out.AllowedMps = FMath::Min(Out.AllowedMps, FMFTrafficDriver::BendMps(V.Conn.RadiusM) * KeenOf(V));
	}
	Out.StopCount = 0;
	Out.Ahead.Points[0] = V.FrontM;
	Out.Ahead.Count = 1;
	for (int32 k = 1; k <= FMFTrafficLookAhead::Steps; ++k)
	{
		Out.Ahead.Points[k] = Walk(V, W, FMFTrafficLookAhead::StepM, &Out);
		Out.Ahead.Count = k + 1;
		if (W.bEnd)
		{
			// Its way ends: at a lane leading nowhere it slows to a stop there; otherwise its route is only not chosen yet.
			if (Net.Lanes[V.Route.Last()].NextCount == 0)
			{
				Out.AllowedMps = FMath::Min(Out.AllowedMps, V.Driver.Approach(0.f, W.WalkedM - V.LengthM * 0.5f));
			}
			break;
		}
	}
}

void AMFGrenobleTraffic::Advance(FVehicle& V, float DistanceM)
{
	float Left = DistanceM;
	for (int32 Guard = 0; Guard < 16 && Left > 0.f; ++Guard)
	{
		if (V.ConnU < 0.f)
		{
			const int32 Lane = V.Route[0];
			const bool bNext = V.Route.Num() > 1;
			float Leave = Net.Lanes[Lane].LengthM;
			float Join = 0.f;
			if (bNext)
			{
				Net.Ends(Lane, V.Route[1], Leave, Join);
			}
			if (V.S + Left < Leave || !bNext)
			{
				V.S = FMath::Min(V.S + Left, Leave);
				break;
			}
			Left -= FMath::Max(0.f, Leave - V.S);
			V.S = Leave;
			V.Conn = Net.Connector(Lane, V.Route[1]);
			V.ConnU = 0.f;
		}
		else
		{
			const float Length = V.Conn.GetLengthM();
			if (V.ConnU + Left < Length)
			{
				V.ConnU += Left;
				break;
			}
			Left -= FMath::Max(0.f, Length - V.ConnU);
			float Leave = 0.f;
			float Join = 0.f;
			Net.Ends(V.Route[0], V.Route[1], Leave, Join);
			V.Route.RemoveAt(0);
			V.S = Join;
			V.ConnU = -1.f;
			ExtendRoute(V, Random);
		}
	}
	// The front wheels on the way, the rear ones drawn after them.
	V.FrontM = V.ConnU >= 0.f ? V.Conn.Sample(V.ConnU) : Net.Sample(V.Route[0], V.S);
	FVector Back = V.RearM - V.FrontM;
	const double Length = Back.Size();
	if (Length < 0.05)
	{
		FVector Direction;
		Net.Sample(V.Route[0], V.S, &Direction);
		Back = -Direction * V.WheelbaseM;
	}
	else
	{
		Back *= V.WheelbaseM / Length;
	}
	V.RearM = V.FrontM + Back;
}

void AMFGrenobleTraffic::UpdateVehicles(float DeltaS, AMFOpenWorldBike* Bike, const FVector& EyeM)
{
	using namespace MFRoads;
	for (const int32 Junction : Touched)
	{
		FJunctionState& J = Signals[Junction];
		J.Demand = 0;
		J.Inside = 0;
		J.bTouched = false;
	}
	Touched.Reset();
	const auto Touch = [this](int32 Junction) -> FJunctionState&
	{
		FJunctionState& J = Signals[Junction];
		if (!J.bTouched)
		{
			J.bTouched = true;
			Touched.Add(Junction);
		}
		return J;
	};

	// What can be in a car's way this frame: points along every vehicle, the bike, the buses and the trams near.
	Obstacles.Reset();
	for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
	{
		const FVehicle& V = Vehicles[Index];
		const FVector Direction = DirectionOf(V);
		const FVector2D Flat = FVector2D(Direction.X, Direction.Y).GetSafeNormal();
		const FVector Centre = DrawnCentreOf(V);
		const int32 Count = V.LengthM > 6.f ? 4 : 3;
		for (int32 k = 0; k < Count; ++k)
		{
			FObstacle& O = Obstacles.AddDefaulted_GetRef();
			O.PointM = Centre + Direction * (V.LengthM * (0.5f - static_cast<float>(k) / (Count - 1)));
			O.Direction = Flat;
			O.HalfWidthM = V.HalfWidthM;
			O.SpeedMps = V.HoldS > 0.f ? 0.f : V.SpeedMps;
			O.Vehicle = Index;
			O.bUrgent = V.bUrgent;
			O.Kind = V.bMoto ? FMFStreetBody::EKind::Moto : FMFStreetBody::EKind::Car;
		}
	}
	if (Bike)
	{
		const FVector Forward = ToMetresDirection(Bike->GetActorForwardVector());
		FObstacle& O = Obstacles.AddDefaulted_GetRef();
		O.PointM = ToMetres(Bike->GetActorLocation());
		O.Direction = FVector2D(Forward.X, Forward.Y).GetSafeNormal();
		O.HalfWidthM = BikeHalfWidthM;
		O.SpeedMps = Bike->IsKnockedDown() ? 0.f : Bike->GetSpeedKmh() / 3.6f;
		O.bBike = true;
	}
	{
		TArray<FMFStreetBody> Street;
		if (const AMFBusNetwork* BusNetwork = Cast<AMFBusNetwork>(Buses.Get()))
		{
			BusNetwork->GetStreetBodies(ToWorld(EyeM), DropM, Street);
		}
		if (const AMFTramNetwork* TramNetwork = Cast<AMFTramNetwork>(Trams.Get()))
		{
			TramNetwork->GetStreetBodies(ToWorld(EyeM), DropM, Street);
		}
		for (const FMFStreetBody& Body : Street)
		{
			const FVector Way = ToMetresDirection(Body.DirectionWorld);
			FObstacle& O = Obstacles.AddDefaulted_GetRef();
			O.PointM = ToMetres(Body.PointWorld);
			O.Direction = FVector2D(Way.X, Way.Y).GetSafeNormal();
			O.HalfWidthM = Body.HalfWidthM;
			O.SpeedMps = Body.SpeedMps;
			O.Kind = Body.Kind;
		}
	}

	for (int32 Index = 0; Index < Vehicles.Num(); ++Index)
	{
		FVehicle& V = Vehicles[Index];
		V.HoldS = FMath::Max(0.f, V.HoldS - DeltaS);
		V.HornRestS = FMath::Max(0.f, V.HornRestS - DeltaS);
		V.GhostS = FMath::Max(0.f, V.GhostS - DeltaS);
		ExtendRoute(V, Random);
		FPlan P;
		Plan(V, P);
		if (V.bUrgent) P.AllowedMps = FMath::Min(P.AllowedMps, UrgentTopMps);
		if (V.bYielding && V.SideM >= FMFEmergencyWay::MinRoomM) P.AllowedMps = FMath::Min(P.AllowedMps, 2.f);
		for (int32 k = 0; k < P.Ahead.Count; ++k) P.Ahead.Points[k] += RightOf(V) * V.SideM;
		const FVector Direction = DirectionOf(V);
		const FVector2D Flat = FVector2D(Direction.X, Direction.Y).GetSafeNormal();
		const float FrontOverhang = (V.LengthM - V.WheelbaseM) * 0.5f;

		// The nearest thing in its way: what it follows, waits for, or stops short of.
		float Gap = -1.f;
		float LeaderMps = 0.f;
		bool bForBike = false;
		bool bCrossing = false;
		for (const FObstacle& O : Obstacles)
		{
			if (O.Vehicle == Index || FVector::DistSquared2D(O.PointM, V.FrontM) > FMath::Square(FMFTrafficLookAhead::RangeM + 8.0))
			{
				continue;
			}
			const float Along = P.Ahead.GapTo(O.PointM, V.HalfWidthM + O.HalfWidthM + 0.15f);
			if (Along < 0.f)
			{
				continue;
			}
			// The bike is a single point at its middle: its rear wheel is a metre nearer.
			const float Bumper = Along - FrontOverhang - (O.bBike ? 1.f : 0.f);
			const double Dot = FVector2D::DotProduct(Flat, O.Direction);
			float Speed = 0.f;
			bool bCross = false;
			if (O.bBike)
			{
				Speed = FMath::Max(0.f, O.SpeedMps * static_cast<float>(Dot));
			}
			else if (O.Kind == FMFStreetBody::EKind::Tram || O.Kind == FMFStreetBody::EKind::Bus)
			{
				// A tram or a bus: followed, or waited for while it crosses; one coming the other way keeps to its side.
				if (Dot < -0.85)
				{
					continue;
				}
				Speed = Dot > 0.5 ? O.SpeedMps * static_cast<float>(Dot) : 0.f;
				bCross = Dot <= 0.5;
			}
			else
			{
				const FMFTrafficYield::EWay Way = FMFTrafficYield::Judge(Flat, O.Direction, O.SpeedMps, Bumper, V.SpeedMps, V.bUrgent, O.bUrgent);
				if (Way == FMFTrafficYield::EWay::Ignore || (Way == FMFTrafficYield::EWay::Wait && !O.bUrgent && V.GhostS > 0.f))
				{
					continue;
				}
				Speed = Way == FMFTrafficYield::EWay::Follow ? O.SpeedMps * static_cast<float>(Dot) : 0.f;
				bCross = Way == FMFTrafficYield::EWay::Wait;
			}
			if (Gap < 0.f || Bumper < Gap)
			{
				Gap = FMath::Max(Bumper, 0.f);
				LeaderMps = Speed;
				bForBike = O.bBike;
				bCrossing = bCross;
			}
		}

		// Its turn at the junctions ahead.
		float StopGap = -1.f;
		for (int32 s = 0; s < P.StopCount; ++s)
		{
			const FStopLine& Line = P.Stops[s];
			if (Line.Junction == V.InJunction)
			{
				continue;
			}
			FJunctionState& J = Touch(Line.Junction);
			const float ToLine = Line.AheadM - FrontOverhang - StopShortM;
			if (Line.AheadM < DemandM)
			{
				J.Demand |= 1u << Line.Group;
			}
			bool bGo = J.Signal.IsGreen(Line.Group) && J.UrgentFrame != FrameNo;
			if (V.bUrgent && !bGo)
			{
				P.AllowedMps = FMath::Min(P.AllowedMps, V.Driver.Approach(UrgentRedMps, FMath::Max(0.f, ToLine)));
				bGo = true;
			}
			// Green, but the way out stands full: it waits before the junction rather than in it.
			if (bGo && s == 0 && Gap >= 0.f && LeaderMps < 1.5f && ToLine > 1.f
				&& Gap < ToLine + 2.f * Net.Junctions[Line.Junction].RadiusM + V.LengthM + 2.f)
			{
				bGo = false;
			}
			if (!bGo)
			{
				const float NeedM = FMath::Square(V.SpeedMps) / (2.f * AmberMps2);
				if (ToLine > NeedM - 0.5f || V.SpeedMps < 1.f)
				{
					StopGap = FMath::Max(ToLine, 0.f);
					break;
				}
				J.Inside += 1;      // too close to stop: it goes through, and the junction waits for it
			}
			if (s == 0 && ToLine < 0.5f)
			{
				V.InJunction = Line.Junction;
				V.InJunctionM = 0.f;
			}
			if (!bGo)
			{
				break;
			}
		}

		// Its speed: towards what it may go, behind what is ahead, short of the stop line.
		float Acc = V.Driver.Accel(V.SpeedMps, P.AllowedMps, Gap, LeaderMps);
		if (StopGap >= 0.f)
		{
			Acc = FMath::Min(Acc, V.Driver.Accel(V.SpeedMps, P.AllowedMps, StopGap, 0.f, 0.3f));
		}
		if (V.HoldS > 0.f)
		{
			Acc = -FMFTrafficDriver::MaxBrakeMps2;
		}
		V.SpeedMps = FMath::Max(0.f, V.SpeedMps + Acc * DeltaS);
		// Never into the vehicle ahead; the bike, though, a car that cannot stop in time runs into.
		if (Gap >= 0.f && Gap < 0.3f && !bForBike)
		{
			V.SpeedMps = FMath::Min(V.SpeedMps, LeaderMps);
		}
		V.bBraking = Acc < -0.8f || (V.SpeedMps < 0.3f && (Gap >= 0.f || StopGap >= 0.f || V.HoldS > 0.f));
		// Check the whole body, including a turning rear axle or a return from the kerb.
		// The driver model only sees ahead, and two drivers can commit to the same gap.
		V.PreviousCentreM = DrawnCentreOf(V);
		FVehicle Proposed = V;
		Proposed.SideM = FMath::FInterpConstantTo(V.SideM, V.SideGoalM, DeltaS, SideMps);
		Advance(Proposed, V.SpeedMps * DeltaS);
		const FVector NextCentre = DrawnCentreOf(Proposed);
		bool bBlocked = false;
		for (const FVehicle& Other : Vehicles)
		{
			if (Other.Id == V.Id || FVector::DistSquared(NextCentre, CentreOf(Other)) > 144.) continue;
			const FVector OtherCentre = DrawnCentreOf(Other);
			if (FMath::Abs(NextCentre.Z - OtherCentre.Z) > 2.5) continue;
			const FVector Span = DirectionOf(Other) * (Other.LengthM * 0.5f - Other.HalfWidthM);
			const auto DistanceSq = [&](const FVehicle& Unit)
			{
				const FVector C = DrawnCentreOf(Unit);
				const FVector Axis = DirectionOf(Unit) * (Unit.LengthM * 0.5f - Unit.HalfWidthM);
				FVector A, B;
				FMath::SegmentDistToSegmentSafe(C - Axis, C + Axis, OtherCentre - Span, OtherCentre + Span, A, B);
				return FVector::DistSquared2D(A, B);
			};
			const double After = DistanceSq(Proposed);
			if (After < FMath::Square((V.HalfWidthM + Other.HalfWidthM) * 0.94f) && After + 1.e-7 < DistanceSq(V))
			{
				bBlocked = true;
				break;
			}
		}
		if (bBlocked)
		{
			V.SpeedMps = 0.f;
			V.bBraking = true;
		}
		else
		{
			V = MoveTemp(Proposed);
		}

		// Across its junction.
		if (V.InJunction != INDEX_NONE)
		{
			V.InJunctionM += V.SpeedMps * DeltaS;
			if (V.InJunctionM > 2.f * Net.Junctions[V.InJunction].RadiusM + V.LengthM + 8.f)
			{
				V.InJunction = INDEX_NONE;
			}
			else
			{
				Touch(V.InJunction).Inside += 1;
			}
		}
		// Waiting: too long for a vehicle crossing (a deadlock), it goes through; for the bike, it sounds its horn.
		V.StillS = V.SpeedMps < 0.3f ? V.StillS + DeltaS : 0.f;
		V.CrossWaitS = V.SpeedMps < 0.5f && bCrossing ? V.CrossWaitS + DeltaS : 0.f;
		if (V.CrossWaitS > 4.f)
		{
			V.GhostS = 2.5f;
			V.CrossWaitS = 0.f;
		}
		V.BikeWaitS = bForBike && Gap < 25.f && (Acc < -0.3f || V.SpeedMps < 1.f) ? V.BikeWaitS + DeltaS : 0.f;
		if (V.BikeWaitS > HornAfterS && V.HornRestS <= 0.f)
		{
			V.HornRestS = HornRestS;
			Honk(V, V.SpeedMps < 0.5f ? 3 : 2);
		}
	}
}

void AMFGrenobleTraffic::UpdateSignals(float DeltaS)
{
	for (const int32 Junction : Touched)
	{
		FJunctionState& J = Signals[Junction];
		J.Signal.Update(Net.Junctions[Junction].GroupCount, J.Demand, J.Inside > 0, DeltaS);
	}
}

void AMFGrenobleTraffic::UpdateHazards(AMFOpenWorldBike& Bike)
{
	if (ImmuneS > 0.f || Bike.IsKnockedDown())
	{
		PreviousRiderM.Reset();
		return;
	}
	const FVector BikeM = ToMetres(Bike.GetActorLocation());
	const FVector Last = PreviousRiderM.Get(BikeM);
	PreviousRiderM = BikeM;
	const bool bContinuous = FVector::DistSquared(Last,BikeM) < 100.;
	const FVector Forward = ToMetresDirection(Bike.GetActorForwardVector());
	const FVector BikeVelocity = FVector(Forward.X, Forward.Y, 0.0).GetSafeNormal() * (Bike.GetSpeedKmh() / 3.6f);
	for (FVehicle& V : Vehicles)
	{
		const FVector Centre = DrawnCentreOf(V);
		if (FVector::DistSquared2D(Centre, BikeM) > FMath::Square(V.LengthM + 14.0))
		{
			continue;
		}
		const FVector Axis = DirectionOf(V);
		const FVector Flat = FVector(Axis.X, Axis.Y, 0.0).GetSafeNormal();
		const FVector Side(Flat.Y, -Flat.X, 0.0);
		const FVector D = BikeM - Centre;
		const double Along = FVector::DotProduct(D, Flat);
		const FVector LocalM(Along, FVector::DotProduct(D, Side), D.Z - Along * Axis.Z);
		if (LocalM.Z <= -1.0 || LocalM.Z >= V.HeightM + 0.6f) continue;
		const FVector Prior = bContinuous ? Last - V.PreviousCentreM : D;
		const FVector2D BikeDir(Forward.Dot(Flat), Forward.Dot(Side));
		FVector2D Push;
		if (FMFRoadContact::Sweep(FVector2D(Prior.Dot(Flat), Prior.Dot(Side)), FVector2D(LocalM),
			BikeDir.GetSafeNormal(), V.LengthM * 0.5, V.HalfWidthM, Bike.CollisionLengthM(), Push))
		{
			const FVector Separation = Flat * Push.X + Side * Push.Y;
			const float Closing = static_cast<float>((Flat * V.SpeedMps - BikeVelocity).Dot(Separation.GetSafeNormal()));
			PreviousRiderM.Reset();
			Hit(V, LocalM, Separation, Closing, Bike);
			return;
		}
	}
}

void AMFGrenobleTraffic::Hit(FVehicle& V, const FVector& LocalM, const FVector& Separation, float BikeMps, AMFOpenWorldBike& Bike)
{
	using namespace MFRoads;
	const FVector Axis = DirectionOf(V);
	const FVector Flat = FVector(Axis.X, Axis.Y, 0.0).GetSafeNormal();
	const FVector Side(Flat.Y, -Flat.X, 0.0);
	const double SideSign = LocalM.Y >= 0.0 ? 1.0 : -1.0;
	if (V.TrafficRole == EMFTrafficRole::Police && BikeMps > BikeCrashMps && LocalM.X < V.LengthM * 0.5f - 0.6f && !V.bUrgent)
	{
		V.Offence = EMFOffence::Rammed;
		V.ReactS = PatrolReactS;
		V.OffenceKmh = BikeMps * 3.6f;
		SetUrgent(V, true, 3.f);
	}
	const TCHAR* What = V.TrafficRole == EMFTrafficRole::Ambulance ? TEXT("UNE AMBULANCE") : V.bMoto ? TEXT("UNE MOTO") : TEXT("UNE VOITURE");
	UMFGarageSubsystem* Garage = nullptr;
	if (const UGameInstance* Game = GetGameInstance())
	{
		Garage = Game->GetSubsystem<UMFGarageSubsystem>();
	}
	if (Separation.GetSafeNormal().Dot(Flat) > 0.7 && V.SpeedMps > KnockMps && BikeMps > KnockMps)
	{
		// Run into from the front: thrown clear to the side it was on and a little ahead, and down. The car stops.
		const double Clear = V.HalfWidthM + 0.34 + 0.8;
		const FVector PushM = Side * (SideSign * Clear - LocalM.Y) + Flat * 1.5;
		Bike.KnockDown(ToWorldVector(PushM), FString::Printf(TEXT("PERCUTÉ PAR %s !"), What));
		ImmuneS = AMFOpenWorldBike::KnockDownTotalS + ImmuneAfterS;
		const float Speed = V.SpeedMps;
		V.SpeedMps *= 0.4f;
		V.HoldS = HoldAfterHitS;
		V.HornRestS = HornRestS;
		Honk(V, 3);
		++Knocks;
		if (Garage)
		{
			Garage->PostNotice(FString::Printf(TEXT("PERCUTÉ PAR %s"), What), FString::Printf(TEXT("À %.0f km/h · elle ne t'avait pas vu"), Speed * 3.6f), Alarm);
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble traffic: a %s hit the bike at %.0f km/h: knocked down, thrown %.1f m"),
			V.bMoto ? TEXT("motorbike") : TEXT("car"), Speed * 3.6f, PushM.Size2D());
		return;
	}
	// The bike ran into it: out the shortest way; hard, the rider comes off.
	const FVector PushM = Separation;
	if (BikeMps > BikeCrashMps)
	{
		Bike.KnockDown(ToWorldVector(PushM + PushM.GetSafeNormal() * 1.2), TEXT("ACCIDENT !"));
		ImmuneS = AMFOpenWorldBike::KnockDownTotalS + ImmuneAfterS;
		V.HoldS = HoldAfterHitS;
		V.HornRestS = HornRestS;
		Honk(V, 2);
		++Knocks;
		if (Garage)
		{
			Garage->PostNotice(TEXT("ACCIDENT"), FString::Printf(TEXT("Dans %s à %.0f km/h"), V.bMoto ? TEXT("une moto") : TEXT("une voiture"), BikeMps * 3.6f), Alarm);
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble traffic: the bike ran into a %s at %.0f km/h: the rider comes off"), V.bMoto ? TEXT("motorbike") : TEXT("car"), BikeMps * 3.6f);
		return;
	}
	Bike.BumpInto(ToWorldVector(PushM), 0.3f);
	if (V.HornRestS <= 0.f)
	{
		V.HornRestS = HornRestS;
		Honk(V, 1);
	}
}

void AMFGrenobleTraffic::Honk(const FVehicle& V, int32 Blasts)
{
	if (Horns.IsEmpty())
	{
		return;
	}
	const int32 Slot = NextHorn;
	NextHorn = (NextHorn + 1) % Horns.Num();
	Horns[Slot]->Stop();
	HornWaves[Slot]->Honk(Blasts);
	Horns[Slot]->SetRelativeLocation(ToLocal(DrawnCentreOf(V) + DirectionOf(V) * (V.LengthM * 0.5f) + FVector(0.0, 0.0, 1.0)));
	Horns[Slot]->Play();
	HornSlots[Slot] = { V.Id, UMFBusHornWave::LengthS(Blasts) + 0.2f };
	if (bQA || HonksLogged < 3)
	{
		++HonksLogged;
		UE_LOG(LogTemp, Display, TEXT("Grenoble traffic: a %s sounds its horn at the bike (%d blasts)"), V.bMoto ? TEXT("motorbike") : TEXT("car"), Blasts);
	}
}

// ------------------------------------------------------------------------------------------------ coming and going

int32 AMFGrenobleTraffic::AddVehicle(bool bMoto, int32 Lane, float AtM, float SpeedMps, EMFTrafficRole TrafficRole)
{
	int32 Model = 0;
	if (bMoto)
	{
		if (MotoLooks.IsEmpty())
		{
			return INDEX_NONE;
		}
		Model = TrafficRole == EMFTrafficRole::Police ? PoliceMotoLook : Random.RandHelper(MotoLooks.Num());
	}
	else
	{
		float Total = 0.f;
		for (int32 m = 0; m < CarModelCount; ++m)
		{
			Total += bCarModel[m] ? CarModels[m].Share : 0.f;
		}
		float Pick = Random.FRand() * Total;
		Model = INDEX_NONE;
		for (int32 m = 0; m < CarModelCount; ++m)
		{
			if (!bCarModel[m])
			{
				continue;
			}
			Model = m;
			Pick -= CarModels[m].Share;
			if (Pick <= 0.f)
			{
				break;
			}
		}
		if (Model == INDEX_NONE)
		{
			return INDEX_NONE;
		}
	}
	if (TrafficRole == EMFTrafficRole::Ambulance) Model = BoxTruck;
	if (TrafficRole == EMFTrafficRole::Police && !bMoto) Model = SportsCar;
	if (!CanDraw(TrafficRole, bMoto)) return INDEX_NONE;
	FVehicle& V = Vehicles.AddDefaulted_GetRef();
	V.TrafficRole = TrafficRole;
	V.Id = NextId++;
	V.bMoto = bMoto;
	V.Model = Model;
	V.Route.Add(Lane);
	V.S = AtM;
	V.Keen = Random.FRandRange(0.92f, 1.08f);
	if (bMoto)
	{
		const FMFBikeLook& Look = MotoLooks[Model].Look;
		V.Keen *= 1.08f;
		V.Driver.AccelMps2 = 3.f;
		V.Driver.HeadwayS = 1.f;
		V.Driver.StandM = 1.6f;
		V.LengthM = 2.1f;
		V.HalfWidthM = 0.45f;
		V.HeightM = 1.65f;
		V.WheelbaseM = FMath::Max(Look.WheelbaseCm / 100.f, 1.f);
	}
	else
	{
		const FCarModel& M = CarModels[Model];
		V.LengthM = M.LengthM;
		V.HalfWidthM = M.HalfWidthM;
		V.HeightM = M.HeightM;
		V.WheelbaseM = M.WheelbaseM;
		if (Model == BoxTruck)
		{
			V.Keen *= 0.9f;
			V.Driver.AccelMps2 = 1.1f;
			V.Driver.HeadwayS = 1.5f;
			V.Driver.StandM = 2.5f;
		}
	}
	if (TrafficRole == EMFTrafficRole::Police && !bMoto)
	{
		V.LengthM = MFEmergency::PoliceLengthM;
		V.HalfWidthM = MFEmergency::PoliceHalfWidthM;
		V.HeightM = MFEmergency::PoliceHeightM;
		V.WheelbaseM = MFEmergency::PoliceFrontAxleM + MFEmergency::PoliceRearAxleM;
	}
	if (TrafficRole == EMFTrafficRole::Ambulance)
	{
		V.LengthM *= MFEmergency::AmbulanceScale;
		V.HeightM *= MFEmergency::AmbulanceScale;
		V.HalfWidthM *= MFEmergency::AmbulanceScale;
		V.WheelbaseM *= MFEmergency::AmbulanceScale;
		if (!bQA) SetUrgent(V, true, Random.FRandRange(25.f, 50.f));
	}
	V.SpeedMps = SpeedMps;
	ExtendRoute(V, Random);
	FVector Direction;
	V.FrontM = Net.Sample(Lane, AtM, &Direction);
	V.RearM = V.FrontM - Direction * V.WheelbaseM;
	V.LastYawDeg = static_cast<float>(ToLocalDirection(Direction).Rotation().Yaw);
	V.Puppet = TakePuppet(bMoto, Model, TrafficRole);
	if (V.Puppet == INDEX_NONE)
	{
		Vehicles.Pop();
		return INDEX_NONE;
	}
	++Spawned;
	return Vehicles.Num() - 1;
}

void AMFGrenobleTraffic::RemoveVehicle(int32 Index)
{
	FVehicle& V = Vehicles[Index];
	if (Puppets.IsValidIndex(V.Puppet))
	{
		FPuppet& Puppet = Puppets[V.Puppet];
		Puppet.bUsed = false;
		MFGrenoblePilotMount::SetVisible(Puppet.MetaRider.Get(), false);
		Puppet.Rig.SetMountedPilotVisible(false);
		if (Puppet.Rig.IsBuilt()) Puppet.Rig.Flash(0., false, false);
		if (Puppet.Root)
		{
			Puppet.Root->SetVisibility(false, true);
		}
	}
	Vehicles.RemoveAtSwap(Index);
}

int32 AMFGrenobleTraffic::TakePuppet(bool bMoto, int32 Model, EMFTrafficRole TrafficRole)
{
	for (int32 Index = 0; Index < Puppets.Num(); ++Index)
	{
		FPuppet& Puppet = Puppets[Index];
		if (!Puppet.bUsed && Puppet.TrafficRole == TrafficRole && Puppet.bMoto == bMoto && Puppet.Model == Model && Puppet.Root)
		{
			Puppet.bUsed = true;
			Puppet.Root->SetVisibility(true, true);
			MFGrenoblePilotMount::SetVisible(Puppet.MetaRider.Get(), true);
			if (Puppet.MetaRider.IsValid() && Puppet.LegacyRider) Puppet.LegacyRider->SetVisibility(false, true);
			Puppet.Rig.SetMountedPilotVisible(true);
			return Index;
		}
	}
	const auto AddMesh = [this](USceneComponent* Parent, UStaticMesh* Mesh, const FVector& At, const FVector& Scale, bool bShadow) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
		Part->SetupAttachment(Parent ? Parent : Root.Get());
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeLocation(At);
		Part->SetRelativeScale3D(Scale);
		// Met by the hazard checks, never by the physics: the bike rides through them.
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(bShadow);
		Part->bAffectDistanceFieldLighting = false;
		AddInstanceComponent(Part);
		Part->RegisterComponent();
		Parts.Add(Part);
		return Part;
	};
	const int32 Index = Puppets.AddDefaulted();
	FPuppet& Puppet = Puppets[Index];
	Puppet.bMoto = bMoto;
	Puppet.Model = Model;
	Puppet.TrafficRole = TrafficRole;
	if (TrafficRole != EMFTrafficRole::None)
	{
		USceneComponent* Mount = NewObject<USceneComponent>(this);
		Mount->SetupAttachment(Root);
		AddInstanceComponent(Mount);
		Mount->RegisterComponent();
		bool bBuilt;
		if (TrafficRole == EMFTrafficRole::Ambulance)
		{
			bBuilt = MFEmergency::BuildAmbulance(*this, *Mount, CarMeshes[Model],
				MakeArrayView(CarMaterials).Slice(CarMaterialFirst[Model], CarMaterialCount[Model]), Puppet.Rig);
		}
		else if (bMoto)
		{
			const FMotoLook& BikeLook = MotoLooks[Model];
			bBuilt = MFEmergency::BuildPoliceMoto(*this, *Mount, BikeLook.Look, BikeLook.HeadLamp, BikeLook.HeadLampSize, BikeLook.TailLamp, Puppet.Rig);
			if (bBuilt)
			{
				Puppet.RearWheel = Puppet.Rig.Wheels[0];
				Puppet.FrontWheel = Puppet.Rig.Wheels[1];
			}
		}
		else
		{
			bBuilt = MFEmergency::BuildPoliceCar(*this, *Mount, FVector(0., 0., MFEmergency::PoliceRideHeightCm), false, Puppet.Rig);
		}
		if (!bBuilt)
		{
			Mount->DestroyComponent();
			Puppets.Pop();
			if (TrafficRole == EMFTrafficRole::Ambulance) bCarModel[BoxTruck] = false;
			else if (bMoto) PoliceMotoLook = INDEX_NONE;
			else bPoliceCar = false;
			return INDEX_NONE;
		}
		Puppet.Root = Mount;
		Puppet.bUsed = true;
		return Index;
	}
	Puppet.bUsed = true;
	if (!bMoto)
	{
		UStaticMeshComponent* Body = AddMesh(nullptr, CarMeshes[Model], FVector::ZeroVector, FVector::OneVector, true);
		for (int32 k = 0; k < CarMaterialCount[Model]; ++k)
		{
			Body->SetMaterial(k, CarMaterials[CarMaterialFirst[Model] + k]);
		}
		Puppet.Root = Body;
		return Index;
	}
	// A motorbike: body, wheels and rider on a rig at the middle of its wheelbase, on the ground (as the old city traffic
	// built them from the garage's looks).
	const FMotoLook& Look = MotoLooks[Model];
	USceneComponent* Rig = NewObject<USceneComponent>(this);
	Rig->SetupAttachment(Root);
	Rig->SetMobility(EComponentMobility::Movable);
	AddInstanceComponent(Rig);
	Rig->RegisterComponent();
	Parts.Add(Rig);
	Puppet.Root = Rig;
	const FVector RearOrigin(-0.5f * Look.Look.WheelbaseCm, 0.f, 0.f);
	AddMesh(Rig, MotoMeshes[Model * 4 + 0], RearOrigin, FVector::OneVector, true);
	Puppet.RearWheel = AddMesh(Rig, MotoMeshes[Model * 4 + 1], RearOrigin + FVector(0.f, 0.f, Look.Look.RearWheelRadiusCm), FVector::OneVector, true);
	Puppet.FrontWheel = AddMesh(Rig, MotoMeshes[Model * 4 + 2], RearOrigin + FVector(Look.Look.WheelbaseCm, 0.f, Look.Look.FrontWheelRadiusCm),
		FVector(Look.Look.FrontWheelScale), true);
	const FName PilotId = MFGrenoblePilotMount::AmbientPilot(Index + Model * 2);
	Puppet.MetaRider = MFGrenoblePilotMount::Spawn(*this, *Rig, MotoMeshes[Model * 4]->GetFName(), PilotId, RearOrigin, true);
	if (!Puppet.MetaRider.IsValid())
	{
		Puppet.LegacyRider = AddMesh(Rig, MotoMeshes[Model * 4 + 3], RearOrigin + Look.Look.RiderOffset, FVector::OneVector, true);
		UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic: native rider unavailable for %s"), *PilotId.ToString());
	}
	if (Cube && LampMaterials.Num() == 2 && LampMaterials[0] && LampMaterials[1])
	{
		UStaticMeshComponent* Head = AddMesh(Rig, Cube, RearOrigin + Look.HeadLamp, Look.HeadLampSize, false);
		Head->SetMaterial(0, LampMaterials[0]);
		UStaticMeshComponent* Tail = AddMesh(Rig, Cube, RearOrigin + Look.TailLamp, FVector(0.022f, 0.112f, 0.026f), false);
		Tail->SetMaterial(0, LampMaterials[1]);
	}
	return Index;
}

bool AMFGrenobleTraffic::TrySpawn(bool bMoto, const FVector& EyeM, const FVector2D& EyeForward, const FVector& BikeM, float MinM, float MaxM, bool bAnywhere, EMFTrafficRole TrafficRole)
{
	// A point in the ring round the camera, evenly over its area, and a lane through its square.
	const float Radius = FMath::Sqrt(Random.FRandRange(MinM * MinM, MaxM * MaxM));
	const float Angle = Random.FRandRange(0.f, UE_TWO_PI);
	const FVector Q = EyeM + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.0);
	const int32 Cell = MFRoads::CellOf(Q.X, Q.Y, CellsPerSide, CellM);
	if (Cell == INDEX_NONE || LaneCells[Cell].IsEmpty())
	{
		return false;
	}
	const int32 Lane = LaneCells[Cell][Random.RandHelper(LaneCells[Cell].Num())];
	const FMFTrafficNetwork::FLane& L = Net.Lanes[Lane];
	if (L.NextCount == 0 || L.LengthM < 12.f || Random.FRand() > MFRoads::RankShare[L.Rank])
	{
		return false;
	}
	const float At = Random.FRandRange(4.f, L.LengthM - 4.f);
	// Not between a stop line and its junction.
	if (L.Junction != INDEX_NONE && At > Net.StopAt(Lane, INDEX_NONE) - 8.f)
	{
		return false;
	}
	FVector Direction;
	const FVector P = Net.Sample(Lane, At, &Direction);
	const double Distance = FVector::Dist2D(P, EyeM);
	if (Distance < MinM || Distance > MaxM || FVector::Dist2D(P, BikeM) < 30.0)
	{
		return false;
	}
	if (!bAnywhere && Distance < SeenM)
	{
		const FVector2D To = FVector2D(P.X - EyeM.X, P.Y - EyeM.Y).GetSafeNormal();
		if (FVector2D::DotProduct(To, EyeForward) > 0.5)
		{
			return false;       // in sight: not out of nowhere
		}
	}
	for (const FVehicle& V : Vehicles)
	{
		if (FVector::DistSquared(DrawnCentreOf(V), P) < FMath::Square(16.0))
		{
			return false;
		}
	}
	return AddVehicle(bMoto, Lane, At, L.SpeedMps * Random.FRandRange(0.55f, 0.85f), TrafficRole) != INDEX_NONE;
}

void AMFGrenobleTraffic::UpdateCrowd(const FVector& EyeM, const FVector2D& EyeForward, AMFOpenWorldBike* Bike)
{
	const FVector BikeM = Bike ? ToMetres(Bike->GetActorLocation()) : EyeM;
	// Leaving: too far from the camera, or stuck out of its sight (or for too long).
	for (int32 Index = Vehicles.Num() - 1; Index >= 0; --Index)
	{
		const FVehicle& V = Vehicles[Index];
		const FVector Centre = DrawnCentreOf(V);
		const double Distance = FVector::Dist2D(Centre, EyeM);
		const FVector2D To = FVector2D(Centre.X - EyeM.X, Centre.Y - EyeM.Y).GetSafeNormal();
		const bool bSeen = Distance < SeenM && FVector2D::DotProduct(To, EyeForward) > 0.5;
		const bool bFar = Distance > DropM && (!bQAAnywhere || FVector::Dist2D(Centre, QAFocusM) > QAFocusRangeM + 150.0);
		if (bFar || (V.StillS > 25.f && !bSeen) || V.StillS > 90.f)
		{
			if (!bFar && bQA)
			{
				UE_LOG(LogTemp, Display, TEXT("Grenoble traffic QA: a %s stuck %.0f s %.0f m away taken off"), V.bMoto ? TEXT("motorbike") : TEXT("car"), V.StillS, Distance);
			}
			if (V.Id == QAFollow)
			{
				QAFollow = 0;
			}
			RemoveVehicle(Index);
			++Dropped;
		}
	}
	// Coming in: round the camera, out of its sight or far; the first time, all round it.
	if (AgeS < 0.5f)
	{
		return;
	}
	if (!bQA)
	{
		int32 PatrolCars = 0, PatrolBikes = 0;
		for (const FVehicle& V : Vehicles)
		{
			if (V.TrafficRole == EMFTrafficRole::Police) ++(V.bMoto ? PatrolBikes : PatrolCars);
		}
		const auto Fill = [&](EMFTrafficRole TrafficRole, bool bMoto, int32 Missing)
		{
			if (!CanDraw(TrafficRole, bMoto)) return;
			for (int32 i = 0; i < 20 && Missing > 0; ++i)
			{
				if (TrySpawn(bMoto, EyeM, EyeForward, BikeM, bFilled ? SpawnMinM : 45.f, 270.f, !bFilled, TrafficRole)) --Missing;
			}
		};
		Fill(EMFTrafficRole::Police, false, PoliceCarTarget - PatrolCars);
		Fill(EMFTrafficRole::Police, true, PoliceMotoTarget - PatrolBikes);
		Fill(EMFTrafficRole::Ambulance, false, AmbulanceTarget - GetEmergencyCount(EMFTrafficRole::Ambulance, false));
	}
	int32 Cars = GetCarCount();
	int32 Motos = Vehicles.Num() - Cars;
	const int32 CarGoal = bQAAnywhere && QACarTarget > 0 ? QACarTarget : CarTarget;
	const int32 MotoGoal = MotoLooks.IsEmpty() ? 0 : MotoTarget;
	const bool bFill = !bFilled;
	const int32 Tries = bFill ? 3000 : 10;
	const int32 MaxAdd = bFill ? CarGoal + MotoGoal : 2;
	int32 Added = 0;
	for (int32 Try = 0; Try < Tries && Added < MaxAdd && (Cars < CarGoal || Motos < MotoGoal); ++Try)
	{
		const bool bMoto = Motos < MotoGoal && (Cars >= CarGoal || Random.FRand() < 0.2f);
		const FVector Centre = bQAAnywhere ? QAFocusM : EyeM;
		const float MinM = bQAAnywhere ? 25.f : bFill ? 40.f : SpawnMinM;
		const float MaxM = bQAAnywhere ? QAFocusRangeM : SpawnMaxM;
		if (TrySpawn(bMoto, Centre, EyeForward, BikeM, MinM, MaxM, bFill || bQAAnywhere))
		{
			++Added;
			(bMoto ? Motos : Cars) += 1;
		}
	}
	if (bFill)
	{
		bFilled = true;
		UE_LOG(LogTemp, Display, TEXT("Grenoble traffic: %d cars and %d motorbikes round the rider"), Cars, Motos);
		const int32 NativeRiders = Puppets.FilterByPredicate([](const FPuppet& P)
		{
			return P.bUsed && (P.MetaRider.IsValid() || P.Rig.MetaRider.IsValid());
		}).Num();
		UE_LOG(LogTemp, Display, TEXT("Grenoble pilot traffic initial: native=%d active motorbikes=%d"), NativeRiders, Motos);
	}
}

// ------------------------------------------------------------------------------------------------ drawing

void AMFGrenobleTraffic::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (FPuppet& Puppet : Puppets)
	{
		if (Puppet.MetaRider.IsValid()) Puppet.MetaRider->Destroy();
		if (Puppet.Rig.MetaRider.IsValid()) Puppet.Rig.MetaRider->Destroy();
	}
	Super::EndPlay(EndPlayReason);
}

void AMFGrenobleTraffic::UpdatePuppets(float DeltaS, const FVector& EyeM)
{
	for (FVehicle& V : Vehicles)
	{
		if (!Puppets.IsValidIndex(V.Puppet) || !Puppets[V.Puppet].Root)
		{
			continue;
		}
		FPuppet& Puppet = Puppets[V.Puppet];
		const FRotator Facing = FRotationMatrix::MakeFromX(ToLocalDirection(DirectionOf(V))).Rotator();
		FRotator Pose = Facing;
		if (V.bMoto)
		{
			// Leaning into the bends (from how fast it turns), its wheels turning.
			const float YawRate = FMath::FindDeltaAngleDegrees(V.LastYawDeg, static_cast<float>(Facing.Yaw)) / FMath::Max(DeltaS, 1e-3f);
			const float Lean = FMath::RadiansToDegrees(FMath::Atan(V.SpeedMps * FMath::DegreesToRadians(YawRate) / 9.81f));
			V.LeanDeg = FMath::FInterpTo(V.LeanDeg, FMath::Clamp(Lean, -35.f, 35.f), DeltaS, 6.f);
			Pose.Roll = V.LeanDeg;
			// Hysteresis avoids swapping expensive LODs every frame on the edge; never swap to the legacy dummy.
			const bool bNear = FVector::DistSquared2D(EyeM, V.FrontM) < FMath::Square(Puppet.bMetaNear ? 105.f : 88.f);
			if (Puppet.bMetaNear != bNear)
			{
				Puppet.bMetaNear = bNear;
				MFGrenoblePilotMount::ApplyCompactLOD(Puppet.MetaRider.Get(), bNear);
				MFGrenoblePilotMount::ApplyCompactLOD(Puppet.Rig.MetaRider.Get(), bNear);
			}
			const FMFBikeLook& Look = MotoLooks[V.Model].Look;
			V.WheelDeg = FMath::Fmod(V.WheelDeg - FMath::RadiansToDegrees(V.SpeedMps * DeltaS / FMath::Max(Look.RearWheelRadiusCm / 100.f, 0.1f)), 360.f);
			if (Puppet.RearWheel)
			{
				Puppet.RearWheel->SetRelativeRotation(FRotator(V.WheelDeg, 0.f, 0.f));
			}
			if (Puppet.FrontWheel)
			{
				Puppet.FrontWheel->SetRelativeRotation(FRotator(V.WheelDeg * Look.RearWheelRadiusCm / FMath::Max(Look.FrontWheelRadiusCm, 1.f), 0.f, 0.f));
			}
		}
		V.LastYawDeg = static_cast<float>(Facing.Yaw);
		if (Puppet.Rig.IsBuilt())
		{
			Puppet.Rig.Flash(AgeS + V.Id * 0.137, V.bUrgent, FVector::DistSquared(EyeM, V.FrontM) < FMath::Square(BeaconLightM));
			if (!V.bMoto && V.TrafficRole == EMFTrafficRole::Police)
			{
				V.WheelDeg = FMath::Fmod(V.WheelDeg - FMath::RadiansToDegrees(V.SpeedMps * DeltaS * 100.f / MFEmergency::PoliceWheelRadiusCm), 360.f);
				MFEmergency::SpinCarWheels(Puppet.Rig, V.WheelDeg);
			}
		}
		Puppet.Root->SetRelativeLocationAndRotation(ToLocal(DrawnCentreOf(V)), Pose);
	}
}

void AMFGrenobleTraffic::UpdateParked(const FVector& EyeM)
{
	if ((!ParkedMotos && !ParkedScooters) || FVector::Dist2D(EyeM, ParkedCentreM) < 20.0)
	{
		return;
	}
	ParkedCentreM = EyeM;
	TArray<FTransform> Motos;
	TArray<FTransform> Scooters;
	const int32 Reach = FMath::CeilToInt32(ParkedRangeM / CellM);
	const int32 IX = FMath::FloorToInt32((EyeM.X + MFRoads::CityHalfM) / CellM);
	const int32 IY = FMath::FloorToInt32((EyeM.Y + MFRoads::CityHalfM) / CellM);
	for (int32 Y = FMath::Max(IY - Reach, 0); Y <= FMath::Min(IY + Reach, CellsPerSide - 1); ++Y)
	{
		for (int32 X = FMath::Max(IX - Reach, 0); X <= FMath::Min(IX + Reach, CellsPerSide - 1); ++X)
		{
			for (const int32 Index : ParkedCells[Y * CellsPerSide + X])
			{
				const FMFTrafficNetwork::FParked& Spot = Net.Parked[Index];
				if (FVector::Dist2D(Spot.PositionM, EyeM) <= ParkedRangeM)
				{
					// The file's heading is anticlockwise from east; this actor's Y points south.
					(Spot.Kind == 0 ? Motos : Scooters).Emplace(FRotator(0.f, -Spot.YawDeg, 0.f), ToLocal(Spot.PositionM));
				}
			}
		}
	}
	if (ParkedMotos)
	{
		ParkedMotos->ClearInstances();
		ParkedMotos->AddInstances(Motos, false);
	}
	if (ParkedScooters)
	{
		ParkedScooters->ClearInstances();
		ParkedScooters->AddInstances(Scooters, false);
	}
}

// ------------------------------------------------------------------------------------------------ each frame

void AMFGrenobleTraffic::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UWorld* World = GetWorld();
	if (Net.Lanes.IsEmpty() || !World)
	{
		return;
	}
	const float DeltaS = FMath::Min(DeltaSeconds, 0.1f);
	AgeS += DeltaS;
	APlayerController* PC = World->GetFirstPlayerController();
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	// The traffic lives round the camera (a QA camera may be far from the bike); the bike meets it where it is.
	FVector Eye = Bike ? Bike->GetActorLocation() : FVector::ZeroVector;
	FVector Look = Bike ? Bike->GetActorForwardVector() : FVector::ForwardVector;
	if (PC && PC->PlayerCameraManager)
	{
		Eye = PC->PlayerCameraManager->GetCameraLocation();
		Look = PC->PlayerCameraManager->GetCameraRotation().Vector();
	}
	const FVector EyeM = ToMetres(Eye);
	const FVector LookM = ToMetresDirection(Look);
	const FVector2D EyeForward = FVector2D(LookM.X, LookM.Y).GetSafeNormal();
	SearchS -= DeltaS;
	if (SearchS <= 0.f && (!Buses.IsValid() || !Trams.IsValid() || !Chase.IsValid()))
	{
		SearchS = 3.f;
		if (TActorIterator<AMFPoliceChase> Found(World); Found) Chase = *Found;
		if (TActorIterator<AMFBusNetwork> Found(World); Found && !Buses.IsValid())
		{
			Buses = *Found;
		}
		if (TActorIterator<AMFTramNetwork> Found(World); Found && !Trams.IsValid())
		{
			Trams = *Found;
		}
	}
	// QA "hit": the bike cuts into the lane when the car is close.
	if (bQA && Bike && QAHitCar != 0)
	{
		if (const FVehicle* Car = FindVehicle(QAHitCar))
		{
			const FVector Front = DrawnCentreOf(*Car) + DirectionOf(*Car) * (Car->LengthM * 0.5f);
			if (FVector::Dist2D(Front, QAHitPointM) < 7.5)
			{
				QAHitCar = 0;
				Bike->WarpTo(QAWarpTo, false);
				UE_LOG(LogTemp, Display, TEXT("Grenoble traffic QA: the bike cuts into the lane, the car %.1f m away at %.0f km/h"),
					FVector::Dist2D(Front, QAHitPointM), Car->SpeedMps * 3.6f);
			}
		}
	}
	if (Bike)
	{
		TrackBike(*Bike, DeltaS);
		WatchBike(*Bike, DeltaS);
	}
	UpdateWay(DeltaS);
	UpdateVehicles(DeltaS, Bike, EyeM);
	UpdateSignals(DeltaS);
	if (Bike)
	{
		ImmuneS = FMath::Max(0.f, ImmuneS - DeltaS);
		UpdateHazards(*Bike);
	}
	UpdateCrowd(EyeM, EyeForward, Bike);
	UpdatePuppets(DeltaS, EyeM);
	UpdateSirens(EyeM, DeltaS);
	ParkedCheckS -= DeltaS;
	if (ParkedCheckS <= 0.f)
	{
		ParkedCheckS = 0.5f;
		UpdateParked(EyeM);
	}
	for (int32 Slot = 0; Slot < HornSlots.Num(); ++Slot)
	{
		FHornSlot& Horn = HornSlots[Slot];
		if (Horn.LeftS <= 0.f)
		{
			continue;
		}
		Horn.LeftS -= DeltaS;
		if (Horn.LeftS <= 0.f)
		{
			Horns[Slot]->Stop();
		}
		else if (const FVehicle* V = FindVehicle(Horn.Vehicle))
		{
			// The horn goes with the car.
			Horns[Slot]->SetRelativeLocation(ToLocal(DrawnCentreOf(*V) + DirectionOf(*V) * (V->LengthM * 0.5f) + FVector(0.0, 0.0, 1.0)));
		}
	}
	if (!bQA)
	{
		return;
	}
	// QA: the camera behind the vehicle followed; every 2 s, the traffic round the bike.
	if (QASirenStartS >= 0.f && QACamera.IsValid())
	{
		// Briefly look away from the nearby ambulance, then watch it drive out of range.
		const float Elapsed = AgeS - QASirenStartS;
		const bool bLookAway = Elapsed >= 1.f && Elapsed < 2.f;
		if (bLookAway != bQALookingAway)
		{
			bQALookingAway = bLookAway;
			QACamera->AddActorWorldRotation(FRotator(0., 180., 0.));
			UE_LOG(LogTemp, Display, TEXT("Grenoble siren camera: %s"), bLookAway ? TEXT("away") : TEXT("back"));
		}
	}
	if (QAFollow != 0 && QACamera.IsValid())
	{
		if (const FVehicle* V = FindVehicle(QAFollow))
		{
			const FVector Direction = DirectionOf(*V);
			const FVector Flat = FVector(Direction.X, Direction.Y, 0.0).GetSafeNormal();
			const FVector At = DrawnCentreOf(*V);
			const FVector EyeAt = ToWorld(At + RightOf(*V) * (V->TrafficRole == EMFTrafficRole::None ? 0. : -3.2) - Flat * (V->bMoto ? 5.5 : 10.) + FVector(0.0, 0.0, V->bMoto ? 1.9 : 5.));
			QACamera->SetActorLocationAndRotation(EyeAt, (ToWorld(At + Flat * (V->bMoto ? 2. : 6.) + FVector(0.0, 0.0, 0.8)) - EyeAt).Rotation());
		}
	}
	QALogS -= DeltaS;
	if (QALogS <= 0.f && Bike)
	{
		QALogS = 2.f;
		UE_LOG(LogTemp, Display, TEXT("Grenoble emergency QA: %d calls, %d yielded, %d chases, limit %.0f"), Calls, PulledOver, HandedOver, BikeLimitKmh);
		const FVector BikeM = ToMetres(Bike->GetActorLocation());
		const FVehicle* Near = nullptr;
		double NearM = TNumericLimits<double>::Max();
		int32 Braking = 0;
		int32 Still = 0;
		for (const FVehicle& V : Vehicles)
		{
			Braking += V.bBraking ? 1 : 0;
			Still += V.StillS > 0.f ? 1 : 0;
			const double Distance = FVector::Dist2D(DrawnCentreOf(V), BikeM);
			if (Distance < NearM)
			{
				NearM = Distance;
				Near = &V;
			}
		}
		// Vehicles drawn into each other: a point of one (front, middle, back) well inside the other's body.
		int32 Overlapping = 0;
		int32 OverlappingAtJunctions = 0;
		for (int32 A = 0; A < Vehicles.Num(); ++A)
		{
			const FVehicle& First = Vehicles[A];
			const FVector Axis = DirectionOf(First);
			const FVector Flat = FVector(Axis.X, Axis.Y, 0.0).GetSafeNormal();
			const FVector Side(Flat.Y, -Flat.X, 0.0);
			for (int32 B = 0; B < Vehicles.Num(); ++B)
			{
				const FVehicle& Second = Vehicles[B];
				if (A == B || FVector::DistSquared2D(DrawnCentreOf(First), DrawnCentreOf(Second)) > FMath::Square((First.LengthM + Second.LengthM) * 0.5 + 1.0))
				{
					continue;
				}
				bool bInside = false;
				for (const float Along : { 0.5f, 0.f, -0.5f })
				{
					const FVector D = DrawnCentreOf(Second) + DirectionOf(Second) * (Second.LengthM * Along) - DrawnCentreOf(First);
					bInside |= FMath::Abs(FVector::DotProduct(D, Flat)) < First.LengthM * 0.42 && FMath::Abs(FVector::DotProduct(D, Side)) < First.HalfWidthM * 0.85;
				}
				if (bInside)
				{
					++Overlapping;
					OverlappingAtJunctions += First.InJunction != INDEX_NONE || Second.InJunction != INDEX_NONE ? 1 : 0;
					break;
				}
			}
		}
		FString Junction;
		if (Signals.IsValidIndex(QAJunction))
		{
			const FMFTrafficSignal& Signal = Signals[QAJunction].Signal;
			Junction = FString::Printf(TEXT("; junction %d: %s %d (%.0f s)"), QAJunction, Signal.IsClearing() ? TEXT("clearing for group") : TEXT("green group"),
				Signal.IsClearing() ? Signal.Next : Signal.Green, Signal.PhaseS);
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble traffic QA: %d cars, %d motorbikes (%d braking, %d standing; %d came, %d left, %d knocks; %d drawn into another, %d of them crossing)%s; nearest %s %.1f m from the bike at %.0f km/h%s; bike %s at %.0f km/h; %.0f fps"),
			GetCarCount(), GetMotoCount(), Braking, Still, Spawned, Dropped, Knocks, Overlapping, OverlappingAtJunctions, *Junction,
			Near ? (Near->bMoto ? TEXT("motorbike") : TEXT("car")) : TEXT("-"), Near ? NearM : 0.0, Near ? Near->SpeedMps * 3.6f : 0.f,
			Near && Near->InJunction != INDEX_NONE ? TEXT(" crossing a junction") : TEXT(""),
			Bike->IsKnockedDown() ? TEXT("knocked down") : TEXT("up"), Bike->GetSpeedKmh(), DeltaSeconds > 0.f ? 1.f / DeltaSeconds : 0.f);
	}
}

// ------------------------------------------------------------------------------------------------ QA

void AMFGrenobleTraffic::StartQA(const FString& Mode)
{
	bQA = true;
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	if (!Bike || Net.Lanes.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic QA: no bike or no street"));
		return;
	}
	const auto Film = [this, World, PC](const FVector& EyeWorld, const FVector& AimWorld, float Fov)
	{
		if (ACameraActor* Camera = World->SpawnActor<ACameraActor>(EyeWorld, (AimWorld - EyeWorld).Rotation()))
		{
			Camera->GetCameraComponent()->SetFieldOfView(Fov);
			PC->SetViewTarget(Camera);
			QACamera = Camera;
		}
	};
	const auto Facing = [this](const FVector& DirectionM)
	{
		return FRotator(0.0, ToWorldVector(DirectionM).Rotation().Yaw, 0.0);
	};
	const FVector BikeM = ToMetres(Bike->GetActorLocation());
	const FVector2D Bike2D(BikeM.X, BikeM.Y);

	if (Mode == TEXT("parked"))
	{
		// The nearest group of parked two-wheelers (two or more close together), from the street beside them.
		int32 Best = INDEX_NONE;
		double BestM = 3000.0;
		for (int32 Index = 0; Index < Net.Parked.Num(); ++Index)
		{
			const FMFTrafficNetwork::FParked& Spot = Net.Parked[Index];
			const double Distance = FVector::Dist2D(Spot.PositionM, BikeM);
			if (Distance >= BestM)
			{
				continue;
			}
			const int32 Kind = Spot.Kind;
			const int32 Group = Net.Parked.FilterByPredicate([&Spot, Kind](const FMFTrafficNetwork::FParked& Other)
			{
				return Other.Kind == Kind && FVector::Dist2D(Other.PositionM, Spot.PositionM) < 6.0;
			}).Num();
			if (Group >= 2)
			{
				Best = Index;
				BestM = Distance;
			}
		}
		if (Best == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic QA: no parked group near the bike"));
			return;
		}
		const FMFTrafficNetwork::FParked& Spot = Net.Parked[Best];
		const double Yaw = FMath::DegreesToRadians(Spot.YawDeg);
		const FVector Along(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
		const FVector Out(Along.Y, -Along.X, 0.0);      // the right of the way it stands: the pavement
		Bike->WarpTo(FTransform(Facing(Along), ToWorld(Spot.PositionM - Out * 2.5 - Along * 12.0)), false);
		ParkedCentreM = FVector(1.0e9, 1.0e9, 0.0);
		Film(ToWorld(Spot.PositionM - Out * 3.6 + Along * 2.2 + FVector(0.0, 0.0, 1.5)), ToWorld(Spot.PositionM + Along * 0.6 + FVector(0.0, 0.0, 0.55)), 55.f);
		UE_LOG(LogTemp, Display, TEXT("Grenoble traffic QA (parked): %s parked at %.0f m E, %.0f m N, %.0f m from the bike"),
			Spot.Kind == 0 ? TEXT("motorbikes") : TEXT("scooters"), Spot.PositionM.X, Spot.PositionM.Y, BestM);
		return;
	}

	const bool bWitness = Mode.StartsWith(TEXT("witness"));
	const bool bPassBy = Mode == TEXT("siren");
	const bool bResponder = bPassBy || Mode.StartsWith(TEXT("police")) || Mode == TEXT("ambulance");
	if (bResponder || bWitness || Mode == TEXT("block") || Mode == TEXT("hit") || Mode == TEXT("moto"))
	{
		// A long lane near the bike on a bigger street, no junction to stop at on the stretch used.
		int32 Best = INDEX_NONE;
		double BestM = 2500.0;
		for (int32 LaneIndex = 0; LaneIndex < Net.Lanes.Num(); ++LaneIndex)
		{
			const FMFTrafficNetwork::FLane& L = Net.Lanes[LaneIndex];
			if (L.LengthM < 130.f || L.Rank < 4 || L.NextCount == 0 || L.SpeedMps < 12.f)
			{
				continue;
			}
			FVector A;
			FVector B;
			Net.Sample(LaneIndex, 10.f, &A);
			Net.Sample(LaneIndex, 100.f, &B);
			if (FVector::DotProduct(A, B) < 0.97)
			{
				continue;       // not straight
			}
			const double Distance = FVector::Dist2D(Net.Sample(LaneIndex, 90.f), BikeM);
			if (Distance < BestM)
			{
				BestM = Distance;
				Best = LaneIndex;
			}
		}
		if (Best == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic QA: no long straight lane near the bike"));
			return;
		}
		const FMFTrafficNetwork::FLane& L = Net.Lanes[Best];
		FVector Direction;
		const float BikeAt = 95.f;
		const FVector At = Net.Sample(Best, BikeAt, &Direction);
		const FVector Right(Direction.Y, -Direction.X, 0.0);
		// The stretch to itself: the other traffic near it goes.
		for (int32 Index = Vehicles.Num() - 1; Index >= 0; --Index)
		{
			if (FVector::Dist2D(DrawnCentreOf(Vehicles[Index]), At) < 160.0)
			{
				RemoveVehicle(Index);
			}
		}
		if (bWitness || bResponder)
		{
			const bool bMoto = Mode.EndsWith(TEXT("moto"));
			const auto TrafficRole = bPassBy || Mode == TEXT("ambulance") ? EMFTrafficRole::Ambulance : EMFTrafficRole::Police;
			const int32 Unit = AddVehicle(bMoto, Best, 20.f, bWitness ? 3.f : 12.f, TrafficRole);
			if (Unit == INDEX_NONE) return;
			FVehicle& V = Vehicles[Unit];
			SetUrgent(V, true, 60.f);
			if (bWitness)
			{
				Bike->WarpTo(FTransform(Facing(Direction), ToWorld(Net.Sample(Best, 36.f))), false);
				bQAWitnessFine = Mode == TEXT("witnessfine");
				V.Offence = EMFOffence::Speeding;
				V.OffenceKmh = 96.f;
				V.OffenceLimitKmh = 50.f;
				V.ReactS = PatrolReactS;
			}
			else
			{
				QAFollow = bPassBy ? 0 : V.Id;
				if (bPassBy) QASirenStartS = AgeS;
				Bike->WarpTo(FTransform(Facing(Direction), ToWorld(Net.Sample(Best, 5.f) + Right * 4.)), false);
				Film(ToWorld(Net.Sample(Best, 10.f) + FVector::UpVector * 4.), ToWorld(V.FrontM), 70.f);
				if (!bPassBy)
				{
					for (int32 k = 0; k < 4; ++k) AddVehicle(false, Best, 46.f + k * 15.f, 5.f);
				}
			}
			UE_LOG(LogTemp, Display, TEXT("Grenoble emergency QA: %s ready"), *Mode);
			return;
		}
		if (Mode == TEXT("moto"))
		{
			if (MotoLooks.IsEmpty())
			{
				UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic QA: no motorbike look"));
				return;
			}
			const int32 Index = AddVehicle(true, Best, 20.f, L.SpeedMps * 0.8f);
			QAFollow = Vehicles[Index].Id;
			Bike->WarpTo(FTransform(Facing(Direction), ToWorld(Net.Sample(Best, 5.f) + Right * (KerbOf(Best) + 0.8f))), false);
			Film(ToWorld(Net.Sample(Best, 12.f) + FVector(0.0, 0.0, 2.0)), ToWorld(Net.Sample(Best, 24.f) + FVector(0.0, 0.0, 0.8)), 70.f);
			UE_LOG(LogTemp, Display, TEXT("Grenoble traffic QA (moto): a motorbike on a %.0f m lane at %.0f km/h, followed"), L.LengthM, L.SpeedMps * 3.6f);
			return;
		}
		// "block": 70 m back; "hit": about 5 s from the bike at its speed (the cut-in then comes near the picture, 20 s in).
		const float Back = Mode == TEXT("hit") ? FMath::Min(L.SpeedMps * 5.f + 7.5f, BikeAt - 2.f) : 70.f;
		const int32 Index = AddVehicle(false, Best, BikeAt - Back, L.SpeedMps);
		if (Index == INDEX_NONE)
		{
			return;
		}
		FVehicle& Car = Vehicles[Index];
		Car.Keen = 1.f;
		if (Mode == TEXT("block"))
		{
			// In the lane, facing the car: it stops short of the bike and sounds its horn.
			Bike->WarpTo(FTransform(Facing(-Direction), ToWorld(At)), false);
		}
		else
		{
			// On the pavement, then into the lane when the car is 7.5 m away: too late for it to stop.
			const float Kerb = KerbOf(Best);
			Bike->WarpTo(FTransform(Facing(-Right), ToWorld(At + Right * (Kerb + 1.2f))), false);
			QAWarpTo = FTransform(Facing(-Right), ToWorld(At));
			QAHitPointM = At;
			QAHitCar = Car.Id;
		}
		if (Mode == TEXT("block"))
			Film(ToWorld(At - Right * 9.0 + Direction * 6.0 + FVector(0.0, 0.0, 3.0)), ToWorld(At - Direction * 8.0 + FVector(0.0, 0.0, 1.2)), 65.f);
		UE_LOG(LogTemp, Display, TEXT("Grenoble traffic QA (%s): the bike at %.0f m E, %.0f m N on a %.0f m lane; a car %.0f m back at %.0f km/h"),
			*Mode, At.X, At.Y, L.LengthM, Back, L.SpeedMps * 3.6f);
		return;
	}

	// A busy junction near the bike: big streets, several groups taking turns.
	TArray<uint8> TopRank;
	TopRank.Init(0, Net.Junctions.Num());
	for (const FMFTrafficNetwork::FLane& L : Net.Lanes)
	{
		if (L.Junction != INDEX_NONE)
		{
			TopRank[L.Junction] = FMath::Max(TopRank[L.Junction], L.Rank);
		}
	}
	int32 Best = INDEX_NONE;
	double BestScore = -TNumericLimits<double>::Max();
	for (int32 Junction = 0; Junction < Net.Junctions.Num(); ++Junction)
	{
		const FMFTrafficNetwork::FJunction& J = Net.Junctions[Junction];
		const double Distance = FVector2D::Distance(J.CentreM, Bike2D);
		if (J.GroupCount < 2 || Distance > 2000.0)
		{
			continue;
		}
		const double Score = TopRank[Junction] * 100.0 + FMath::Min(J.GroupCount, 3) * 30.0 - Distance / 20.0;
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Junction;
		}
	}
	if (Best == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble traffic QA: no junction taking turns near the bike"));
		return;
	}
	// Its main approach: the bike at the kerb 25 m before the stop line.
	int32 Approach = INDEX_NONE;
	for (int32 LaneIndex = 0; LaneIndex < Net.Lanes.Num(); ++LaneIndex)
	{
		const FMFTrafficNetwork::FLane& L = Net.Lanes[LaneIndex];
		if (L.Junction == Best && L.LengthM > 45.f && (Approach == INDEX_NONE || L.Rank > Net.Lanes[Approach].Rank
			|| (L.Rank == Net.Lanes[Approach].Rank && L.Group < Net.Lanes[Approach].Group)))
		{
			Approach = LaneIndex;
		}
	}
	const FMFTrafficNetwork::FJunction& J = Net.Junctions[Best];
	const FVector Centre(J.CentreM.X, J.CentreM.Y, 0.0);
	FVector Direction(1.0, 0.0, 0.0);
	FVector Stand = Centre;
	if (Approach != INDEX_NONE)
	{
		const float Stop = Net.StopAt(Approach, INDEX_NONE);
		const FVector OnLane = Net.Sample(Approach, Stop - 25.f, &Direction);
		Stand = OnLane + FVector(Direction.Y, -Direction.X, 0.0) * (KerbOf(Approach) + 0.9f);
	}
	const FVector Ground = Approach != INDEX_NONE ? Net.Sample(Approach, Net.Lanes[Approach].LengthM) : Centre;
	QAJunction = Best;
	bQAAnywhere = true;
	QAFocusM = FVector(Centre.X, Centre.Y, Ground.Z);
	QAFocusRangeM = 260.f;
	QACarTarget = 70;
	Bike->WarpTo(FTransform(Facing(Direction), ToWorld(Stand)), false);
	if (Mode == TEXT("aerial"))
	{
		Film(ToWorld(QAFocusM - Direction * 32.0 + FVector(0.0, 0.0, 26.0)), ToWorld(QAFocusM), 62.f);
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble traffic QA (%s): junction %d at %.0f m E, %.0f m N (%d groups, best street rank %d), the bike %.0f m before it"),
		Mode.IsEmpty() ? TEXT("view") : *Mode, Best, Centre.X, Centre.Y, J.GroupCount, TopRank[Best], FVector::Dist2D(Stand, Centre));
}


bool AMFGrenobleTraffic::CanDraw(EMFTrafficRole TrafficRole, bool bMoto) const
{
	if (TrafficRole == EMFTrafficRole::Police) return bMoto ? MotoLooks.IsValidIndex(PoliceMotoLook) : bPoliceCar;
	return TrafficRole != EMFTrafficRole::Ambulance || (!bMoto && bCarModel[BoxTruck]);
}

int32 AMFGrenobleTraffic::GetEmergencyCount(EMFTrafficRole TrafficRole, bool bUrgentOnly) const
{
	int32 Count = 0;
	for (const FVehicle& V : Vehicles)
	{
		if (V.TrafficRole == TrafficRole && (!bUrgentOnly || V.bUrgent)) ++Count;
	}
	return Count;
}

FVector AMFGrenobleTraffic::RightOf(const FVehicle& V)
{
	const FVector D = DirectionOf(V);
	return FVector(D.Y, -D.X, 0.).GetSafeNormal();
}

FVector AMFGrenobleTraffic::DrawnCentreOf(const FVehicle& V)
{
	return CentreOf(V) + RightOf(V) * V.SideM;
}

float AMFGrenobleTraffic::KerbOf(int32 Lane) const
{
	const auto& L = Net.Lanes[Lane];
	return L.bOneWay ? 2.8f : FMath::Max(0.28f * L.WidthM, 2.f);
}

void AMFGrenobleTraffic::SetUrgent(FVehicle& V, bool bOn, float ForS)
{
	if (bOn && !V.bUrgent) ++Calls;
	V.bUrgent = bOn;
	V.UrgentS = ForS;
}

void AMFGrenobleTraffic::UpdateWay(float DeltaS)
{
	++FrameNo;
	Urgents.Reset();
	for (int32 i = 0; i < Vehicles.Num(); ++i)
	{
		FVehicle& V = Vehicles[i];
		V.SideGoalM = 0.f;
		if (V.bUrgent && (V.UrgentS -= DeltaS) <= 0.f) SetUrgent(V, false, 0.f);
		else if (!bQA && !V.bUrgent && V.TrafficRole != EMFTrafficRole::None &&
			Random.FRand() < DeltaS / (V.TrafficRole == EMFTrafficRole::Police ? 125.f : 40.f))
		{
			SetUrgent(V, true, Random.FRandRange(15.f, 30.f));
		}
		if (!V.bUrgent) continue;
		Urgents.Add({FVector2D(CentreOf(V)), FVector2D(DirectionOf(V)).GetSafeNormal(), V.HalfWidthM, i});
		FPlan Preview;
		Plan(V, Preview);
		for (int32 k = 0; k < Preview.StopCount; ++k)
		{
			const FStopLine& Stop = Preview.Stops[k];
			if (Stop.AheadM < UrgentJunctionM) Signals[Stop.Junction].UrgentFrame = FrameNo;
		}
	}
	if (Chase.IsValid() && Chase->IsChasing())
	{
		Urgents.Add({FVector2D(ToMetres(Chase->GetActorLocation())),
			FVector2D(ToMetresDirection(Chase->GetActorForwardVector())).GetSafeNormal(), Chase->IsMotoPatrol() ? 0.45f : 1.f, INDEX_NONE});
	}
	for (FVehicle& V : Vehicles)
	{
		const bool bWasYielding = V.bYielding;
		V.bYielding = false;
		if (V.bUrgent || V.Route.IsEmpty()) continue;
		const FVector2D D = FVector2D(DirectionOf(V)).GetSafeNormal();
		for (const FUrgent& U : Urgents)
		{
			const double Z = U.Vehicle == INDEX_NONE ? ToMetres(Chase->GetActorLocation()).Z : Vehicles[U.Vehicle].FrontM.Z;
			if (FMath::Abs(Z - V.FrontM.Z) > 3.) continue;
			// Keep both lateral offsets until the back of the responder clears the other bumper.
			const float Length = U.Vehicle == INDEX_NONE ? 5.f : Vehicles[U.Vehicle].LengthM;
			const float Clearance = 0.5f * (V.LengthM + Length) + 2.f;
			if (!FMFEmergencyWay::MakesWay(FVector2D(CentreOf(V)), D, U.PointM, U.Direction, Clearance)) continue;
			V.SideGoalM = FMFEmergencyWay::PullOverM(KerbOf(V.Route[0]), V.HalfWidthM);
			V.bYielding = true;
			if (!bWasYielding) ++PulledOver;
			if (U.Vehicle != INDEX_NONE && FVector2D::DotProduct(D, U.Direction) > 0.7)
			{
				FVehicle& Responder = Vehicles[U.Vehicle];
				Responder.SideGoalM = FMath::Min(Responder.SideGoalM, -FMFEmergencyWay::PassM(U.HalfWidthM, V.HalfWidthM, V.SideGoalM));
			}
		}
	}
}

void AMFGrenobleTraffic::BuildSirens()
{
	bPoliceCar = true;
	SirenFor.SetNumZeroed(SirenCount);
	for (int32 i = 0; i < SirenCount; ++i)
	{
		auto* Wave = NewObject<UMFSirenWave>(this);
		auto* Audio = NewObject<UAudioComponent>(this);
		Audio->SetupAttachment(Root);
		Audio->bAutoActivate = false;
		Audio->bAllowSpatialization = true;
		Audio->bOverrideAttenuation = true;
		Audio->AttenuationOverrides.bAttenuate = true;
		Audio->AttenuationOverrides.bSpatialize = true;
		Audio->AttenuationOverrides.AttenuationShapeExtents = FVector(800., 0., 0.);
		Audio->AttenuationOverrides.FalloffDistance = (SirenRangeM - 8.f) * 100.f;
		Audio->SetVolumeMultiplier(0.16f);
		Audio->SetSound(Wave);
		Audio->RegisterComponent();
		Sirens.Add(Audio);
		SirenWaves.Add(Wave);
	}
}

void AMFGrenobleTraffic::UpdateSirens(const FVector& EyeM, float DeltaS)
{
	// Pursuits keep their own directional sound. Only play ambient calls the rider can see.
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	int32 Width = 0, Height = 0;
	if (PC) PC->GetViewportSize(Width, Height);
	const auto Audible = [&](const FVehicle& Unit)
	{
		if (!Unit.bUrgent || (Chase.IsValid() && Chase->IsChasing())) return false;
		const FVector SourceM = DrawnCentreOf(Unit) + FVector::UpVector * Unit.HeightM;
		if (!PC || FVector::DistSquared(SourceM, EyeM) >= FMath::Square(SirenRangeM)) return false;
		const FVector Target = ToWorld(DrawnCentreOf(Unit) + FVector::UpVector * (Unit.HeightM * 0.6));
		FVector2D Pixel;
		if (!PC->ProjectWorldLocationToScreen(Target, Pixel) ||
			Pixel.X < 0. || Pixel.Y < 0. || Pixel.X >= Width || Pixel.Y >= Height) return false;
		return !GetWorld()->LineTraceTestByChannel(ToWorld(EyeM), Target, ECC_Visibility,
				FCollisionQueryParams(SCENE_QUERY_STAT(MFTrafficSiren), false, this));
	};
	for (int32 i = 0; i < Sirens.Num(); ++i)
	{
		FVehicle* V = SirenFor[i] ? FindVehicle(SirenFor[i]) : nullptr;
		if (!V || !Audible(*V))
		{
			if (SirenFor[i])
			{
				Sirens[i]->Stop();
				if (bQA) UE_LOG(LogTemp, Display, TEXT("Grenoble ambient siren OFF, %.1f m"), V ? FVector::Dist(EyeM, V->FrontM) : -1.);
			}
			SirenFor[i] = 0;
			V = nullptr;
			double Best = SirenRangeM;
			for (FVehicle& Candidate : Vehicles)
			{
				if (!Audible(Candidate) || SirenFor.Contains(Candidate.Id)) continue;
				const double Distance = FVector::Dist(EyeM, Candidate.FrontM);
				if (Distance < Best)
				{
					V = &Candidate;
					Best = Distance;
				}
			}
			if (!V) continue;
			SirenFor[i] = V->Id;
			if (bQA) UE_LOG(LogTemp, Display, TEXT("Grenoble ambient siren ON, %.1f m"), Best);
			using namespace MFEmergency;
			if (V->TrafficRole == EMFTrafficRole::Ambulance) SirenWaves[i]->SetTones(AmbulanceLowHz, AmbulanceHighHz, AmbulanceToneS);
			else SirenWaves[i]->SetTones(PoliceLowHz, PoliceHighHz, PoliceToneS);
		}
		Sirens[i]->SetRelativeLocation(ToLocal(DrawnCentreOf(*V) + FVector::UpVector * V->HeightM));
		if (!Sirens[i]->IsPlaying()) Sirens[i]->FadeIn(0.25f, 1.f);
	}
}

float AMFGrenobleTraffic::GetBikeLimitKmh() const
{
	return BikeLimitKmh;
}

void AMFGrenobleTraffic::TrackBike(AMFOpenWorldBike& Bike, float DeltaS)
{
	BikeSearchS -= DeltaS;
	if (BikeSearchS > 0.f) return;
	BikeSearchS = 0.08f;
	const FVector P = ToMetres(Bike.GetActorLocation());
	const FVector D = ToMetresDirection(Bike.GetActorForwardVector());
	int32 Best = INDEX_NONE;
	double Score = 12.;
	float At = 0.f;
	for (int32 x = -1; x <= 1; ++x)
	for (int32 y = -1; y <= 1; ++y)
	{
		const int32 Cell = MFRoads::CellOf(P.X + x * CellM, P.Y + y * CellM, CellsPerSide, CellM);
		if (!LaneCells.IsValidIndex(Cell)) continue;
		for (int32 Id : LaneCells[Cell])
		{
			const auto& L = Net.Lanes[Id];
			for (int32 k = L.FirstPoint + 1; k < L.FirstPoint + L.PointCount; ++k)
			{
				const FVector A = Net.Points[k-1], B = Net.Points[k];
				const FVector Q = FMath::ClosestPointOnSegment(P, A, B);
				const double Dist = FVector::DistSquared2D(P, Q);
				if (Dist > Score || FMath::Abs(P.Z - Q.Z) > 3.) continue;
				const double Dot = D.Dot((B-A).GetSafeNormal());
				if (Dot < 0.45 || Dist + 6. * (1.-Dot) >= Score) continue;
				Score = Dist + 6. * (1.-Dot);
				Best = Id;
				At = Net.AlongM[k-1] + FVector::Dist(A, Q);
			}
		}
	}
	if (Best != BikeLane || RedAheadM < 0.f) RedSinceS = AgeS;
	RedAheadM = -1.f;
	if (Best != INDEX_NONE)
	{
		const auto& Approach = Net.Lanes[Best];
		if (Approach.Junction != INDEX_NONE)
		{
			const auto& J = Signals[Approach.Junction];
			if (J.Demand && !J.Signal.IsGreen(Approach.Group)) RedAheadM = Net.StopAt(Best, INDEX_NONE) - At;
		}
	}
	BikeLimitKmh = Best == INDEX_NONE ? 0.f : FMath::RoundToFloat(Net.Lanes[Best].SpeedMps * 3.6f);
	if (Best != INDEX_NONE && AgeS - RedSinceS > 0.6f && Best == BikeLane && At > BikeLaneS && At - BikeLaneS < 12.f)
	{
		const auto& L = Net.Lanes[Best];
		const float Line = Net.StopAt(Best, INDEX_NONE);
		if (L.Junction != INDEX_NONE && BikeLaneS < Line && At >= Line && Bike.GetSpeedKmh() > FMFPatrolWatch::RedLightKmh)
		{
			const auto& J = Signals[L.Junction];
			if (J.Demand && !J.Signal.IsGreen(L.Group))
			{
				RanRedAgeS = AgeS;
				RanRedKmh = Bike.GetSpeedKmh();
			}
		}
	}
	BikeLane = Best;
	BikeLaneS = At;
}

void AMFGrenobleTraffic::WatchBike(AMFOpenWorldBike& Bike, float DeltaS)
{
	const FVector P = ToMetres(Bike.GetActorLocation());
	for (int32 i = 0; i < Vehicles.Num(); ++i)
	{
		FVehicle& V = Vehicles[i];
		if (V.TrafficRole != EMFTrafficRole::Police) continue;
		if (!Chase.IsValid() || !Chase->IsFreeForPatrol() || Bike.IsVivyRide())
		{
			V.Offence = EMFOffence::None;
			V.SpeedingS = V.WheelieS = 0.f;
			continue;
		}
		if (V.Offence != EMFOffence::None)
		{
			if ((V.ReactS -= DeltaS) <= 0.f && HandOver(i)) return;
			continue;
		}
		const FVector From = DrawnCentreOf(V);
		const bool bSees = !V.bUrgent && FMath::Abs(P.Z - From.Z) < 4. &&
			FMFPatrolWatch::Sees(FVector2D(From), FVector2D(DirectionOf(V)).GetSafeNormal(), FVector2D(P)) &&
			!GetWorld()->LineTraceTestByChannel(ToWorld(From + FVector::UpVector * 1.4),
				Bike.GetActorLocation() + FVector::UpVector * 60., ECC_Visibility,
				FCollisionQueryParams(SCENE_QUERY_STAT(MFPatrolSight), false, &Bike));
		const float Speed = Bike.GetSpeedKmh();
		V.SpeedingS = bSees && BikeLimitKmh > 0.f && FMFPatrolWatch::IsSpeeding(Speed, BikeLimitKmh) ? V.SpeedingS + DeltaS : 0.f;
		V.WheelieS = bSees && Speed > FMFPatrolWatch::WheelieKmh && Bike.GetWheelieDeg() > 15.f ? V.WheelieS + DeltaS : 0.f;
		if (bSees && AgeS - RanRedAgeS < 0.2f) V.Offence = EMFOffence::RedLight;
		else if (V.SpeedingS >= FMFPatrolWatch::SpeedingS) V.Offence = EMFOffence::Speeding;
		else if (V.WheelieS >= FMFPatrolWatch::WheelieS) V.Offence = EMFOffence::Wheelie;
		else continue;
		V.OffenceKmh = V.Offence == EMFOffence::RedLight ? RanRedKmh : Speed;
		V.OffenceLimitKmh = BikeLimitKmh;
		V.ReactS = PatrolReactS;
		SetUrgent(V, true, PatrolReactS + 1.f);
	}
}

bool AMFGrenobleTraffic::HandOver(int32 Index)
{
	const FVehicle& V = Vehicles[Index];
	if (!Chase->StartFromPatrol(ToWorld(DrawnCentreOf(V)), ToWorldVector(DirectionOf(V)).GetSafeNormal(),
		V.SpeedMps, V.bMoto, V.Offence, V.OffenceKmh, V.OffenceLimitKmh)) return false;
	if (bQA) Chase->SetPatrolQA(!bQAWitnessFine, true);
	RemoveVehicle(Index);
	++HandedOver;
	return true;
}
