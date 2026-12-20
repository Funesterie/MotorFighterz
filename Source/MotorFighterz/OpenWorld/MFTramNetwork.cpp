// MotorFighterz — the trams of Grenoble.

#include "MFTramNetwork.h"

#include "Algo/BinarySearch.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MFCityGenerator.h"
#include "MFGarageSubsystem.h"
#include "MFGrenobleMap.h"
#include "MFOpenWorldBike.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MFTram
{
	/** The detailed city (m either side of place Victor-Hugo): beyond it there are no streets, so no rails and no trams. */
	constexpr double CityHalfM = 3600.0;
	constexpr double TileM = 1000.0;
	/** Standard gauge: each rail's middle this far from the track's axis (m); a rail head this wide, standing out of the
	 *  road this much, its sides going this far down so a road a little higher or lower never shows a gap. */
	constexpr double RailOffsetM = 0.7175;
	constexpr double RailHalfWidthM = 0.036;
	constexpr double RailTopM = 0.025;
	constexpr double RailFootM = -0.1;
	/** The platforms: their width, and how deep the slab goes under its top to meet the ground. */
	constexpr double PlatformWidthM = 2.9;
	constexpr double PlatformDepthM = 0.85;
	/** The tram-only bridges: a deck under the rails. */
	constexpr double DeckWidthM = 4.4;
	constexpr double DeckDepthM = 0.5;
	/** The bell at a level crossing: the tram this close to it, the bike this close to the crossing. */
	constexpr float CrossingAheadM = 25.f;
	constexpr float CrossingNearM = 60.f;
	constexpr float BellRestS = 2.5f;
	constexpr float CrossingRestS = 6.f;
	/** Trams nearer the bike than this are checked for the bell and the bumper (m). */
	constexpr double HazardRangeM = 90.0;
	/** Once back up after a knock-down, the bike is left alone this long. */
	constexpr float ImmuneAfterS = 1.f;
	/** Beyond this from the camera, a tram's headlight beam is off (m). */
	constexpr double BeamRangeM = 250.0;
	const FLinearColor TramWhite(0.74f, 0.75f, 0.77f);
	const FLinearColor Ink(0.012f, 0.012f, 0.016f);
	/** The gong's partials: a bell's, the high ones dying first. */
	const float Ratios[] = { 1.f, 2.f, 2.76f, 3.9f, 5.4f };
	const float Amplitudes[] = { 0.6f, 0.24f, 0.32f, 0.12f, 0.08f };
	const float DecaysS[] = { 0.55f, 0.35f, 0.3f, 0.18f, 0.12f };

	enum ETramMaterial : int32 { Shell, Glazing, Dark, Windscreen, SignPanel, HeadLamp, TailLamp, TramMaterialCount };
	/** Mesh sections of a body: the materials above, plus the line's band and the square behind its letter. */
	enum EBodySection : int32 { SecShell, SecWindows, SecBand, SecDark, SecWindscreen, SecSign, SecLamps, SecSquare, SecCount };

	/** Distance from P to the segment AB. */
	double DistToSegment(const FVector& P, const FVector& A, const FVector& B)
	{
		const FVector AB = B - A;
		const double Length2 = AB.SizeSquared();
		const double T = Length2 > UE_SMALL_NUMBER ? FMath::Clamp(FVector::DotProduct(P - A, AB) / Length2, 0.0, 1.0) : 0.0;
		return FVector::Dist(P, A + AB * T);
	}

	/** Keeps the points a polyline needs: each dropped one is within ToleranceM of the chord that replaces it. */
	TArray<FVector> Simplify(const TArray<FVector>& Points, double ToleranceM, double MaxGapM)
	{
		if (Points.Num() < 3)
		{
			return Points;
		}
		TArray<FVector> Out;
		Out.Add(Points[0]);
		int32 Anchor = 0;
		for (int32 i = 2; i < Points.Num(); ++i)
		{
			bool bFits = FVector::Dist(Points[Anchor], Points[i]) <= MaxGapM;
			for (int32 k = Anchor + 1; k < i && bFits; ++k)
			{
				bFits = DistToSegment(Points[k], Points[Anchor], Points[i]) <= ToleranceM;
			}
			if (!bFits)
			{
				Anchor = i - 1;
				Out.Add(Points[Anchor]);
			}
		}
		Out.Add(Points.Last());
		return Out;
	}

	/** A quad (corners in order round it) facing Normal. Unreal's front faces: the cross product of the first two edges
	 *  points away from the viewer (as Tools/Grenoble/build_grenoble.py writes the map). */
	void AddQuad(FProcMeshSection& Section, const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Normal)
	{
		const int32 Base = Section.ProcVertexBuffer.Num();
		const FVector Tangent = (B - A).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		for (const FVector& P : { A, B, C, D })
		{
			FProcMeshVertex& Vertex = Section.ProcVertexBuffer.AddDefaulted_GetRef();
			Vertex.Position = P;
			Vertex.Normal = Normal;
			Vertex.Tangent = FProcMeshTangent(Tangent, false);
			Vertex.Color = FColor::White;
			Vertex.UV0 = FVector2D::ZeroVector;
			Section.SectionLocalBox += P;
		}
		const bool bFlip = FVector::DotProduct(FVector::CrossProduct(B - A, C - A), Normal) > 0.0;
		const uint32 Corners[6] = { 0, 1, 2, 0, 2, 3 };
		for (int32 k = 0; k < 6; k += 3)
		{
			Section.ProcIndexBuffer.Add(Base + Corners[k]);
			Section.ProcIndexBuffer.Add(Base + Corners[bFlip ? k + 2 : k + 1]);
			Section.ProcIndexBuffer.Add(Base + Corners[bFlip ? k + 1 : k + 2]);
		}
	}

	/** A box (cm) set in a frame: its centre and size in the frame's axes, all six faces out. */
	void AddBox(FProcMeshSection& Section, const FTransform& Frame, const FVector& Centre, const FVector& Size)
	{
		const FVector H = Size * 0.5;
		const FVector Axes[3] = { FVector::XAxisVector, FVector::YAxisVector, FVector::ZAxisVector };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const FVector U = Axes[(Axis + 1) % 3] * H[(Axis + 1) % 3];
			const FVector V = Axes[(Axis + 2) % 3] * H[(Axis + 2) % 3];
			for (const double Side : { -1.0, 1.0 })
			{
				const FVector N = Axes[Axis] * Side;
				const FVector Face = Centre + N * H[Axis];
				AddQuad(Section, Frame.TransformPosition(Face - U - V), Frame.TransformPosition(Face + U - V),
					Frame.TransformPosition(Face + U + V), Frame.TransformPosition(Face - U + V), Frame.TransformVectorNoScale(N));
			}
		}
	}

	/** A box (cm), all six faces out. */
	void AddBox(FProcMeshSection& Section, const FVector& Centre, const FVector& Size)
	{
		AddBox(Section, FTransform::Identity, Centre, Size);
	}

	/** Instance transform that makes the 1 m engine cube this box (cm), in a frame. */
	FTransform Box(const UStaticMesh& Mesh, const FTransform& Frame, const FVector& Centre, const FVector& Size)
	{
		const FBoxSphereBounds Bounds = Mesh.GetBounds();
		const FVector Scale = Size / (2.0 * Bounds.BoxExtent.ComponentMax(FVector(0.01)));
		const FVector At = Frame.TransformPosition(Centre) - Frame.GetRotation().RotateVector(Bounds.Origin * Scale);
		return FTransform(Frame.GetRotation(), At, Scale);
	}

	/** "#3376B8" -> the line's colour. */
	FLinearColor ColourOf(const FString& Hex)
	{
		return FLinearColor(FColor::FromHex(Hex));
	}
}

// ------------------------------------------------------------------------------------------------ path, timetable

void FMFTramPath::Build(TArray<FVector> InPoints)
{
	Points = MoveTemp(InPoints);
	AlongM.SetNumUninitialized(Points.Num());
	double Run = 0.0;
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		if (i > 0)
		{
			Run += FVector::Dist(Points[i - 1], Points[i]);
		}
		AlongM[i] = Run;
	}
}

double FMFTramPath::Wrap(double DistanceM) const
{
	const double Length = GetLengthM();
	if (Length <= 0.0)
	{
		return 0.0;
	}
	const double D = FMath::Fmod(DistanceM, Length);
	return D < 0.0 ? D + Length : D;
}

FVector FMFTramPath::Sample(double DistanceM, FVector* OutDirection) const
{
	if (Points.Num() < 2)
	{
		if (OutDirection) *OutDirection = FVector::ForwardVector;
		return Points.IsEmpty() ? FVector::ZeroVector : Points[0];
	}
	const double D = Wrap(DistanceM);
	const int32 Next = FMath::Clamp(Algo::UpperBound(AlongM, D), 1, Points.Num() - 1);
	const int32 Prev = Next - 1;
	const double Span = AlongM[Next] - AlongM[Prev];
	const double Alpha = Span > UE_KINDA_SMALL_NUMBER ? FMath::Clamp((D - AlongM[Prev]) / Span, 0.0, 1.0) : 0.0;
	if (OutDirection)
	{
		const FVector Flat(Points[Next].X - Points[Prev].X, Points[Next].Y - Points[Prev].Y, 0.0);
		*OutDirection = Flat.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	}
	return FMath::Lerp(Points[Prev], Points[Next], Alpha);
}

float FMFTramTimetable::DriveS(double GapM) const
{
	if (GapM <= 0.0)
	{
		return 0.f;
	}
	const double V = TopMps;
	const double A = AccelMps2;
	const double B = BrakeMps2;
	if (GapM >= V * V / (2.0 * A) + V * V / (2.0 * B))
	{
		return static_cast<float>(GapM / V + V / (2.0 * A) + V / (2.0 * B));
	}
	const double Peak = FMath::Sqrt(2.0 * GapM * A * B / (A + B));
	return static_cast<float>(Peak / A + Peak / B);
}

double FMFTramTimetable::DrivenM(double GapM, double TimeS, float* OutSpeedMps) const
{
	const double A = AccelMps2;
	const double B = BrakeMps2;
	const double Total = DriveS(GapM);
	double Peak = TopMps;
	if (GapM < Peak * Peak / (2.0 * A) + Peak * Peak / (2.0 * B))
	{
		Peak = FMath::Sqrt(FMath::Max(0.0, 2.0 * GapM * A * B / (A + B)));
	}
	const double Up = Peak / A;
	const double Down = Peak / B;
	const double Cruise = FMath::Max(0.0, Total - Up - Down);
	double Driven = 0.0;
	double Speed = 0.0;
	if (TimeS <= 0.0 || GapM <= 0.0)
	{
	}
	else if (TimeS >= Total)
	{
		Driven = GapM;
	}
	else if (TimeS < Up)
	{
		Driven = 0.5 * A * TimeS * TimeS;
		Speed = A * TimeS;
	}
	else if (TimeS < Up + Cruise)
	{
		Driven = 0.5 * A * Up * Up + Peak * (TimeS - Up);
		Speed = Peak;
	}
	else
	{
		const double Left = Total - TimeS;
		Driven = GapM - 0.5 * B * Left * Left;
		Speed = B * Left;
	}
	if (OutSpeedMps)
	{
		*OutSpeedMps = static_cast<float>(Speed);
	}
	return FMath::Clamp(Driven, 0.0, FMath::Max(GapM, 0.0));
}

int32 FMFTramTimetable::TramsFor(double InLoopS, double HeadwayS)
{
	return HeadwayS > 0.0 ? FMath::Max(1, FMath::RoundToInt32(InLoopS / HeadwayS)) : 1;
}

double FMFTramTimetable::WrapM(double DistanceM) const
{
	if (LoopM <= 0.0)
	{
		return DistanceM;
	}
	const double D = FMath::Fmod(DistanceM, LoopM);
	return D < 0.0 ? D + LoopM : D;
}

bool FMFTramTimetable::Build(double InLoopM, TArray<FMFTramHalt> Halts)
{
	Legs.Reset();
	LoopM = InLoopM;
	LoopS = 0.0;
	if (Halts.IsEmpty() || LoopM <= 0.0)
	{
		return false;
	}
	Halts.Sort([](const FMFTramHalt& A, const FMFTramHalt& B) { return A.AtM < B.AtM; });
	double Head = Halts.Last().AtM + Halts.Last().JumpM - LoopM;
	for (FMFTramHalt& Halt : Halts)
	{
		FLeg& Leg = Legs.AddDefaulted_GetRef();
		Leg.StartS = LoopS;
		Leg.FromM = Head;
		Leg.GapM = FMath::Max(0.0, Halt.AtM - Head);
		Leg.DriveS = DriveS(Leg.GapM);
		LoopS += Leg.DriveS + Halt.WaitS;
		Head = FMath::Max(Head, Halt.AtM) + Halt.JumpM;
		Leg.Halt = MoveTemp(Halt);
	}
	return LoopS > 0.0;
}

double FMFTramTimetable::HeadAt(double TimeS, float* OutSpeedMps, int32* OutHalt) const
{
	if (Legs.IsEmpty() || LoopS <= 0.0)
	{
		if (OutSpeedMps) *OutSpeedMps = 0.f;
		if (OutHalt) *OutHalt = INDEX_NONE;
		return 0.0;
	}
	double T = FMath::Fmod(TimeS, LoopS);
	if (T < 0.0)
	{
		T += LoopS;
	}
	const int32 Index = FMath::Clamp(Algo::UpperBoundBy(Legs, T, &FLeg::StartS) - 1, 0, Legs.Num() - 1);
	const FLeg& Leg = Legs[Index];
	const double Into = T - Leg.StartS;
	float Speed = 0.f;
	const double Driven = DrivenM(Leg.GapM, Into, &Speed);
	if (OutSpeedMps) *OutSpeedMps = Into < Leg.DriveS ? Speed : 0.f;
	if (OutHalt) *OutHalt = Index;
	return WrapM(Leg.FromM + Driven);
}

double FMFTramTimetable::ArrivalS(int32 Halt) const
{
	return Legs.IsValidIndex(Halt) ? Legs[Halt].StartS + Legs[Halt].DriveS : 0.0;
}

bool FMFTramHazard::InBellCorridor(const FVector& HeadM, const FVector& DirectionM, const FVector& BikeM, float SpeedMps)
{
	const FVector Direction = FVector(DirectionM.X, DirectionM.Y, 0.0).GetSafeNormal();
	if (Direction.IsZero() || SpeedMps < 1.f)
	{
		return false;
	}
	const FVector D = BikeM - HeadM;
	const double Ahead = D.X * Direction.X + D.Y * Direction.Y;
	const double Across = FMath::Abs(D.X * Direction.Y - D.Y * Direction.X);
	return Ahead > 0.0 && Ahead < BellAheadM + SpeedMps * 1.5f && Across < BellHalfWidthM && FMath::Abs(D.Z) < 4.0;
}

bool FMFTramHazard::Touches(const FVector& LocalM)
{
	return FMath::Abs(LocalM.X) < (FMFTramConsist::BodyM + FMFTramConsist::GapM) * 0.5 + ReachAlongM
		&& FMath::Abs(LocalM.Y) < FMFTramConsist::WidthM * 0.5 + ReachAcrossM
		&& LocalM.Z > -1.0 && LocalM.Z < 4.2;
}

// ------------------------------------------------------------------------------------------------ the bell

UMFTramBellWave::UMFTramBellWave(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetSampleRate(RateHz);
	NumChannels = 1;
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = true;
	bCanProcessAsync = true;
}

int32 UMFTramBellWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	const int32 Request = Requested.Reset();
	if (Request > 0)
	{
		Strikes = Request;
		TimeS = 0.0;
	}
	OutAudio.Reset();
	OutAudio.AddUninitialized(NumSamples * static_cast<int32>(sizeof(int16)));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());
	const double StepS = 1.0 / RateHz;
	for (int32 i = 0; i < NumSamples; ++i)
	{
		float Sample = 0.f;
		for (int32 Strike = 0; Strike < Strikes; ++Strike)
		{
			const double Since = TimeS - Strike * StrikeGapS;
			if (Since < 0.0 || Since > RingS)
			{
				continue;
			}
			// A soft attack, then each partial dies away at its own pace.
			const float Attack = static_cast<float>(FMath::Min(1.0, Since / 0.004));
			for (int32 p = 0; p < UE_ARRAY_COUNT(MFTram::Ratios); ++p)
			{
				Sample += MFTram::Amplitudes[p] * Attack * static_cast<float>(FMath::Exp(-Since / MFTram::DecaysS[p])
					* FMath::Sin(UE_DOUBLE_TWO_PI * PitchHz * MFTram::Ratios[p] * Since));
			}
		}
		Out[i] = static_cast<int16>(FMath::Clamp(Sample * 0.5f, -1.f, 1.f) * 32767.f);
		TimeS += StepS;
	}
	return NumSamples;
}

// ------------------------------------------------------------------------------------------------ the network

AMFTramNetwork::AMFTramNetwork()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

void AMFTramNetwork::BeginPlay()
{
	Super::BeginPlay();
}

int32 AMFTramNetwork::GetTramCount() const
{
	int32 Count = 0;
	for (const FLine& Line : Lines)
	{
		Count += Line.TramCount;
	}
	return Count;
}

FVector AMFTramNetwork::ToMetres(const FVector& World) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(World);
	return FVector(Local.X / 100.0, -Local.Y / 100.0, Local.Z / 100.0);
}

bool AMFTramNetwork::InCity(const FVector& PointM, double HalfM)
{
	return FMath::Abs(PointM.X) < HalfM && FMath::Abs(PointM.Y) < HalfM;
}

bool AMFTramNetwork::IsHidden(const FLine& Line, double AtM)
{
	for (const FVector2D& Range : Line.Hidden)
	{
		if (AtM >= Range.X && AtM <= Range.Y)
		{
			return true;
		}
	}
	return false;
}

UMaterialInterface* AMFTramNetwork::Paint(const FLinearColor& Colour, float Roughness) const
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Base)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, const_cast<AMFTramNetwork*>(this));
	Mid->SetVectorParameterValue(TEXT("Color"), Colour);
	Mid->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	return Mid;
}

UMaterialInterface* AMFTramNetwork::Glow(const FLinearColor& Colour) const
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	if (!Base)
	{
		return Paint(Colour, 0.5f);
	}
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, const_cast<AMFTramNetwork*>(this));
	Mid->SetVectorParameterValue(TEXT("Color"), Colour);
	return Mid;
}

bool AMFTramNetwork::Load(const FString& Path, TArray<TArray<FVector>>& OutTracks, TArray<TArray<FVector>>& OutDecks)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble trams: no network file at %s (build it with Tools/Grenoble/build_grenoble_tram.py): no trams"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Document;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	const TArray<TSharedPtr<FJsonValue>>* LineItems = nullptr;
	if (!FJsonSerializer::Deserialize(Reader, Document) || !Document.IsValid() || !Document->TryGetArrayField(TEXT("lines"), LineItems) || !LineItems)
	{
		UE_LOG(LogTemp, Error, TEXT("Grenoble trams: %s is not a tram network file"), *Path);
		return false;
	}

	const auto ReadPoints = [](const TArray<TSharedPtr<FJsonValue>>& Values, TArray<FVector>& Out)
	{
		Out.Reset(Values.Num());
		for (const TSharedPtr<FJsonValue>& Value : Values)
		{
			const TArray<TSharedPtr<FJsonValue>>* P = nullptr;
			if (!Value.IsValid() || !Value->TryGetArray(P) || !P || P->Num() < 3)
			{
				return false;
			}
			Out.Emplace((*P)[0]->AsNumber(), (*P)[1]->AsNumber(), (*P)[2]->AsNumber());
		}
		return true;
	};
	const auto ReadPieces = [&ReadPoints](const FJsonObject& Object, const TCHAR* Field, TArray<TArray<FVector>>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (!Object.TryGetArrayField(Field, Items) || !Items)
		{
			return;
		}
		for (const TSharedPtr<FJsonValue>& Item : *Items)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			TArray<FVector> Piece;
			if (Item.IsValid() && Item->TryGetArray(Values) && Values && ReadPoints(*Values, Piece) && Piece.Num() >= 2)
			{
				Out.Add(MoveTemp(Piece));
			}
		}
	};

	double DwellS = 20.0;
	double LayoverS = 150.0;
	double TramLengthM = FMFTramConsist::LengthM;
	double TopMps = 13.9;
	double AccelMps2 = 1.1;
	double BrakeMps2 = 1.2;
	Document->TryGetNumberField(TEXT("dwellS"), DwellS);
	Document->TryGetNumberField(TEXT("layoverS"), LayoverS);
	Document->TryGetNumberField(TEXT("tramLengthM"), TramLengthM);
	Document->TryGetNumberField(TEXT("vmaxMps"), TopMps);
	Document->TryGetNumberField(TEXT("accelMps2"), AccelMps2);
	Document->TryGetNumberField(TEXT("brakeMps2"), BrakeMps2);
	if (!FMath::IsNearlyEqual(TramLengthM, static_cast<double>(FMFTramConsist::LengthM), 0.5))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble trams: the file's trams are %.1f m long, the game's %.1f m"), TramLengthM, FMFTramConsist::LengthM);
	}

	int32 Skipped = 0;
	for (const TSharedPtr<FJsonValue>& Value : *LineItems)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			++Skipped;
			continue;
		}
		const FJsonObject& Item = **Object;
		FLine Line;
		FString Colour;
		const TArray<TSharedPtr<FJsonValue>>* PathValues = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Termini = nullptr;
		TArray<FVector> Points;
		if (!Item.TryGetStringField(TEXT("ref"), Line.Ref) || !Item.TryGetStringField(TEXT("color"), Colour)
			|| !Item.TryGetArrayField(TEXT("path"), PathValues) || !PathValues || !ReadPoints(*PathValues, Points) || Points.Num() < 2
			|| !Item.TryGetArrayField(TEXT("termini"), Termini) || !Termini || Termini->Num() != 2)
		{
			++Skipped;
			continue;
		}
		Line.Color = MFTram::ColourOf(Colour);
		Line.Termini[0] = (*Termini)[0]->AsString();
		Line.Termini[1] = (*Termini)[1]->AsString();
		Item.TryGetNumberField(TEXT("split"), Line.SplitM);
		Item.TryGetNumberField(TEXT("headwayS"), Line.HeadwayS);
		Line.Path.Build(MoveTemp(Points));

		TArray<FMFTramHalt> Halts;
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (Item.TryGetArrayField(TEXT("stops"), Items) && Items)
		{
			for (const TSharedPtr<FJsonValue>& Stop : *Items)
			{
				const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
				if (Stop.IsValid() && Stop->TryGetArray(Pair) && Pair && Pair->Num() == 2)
				{
					Halts.Add({ (*Pair)[0]->AsNumber(), static_cast<float>(DwellS), 0.f, (*Pair)[1]->AsString() });
				}
			}
		}
		if (Item.TryGetArrayField(TEXT("folds"), Items) && Items)
		{
			for (int32 Fold = 0; Fold < Items->Num(); ++Fold)
			{
				// The first turn-back is the far end of the outbound run, the second the start of the loop.
				Halts.Add({ (*Items)[Fold]->AsNumber(), static_cast<float>(LayoverS), static_cast<float>(TramLengthM),
					Line.Termini[Fold == 0 ? 1 : 0] });
			}
		}
		if (Item.TryGetArrayField(TEXT("hidden"), Items) && Items)
		{
			for (const TSharedPtr<FJsonValue>& Range : *Items)
			{
				const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
				if (Range.IsValid() && Range->TryGetArray(Pair) && Pair && Pair->Num() == 2)
				{
					Line.Hidden.Emplace((*Pair)[0]->AsNumber(), (*Pair)[1]->AsNumber());
				}
			}
		}
		if (Item.TryGetArrayField(TEXT("crossings"), Items) && Items)
		{
			for (const TSharedPtr<FJsonValue>& Crossing : *Items)
			{
				Line.Crossings.Add(Crossing->AsNumber());
			}
			Line.Crossings.Sort();
		}
		Line.Timetable.TopMps = static_cast<float>(TopMps);
		Line.Timetable.AccelMps2 = static_cast<float>(AccelMps2);
		Line.Timetable.BrakeMps2 = static_cast<float>(BrakeMps2);
		if (!Line.Timetable.Build(Line.Path.GetLengthM(), MoveTemp(Halts)))
		{
			++Skipped;
			continue;
		}
		Line.TramCount = FMFTramTimetable::TramsFor(Line.Timetable.GetLoopS(), Line.HeadwayS);
		// Each line's trams start at their own times, so lines sharing a track do not run in pairs.
		Line.ClockOffsetS = Lines.Num() * 97.0;
		Line.BellRestS.Init(0.f, Line.TramCount);
		Line.CrossingRestS.Init(0.f, Line.TramCount);
		Lines.Add(MoveTemp(Line));
	}

	const TArray<TSharedPtr<FJsonValue>>* StationItems = nullptr;
	if (Document->TryGetArrayField(TEXT("stations"), StationItems) && StationItems)
	{
		for (const TSharedPtr<FJsonValue>& Value : *StationItems)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				continue;
			}
			const FJsonObject& Item = **Object;
			FStation Station;
			double X = 0.0, Y = 0.0, Z = 0.0;
			const TArray<TSharedPtr<FJsonValue>>* Dir = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Out = nullptr;
			if (!Item.TryGetStringField(TEXT("name"), Station.Name) || !Item.TryGetNumberField(TEXT("x"), X) || !Item.TryGetNumberField(TEXT("y"), Y)
				|| !Item.TryGetNumberField(TEXT("z"), Z) || !Item.TryGetArrayField(TEXT("dir"), Dir) || !Dir || Dir->Num() != 2
				|| !Item.TryGetArrayField(TEXT("out"), Out) || !Out || Out->Num() != 2)
			{
				continue;
			}
			Item.TryGetStringField(TEXT("lines"), Station.Lines);
			Item.TryGetNumberField(TEXT("lengthM"), Station.LengthM);
			Station.CentreM = FVector(X, Y, Z);
			Station.Direction = FVector2D((*Dir)[0]->AsNumber(), (*Dir)[1]->AsNumber()).GetSafeNormal();
			Station.Out = FVector2D((*Out)[0]->AsNumber(), (*Out)[1]->AsNumber()).GetSafeNormal();
			if (!Station.Direction.IsNearlyZero() && !Station.Out.IsNearlyZero())
			{
				Stations.Add(MoveTemp(Station));
			}
		}
	}
	ReadPieces(*Document, TEXT("tracks"), OutTracks);
	ReadPieces(*Document, TEXT("decks"), OutDecks);
	if (Skipped > 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble trams: %d damaged lines skipped in %s"), Skipped, *Path);
	}
	return Lines.Num() > 0;
}

bool AMFTramNetwork::Setup(AMFGrenobleMap& Map)
{
	const double StartS = FPlatformTime::Seconds();
	SetActorTransform(Map.GetFrameTransform());
	Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / NetworkFile);
	TArray<TArray<FVector>> Tracks;
	TArray<TArray<FVector>> Decks;
	if (!Cube || !Load(Path, Tracks, Decks))
	{
		Lines.Reset();
		return false;
	}
	BuildMaterials();
	BuildRails(Tracks);
	BuildDecks(Decks);
	BuildStations();
	BuildPuppets();
	// The radar's tracks: a point every 25 m is plenty at its scale.
	for (const TArray<FVector>& Piece : Tracks)
	{
		TArray<FVector>& Drawn = RadarTracks.AddDefaulted_GetRef();
		FVector Last = Piece[0];
		Drawn.Add(ToWorld(Last));
		for (int32 i = 1; i < Piece.Num(); ++i)
		{
			if (i == Piece.Num() - 1 || FVector::Dist2D(Piece[i], Last) > 25.0)
			{
				Last = Piece[i];
				Drawn.Add(ToWorld(Last));
			}
		}
	}
	for (const FLine& Line : Lines)
	{
		UE_LOG(LogTemp, Display, TEXT("Grenoble trams: line %s %s - %s, %.2f km loop, %d halts, %d level crossings, %.0f min round, %d trams"),
			*Line.Ref, *Line.Termini[0], *Line.Termini[1], Line.Path.GetLengthM() / 1000.0, Line.Timetable.GetHaltCount(),
			Line.Crossings.Num(), Line.Timetable.GetLoopS() / 60.0, Line.TramCount);
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble trams: %d lines, %d trams running, %d track pieces in %d rail meshes, %d platforms, %d tram bridges, %.2f s"),
		Lines.Num(), GetTramCount(), Tracks.Num(), RailTiles.Num(), Stations.Num(), Decks.Num(), FPlatformTime::Seconds() - StartS);
	return true;
}

void AMFTramNetwork::BuildMaterials()
{
	TramMaterials.SetNum(MFTram::TramMaterialCount);
	TramMaterials[MFTram::Shell] = Paint(MFTram::TramWhite, 0.35f);
	// Lit inside: at dusk a tram is a row of warm windows.
	TramMaterials[MFTram::Glazing] = Glow(FLinearColor(1.f, 0.83f, 0.58f) * 0.42f);
	TramMaterials[MFTram::Dark] = Paint(FLinearColor(0.03f, 0.032f, 0.036f), 0.6f);
	TramMaterials[MFTram::Windscreen] = Paint(FLinearColor(0.008f, 0.01f, 0.014f), 0.08f);
	TramMaterials[MFTram::SignPanel] = Glow(FLinearColor(1.f, 0.62f, 0.12f) * 0.9f);
	TramMaterials[MFTram::HeadLamp] = Glow(FLinearColor(1.f, 0.97f, 0.9f) * 3.f);
	TramMaterials[MFTram::TailLamp] = Glow(FLinearColor(1.f, 0.04f, 0.02f) * 2.f);
	for (const FLine& Line : Lines)
	{
		LineBands.Add(Paint(Line.Color, 0.4f));
		LineSquares.Add(Glow(Line.Color));
	}
}

UInstancedStaticMeshComponent* AMFTramNetwork::MakeSet(const TCHAR* Name, UMaterialInterface* Material, bool bRideable, bool bShadow)
{
	UInstancedStaticMeshComponent* Set = NewObject<UInstancedStaticMeshComponent>(this, Name);
	Set->SetupAttachment(Root);
	Set->SetStaticMesh(Cube);
	Set->SetMaterial(0, Material);
	if (bRideable)
	{
		// Like the map's ground: traces and the camera find it, the bike's box does not, and the bike climbs it like a
		// kerb (or stops at a side taller than a step).
		Set->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Set->SetCollisionObjectType(ECC_WorldStatic);
		Set->SetCollisionResponseToAllChannels(ECR_Ignore);
		Set->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Set->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		Set->ComponentTags.Add(AMFCityGenerator::RideableTag());
	}
	else
	{
		Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	Set->SetGenerateOverlapEvents(false);
	Set->SetCanEverAffectNavigation(false);
	Set->SetCastShadow(bShadow);
	Set->bAffectDynamicIndirectLighting = false;
	Set->bAffectDistanceFieldLighting = false;
	Set->SetCullDistances(60000, 80000);
	AddInstanceComponent(Set);
	Set->RegisterComponent();
	Sets.Add(Set);
	return Set;
}

UTextRenderComponent* AMFTramNetwork::MakeText(USceneComponent* Parent, const FString& Words, float SizeCm, const FTransform& Where)
{
	UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this);
	Text->SetupAttachment(Parent);
	Text->SetMobility(EComponentMobility::Movable);
	Text->SetText(FText::FromString(Words));
	Text->SetHorizontalAlignment(EHTA_Center);
	Text->SetVerticalAlignment(EVRTA_TextCenter);
	Text->SetWorldSize(SizeCm);
	// Dark letters on a glowing panel: lit light ones would go dark at dusk.
	Text->SetTextRenderColor(MFTram::Ink.ToFColor(true));
	Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Text->SetCastShadow(false);
	Text->SetCullDistance(25000.f);
	Text->SetRelativeTransform(Where);
	AddInstanceComponent(Text);
	Text->RegisterComponent();
	return Text;
}

void AMFTramNetwork::BuildRails(const TArray<TArray<FVector>>& Pieces)
{
	using namespace MFTram;
	TMap<FIntPoint, FProcMeshSection> ByTile;
	const FVector Up = FVector::UpVector;
	for (const TArray<FVector>& Raw : Pieces)
	{
		const TArray<FVector> P = Simplify(Raw, 0.02, 30.0);
		if (P.Num() < 2)
		{
			continue;
		}
		const FIntPoint Tile(FMath::FloorToInt32(P[0].X / TileM), FMath::FloorToInt32(P[0].Y / TileM));
		FProcMeshSection& Section = ByTile.FindOrAdd(Tile);
		// The track's right, flat, at each point: from its neighbours.
		TArray<FVector> Right;
		Right.SetNum(P.Num());
		for (int32 i = 0; i < P.Num(); ++i)
		{
			const FVector Along = P[FMath::Min(i + 1, P.Num() - 1)] - P[FMath::Max(i - 1, 0)];
			Right[i] = FVector(Along.Y, -Along.X, 0.0).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
		}
		for (const double Side : { -1.0, 1.0 })
		{
			for (int32 i = 0; i + 1 < P.Num(); ++i)
			{
				const FVector C0 = P[i] + Right[i] * (Side * RailOffsetM);
				const FVector C1 = P[i + 1] + Right[i + 1] * (Side * RailOffsetM);
				const FVector L0 = C0 - Right[i] * RailHalfWidthM;
				const FVector R0 = C0 + Right[i] * RailHalfWidthM;
				const FVector L1 = C1 - Right[i + 1] * RailHalfWidthM;
				const FVector R1 = C1 + Right[i + 1] * RailHalfWidthM;
				const FVector Top = Up * RailTopM;
				const FVector Foot = Up * RailFootM;
				const FVector Outward = ToLocalDirection(Right[i]);
				AddQuad(Section, ToLocal(L0 + Top), ToLocal(L1 + Top), ToLocal(R1 + Top), ToLocal(R0 + Top), FVector::UpVector);
				AddQuad(Section, ToLocal(R0 + Top), ToLocal(R1 + Top), ToLocal(R1 + Foot), ToLocal(R0 + Foot), Outward);
				AddQuad(Section, ToLocal(L0 + Foot), ToLocal(L1 + Foot), ToLocal(L1 + Top), ToLocal(L0 + Top), -Outward);
			}
		}
	}
	UMaterialInterface* Steel = Paint(FLinearColor(0.5f, 0.5f, 0.52f), 0.22f);
	for (TPair<FIntPoint, FProcMeshSection>& Tile : ByTile)
	{
		if (Tile.Value.ProcIndexBuffer.IsEmpty())
		{
			continue;
		}
		const FName Name(*FString::Printf(TEXT("GrenobleTramRails_%d_%d"), Tile.Key.X, Tile.Key.Y));
		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, Name);
		Mesh->SetupAttachment(Root);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->bUseComplexAsSimpleCollision = false;
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetCastShadow(false);
		Mesh->bAffectDynamicIndirectLighting = false;
		Mesh->bAffectDistanceFieldLighting = false;
		Mesh->SetCullDistance(90000.f);
		Tile.Value.bEnableCollision = false;
		Mesh->SetProcMeshSection(0, Tile.Value);
		Mesh->SetMaterial(0, Steel);
		AddInstanceComponent(Mesh);
		Mesh->RegisterComponent();
		RailTiles.Add(Mesh);
	}
}

void AMFTramNetwork::BuildDecks(const TArray<TArray<FVector>>& Pieces)
{
	using namespace MFTram;
	if (Pieces.IsEmpty())
	{
		return;
	}
	UInstancedStaticMeshComponent* Decks = MakeSet(TEXT("GrenobleTramDecks"), Paint(FLinearColor(0.2f, 0.19f, 0.18f), 0.85f), true, true);
	TArray<FTransform> Slabs;
	for (const TArray<FVector>& Raw : Pieces)
	{
		const TArray<FVector> P = Simplify(Raw, 0.05, 20.0);
		for (int32 i = 0; i + 1 < P.Num(); ++i)
		{
			const FVector Axis = P[i + 1] - P[i];
			const double Length = Axis.Size();
			if (Length < 0.1)
			{
				continue;
			}
			// Just under the rails' feet, a little longer than the chord so the slabs meet on a curve.
			const FVector Middle = (P[i] + P[i + 1]) * 0.5 - FVector(0.0, 0.0, 0.11 + DeckDepthM * 0.5);
			const FTransform Frame(FRotationMatrix::MakeFromX(ToLocalDirection(Axis)).ToQuat(), ToLocal(Middle));
			Slabs.Add(Box(*Cube, Frame, FVector::ZeroVector, FVector((Length + 0.4) * 100.0, DeckWidthM * 100.0, DeckDepthM * 100.0)));
		}
	}
	Decks->AddInstances(Slabs, false, false, false);
}

void AMFTramNetwork::BuildStations()
{
	using namespace MFTram;
	if (Stations.IsEmpty())
	{
		return;
	}
	UInstancedStaticMeshComponent* Slabs = MakeSet(TEXT("GrenobleTramPlatforms"), Paint(FLinearColor(0.3f, 0.29f, 0.27f), 0.8f), true, true);
	UInstancedStaticMeshComponent* Edges = MakeSet(TEXT("GrenobleTramPlatformEdges"), Paint(FLinearColor(0.78f, 0.78f, 0.74f), 0.6f), false, false);
	UInstancedStaticMeshComponent* Roofs = MakeSet(TEXT("GrenobleTramShelterRoofs"), Paint(FLinearColor(0.05f, 0.055f, 0.06f), 0.5f), false, true);
	UInstancedStaticMeshComponent* Posts = MakeSet(TEXT("GrenobleTramShelterPosts"), Paint(FLinearColor(0.05f, 0.055f, 0.06f), 0.5f), false, true);
	UInstancedStaticMeshComponent* Panes = MakeSet(TEXT("GrenobleTramShelterGlass"), Paint(FLinearColor(0.16f, 0.21f, 0.24f), 0.05f), false, false);
	TArray<FTransform> SlabT, EdgeT, RoofT, PostT, PaneT;
	// The glowing signs are generated (see SignPanels): the banners, then a section per line for its squares. Their
	// material adds light without hiding what is behind it, so each panel has a dark opaque core: through it, a face
	// shows only its own colour, never the one on the back or the street beyond.
	FProcMeshSection CoreSection;
	FProcMeshSection BannerSection;
	TArray<FProcMeshSection> SquareSections;
	SquareSections.SetNum(Lines.Num());
	for (const FStation& Station : Stations)
	{
		// X along the track, Y (Unreal's right) across it; Out is +Y or -Y.
		const FVector DirLocal = ToLocalDirection(FVector(Station.Direction, 0.0));
		const FTransform Frame(FRotationMatrix::MakeFromX(DirLocal).ToQuat(), ToLocal(Station.CentreM));
		const FVector2D Right(Station.Direction.Y, -Station.Direction.X);
		const double O = FVector2D::DotProduct(Station.Out, Right) >= 0.0 ? 1.0 : -1.0;
		const double L = Station.LengthM * 100.0;
		const double W = PlatformWidthM * 100.0;
		SlabT.Add(Box(*Cube, Frame, FVector(0.0, 0.0, -PlatformDepthM * 50.0), FVector(L, W, PlatformDepthM * 100.0)));
		EdgeT.Add(Box(*Cube, Frame, FVector(0.0, -O * (W * 0.5 - 18.0), 1.0), FVector(L, 30.0, 2.5)));
		// The shelter on the outer half: a roof, two posts, a glass back.
		RoofT.Add(Box(*Cube, Frame, FVector(0.0, O * 55.0, 272.0), FVector(700.0, 185.0, 10.0)));
		for (const double End : { -1.0, 1.0 })
		{
			PostT.Add(Box(*Cube, Frame, FVector(End * 330.0, O * 128.0, 135.0), FVector(9.0, 9.0, 270.0)));
		}
		PaneT.Add(Box(*Cube, Frame, FVector(0.0, O * 136.0, 125.0), FVector(680.0, 3.0, 190.0)));
		// On the roof, the stop's name both ways and a square per line in its colour, its letter on it.
		const double BannerW = FMath::Clamp(Station.Name.Len() * 15.0 + 60.0, 260.0, 660.0);
		AddBox(BannerSection, Frame, FVector(0.0, O * 55.0, 302.0), FVector(BannerW, 6.0, 40.0));
		AddBox(CoreSection, Frame, FVector(0.0, O * 55.0, 302.0), FVector(BannerW + 0.6, 2.0, 40.6));
		for (const double Face : { -1.0, 1.0 })
		{
			const double Y = O * 55.0 + Face * O * 4.0;
			const float Yaw = Face * O > 0.0 ? 90.f : -90.f;
			// The text's +X faces its readers.
			Signs.Add(MakeText(Root, Station.Name, 23.f, FTransform(FRotator(0.f, Yaw, 0.f), FVector(0.0, Y, 302.0)) * Frame));
		}
		TArray<int32> Served;
		for (const TCHAR Letter : Station.Lines)
		{
			const int32 LineIndex = Lines.IndexOfByPredicate([Letter](const FLine& Line) { return Line.Ref.Len() == 1 && Line.Ref[0] == Letter; });
			if (LineIndex != INDEX_NONE)
			{
				Served.Add(LineIndex);
			}
		}
		// The squares at the +X end of the name: a thin one per face, back to back on a shared core, so the row reads
		// A, B... from either side (that end is on the right of the +Y side's readers, on the left of the other side's).
		for (int32 Place = 0; Place < Served.Num(); ++Place)
		{
			AddBox(CoreSection, Frame, FVector(BannerW * 0.5 + 26.0 + Place * 40.0, O * 55.0, 302.0), FVector(34.6, 2.0, 34.6));
		}
		for (const double Face : { -1.0, 1.0 })
		{
			const double S = Face * O;
			const float Yaw = S > 0.0 ? 90.f : -90.f;
			for (int32 Slot = 0; Slot < Served.Num(); ++Slot)
			{
				const int32 Place = S > 0.0 ? Slot : Served.Num() - 1 - Slot;
				const double X = BannerW * 0.5 + 26.0 + Place * 40.0;
				AddBox(SquareSections[Served[Slot]], Frame, FVector(X, O * 55.0 + S * 1.75, 302.0), FVector(34.0, 3.5, 34.0));
				Signs.Add(MakeText(Root, Lines[Served[Slot]].Ref, 24.f, FTransform(FRotator(0.f, Yaw, 0.f), FVector(X, O * 55.0 + S * 4.5, 302.0)) * Frame));
			}
		}
	}
	Slabs->AddInstances(SlabT, false, false, false);
	Edges->AddInstances(EdgeT, false, false, false);
	Roofs->AddInstances(RoofT, false, false, false);
	Posts->AddInstances(PostT, false, false, false);
	Panes->AddInstances(PaneT, false, false, false);

	SignPanels = NewObject<UProceduralMeshComponent>(this, TEXT("GrenobleTramSigns"));
	SignPanels->SetupAttachment(Root);
	SignPanels->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SignPanels->bUseComplexAsSimpleCollision = false;
	SignPanels->SetGenerateOverlapEvents(false);
	SignPanels->SetCanEverAffectNavigation(false);
	SignPanels->SetCastShadow(false);
	SignPanels->bAffectDynamicIndirectLighting = false;
	SignPanels->bAffectDistanceFieldLighting = false;
	int32 SectionIndex = 0;
	const auto AddPanels = [this, &SectionIndex](FProcMeshSection& Section, UMaterialInterface* Material)
	{
		if (Section.ProcIndexBuffer.IsEmpty())
		{
			return;
		}
		Section.bEnableCollision = false;
		SignPanels->SetProcMeshSection(SectionIndex, Section);
		SignPanels->SetMaterial(SectionIndex++, Material);
	};
	AddPanels(CoreSection, Paint(FLinearColor(0.02f, 0.022f, 0.025f), 0.5f));
	AddPanels(BannerSection, Glow(FLinearColor(0.92f, 0.94f, 1.f) * 0.9f));
	for (int32 Index = 0; Index < SquareSections.Num(); ++Index)
	{
		// A little brighter than on the trams' faces, so the darker colours (violet E) still carry their letter at night.
		AddPanels(SquareSections[Index], Glow(Lines[Index].Color * 1.6f));
	}
	AddInstanceComponent(SignPanels);
	SignPanels->RegisterComponent();
}

void AMFTramNetwork::BuildPuppets()
{
	using namespace MFTram;
	// The three bodies (cm, origin on the rails under the body's middle, X towards the head): white, a band of windows
	// lit from inside, the line's colour under them, a dark skirt and roof pod. The middle and tail ones carry the
	// gangway into the gap ahead; the head and tail ones a cab: windscreen, destination, line square, lamps.
	const double Half = FMFTramConsist::BodyM * 50.0;
	for (int32 Kind = 0; Kind < 3; ++Kind)
	{
		TArray<FProcMeshSection>& Mesh = BodyMeshes[Kind];
		Mesh.SetNum(Kind == 1 ? SecCount - 4 : SecCount);
		AddBox(Mesh[SecShell], FVector(0.0, 0.0, 162.5), FVector(Half * 2.0, 240.0, 255.0));
		AddBox(Mesh[SecWindows], FVector(0.0, 0.0, 187.0), FVector(Half * 2.0 - 60.0, 244.0, 96.0));
		AddBox(Mesh[SecBand], FVector(0.0, 0.0, 120.0), FVector(Half * 2.0, 243.0, 22.0));
		AddBox(Mesh[SecDark], FVector(0.0, 0.0, 22.0), FVector(Half * 2.0 - 40.0, 232.0, 30.0));
		AddBox(Mesh[SecDark], FVector(0.0, 0.0, 304.0), FVector(Half * 1.1, 150.0, 28.0));
		if (Kind != 0)
		{
			AddBox(Mesh[SecDark], FVector(Half + 25.0, 0.0, 152.5), FVector(70.0, 216.0, 236.0));
		}
		if (Kind != 1)
		{
			const double End = Kind == 0 ? 1.0 : -1.0;
			const double Face = End * Half;
			AddBox(Mesh[SecDark], FVector(Face + End * 8.0, 0.0, 45.0), FVector(16.0, 236.0, 44.0));
			AddBox(Mesh[SecBand], FVector(Face + End * 2.0, 0.0, 120.0), FVector(6.0, 200.0, 22.0));
			AddBox(Mesh[SecWindscreen], FVector(Face + End * 2.0, 0.0, 192.0), FVector(6.0, 216.0, 112.0));
			// Seen from in front, the line's square on the left of the destination.
			AddBox(Mesh[SecSign], FVector(Face + End * 3.0, -End * 18.0, 268.0), FVector(6.0, 170.0, 30.0));
			AddBox(Mesh[SecSquare], FVector(Face + End * 3.0, End * 95.0, 268.0), FVector(6.0, 30.0, 30.0));
			for (const double Side : { -1.0, 1.0 })
			{
				AddBox(Mesh[SecLamps], FVector(Face + End * 2.0, Side * 88.0, 72.0), FVector(6.0, 30.0, 14.0));
			}
		}
	}

	Puppets.SetNum(PoolSize);
	for (int32 Index = 0; Index < PoolSize; ++Index)
	{
		for (int32 Body = 0; Body < FMFTramConsist::BodyCount; ++Body)
		{
			const int32 Kind = Body == 0 ? 0 : Body == FMFTramConsist::BodyCount - 1 ? 2 : 1;
			UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, *FString::Printf(TEXT("GrenobleTram%d_Body%d"), Index, Body));
			Mesh->SetupAttachment(Root);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->bUseComplexAsSimpleCollision = false;
			Mesh->SetGenerateOverlapEvents(false);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->SetCastShadow(true);
			Mesh->bAffectDynamicIndirectLighting = false;
			Mesh->bAffectDistanceFieldLighting = false;
			const TArray<FProcMeshSection>& Sections = BodyMeshes[Kind];
			for (int32 Section = 0; Section < Sections.Num(); ++Section)
			{
				FProcMeshSection Copy = Sections[Section];
				Copy.bEnableCollision = false;
				Mesh->SetProcMeshSection(Section, Copy);
			}
			UMaterialInterface* Lamp = Kind == 0 ? TramMaterials[HeadLamp].Get() : TramMaterials[TailLamp].Get();
			Mesh->SetMaterial(SecShell, TramMaterials[Shell]);
			Mesh->SetMaterial(SecWindows, TramMaterials[Glazing]);
			Mesh->SetMaterial(SecBand, LineBands.IsEmpty() ? nullptr : LineBands[0]);
			Mesh->SetMaterial(SecDark, TramMaterials[Dark]);
			if (Kind != 1)
			{
				Mesh->SetMaterial(SecWindscreen, TramMaterials[Windscreen]);
				Mesh->SetMaterial(SecSign, TramMaterials[SignPanel]);
				Mesh->SetMaterial(SecLamps, Lamp);
				Mesh->SetMaterial(SecSquare, LineSquares.IsEmpty() ? nullptr : LineSquares[0]);
			}
			AddInstanceComponent(Mesh);
			Mesh->RegisterComponent();
			Mesh->SetVisibility(false, true);
			Bodies.Add(Mesh);
		}
		// The destination and the line letter at both ends: at the head facing forward, at the tail facing back.
		UProceduralMeshComponent* Head = Bodies[Index * FMFTramConsist::BodyCount];
		UProceduralMeshComponent* Tail = Bodies[Index * FMFTramConsist::BodyCount + FMFTramConsist::BodyCount - 1];
		Headsigns.Add(MakeText(Head, FString(), 12.f, FTransform(FRotator::ZeroRotator, FVector(Half + 7.0, -18.0, 268.0))));
		Headsigns.Add(MakeText(Tail, FString(), 12.f, FTransform(FRotator(0.f, 180.f, 0.f), FVector(-Half - 7.0, 18.0, 268.0))));
		Headsigns.Add(MakeText(Head, FString(), 24.f, FTransform(FRotator::ZeroRotator, FVector(Half + 7.0, 95.0, 268.0))));
		Headsigns.Add(MakeText(Tail, FString(), 24.f, FTransform(FRotator(0.f, 180.f, 0.f), FVector(-Half - 7.0, -95.0, 268.0))));
		USpotLightComponent* Beam = NewObject<USpotLightComponent>(this);
		Beam->SetupAttachment(Head);
		Beam->SetMobility(EComponentMobility::Movable);
		Beam->SetRelativeLocationAndRotation(FVector(Half + 20.0, 0.0, 80.0), FRotator(-6.f, 0.f, 0.f));
		Beam->SetInnerConeAngle(18.f);
		Beam->SetOuterConeAngle(38.f);
		Beam->SetIntensityUnits(ELightUnits::Lumens);
		Beam->SetIntensity(3200.f);
		Beam->SetLightColor(FLinearColor(1.f, 0.96f, 0.88f));
		Beam->SetAttenuationRadius(3500.f);
		Beam->SetCastShadows(false);
		Beam->SetVolumetricScatteringIntensity(0.f);
		AddInstanceComponent(Beam);
		Beam->RegisterComponent();
		Beam->SetVisibility(false);
		Beams.Add(Beam);
		for (int32 Body = 0; Body < FMFTramConsist::BodyCount; ++Body)
		{
			Bodies[Index * FMFTramConsist::BodyCount + Body]->SetVisibility(false, true);
		}
	}

	// Three gongs, passed round the trams that ring.
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UMFTramBellWave* Wave = NewObject<UMFTramBellWave>(this);
		UAudioComponent* Bell = NewObject<UAudioComponent>(this);
		Bell->SetupAttachment(Root);
		Bell->bAutoActivate = false;
		Bell->bAllowSpatialization = true;
		Bell->bOverrideAttenuation = true;
		Bell->AttenuationOverrides.bAttenuate = true;
		Bell->AttenuationOverrides.bSpatialize = true;
		Bell->AttenuationOverrides.AttenuationShapeExtents = FVector(500.f, 0.f, 0.f);
		Bell->AttenuationOverrides.FalloffDistance = 9000.f;
		Bell->SetVolumeMultiplier(0.8f);
		Bell->SetSound(Wave);
		AddInstanceComponent(Bell);
		Bell->RegisterComponent();
		Bells.Add(Bell);
		BellWaves.Add(Wave);
	}
	BellSlots.SetNum(Bells.Num());
}

double AMFTramNetwork::TramHead(int32 LineIndex, int32 Tram, double Now, float* OutSpeedMps) const
{
	const FLine& Line = Lines[LineIndex];
	const double LoopS = Line.Timetable.GetLoopS();
	return Line.Timetable.HeadAt(Now + Line.ClockOffsetS + Tram * LoopS / Line.TramCount, OutSpeedMps);
}

AMFTramNetwork::FBodyPose AMFTramNetwork::GetBodyPose(const FLine& Line, double HeadM, int32 Body) const
{
	FBodyPose Pose;
	FVector Direction;
	const FVector Front = Line.Path.Sample(HeadM - FMFTramConsist::FrontOf(Body), &Direction);
	const FVector Back = Line.Path.Sample(HeadM - FMFTramConsist::BackOf(Body));
	Pose.CentreM = (Front + Back) * 0.5;
	Pose.AxisM = (Front - Back).GetSafeNormal(UE_SMALL_NUMBER, Direction);
	Pose.bHidden = IsHidden(Line, Line.Path.Wrap(HeadM - (FMFTramConsist::FrontOf(Body) + FMFTramConsist::BackOf(Body)) * 0.5));
	return Pose;
}

void AMFTramNetwork::GetTramViews(const FVector& NearWorld, float RangeM, TArray<FMFTramView>& Out) const
{
	Out.Reset();
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FVector Near = ToMetres(NearWorld);
	const double Now = World->GetTimeSeconds();
	for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
	{
		const FLine& Line = Lines[LineIndex];
		for (int32 Tram = 0; Tram < Line.TramCount; ++Tram)
		{
			const double Head = TramHead(LineIndex, Tram, Now);
			const FVector HeadM = Line.Path.Sample(Head);
			if (FVector::Dist2D(HeadM, Near) > RangeM + FMFTramConsist::LengthM || IsHidden(Line, Line.Path.Wrap(Head - FMFTramConsist::LengthM * 0.5)))
			{
				continue;
			}
			FMFTramView& View = Out.AddDefaulted_GetRef();
			View.HeadWorld = ToWorld(HeadM);
			View.TailWorld = ToWorld(Line.Path.Sample(Head - FMFTramConsist::LengthM));
			View.Color = Line.Color;
			View.Ref = Line.Ref;
		}
	}
}

void AMFTramNetwork::GetStreetBodies(const FVector& NearWorld, float RangeM, TArray<FMFStreetBody>& Out) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FVector Near = ToMetres(NearWorld);
	const double Now = World->GetTimeSeconds();
	for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
	{
		const FLine& Line = Lines[LineIndex];
		for (int32 Tram = 0; Tram < Line.TramCount; ++Tram)
		{
			float Speed = 0.f;
			const double Head = TramHead(LineIndex, Tram, Now, &Speed);
			if (FVector::Dist2D(Line.Path.Sample(Head), Near) > RangeM + FMFTramConsist::LengthM)
			{
				continue;
			}
			for (float Back = 0.f; Back < FMFTramConsist::LengthM + 2.9f; Back += 3.f)
			{
				const double At = Head - FMath::Min(Back, FMFTramConsist::LengthM);
				if (IsHidden(Line, Line.Path.Wrap(At)))
				{
					continue;
				}
				FVector Direction;
				const FVector PointM = Line.Path.Sample(At, &Direction);
				FMFStreetBody& Body = Out.AddDefaulted_GetRef();
				Body.PointWorld = ToWorld(PointM);
				Body.DirectionWorld = ToWorldVector(Direction).GetSafeNormal2D();
				Body.HalfWidthM = FMFTramConsist::WidthM * 0.5f;
				Body.SpeedMps = Speed;
				Body.Kind = FMFStreetBody::EKind::Tram;
			}
		}
	}
}

void AMFTramNetwork::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UWorld* World = GetWorld();
	if (Lines.IsEmpty() || !World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	APlayerController* PC = World->GetFirstPlayerController();
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	// The trams are drawn round the camera (a QA camera may be far from the bike); the bike meets them where it is.
	FVector Eye = Bike ? Bike->GetActorLocation() : FVector::ZeroVector;
	if (PC && PC->PlayerCameraManager)
	{
		Eye = PC->PlayerCameraManager->GetCameraLocation();
	}
	UpdatePuppets(Now, ToMetres(Eye));
	if (Bike)
	{
		UpdateHazards(Now, DeltaSeconds, *Bike);
	}
	// QA: every 2 s, the tram nearest the bike.
	QALogS -= DeltaSeconds;
	if (bQA && Bike && QALogS <= 0.f)
	{
		QALogS = 2.f;
		const FVector BikeM = ToMetres(Bike->GetActorLocation());
		int32 NearLine = INDEX_NONE;
		int32 NearTram = INDEX_NONE;
		float NearSpeed = 0.f;
		double NearM = TNumericLimits<double>::Max();
		for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
		{
			for (int32 Tram = 0; Tram < Lines[LineIndex].TramCount; ++Tram)
			{
				float Speed = 0.f;
				const double Distance = FVector::Dist2D(Lines[LineIndex].Path.Sample(TramHead(LineIndex, Tram, Now, &Speed)), BikeM);
				if (Distance < NearM)
				{
					NearM = Distance;
					NearLine = LineIndex;
					NearTram = Tram;
					NearSpeed = Speed;
				}
			}
		}
		if (NearLine != INDEX_NONE)
		{
			UE_LOG(LogTemp, Display, TEXT("Grenoble trams QA: nearest tram line %s #%d, head %.1f m from the bike at %.0f km/h; bike %s at %.0f km/h; %.0f fps"),
				*Lines[NearLine].Ref, NearTram, NearM, NearSpeed * 3.6f, Bike->IsKnockedDown() ? TEXT("knocked down") : TEXT("up"),
				Bike->GetSpeedKmh(), DeltaSeconds > 0.f ? 1.f / DeltaSeconds : 0.f);
		}
	}
	for (int32 Slot = 0; Slot < BellSlots.Num(); ++Slot)
	{
		FBellSlot& Bell = BellSlots[Slot];
		if (Bell.LeftS <= 0.f)
		{
			continue;
		}
		Bell.LeftS -= DeltaSeconds;
		if (Bell.LeftS <= 0.f)
		{
			Bells[Slot]->Stop();
		}
		else if (Lines.IsValidIndex(Bell.Line))
		{
			// The gong rides on the tram's roof as it goes.
			Bells[Slot]->SetRelativeLocation(ToLocal(Lines[Bell.Line].Path.Sample(TramHead(Bell.Line, Bell.Tram, Now)) + FVector(0.0, 0.0, 2.6)));
		}
	}
}

void AMFTramNetwork::UpdatePuppets(double Now, const FVector& EyeM)
{
	using namespace MFTram;
	// The trams near the camera, nearest first; each keeps its puppet while it stays in range.
	struct FNear
	{
		int32 Line;
		int32 Tram;
		double DistanceM;
	};
	TArray<FNear, TInlineAllocator<64>> Near;
	for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
	{
		const FLine& Line = Lines[LineIndex];
		for (int32 Tram = 0; Tram < Line.TramCount; ++Tram)
		{
			const double Head = TramHead(LineIndex, Tram, Now);
			const FVector HeadM = Line.Path.Sample(Head);
			const FVector TailM = Line.Path.Sample(Head - FMFTramConsist::LengthM);
			if (!InCity(HeadM, CityHalfM) || !InCity(TailM, CityHalfM))
			{
				continue;
			}
			const double Distance = FMath::Min(FVector::Dist2D(HeadM, EyeM), FVector::Dist2D(TailM, EyeM));
			if (Distance < ShowRangeM)
			{
				Near.Add({ LineIndex, Tram, Distance });
			}
		}
	}
	Near.Sort([](const FNear& A, const FNear& B) { return A.DistanceM < B.DistanceM; });
	if (Near.Num() > Puppets.Num())
	{
		Near.SetNum(Puppets.Num());
	}
	TArray<bool, TInlineAllocator<64>> Taken;
	Taken.Init(false, Near.Num());
	for (FPuppet& Puppet : Puppets)
	{
		const int32 Found = Near.IndexOfByPredicate([&Puppet](const FNear& N) { return N.Line == Puppet.Line && N.Tram == Puppet.Tram; });
		if (Found == INDEX_NONE)
		{
			Puppet.Line = INDEX_NONE;
			Puppet.Tram = INDEX_NONE;
		}
		else
		{
			Taken[Found] = true;
		}
	}
	for (int32 Index = 0; Index < Near.Num(); ++Index)
	{
		if (Taken[Index])
		{
			continue;
		}
		if (FPuppet* Free = Puppets.FindByPredicate([](const FPuppet& Puppet) { return Puppet.Line == INDEX_NONE; }))
		{
			Free->Line = Near[Index].Line;
			Free->Tram = Near[Index].Tram;
		}
	}

	for (int32 Index = 0; Index < Puppets.Num(); ++Index)
	{
		FPuppet& Puppet = Puppets[Index];
		const auto Own = [this, Index](int32 Body) { return Bodies[Index * FMFTramConsist::BodyCount + Body].Get(); };
		if (Puppet.Line == INDEX_NONE)
		{
			if (Puppet.bShown)
			{
				Puppet.bShown = false;
				for (int32 Body = 0; Body < FMFTramConsist::BodyCount; ++Body)
				{
					Own(Body)->SetVisibility(false, true);
					Puppet.bBodyShown[Body] = false;
				}
				Beams[Index]->SetVisibility(false);
			}
			continue;
		}
		const FLine& Line = Lines[Puppet.Line];
		const double Head = TramHead(Puppet.Line, Puppet.Tram, Now);
		Puppet.bShown = true;
		// A new line: its colours. A new way: its destination.
		if (Puppet.ShownLine != Puppet.Line)
		{
			Puppet.ShownLine = Puppet.Line;
			Puppet.ShownTerminus = INDEX_NONE;
			for (int32 Body = 0; Body < FMFTramConsist::BodyCount; ++Body)
			{
				Own(Body)->SetMaterial(SecBand, LineBands[Puppet.Line]);
				if (Body == 0 || Body == FMFTramConsist::BodyCount - 1)
				{
					Own(Body)->SetMaterial(SecSquare, LineSquares[Puppet.Line]);
				}
			}
			Headsigns[Index * 4 + 2]->SetText(FText::FromString(Line.Ref));
			Headsigns[Index * 4 + 3]->SetText(FText::FromString(Line.Ref));
		}
		const int32 Terminus = Head < Line.SplitM - 0.01 ? 1 : 0;
		if (Puppet.ShownTerminus != Terminus)
		{
			Puppet.ShownTerminus = Terminus;
			const FString Words = AMFGrenobleMap::Upper(Line.Termini[Terminus]);
			// About 0.6 of a letter's height per letter, on a 1.7 m panel.
			const float Size = FMath::Min(12.f, 160.f / (0.62f * FMath::Max(Words.Len(), 1)));
			for (int32 End = 0; End < 2; ++End)
			{
				Headsigns[Index * 4 + End]->SetText(FText::FromString(Words));
				Headsigns[Index * 4 + End]->SetWorldSize(Size);
			}
		}
		for (int32 Body = 0; Body < FMFTramConsist::BodyCount; ++Body)
		{
			const FBodyPose Pose = GetBodyPose(Line, Head, Body);
			if (Puppet.bBodyShown[Body] == Pose.bHidden)
			{
				Puppet.bBodyShown[Body] = !Pose.bHidden;
				Own(Body)->SetVisibility(!Pose.bHidden, true);
			}
			if (!Pose.bHidden)
			{
				Own(Body)->SetRelativeLocationAndRotation(ToLocal(Pose.CentreM), FRotationMatrix::MakeFromX(ToLocalDirection(Pose.AxisM)).Rotator());
			}
		}
		const bool bBeam = Puppet.bBodyShown[0] && FVector::Dist2D(Line.Path.Sample(Head), EyeM) < BeamRangeM;
		if (Beams[Index]->IsVisible() != bBeam)
		{
			Beams[Index]->SetVisibility(bBeam);
		}
	}
}

void AMFTramNetwork::UpdateHazards(double Now, float DeltaS, AMFOpenWorldBike& Bike)
{
	using namespace MFTram;
	ImmuneS = FMath::Max(0.f, ImmuneS - DeltaS);
	const FVector BikeM = ToMetres(Bike.GetActorLocation());
	const bool bFree = ImmuneS <= 0.f && !Bike.IsKnockedDown();
	for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
	{
		FLine& Line = Lines[LineIndex];
		for (int32 Tram = 0; Tram < Line.TramCount; ++Tram)
		{
			Line.BellRestS[Tram] = FMath::Max(0.f, Line.BellRestS[Tram] - DeltaS);
			Line.CrossingRestS[Tram] = FMath::Max(0.f, Line.CrossingRestS[Tram] - DeltaS);
			float Speed = 0.f;
			const double Head = TramHead(LineIndex, Tram, Now, &Speed);
			FVector Direction;
			const FVector HeadM = Line.Path.Sample(Head, &Direction);
			if (FVector::Dist2D(HeadM, BikeM) > HazardRangeM + FMFTramConsist::LengthM || IsHidden(Line, Head))
			{
				continue;
			}
			// The bumper: any body the bike is in.
			if (bFree)
			{
				for (int32 Body = 0; Body < FMFTramConsist::BodyCount; ++Body)
				{
					const FBodyPose Pose = GetBodyPose(Line, Head, Body);
					if (Pose.bHidden)
					{
						continue;
					}
					const FVector D = BikeM - Pose.CentreM;
					const FVector Side = FVector(Pose.AxisM.Y, -Pose.AxisM.X, 0.0).GetSafeNormal();
					const double Along = FVector::DotProduct(D, Pose.AxisM);
					const FVector LocalM(Along, FVector::DotProduct(D, Side), D.Z - Along * Pose.AxisM.Z);
					if (FMFTramHazard::Touches(LocalM))
					{
						Hit(Line, Tram, Pose, LocalM, Speed, Bike);
						return;
					}
				}
			}
			// The gong: at a bike in the way, and before a level crossing the bike is near.
			if (Speed > 1.5f && Line.BellRestS[Tram] <= 0.f && FMFTramHazard::InBellCorridor(HeadM, Direction, BikeM, Speed))
			{
				Line.BellRestS[Tram] = BellRestS;
				Ring(LineIndex, Tram, 2, Head, TEXT("the bike in the way"));
			}
			else if (Speed > 1.5f && Line.CrossingRestS[Tram] <= 0.f && !Line.Crossings.IsEmpty())
			{
				const int32 Next = Algo::LowerBound(Line.Crossings, Head);
				const double Crossing = Line.Crossings.IsValidIndex(Next) ? Line.Crossings[Next] : Line.Crossings[0] + Line.Path.GetLengthM();
				if (Crossing - Head < CrossingAheadM && FVector::Dist2D(Line.Path.Sample(Crossing), BikeM) < CrossingNearM)
				{
					Line.CrossingRestS[Tram] = CrossingRestS;
					Ring(LineIndex, Tram, 2, Head, TEXT("a level crossing"));
				}
			}
		}
	}
}

void AMFTramNetwork::Ring(int32 LineIndex, int32 Tram, int32 Strikes, double HeadM, const TCHAR* Why)
{
	if (Bells.IsEmpty())
	{
		return;
	}
	const int32 Slot = NextBell;
	NextBell = (NextBell + 1) % Bells.Num();
	Bells[Slot]->Stop();
	BellWaves[Slot]->Strike(Strikes);
	Bells[Slot]->SetRelativeLocation(ToLocal(Lines[LineIndex].Path.Sample(HeadM) + FVector(0.0, 0.0, 2.6)));
	Bells[Slot]->Play();
	BellSlots[Slot] = { LineIndex, Tram, UMFTramBellWave::LengthS(Strikes) + 0.2f };
	if (bQA || RingsLogged < 3)
	{
		++RingsLogged;
		UE_LOG(LogTemp, Display, TEXT("Grenoble trams: line %s tram %d rings its bell for %s"), *Lines[LineIndex].Ref, Tram, Why);
	}
}

void AMFTramNetwork::Hit(const FLine& Line, int32 Tram, const FBodyPose& Pose, const FVector& LocalM, float SpeedMps, AMFOpenWorldBike& Bike)
{
	const FVector Flat = FVector(Pose.AxisM.X, Pose.AxisM.Y, 0.0).GetSafeNormal();
	const FVector Side(Flat.Y, -Flat.X, 0.0);
	const double SideSign = LocalM.Y >= 0.0 ? 1.0 : -1.0;
	if (SpeedMps > 1.f)
	{
		// Moving: thrown clear to the side it was on and a little ahead, and down. The tram goes on.
		const double Clear = FMFTramConsist::WidthM * 0.5 + FMFTramHazard::ReachAcrossM + 0.7;
		const FVector PushM = Side * (SideSign * Clear - LocalM.Y) + Flat * 1.5;
		Bike.KnockDown(ToWorldVector(PushM), TEXT("PERCUTÉ PAR LE TRAM !"));
		ImmuneS = AMFOpenWorldBike::KnockDownTotalS + MFTram::ImmuneAfterS;
		if (const UGameInstance* Game = GetGameInstance())
		{
			if (UMFGarageSubsystem* Garage = Game->GetSubsystem<UMFGarageSubsystem>())
			{
				Garage->PostNotice(TEXT("PERCUTÉ PAR LE TRAM"), FString::Printf(TEXT("Ligne %s · un tram ne freine jamais pour toi"), *Line.Ref), Line.Color);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble trams: line %s tram %d hit the bike at %.0f km/h: knocked down, thrown %.1f m"),
			*Line.Ref, Tram, SpeedMps * 3.6f, PushM.Size2D());
		return;
	}
	// Standing at its stop, a tram is a wall: back out the shortest way.
	const double OutAlong = (FMFTramConsist::BodyM + FMFTramConsist::GapM) * 0.5 + FMFTramHazard::ReachAlongM - FMath::Abs(LocalM.X);
	const double OutAcross = FMFTramConsist::WidthM * 0.5 + FMFTramHazard::ReachAcrossM - FMath::Abs(LocalM.Y);
	const FVector PushM = OutAcross <= OutAlong ? Side * (SideSign * (OutAcross + 0.05))
		: Flat * ((LocalM.X >= 0.0 ? 1.0 : -1.0) * (OutAlong + 0.05));
	Bike.BumpInto(ToWorldVector(PushM), 0.3f);
}

void AMFTramNetwork::StartQA(const FString& Mode)
{
	using namespace MFTram;
	bQA = true;
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	if (!Bike || Lines.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble trams QA: no bike or no tram line"));
		return;
	}
	FLine& Line = Lines[0];
	const double Now = World->GetTimeSeconds();
	const auto Film = [World, PC](const FVector& EyeWorld, const FVector& AimWorld, float Fov)
	{
		if (ACameraActor* Camera = World->SpawnActor<ACameraActor>(EyeWorld, (AimWorld - EyeWorld).Rotation()))
		{
			Camera->GetCameraComponent()->SetFieldOfView(Fov);
			PC->SetViewTarget(Camera);
		}
	};
	const auto Facing = [this](const FVector& DirectionM)
	{
		return FRotator(0.0, ToWorldVector(DirectionM).Rotation().Yaw, 0.0);
	};

	if (Mode == TEXT("hit"))
	{
		// A time when, LeadS later, a line A tram cruises through the city out of a tunnel, near the middle of town.
		constexpr double LeadS = 8.5;
		const float Cruise = Line.Timetable.TopMps * 0.95f;
		double BestT = -1.0;
		double BestDistance = TNumericLimits<double>::Max();
		for (double T = 0.0; T < Line.Timetable.GetLoopS(); T += 0.5)
		{
			float Speed = 0.f;
			float Before = 0.f;
			const double Head = Line.Timetable.HeadAt(T + LeadS, &Speed);
			Line.Timetable.HeadAt(T + LeadS - 1.5, &Before);
			const FVector P = Line.Path.Sample(Head);
			if (Speed < Cruise || Before < Cruise || !InCity(P, 2500.0) || IsHidden(Line, Head))
			{
				continue;
			}
			if (P.Size2D() < BestDistance)
			{
				BestDistance = P.Size2D();
				BestT = T;
			}
		}
		if (BestT < 0.0)
		{
			UE_LOG(LogTemp, Warning, TEXT("Grenoble trams QA: no stretch where line %s cruises in town"), *Line.Ref);
			return;
		}
		Line.ClockOffsetS = BestT - Now;
		FVector Direction;
		const FVector At = Line.Path.Sample(Line.Timetable.HeadAt(BestT + LeadS), &Direction);
		const FVector Side(Direction.Y, -Direction.X, 0.0);
		// Half a metre off the axis on the camera's side: thrown that way, in front of the passing tram.
		Bike->WarpTo(FTransform(Facing(-Direction), ToWorld(At + Side * 0.5)));
		Film(ToWorld(At + Side * 13.0 + Direction * 5.0 + FVector(0.0, 0.0, 3.0)), ToWorld(At - Direction * 8.0 + FVector(0.0, 0.0, 1.2)), 65.f);
		UE_LOG(LogTemp, Display, TEXT("Grenoble trams QA: the bike stands on line %s's track at %.0f m E, %.0f m N; a tram %.0f m away at %.0f km/h reaches it in %.1f s"),
			*Line.Ref, At.X, At.Y, FVector::Dist(At, Line.Path.Sample(Line.Timetable.HeadAt(BestT))), Line.Timetable.TopMps * 3.6f, LeadS);
		return;
	}

	// The nearest line A stop in town with its platform, where the head halts.
	const FVector BikeM = ToMetres(Bike->GetActorLocation());
	int32 BestHalt = INDEX_NONE;
	int32 BestStation = INDEX_NONE;
	double BestDistance = TNumericLimits<double>::Max();
	for (int32 Halt = 0; Halt < Line.Timetable.GetHaltCount(); ++Halt)
	{
		const FMFTramHalt& Stop = Line.Timetable.GetHalt(Halt);
		const FVector At = Line.Path.Sample(Stop.AtM);
		if (Stop.JumpM > 0.f || !InCity(At, 3000.0))
		{
			continue;
		}
		const FVector Middle = Line.Path.Sample(Stop.AtM - FMFTramConsist::LengthM * 0.5);
		const int32 Station = Stations.IndexOfByPredicate([&Middle](const FStation& S) { return FVector::Dist2D(S.CentreM, Middle) < 4.0; });
		if (Station != INDEX_NONE && FVector::Dist2D(At, BikeM) < BestDistance)
		{
			BestDistance = FVector::Dist2D(At, BikeM);
			BestHalt = Halt;
			BestStation = Station;
		}
	}
	if (BestHalt == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble trams QA: no line %s stop with a platform in town"), *Line.Ref);
		return;
	}
	// Tram 0 pulls in 12 s from now.
	Line.ClockOffsetS = Line.Timetable.ArrivalS(BestHalt) - (Now + 12.0);
	const FMFTramHalt& Stop = Line.Timetable.GetHalt(BestHalt);
	const FStation& Station = Stations[BestStation];
	FVector Direction;
	const FVector HaltM = Line.Path.Sample(Stop.AtM, &Direction);
	const FVector Out = FVector(Station.Out, 0.0);
	// The bike on the platform, near its head end, facing the tram to come.
	const FVector Wait = Station.CentreM + Direction * (Station.LengthM * 0.5 - 6.0) + Out * 0.4;
	Bike->WarpTo(FTransform(Facing(-Direction), ToWorld(Wait)));
	if (Mode == TEXT("aerial"))
	{
		Film(ToWorld(Station.CentreM + Out * 26.0 - Direction * 18.0 + FVector(0.0, 0.0, 20.0)), ToWorld(Station.CentreM), 60.f);
	}
	else if (Mode == TEXT("sign"))
	{
		// From across the track, over the roof of the tram at the platform: the stop's name and its lines' letters.
		Film(ToWorld(Station.CentreM - Out * 7.5 + Direction * 1.5 + FVector(0.0, 0.0, 6.0)),
			ToWorld(Station.CentreM + Out * 0.55 + Direction * 0.8 + FVector(0.0, 0.0, 3.0)), 50.f);
	}
	else if (Mode != TEXT("view"))
	{
		// Past the head end of the platform, just clear of the tram on the platform's side (the kerb further out has
		// lamp posts): the tram comes in face on, the platform beside it.
		Film(ToWorld(HaltM + Direction * 11.0 + Out * 2.2 + FVector(0.0, 0.0, 2.6)),
			ToWorld(Line.Path.Sample(Stop.AtM - 20.0) + Out * 1.2 + FVector(0.0, 0.0, 1.6)), 62.f);
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble trams QA: line %s, stop %s (platform %s, lines %s): a tram pulls in 12 s from now"),
		*Line.Ref, *Stop.Name, *Station.Name, *Station.Lines);
}
