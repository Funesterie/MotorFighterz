// MotorFighterz — the buses of Grenoble.

#include "MFBusNetwork.h"

#include "Algo/BinarySearch.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MFGarageSubsystem.h"
#include "MFGrenobleMap.h"
#include "MFGrenobleTraffic.h"
#include "MFOpenWorldBike.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MFBus
{
	/** The detailed city (m either side of place Victor-Hugo): beyond it there are no streets, so no buses drawn. */
	constexpr double CityHalfM = 3600.0;
	/** Once back up after a knock-down, the bike is left alone this long. */
	constexpr float ImmuneAfterS = 1.f;
	/** Between two honks of a bus at the bike; after running into it, a bus stands this long. */
	constexpr float HornRestS = 5.f;
	constexpr float HoldAfterHitS = 4.f;
	/** The sign on a stop's pole (cm, in the stop's frame): it hangs off the pole towards the pavement, its middle this
	 *  far out (clear of the pole), its name strip and its row of line numbers at these heights. */
	constexpr double FlagYcm = 45.0;
	constexpr double NameZcm = 286.0;
	constexpr double BadgeZcm = 248.0;
	/** At a stop, a bus eases in to the kerb over this much before the stretch where it stands (m), and back out over
	 *  this much after it. */
	constexpr double PullInM = 22.0;
	constexpr double PullOutM = 16.0;
	/** A shelter's middle (cm): before the pole along the pavement, and behind it. */
	constexpr double ShelterXcm = -300.0;
	constexpr double ShelterYcm = 105.0;
	const FLinearColor BusWhite(0.76f, 0.77f, 0.78f);
	const FLinearColor Ink(0.012f, 0.012f, 0.016f);

	enum EBusMaterial : int32 { Shell, Dark, Glazing, Windscreen, SignPanel, HeadLamp, TailLamp, Hub, BusMaterialCount };
	/** Mesh sections of a body: the materials above, plus the line's band and the square behind its number. */
	enum EBodySection : int32 { SecShell, SecDark, SecGlazing, SecBand, SecWindscreen, SecSign, SecHeadLamps, SecTailLamps, SecSquare, SecHub, SecCount };
	/** Body kinds: a 12 m bus, an articulated bus's front and rear. */
	enum EBodyKind : int32 { Rigid, ArticFront, ArticRear };

	/** A quad (corners in order round it) facing Normal (the same convention as MFTramNetwork's: Unreal's front faces). */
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

	void AddTriangle(FProcMeshSection& Section, const FVector& A, const FVector& B, const FVector& C, const FVector& Normal)
	{
		const int32 Base = Section.ProcVertexBuffer.Num();
		const FVector Tangent = (B - A).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		for (const FVector& P : { A, B, C })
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
		Section.ProcIndexBuffer.Add(Base);
		Section.ProcIndexBuffer.Add(Base + (bFlip ? 2 : 1));
		Section.ProcIndexBuffer.Add(Base + (bFlip ? 1 : 2));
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

	void AddBox(FProcMeshSection& Section, const FVector& Centre, const FVector& Size)
	{
		AddBox(Section, FTransform::Identity, Centre, Size);
	}

	/** A wheel (cm): a twelve-sided drum across the bus (along Y). */
	void AddWheel(FProcMeshSection& Section, const FVector& Centre, double Radius, double Width)
	{
		constexpr int32 Sides = 12;
		const FVector HalfW(0.0, Width * 0.5, 0.0);
		for (int32 k = 0; k < Sides; ++k)
		{
			const double A0 = UE_DOUBLE_TWO_PI * k / Sides;
			const double A1 = UE_DOUBLE_TWO_PI * (k + 1) / Sides;
			const double Mid = (A0 + A1) * 0.5;
			const FVector P0 = Centre + FVector(FMath::Cos(A0) * Radius, 0.0, FMath::Sin(A0) * Radius);
			const FVector P1 = Centre + FVector(FMath::Cos(A1) * Radius, 0.0, FMath::Sin(A1) * Radius);
			AddQuad(Section, P0 - HalfW, P1 - HalfW, P1 + HalfW, P0 + HalfW, FVector(FMath::Cos(Mid), 0.0, FMath::Sin(Mid)));
			AddTriangle(Section, Centre + HalfW, P0 + HalfW, P1 + HalfW, FVector::YAxisVector);
			AddTriangle(Section, Centre - HalfW, P1 - HalfW, P0 - HalfW, -FVector::YAxisVector);
		}
	}

	/** Instance transform that makes the 1 m engine cube this box (cm), in a frame. */
	FTransform Box(const UStaticMesh& Mesh, const FTransform& Frame, const FVector& Centre, const FVector& Size)
	{
		const FBoxSphereBounds Bounds = Mesh.GetBounds();
		const FVector Scale = Size / (2.0 * Bounds.BoxExtent.ComponentMax(FVector(0.01)));
		const FVector At = Frame.TransformPosition(Centre) - Frame.GetRotation().RotateVector(Bounds.Origin * Scale);
		return FTransform(Frame.GetRotation(), At, Scale);
	}

	FLinearColor ColourOf(const FString& Hex)
	{
		return FLinearColor(FColor::FromHex(Hex));
	}

	/** A body (cm, origin on the road under its middle, X towards the head): white, a band of windows lit from inside on a
	 *  dark core, the line's colour under them, a dark skirt, the wheels in their arches and the doors on the right
	 *  (the pavement's side). A cab at the front (windscreen, destination, line square, lamps) if bCab; a closed back
	 *  (rear window, red lamps) if bTail; the bellows into the gap ahead if bBellows. */
	void BuildBody(TArray<FProcMeshSection>& Mesh, double LengthCm, bool bCab, bool bTail, bool bBellows, const TArray<double>& Axles,
		const TArray<double>& Doors)
	{
		Mesh.SetNum(SecCount);
		const double H = LengthCm * 0.5;
		const double ArchHalf = 62.0;
		AddBox(Mesh[SecShell], FVector(0.0, 0.0, 200.0), FVector(LengthCm, 255.0, 200.0));
		// Under the windows' line, round the wheels: the body down to the skirt between the arches.
		TArray<double> Cuts = { -H };
		for (const double Axle : Axles)
		{
			Cuts.Add(Axle - ArchHalf);
			Cuts.Add(Axle + ArchHalf);
		}
		Cuts.Add(H);
		Cuts.Sort();
		for (int32 i = 0; i + 1 < Cuts.Num(); i += 2)
		{
			const double A = Cuts[i];
			const double B = Cuts[i + 1];
			if (B - A > 1.0)
			{
				AddBox(Mesh[SecShell], FVector((A + B) * 0.5, 0.0, 69.0), FVector(B - A, 255.0, 62.0));
				AddBox(Mesh[SecDark], FVector((A + B) * 0.5, 0.0, 33.0), FVector(B - A, 252.0, 10.0));
			}
		}
		// The windows, from just behind the cab to just before the back.
		const double WinFront = bCab ? H - 30.0 : H - 4.0;
		const double WinBack = bTail ? -H + 45.0 : -H + 4.0;
		const double WinMid = (WinFront + WinBack) * 0.5;
		AddBox(Mesh[SecDark], FVector(WinMid, 0.0, 206.0), FVector(WinFront - WinBack + 4.0, 257.0, 104.0));
		AddBox(Mesh[SecGlazing], FVector(WinMid, 0.0, 206.0), FVector(WinFront - WinBack, 259.0, 94.0));
		AddBox(Mesh[SecBand], FVector(0.0, 0.0, 135.0), FVector(LengthCm, 257.0, 18.0));
		// The air conditioning on the roof.
		AddBox(Mesh[SecDark], FVector(-LengthCm * 0.12, 0.0, 312.0), FVector(LengthCm * 0.38, 190.0, 24.0));
		// The doors on the right, dark glass over the windows and the band.
		for (const double Door : Doors)
		{
			AddBox(Mesh[SecWindscreen], FVector(Door, 129.3, 165.0), FVector(124.0, 2.4, 240.0));
		}
		for (const double Axle : Axles)
		{
			for (const double Side : { -1.0, 1.0 })
			{
				AddWheel(Mesh[SecDark], FVector(Axle, Side * 113.0, 50.0), 50.0, 28.0);
				AddWheel(Mesh[SecHub], FVector(Axle, Side * 126.5, 50.0), 24.0, 3.0);
			}
		}
		if (bCab)
		{
			AddBox(Mesh[SecWindscreen], FVector(H + 1.5, 0.0, 195.0), FVector(5.0, 240.0, 150.0));
			// The destination and, seen from in front, the line's square on its left, glowing on a dark core.
			AddBox(Mesh[SecDark], FVector(H + 2.0, 0.0, 284.0), FVector(6.0, 236.0, 30.0));
			AddBox(Mesh[SecSign], FVector(H + 3.5, -22.0, 284.0), FVector(5.0, 170.0, 24.0));
			AddBox(Mesh[SecSquare], FVector(H + 3.5, 92.0, 284.0), FVector(5.0, 40.0, 24.0));
			for (const double Side : { -1.0, 1.0 })
			{
				AddBox(Mesh[SecHeadLamps], FVector(H + 2.5, Side * 96.0, 78.0), FVector(5.0, 36.0, 16.0));
			}
			AddBox(Mesh[SecDark], FVector(H + 4.0, 0.0, 46.0), FVector(10.0, 252.0, 30.0));
		}
		if (bTail)
		{
			AddBox(Mesh[SecWindscreen], FVector(-H - 1.5, 0.0, 225.0), FVector(5.0, 220.0, 80.0));
			for (const double Side : { -1.0, 1.0 })
			{
				AddBox(Mesh[SecTailLamps], FVector(-H - 2.5, Side * 112.0, 115.0), FVector(5.0, 20.0, 46.0));
			}
			AddBox(Mesh[SecDark], FVector(-H - 2.0, 0.0, 80.0), FVector(5.0, 190.0, 56.0));
			AddBox(Mesh[SecDark], FVector(-H - 4.0, 0.0, 46.0), FVector(10.0, 252.0, 30.0));
		}
		if (bBellows)
		{
			AddBox(Mesh[SecDark], FVector(H + FMFBusLayout::BellowsM * 50.0, 0.0, 175.0), FVector(FMFBusLayout::BellowsM * 100.0 + 4.0, 236.0, 250.0));
		}
	}
}

// ------------------------------------------------------------------------------------------------ pace, look-ahead, hazard

float FMFBusPace::Next(float Pace, float ScheduleMps, float GapM, double LagS, float DeltaS)
{
	Pace = FMath::Clamp(Pace, 0.f, CatchUp);
	const float Speed = FMath::Max(ScheduleMps, 0.5f);
	float Target = LagS > 0.5 ? CatchUp : 1.f;
	if (GapM >= 0.f)
	{
		const float Room = FMath::Max(0.f, GapM - StopShortM);
		Target = FMath::Min(Target, FMath::Sqrt(2.f * PlanMps2 * Room) / Speed);
	}
	const float Down = BrakeMps2 / Speed * DeltaS;
	const float Up = PullMps2 / Speed * DeltaS;
	return FMath::Clamp(Target, FMath::Max(0.f, Pace - Down), FMath::Min(CatchUp, Pace + Up));
}

void FMFBusLookAhead::Build(const FMFTramPath& Path, double HeadM)
{
	Build(HeadM, [&Path](double AtM) { return Path.Sample(AtM); });
}

float FMFBusLookAhead::GapTo(const FVector& PointM, float HalfWidthM) const
{
	// Along the path, the first time it comes within reach of the point, down to where it passes closest.
	float Best = -1.f;
	double BestDistance = HalfWidthM;
	for (int32 k = 0; k < Steps; ++k)
	{
		const FVector A = Points[k];
		const FVector AB = Points[k + 1] - A;
		const double Length2 = AB.X * AB.X + AB.Y * AB.Y;
		const double Raw = Length2 > UE_SMALL_NUMBER ? ((PointM.X - A.X) * AB.X + (PointM.Y - A.Y) * AB.Y) / Length2 : 0.0;
		if (k == 0 && Raw < 0.0)
		{
			continue;       // behind the head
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

bool FMFBusHazard::Touches(const FVector& LocalM, float BodyLengthM)
{
	return FMath::Abs(LocalM.X) < BodyLengthM * 0.5f + ReachAlongM && FMath::Abs(LocalM.Y) < FMFBusLayout::WidthM * 0.5f + ReachAcrossM
		&& LocalM.Z > -1.0 && LocalM.Z < 3.6;
}

bool FMFBusHazard::IsFrontHit(const FVector& LocalM, float BodyLengthM)
{
	return LocalM.X > BodyLengthM * 0.5f - 0.6f && FMath::Abs(LocalM.Y) < FMFBusLayout::WidthM * 0.5f + ReachAcrossM;
}

// ------------------------------------------------------------------------------------------------ the horn

UMFBusHornWave::UMFBusHornWave(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetSampleRate(RateHz);
	NumChannels = 1;
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = true;
	bCanProcessAsync = true;
}

int32 UMFBusHornWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	const int32 Request = Requested.Reset();
	if (Request > 0)
	{
		Sounding = Request;
		TimeS = 0.0;
	}
	OutAudio.Reset();
	OutAudio.AddUninitialized(NumSamples * static_cast<int32>(sizeof(int16)));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());
	const double StepS = 1.0 / RateHz;
	const double Period = BlastS + GapS;
	for (int32 i = 0; i < NumSamples; ++i)
	{
		float Sample = 0.f;
		const int32 Blast = FMath::FloorToInt32(static_cast<float>(TimeS / Period));
		const double Into = TimeS - Blast * Period;
		if (Blast >= 0 && Blast < Sounding && Into < BlastS)
		{
			// A quick attack and release; two tones a third apart, rich in harmonics: a horn's buzz.
			const float Envelope = FMath::Min3(1.f, static_cast<float>(Into / 0.012), static_cast<float>((BlastS - Into) / 0.03));
			for (const float Hz : { ToneLowHz, ToneHighHz })
			{
				for (int32 Harmonic = 1; Harmonic <= 6; ++Harmonic)
				{
					Sample += Envelope * (0.5f / Harmonic) * static_cast<float>(FMath::Sin(UE_DOUBLE_TWO_PI * Hz * Harmonic * TimeS));
				}
			}
		}
		Out[i] = static_cast<int16>(FMath::Clamp(Sample * 0.32f, -1.f, 1.f) * 32767.f);
		TimeS += StepS;
	}
	return NumSamples;
}

// ------------------------------------------------------------------------------------------------ the network

AMFBusNetwork::AMFBusNetwork()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

int32 AMFBusNetwork::GetBusCount() const
{
	int32 Count = 0;
	for (const FLine& Line : Lines)
	{
		Count += Line.BusCount;
	}
	return Count;
}

FVector AMFBusNetwork::ToMetres(const FVector& World) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(World);
	return FVector(Local.X / 100.0, -Local.Y / 100.0, Local.Z / 100.0);
}

bool AMFBusNetwork::InCity(const FVector& PointM, double HalfM)
{
	return FMath::Abs(PointM.X) < HalfM && FMath::Abs(PointM.Y) < HalfM;
}

bool AMFBusNetwork::IsHidden(const FLine& Line, double AtM)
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

FTransform AMFBusNetwork::StopFrame(const FStop& Stop) const
{
	return FTransform(FRotationMatrix::MakeFromX(ToLocalDirection(FVector(Stop.Direction, 0.0))).ToQuat(), ToLocal(Stop.PoleM));
}

UMaterialInterface* AMFBusNetwork::Paint(const FLinearColor& Colour, float Roughness) const
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Base)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, const_cast<AMFBusNetwork*>(this));
	Mid->SetVectorParameterValue(TEXT("Color"), Colour);
	Mid->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	return Mid;
}

UMaterialInterface* AMFBusNetwork::Glow(const FLinearColor& Colour) const
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	if (!Base)
	{
		return Paint(Colour, 0.5f);
	}
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, const_cast<AMFBusNetwork*>(this));
	Mid->SetVectorParameterValue(TEXT("Color"), Colour);
	return Mid;
}

bool AMFBusNetwork::Load(const FString& Path)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble buses: no network file at %s (build it with Tools/Grenoble/build_grenoble_bus.py): no buses"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Document;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	const TArray<TSharedPtr<FJsonValue>>* LineItems = nullptr;
	if (!FJsonSerializer::Deserialize(Reader, Document) || !Document.IsValid() || !Document->TryGetArrayField(TEXT("lines"), LineItems) || !LineItems)
	{
		UE_LOG(LogTemp, Error, TEXT("Grenoble buses: %s is not a bus network file"), *Path);
		return false;
	}
	const auto ReadPoints = [](const TArray<TSharedPtr<FJsonValue>>& Values, TArray<FVector>& Out)
	{
		Out.Reset(Values.Num() + 1);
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

	double TopMps = 12.5;
	double AccelMps2 = 1.0;
	double BrakeMps2 = 1.3;
	Document->TryGetNumberField(TEXT("vmaxMps"), TopMps);
	Document->TryGetNumberField(TEXT("accelMps2"), AccelMps2);
	Document->TryGetNumberField(TEXT("brakeMps2"), BrakeMps2);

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
			|| !Item.TryGetArrayField(TEXT("path"), PathValues) || !PathValues || !ReadPoints(*PathValues, Points) || Points.Num() < 3
			|| !Item.TryGetArrayField(TEXT("termini"), Termini) || !Termini || Termini->Num() != 2)
		{
			++Skipped;
			continue;
		}
		Item.TryGetStringField(TEXT("network"), Line.Network);
		Line.Color = MFBus::ColourOf(Colour);
		Line.Termini[0] = (*Termini)[0]->AsString();
		Line.Termini[1] = (*Termini)[1]->AsString();
		Item.TryGetNumberField(TEXT("split"), Line.SplitM);
		Item.TryGetNumberField(TEXT("headwayS"), Line.HeadwayS);
		Item.TryGetBoolField(TEXT("articulated"), Line.bArticulated);
		// The file's path does not repeat its first point: the loop closes on it.
		const FVector First = Points[0];
		Points.Add(First);
		Line.Path.Build(MoveTemp(Points));
		double LengthM = 0.0;
		if (Item.TryGetNumberField(TEXT("lengthM"), LengthM) && !FMath::IsNearlyEqual(LengthM, Line.Path.GetLengthM(), 1.0))
		{
			UE_LOG(LogTemp, Warning, TEXT("Grenoble buses: line %s is %.1f m round, the file says %.1f m"), *Line.Ref, Line.Path.GetLengthM(), LengthM);
		}

		TArray<FMFTramHalt> Halts;
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (Item.TryGetArrayField(TEXT("halts"), Items) && Items)
		{
			for (const TSharedPtr<FJsonValue>& Halt : *Items)
			{
				// [where its front stands, how long it waits, the stop's name, how far it pulls in to the kerb]
				const TArray<TSharedPtr<FJsonValue>>* Entry = nullptr;
				if (Halt.IsValid() && Halt->TryGetArray(Entry) && Entry && Entry->Num() >= 3)
				{
					const double AtM = (*Entry)[0]->AsNumber();
					Halts.Add({ AtM, static_cast<float>((*Entry)[1]->AsNumber()), 0.f, (*Entry)[2]->AsString() });
					const double PullM = Entry->Num() >= 4 ? (*Entry)[3]->AsNumber() : 0.0;
					if (PullM > 0.05)
					{
						Line.Pulls.Emplace(AtM, FMath::Min(PullM, 3.5));
					}
				}
			}
			Line.Pulls.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });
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
		Line.Timetable.TopMps = static_cast<float>(TopMps);
		Line.Timetable.AccelMps2 = static_cast<float>(AccelMps2);
		Line.Timetable.BrakeMps2 = static_cast<float>(BrakeMps2);
		if (!Line.Timetable.Build(Line.Path.GetLengthM(), MoveTemp(Halts)))
		{
			++Skipped;
			continue;
		}
		int32 Buses = 0;
		Item.TryGetNumberField(TEXT("buses"), Buses);
		Line.BusCount = Buses > 0 ? Buses : FMFTramTimetable::TramsFor(Line.Timetable.GetLoopS(), Line.HeadwayS);
		// Each line's buses start at their own times, so lines sharing a street do not run in pairs.
		Line.ClockOffsetS = Lines.Num() * 61.0;
		Line.LagS.Init(0.0, Line.BusCount);
		Line.Pace.Init(1.f, Line.BusCount);
		Line.HornRestS.Init(0.f, Line.BusCount);
		Line.HoldS.Init(0.f, Line.BusCount);
		Lines.Add(MoveTemp(Line));
	}

	const TArray<TSharedPtr<FJsonValue>>* StopItems = nullptr;
	if (Document->TryGetArrayField(TEXT("stops"), StopItems) && StopItems)
	{
		for (const TSharedPtr<FJsonValue>& Value : *StopItems)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				continue;
			}
			const FJsonObject& Item = **Object;
			FStop Stop;
			double X = 0.0, Y = 0.0, Z = 0.0;
			const TArray<TSharedPtr<FJsonValue>>* Dir = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Out = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Refs = nullptr;
			if (!Item.TryGetStringField(TEXT("name"), Stop.Name) || !Item.TryGetNumberField(TEXT("x"), X) || !Item.TryGetNumberField(TEXT("y"), Y)
				|| !Item.TryGetNumberField(TEXT("z"), Z) || !Item.TryGetArrayField(TEXT("dir"), Dir) || !Dir || Dir->Num() != 2
				|| !Item.TryGetArrayField(TEXT("out"), Out) || !Out || Out->Num() != 2)
			{
				continue;
			}
			Item.TryGetBoolField(TEXT("shelter"), Stop.bShelter);
			if (Item.TryGetArrayField(TEXT("lines"), Refs) && Refs)
			{
				for (const TSharedPtr<FJsonValue>& Ref : *Refs)
				{
					const FString Name = Ref->AsString();
					const int32 LineIndex = Lines.IndexOfByPredicate([&Name](const FLine& Line) { return Line.Ref == Name; });
					if (LineIndex != INDEX_NONE && Stop.Lines.Num() < MaxStopLines)
					{
						Stop.Lines.Add(LineIndex);
					}
				}
			}
			Stop.PoleM = FVector(X, Y, Z);
			Stop.Direction = FVector2D((*Dir)[0]->AsNumber(), (*Dir)[1]->AsNumber()).GetSafeNormal();
			Stop.Out = FVector2D((*Out)[0]->AsNumber(), (*Out)[1]->AsNumber()).GetSafeNormal();
			if (!Stop.Direction.IsNearlyZero() && !Stop.Out.IsNearlyZero() && !Stop.Lines.IsEmpty())
			{
				Stops.Add(MoveTemp(Stop));
			}
		}
	}
	if (Skipped > 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble buses: %d damaged lines skipped in %s"), Skipped, *Path);
	}
	return Lines.Num() > 0;
}

bool AMFBusNetwork::Setup(AMFGrenobleMap& Map)
{
	const double StartS = FPlatformTime::Seconds();
	SetActorTransform(Map.GetFrameTransform());
	Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / NetworkFile);
	if (!Cube || !Load(Path))
	{
		Lines.Reset();
		Stops.Reset();
		return false;
	}
	BuildMaterials();
	BuildStops();
	BuildPuppets();
	int32 Shelters = 0;
	for (const FStop& Stop : Stops)
	{
		Shelters += Stop.bShelter ? 1 : 0;
	}
	for (const FLine& Line : Lines)
	{
		UE_LOG(LogTemp, Display, TEXT("Grenoble buses: line %s %s - %s, %.2f km loop, %d halts, %.0f min round, a bus every %.1f min, %d buses%s"),
			*Line.Ref, *Line.Termini[1], *Line.Termini[0], Line.Path.GetLengthM() / 1000.0, Line.Timetable.GetHaltCount(),
			Line.Timetable.GetLoopS() / 60.0, Line.HeadwayS / 60.0, Line.BusCount, Line.bArticulated ? TEXT(" (articulated)") : TEXT(""));
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble buses: %d lines, %d buses running, %d stops (%d with a shelter), %.2f s"),
		Lines.Num(), GetBusCount(), Stops.Num(), Shelters, FPlatformTime::Seconds() - StartS);
	return true;
}

void AMFBusNetwork::BuildMaterials()
{
	using namespace MFBus;
	BusMaterials.SetNum(BusMaterialCount);
	BusMaterials[Shell] = Paint(BusWhite, 0.35f);
	BusMaterials[Dark] = Paint(FLinearColor(0.03f, 0.032f, 0.036f), 0.6f);
	// Lit inside: at dusk a bus is a row of warm windows.
	BusMaterials[Glazing] = Glow(FLinearColor(1.f, 0.83f, 0.58f) * 0.42f);
	BusMaterials[Windscreen] = Paint(FLinearColor(0.008f, 0.01f, 0.014f), 0.08f);
	BusMaterials[SignPanel] = Glow(FLinearColor(1.f, 0.62f, 0.12f) * 0.9f);
	BusMaterials[HeadLamp] = Glow(FLinearColor(1.f, 0.97f, 0.9f) * 3.f);
	BusMaterials[TailLamp] = Glow(FLinearColor(1.f, 0.04f, 0.02f) * 2.f);
	BusMaterials[Hub] = Paint(FLinearColor(0.32f, 0.33f, 0.34f), 0.4f);
	for (const FLine& Line : Lines)
	{
		LineBands.Add(Paint(Line.Color, 0.4f));
		// A little brighter than the band, so the darker blues still carry their number at night.
		LineSquares.Add(Glow(Line.Color * 1.6f));
	}
}

UInstancedStaticMeshComponent* AMFBusNetwork::MakeSet(const TCHAR* Name, UMaterialInterface* Material, bool bShadow)
{
	UInstancedStaticMeshComponent* Set = NewObject<UInstancedStaticMeshComponent>(this, Name);
	Set->SetupAttachment(Root);
	Set->SetStaticMesh(Cube);
	Set->SetMaterial(0, Material);
	// Street furniture, like the tram stops' shelters: ridden through, never in the way (unlike the lamp posts).
	Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Set->SetGenerateOverlapEvents(false);
	Set->SetCanEverAffectNavigation(false);
	Set->SetCastShadow(bShadow);
	Set->bAffectDynamicIndirectLighting = false;
	Set->bAffectDistanceFieldLighting = false;
	Set->SetCullDistances(30000, 45000);
	AddInstanceComponent(Set);
	Set->RegisterComponent();
	Sets.Add(Set);
	return Set;
}

UProceduralMeshComponent* AMFBusNetwork::MakeMesh(const FName& Name, bool bShadow)
{
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, Name);
	Mesh->SetupAttachment(Root);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->bUseComplexAsSimpleCollision = false;
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetCastShadow(bShadow);
	Mesh->bAffectDynamicIndirectLighting = false;
	Mesh->bAffectDistanceFieldLighting = false;
	return Mesh;
}

UTextRenderComponent* AMFBusNetwork::MakeText(USceneComponent* Parent, const FString& Words, float SizeCm, const FTransform& Where, float CullCm)
{
	UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this);
	Text->SetupAttachment(Parent);
	Text->SetMobility(EComponentMobility::Movable);
	Text->SetText(FText::FromString(Words));
	Text->SetHorizontalAlignment(EHTA_Center);
	Text->SetVerticalAlignment(EVRTA_TextCenter);
	Text->SetWorldSize(SizeCm);
	// Dark letters on a glowing panel: lit light ones would go dark at dusk.
	Text->SetTextRenderColor(MFBus::Ink.ToFColor(true));
	Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Text->SetCastShadow(false);
	Text->SetCullDistance(CullCm);
	Text->SetRelativeTransform(Where);
	AddInstanceComponent(Text);
	Text->RegisterComponent();
	return Text;
}

void AMFBusNetwork::BuildStops()
{
	using namespace MFBus;
	if (Stops.IsEmpty())
	{
		return;
	}
	UInstancedStaticMeshComponent* Poles = MakeSet(TEXT("GrenobleBusStopPoles"), Paint(FLinearColor(0.07f, 0.08f, 0.09f), 0.45f), true);
	UInstancedStaticMeshComponent* Roofs = MakeSet(TEXT("GrenobleBusShelterRoofs"), Paint(FLinearColor(0.05f, 0.055f, 0.06f), 0.5f), true);
	UInstancedStaticMeshComponent* Posts = MakeSet(TEXT("GrenobleBusShelterPosts"), Paint(FLinearColor(0.05f, 0.055f, 0.06f), 0.5f), true);
	UInstancedStaticMeshComponent* Panes = MakeSet(TEXT("GrenobleBusShelterGlass"), Paint(FLinearColor(0.16f, 0.21f, 0.24f), 0.05f), false);
	UInstancedStaticMeshComponent* Benches = MakeSet(TEXT("GrenobleBusShelterBenches"), Paint(FLinearColor(0.1f, 0.1f, 0.11f), 0.5f), true);
	TArray<FTransform> PoleT, RoofT, PostT, PaneT, BenchT;
	// The glowing parts are generated (see SignPanels): a dark core under each, then the name strips, the shelters' lit
	// panels, and a section per line for its numbers' squares.
	FProcMeshSection CoreSection;
	FProcMeshSection StripSection;
	FProcMeshSection AdSection;
	TArray<FProcMeshSection> SquareSections;
	SquareSections.SetNum(Lines.Num());
	for (const FStop& Stop : Stops)
	{
		// X the way the buses go, Y (Unreal's right) towards the pavement; O flips it if the file says the other side.
		const FTransform Frame = StopFrame(Stop);
		const FVector2D Right(Stop.Direction.Y, -Stop.Direction.X);
		const double O = FVector2D::DotProduct(Stop.Out, Right) >= 0.0 ? 1.0 : -1.0;
		PoleT.Add(Box(*Cube, Frame, FVector(0.0, 0.0, 150.0), FVector(7.0, 7.0, 300.0)));
		// The sign on top of the pole, across the street so it reads from both ways: the stop's name on a white strip,
		// under it a square per line in its colour, its number on it.
		AddBox(CoreSection, Frame, FVector(0.0, O * FlagYcm, 262.0), FVector(3.0, 82.0, 76.0));
		AddBox(StripSection, Frame, FVector(0.0, O * FlagYcm, NameZcm), FVector(6.0, 80.0, 22.0));
		const int32 N = Stop.Lines.Num();
		const double Spacing = FMath::Min(27.0, 78.0 / FMath::Max(N, 1));
		const double Square = FMath::Min(22.0, Spacing - 4.0);
		for (const double Face : { -1.0, 1.0 })
		{
			for (int32 Slot = 0; Slot < N; ++Slot)
			{
				// Read left to right from either side.
				const double Y = O * FlagYcm - Face * (Slot - (N - 1) * 0.5) * Spacing;
				AddBox(SquareSections[Stop.Lines[Slot]], Frame, FVector(Face * 1.75, Y, BadgeZcm), FVector(3.5, Square, Square));
			}
		}
		if (!Stop.bShelter)
		{
			continue;
		}
		// The shelter along the pavement just before the pole (beside the front of a bus at the stop, clear of the sign): a
		// roof on four posts, a glass back and an end against the oncoming traffic, a bench, and a lit panel at the far end
		// of the back, like the city's advertising boards.
		const double Xc = ShelterXcm;
		const double Yc = O * ShelterYcm;
		RoofT.Add(Box(*Cube, Frame, FVector(Xc, Yc, 262.0), FVector(440.0, 180.0, 10.0)));
		for (const double End : { -1.0, 1.0 })
		{
			for (const double Side : { -1.0, 1.0 })
			{
				PostT.Add(Box(*Cube, Frame, FVector(Xc + End * 212.0, Yc + Side * 82.0, 131.0), FVector(8.0, 8.0, 262.0)));
			}
		}
		PaneT.Add(Box(*Cube, Frame, FVector(Xc - 30.0, Yc + O * 82.0, 130.0), FVector(360.0, 3.0, 200.0)));
		PaneT.Add(Box(*Cube, Frame, FVector(Xc - 212.0, Yc + O * 6.0, 130.0), FVector(3.0, 150.0, 200.0)));
		BenchT.Add(Box(*Cube, Frame, FVector(Xc - 40.0, Yc + O * 52.0, 46.0), FVector(200.0, 42.0, 6.0)));
		BenchT.Add(Box(*Cube, Frame, FVector(Xc - 40.0, Yc + O * 62.0, 22.0), FVector(190.0, 8.0, 44.0)));
		AddBox(CoreSection, Frame, FVector(Xc + 150.0, Yc + O * 80.0, 135.0), FVector(118.6, 4.0, 172.6));
		AddBox(AdSection, Frame, FVector(Xc + 150.0, Yc + O * 80.0, 135.0), FVector(118.0, 8.0, 172.0));
	}
	Poles->AddInstances(PoleT, false, false, false);
	Roofs->AddInstances(RoofT, false, false, false);
	Posts->AddInstances(PostT, false, false, false);
	Panes->AddInstances(PaneT, false, false, false);
	Benches->AddInstances(BenchT, false, false, false);

	SignPanels = MakeMesh(TEXT("GrenobleBusSigns"), false);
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
	AddPanels(StripSection, Glow(FLinearColor(0.92f, 0.94f, 1.f) * 0.9f));
	AddPanels(AdSection, Glow(FLinearColor(0.82f, 0.88f, 1.f) * 0.75f));
	for (int32 Index = 0; Index < SquareSections.Num(); ++Index)
	{
		AddPanels(SquareSections[Index], LineSquares[Index]);
	}
	AddInstanceComponent(SignPanels);
	SignPanels->RegisterComponent();

	// The letters: only on the stops near the camera (see UpdateLettering), a pool passed round as the bike rides.
	LetterSlots.SetNum(LetteredStops);
	for (int32 Slot = 0; Slot < LetteredStops; ++Slot)
	{
		for (int32 Index = 0; Index < 2 + 2 * MaxStopLines; ++Index)
		{
			UTextRenderComponent* Text = MakeText(Root, FString(), 10.f, FTransform::Identity, LetterRangeM * 100.f);
			Text->SetVisibility(false);
			Letters.Add(Text);
		}
	}
}

void AMFBusNetwork::BuildPuppets()
{
	using namespace MFBus;
	const double RigidH = FMFBusLayout::RigidM * 50.0;
	const double FrontH = FMFBusLayout::FrontM * 50.0;
	const double RearH = FMFBusLayout::RearM * 50.0;
	// Axles and doors from each body's middle: a 12 m bus (5.9 m between its axles, three doors); an 18 m one, its front
	// on two axles and its rear on one, four doors.
	BuildBody(BodyMeshes[Rigid], RigidH * 2.0, true, true, false, { RigidH - 270.0, -RigidH + 330.0 }, { RigidH - 95.0, 40.0, -RigidH + 190.0 });
	BuildBody(BodyMeshes[ArticFront], FrontH * 2.0, true, false, false, { FrontH - 270.0, -FrontH + 210.0 }, { FrontH - 95.0, -60.0 });
	BuildBody(BodyMeshes[ArticRear], RearH * 2.0, false, true, true, { -110.0 }, { 190.0, -RearH + 130.0 });

	const auto MakeBody = [this](int32 Kind, const FName& Name)
	{
		UProceduralMeshComponent* Mesh = MakeMesh(Name, true);
		const TArray<FProcMeshSection>& Sections = BodyMeshes[Kind];
		for (int32 Section = 0; Section < Sections.Num(); ++Section)
		{
			if (Sections[Section].ProcIndexBuffer.IsEmpty())
			{
				continue;
			}
			FProcMeshSection Copy = Sections[Section];
			Copy.bEnableCollision = false;
			Mesh->SetProcMeshSection(Section, Copy);
		}
		Mesh->SetMaterial(SecShell, BusMaterials[Shell]);
		Mesh->SetMaterial(SecDark, BusMaterials[Dark]);
		Mesh->SetMaterial(SecGlazing, BusMaterials[Glazing]);
		Mesh->SetMaterial(SecBand, LineBands.IsEmpty() ? nullptr : LineBands[0].Get());
		Mesh->SetMaterial(SecWindscreen, BusMaterials[Windscreen]);
		Mesh->SetMaterial(SecSign, BusMaterials[SignPanel]);
		Mesh->SetMaterial(SecHeadLamps, BusMaterials[HeadLamp]);
		Mesh->SetMaterial(SecTailLamps, BusMaterials[TailLamp]);
		Mesh->SetMaterial(SecSquare, LineSquares.IsEmpty() ? nullptr : LineSquares[0].Get());
		Mesh->SetMaterial(SecHub, BusMaterials[Hub]);
		AddInstanceComponent(Mesh);
		Mesh->RegisterComponent();
		Mesh->SetVisibility(false, true);
		Bodies.Add(Mesh);
		return Mesh;
	};
	for (int32 Index = 0; Index < RigidPoolSize + ArticulatedPoolSize; ++Index)
	{
		FPuppet& Puppet = Puppets.AddDefaulted_GetRef();
		Puppet.bArticulated = Index >= RigidPoolSize;
		Puppet.FirstBody = Bodies.Num();
		const double HeadH = Puppet.bArticulated ? FrontH : RigidH;
		UProceduralMeshComponent* Head = MakeBody(Puppet.bArticulated ? ArticFront : Rigid, *FString::Printf(TEXT("GrenobleBus%d_Body0"), Index));
		if (Puppet.bArticulated)
		{
			MakeBody(ArticRear, *FString::Printf(TEXT("GrenobleBus%d_Body1"), Index));
		}
		// The destination and the line number, facing forward on the front.
		Headsigns.Add(MakeText(Head, FString(), 12.f, FTransform(FRotator::ZeroRotator, FVector(HeadH + 6.5, -22.0, 284.0)), 25000.f));
		Headsigns.Add(MakeText(Head, FString(), 18.f, FTransform(FRotator::ZeroRotator, FVector(HeadH + 6.5, 92.0, 284.0)), 25000.f));
		Head->SetVisibility(false, true);
	}

	// Three horns, passed round the buses that sound them.
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UMFBusHornWave* Wave = NewObject<UMFBusHornWave>(this);
		UAudioComponent* Horn = NewObject<UAudioComponent>(this);
		Horn->SetupAttachment(Root);
		Horn->bAutoActivate = false;
		Horn->bAllowSpatialization = true;
		Horn->bOverrideAttenuation = true;
		Horn->AttenuationOverrides.bAttenuate = true;
		Horn->AttenuationOverrides.bSpatialize = true;
		Horn->AttenuationOverrides.AttenuationShapeExtents = FVector(400.f, 0.f, 0.f);
		Horn->AttenuationOverrides.FalloffDistance = 7000.f;
		Horn->SetVolumeMultiplier(0.75f);
		Horn->SetSound(Wave);
		AddInstanceComponent(Horn);
		Horn->RegisterComponent();
		Horns.Add(Horn);
		HornWaves.Add(Wave);
	}
	HornSlots.SetNum(Horns.Num());
}

double AMFBusNetwork::BusHead(int32 LineIndex, int32 Bus, double Now, float* OutScheduleMps) const
{
	const FLine& Line = Lines[LineIndex];
	const double LoopS = Line.Timetable.GetLoopS();
	return Line.Timetable.HeadAt(Now + Line.ClockOffsetS + Bus * LoopS / Line.BusCount - Line.LagS[Bus], OutScheduleMps);
}

double AMFBusNetwork::PullAt(const FLine& Line, double AtM) const
{
	if (Line.Pulls.IsEmpty())
	{
		return 0.0;
	}
	using namespace MFBus;
	// At a stop, the whole bus stands pulled in, from just behind its tail to just past its front; it eases in over
	// PullInM before that and back out over PullOutM after (every part of the bus follows the same line).
	const double Loop = Line.Path.GetLengthM();
	const double Tail = FMFBusLayout::LengthM(Line.bArticulated) + 1.0;
	const double Here = Line.Path.Wrap(AtM);
	double Best = 0.0;
	for (const double Shift : { 0.0, Loop, -Loop })
	{
		const double At = Here + Shift;
		int32 Index = Algo::LowerBoundBy(Line.Pulls, At - 1.0 - PullOutM, [](const FVector2D& Pull) { return Pull.X; });
		for (; Index < Line.Pulls.Num() && Line.Pulls[Index].X <= At + Tail + PullInM; ++Index)
		{
			const double D = At - Line.Pulls[Index].X;
			const double Share = D < -Tail ? FMath::SmoothStep(-Tail - PullInM, -Tail, D)
				: D > 1.0 ? 1.0 - FMath::SmoothStep(1.0, 1.0 + PullOutM, D) : 1.0;
			Best = FMath::Max(Best, Line.Pulls[Index].Y * Share);
		}
	}
	return Best;
}

FVector AMFBusNetwork::Where(const FLine& Line, double AtM, FVector* OutDirection) const
{
	FVector Direction;
	const FVector Point = Line.Path.Sample(AtM, &Direction);
	if (OutDirection)
	{
		*OutDirection = Direction;
	}
	const double Pull = PullAt(Line, AtM);
	return Pull > 0.0 ? Point + FVector(Direction.Y, -Direction.X, 0.0) * Pull : Point;
}

AMFBusNetwork::FBodyPose AMFBusNetwork::GetBodyPose(const FLine& Line, double HeadM, int32 Body) const
{
	FBodyPose Pose;
	FVector Direction;
	const double FromM = FMFBusLayout::FrontOf(Line.bArticulated, Body);
	const double ToM = FMFBusLayout::BackOf(Line.bArticulated, Body);
	const FVector Front = Where(Line, HeadM - FromM, &Direction);
	const FVector Back = Where(Line, HeadM - ToM);
	Pose.CentreM = (Front + Back) * 0.5;
	Pose.AxisM = (Front - Back).GetSafeNormal(UE_SMALL_NUMBER, Direction);
	Pose.bHidden = IsHidden(Line, Line.Path.Wrap(HeadM - (FromM + ToM) * 0.5));
	return Pose;
}

void AMFBusNetwork::GetBusViews(const FVector& NearWorld, float RangeM, TArray<FMFBusView>& Out) const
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
		const double Length = FMFBusLayout::LengthM(Line.bArticulated);
		for (int32 Bus = 0; Bus < Line.BusCount; ++Bus)
		{
			const double Head = BusHead(LineIndex, Bus, Now);
			const FVector HeadM = Line.Path.Sample(Head);
			if (FVector::Dist2D(HeadM, Near) > RangeM + Length || IsHidden(Line, Line.Path.Wrap(Head - Length * 0.5)))
			{
				continue;
			}
			FMFBusView& View = Out.AddDefaulted_GetRef();
			View.HeadWorld = ToWorld(HeadM);
			View.TailWorld = ToWorld(Line.Path.Sample(Head - Length));
			View.Color = Line.Color;
			View.Ref = Line.Ref;
		}
	}
}

void AMFBusNetwork::GetStreetBodies(const FVector& NearWorld, float RangeM, TArray<FMFStreetBody>& Out) const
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
		const float Length = FMFBusLayout::LengthM(Line.bArticulated);
		for (int32 Bus = 0; Bus < Line.BusCount; ++Bus)
		{
			float Schedule = 0.f;
			const double Head = BusHead(LineIndex, Bus, Now, &Schedule);
			if (FVector::Dist2D(Line.Path.Sample(Head), Near) > RangeM + Length)
			{
				continue;
			}
			for (float Back = 0.f; Back < Length + 2.9f; Back += 3.f)
			{
				const double At = Head - FMath::Min(Back, Length);
				if (IsHidden(Line, Line.Path.Wrap(At)))
				{
					continue;
				}
				FVector Direction;
				const FVector PointM = Where(Line, At, &Direction);
				FMFStreetBody& Body = Out.AddDefaulted_GetRef();
				Body.PointWorld = ToWorld(PointM);
				Body.DirectionWorld = ToWorldVector(Direction).GetSafeNormal2D();
				Body.HalfWidthM = FMFBusLayout::WidthM * 0.5f;
				Body.SpeedMps = Line.HoldS[Bus] > 0.f ? 0.f : Schedule * Line.Pace[Bus];
				Body.Kind = FMFStreetBody::EKind::Bus;
			}
		}
	}
}

void AMFBusNetwork::Tick(float DeltaSeconds)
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
	// The buses are drawn round the camera (a QA camera may be far from the bike); the bike meets them where it is.
	FVector Eye = Bike ? Bike->GetActorLocation() : FVector::ZeroVector;
	if (PC && PC->PlayerCameraManager)
	{
		Eye = PC->PlayerCameraManager->GetCameraLocation();
	}
	const FVector EyeM = ToMetres(Eye);
	if (bQA && Bike && QAWarpAtS > 0.0 && Now >= QAWarpAtS)
	{
		QAWarpAtS = -1.0;
		Bike->WarpTo(QAWarpTo, false);
		UE_LOG(LogTemp, Display, TEXT("Grenoble buses QA: the bike cuts into the lane"));
	}
	UpdatePaces(Now, DeltaSeconds, Bike, EyeM);
	if (Bike)
	{
		ImmuneS = FMath::Max(0.f, ImmuneS - DeltaSeconds);
		UpdateHazards(*Bike);
	}
	UpdatePuppets(Now, EyeM);
	LetterCheckS -= DeltaSeconds;
	if (LetterCheckS <= 0.f)
	{
		LetterCheckS = 0.3f;
		UpdateLettering(EyeM);
	}
	// QA: every 2 s, the bus nearest the bike.
	QALogS -= DeltaSeconds;
	if (bQA && Bike && QALogS <= 0.f)
	{
		QALogS = 2.f;
		const FVector BikeM = ToMetres(Bike->GetActorLocation());
		int32 NearLine = INDEX_NONE;
		int32 NearBus = INDEX_NONE;
		float NearSpeed = 0.f;
		double NearM = TNumericLimits<double>::Max();
		for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
		{
			for (int32 Bus = 0; Bus < Lines[LineIndex].BusCount; ++Bus)
			{
				float Speed = 0.f;
				const double Distance = FVector::Dist2D(Lines[LineIndex].Path.Sample(BusHead(LineIndex, Bus, Now, &Speed)), BikeM);
				if (Distance < NearM)
				{
					NearM = Distance;
					NearLine = LineIndex;
					NearBus = Bus;
					NearSpeed = Speed * Lines[LineIndex].Pace[Bus];
				}
			}
		}
		if (NearLine != INDEX_NONE)
		{
			UE_LOG(LogTemp, Display, TEXT("Grenoble buses QA: nearest bus line %s #%d, front %.1f m from the bike at %.0f km/h (pace %.2f, %.0f s late); bike %s at %.0f km/h; %.0f fps"),
				*Lines[NearLine].Ref, NearBus, NearM, NearSpeed * 3.6f, Lines[NearLine].Pace[NearBus], Lines[NearLine].LagS[NearBus],
				Bike->IsKnockedDown() ? TEXT("knocked down") : TEXT("up"), Bike->GetSpeedKmh(), DeltaSeconds > 0.f ? 1.f / DeltaSeconds : 0.f);
		}
	}
	for (int32 Slot = 0; Slot < HornSlots.Num(); ++Slot)
	{
		FHornSlot& Horn = HornSlots[Slot];
		if (Horn.LeftS <= 0.f)
		{
			continue;
		}
		Horn.LeftS -= DeltaSeconds;
		if (Horn.LeftS <= 0.f)
		{
			Horns[Slot]->Stop();
		}
		else if (Lines.IsValidIndex(Horn.Line))
		{
			// The horn goes with the bus's front.
			Horns[Slot]->SetRelativeLocation(ToLocal(Lines[Horn.Line].Path.Sample(BusHead(Horn.Line, Horn.Bus, Now)) + FVector(0.0, 0.0, 1.2)));
		}
	}
}

void AMFBusNetwork::UpdatePaces(double Now, float DeltaS, AMFOpenWorldBike* Bike, const FVector& EyeM)
{
	using namespace MFBus;
	const FVector BikeM = Bike ? ToMetres(Bike->GetActorLocation()) : FVector::ZeroVector;
	// Where every bus is (by its own clock). Those near the bike or the camera look ahead; the others, out of sight,
	// have nothing in their way and make up any time lost.
	Active.Reset();
	for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
	{
		FLine& Line = Lines[LineIndex];
		for (int32 Bus = 0; Bus < Line.BusCount; ++Bus)
		{
			Line.HornRestS[Bus] = FMath::Max(0.f, Line.HornRestS[Bus] - DeltaS);
			Line.HoldS[Bus] = FMath::Max(0.f, Line.HoldS[Bus] - DeltaS);
			float Speed = 0.f;
			const double Head = BusHead(LineIndex, Bus, Now, &Speed);
			FVector Direction;
			const FVector HeadM = Where(Line, Head, &Direction);
			const bool bNear = (Bike && FVector::Dist2D(HeadM, BikeM) < ShowRangeM) || FVector::Dist2D(HeadM, EyeM) < ShowRangeM;
			if (bNear && !IsHidden(Line, Head))
			{
				Active.Add({ LineIndex, Bus, Head, Speed, HeadM, Direction });
				continue;
			}
			Line.Pace[Bus] = FMFBusPace::Next(Line.Pace[Bus], Speed, Line.HoldS[Bus] > 0.f ? 0.f : -1.f, Line.LagS[Bus], DeltaS);
			Line.LagS[Bus] = FMath::Max(0.0, Line.LagS[Bus] + (1.0 - Line.Pace[Bus]) * DeltaS);
		}
	}
	// The street traffic round the buses drawn, brought into the map frame (metres): they queue behind it too.
	TrafficBodies.Reset();
	if (!Active.IsEmpty())
	{
		if (!Traffic.IsValid() && Now >= TrafficSearchS)
		{
			TrafficSearchS = Now + 2.0;
			if (TActorIterator<AMFGrenobleTraffic> Found(GetWorld()); Found)
			{
				Traffic = *Found;
			}
		}
		if (const AMFGrenobleTraffic* Cars = Cast<AMFGrenobleTraffic>(Traffic.Get()))
		{
			Cars->GetStreetBodies(ToWorld(EyeM), ShowRangeM + 100.f, TrafficBodies);
			for (FMFStreetBody& Car : TrafficBodies)
			{
				const FVector Local = GetActorTransform().InverseTransformVector(Car.DirectionWorld);
				Car.PointWorld = ToMetres(Car.PointWorld);
				Car.DirectionWorld = FVector(Local.X, -Local.Y, 0.0).GetSafeNormal();
			}
		}
	}
	for (const FActive& A : Active)
	{
		FLine& Line = Lines[A.Line];
		// Its way ahead, pulling in to the kerb at a stop as it will.
		FMFBusLookAhead Ahead;
		Ahead.Build(A.HeadM, [this, &Line](double AtM) { return Where(Line, AtM); });
		float Gap = Line.HoldS[A.Bus] > 0.f ? 0.f : -1.f;
		bool bForBike = false;
		if (Bike && FVector::Dist2D(A.HeadPosM, BikeM) < FMFBusLookAhead::RangeM + 5.0)
		{
			const float ToBike = Ahead.GapTo(BikeM, FMFBusHazard::BikeHalfWidthM);
			if (ToBike >= 0.f && (Gap < 0.f || ToBike < Gap))
			{
				Gap = FMath::Max(0.f, ToBike - FMFBusHazard::BikeHalfLengthM);
				bForBike = true;
			}
		}
		// The bus ahead going the same way, whatever its line: its body from just behind its front to its back.
		for (const FActive& O : Active)
		{
			if (&O == &A || FVector::Dist2D(O.HeadPosM, A.HeadPosM) > FMFBusLookAhead::RangeM + FMFBusLayout::ArticulatedM
				|| FVector::DotProduct(O.Direction, A.Direction) < 0.7)
			{
				continue;
			}
			const FLine& Other = Lines[O.Line];
			const float Length = FMFBusLayout::LengthM(Other.bArticulated);
			for (float Back = 1.f; Back < Length + 2.9f; Back += 3.f)
			{
				const float ToBus = Ahead.GapTo(Where(Other, O.HeadM - FMath::Min(Back, Length)), FMFBusHazard::BusHalfWidthM);
				if (ToBus >= 0.f && (Gap < 0.f || ToBus < Gap))
				{
					Gap = ToBus;
					bForBike = false;
				}
			}
		}
		// The cars and motorbikes ahead going its way (those crossing its way wait for it).
		for (const FMFStreetBody& Car : TrafficBodies)
		{
			const FVector2D Way(Car.DirectionWorld.X, Car.DirectionWorld.Y);
			if (FVector::DistSquared2D(Car.PointWorld, A.HeadPosM) > FMath::Square(FMFBusLookAhead::RangeM + 5.0)
				|| FVector2D::DotProduct(Way, FVector2D(A.Direction.X, A.Direction.Y)) < 0.7)
			{
				continue;
			}
			const float ToCar = Ahead.GapTo(Car.PointWorld, FMFBusLayout::WidthM * 0.5f + Car.HalfWidthM);
			if (ToCar >= 0.f && (Gap < 0.f || ToCar < Gap))
			{
				Gap = ToCar;
				bForBike = false;
			}
		}
		float& Pace = Line.Pace[A.Bus];
		const float Before = Pace;
		Pace = FMFBusPace::Next(Pace, A.ScheduleMps, Gap, Line.LagS[A.Bus], DeltaS);
		Line.LagS[A.Bus] = FMath::Max(0.0, Line.LagS[A.Bus] + (1.0 - Pace) * DeltaS);
		// The horn: at a bike it has to brake for, or that keeps it from pulling away.
		if (bForBike && Gap < FMFBusHazard::HornGapM && A.ScheduleMps > 0.5f && Line.HornRestS[A.Bus] <= 0.f && (Pace < Before - 1e-4f || Pace < 0.2f))
		{
			Line.HornRestS[A.Bus] = MFBus::HornRestS;
			Honk(A.Line, A.Bus, Pace < 0.2f ? 3 : 2, A.HeadM);
		}
	}
}

void AMFBusNetwork::UpdateHazards(AMFOpenWorldBike& Bike)
{
	if (ImmuneS > 0.f || Bike.IsKnockedDown())
	{
		return;
	}
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const FVector BikeM = ToMetres(Bike.GetActorLocation());
	for (const FActive& A : Active)
	{
		const FLine& Line = Lines[A.Line];
		if (FVector::Dist2D(A.HeadPosM, BikeM) > FMFBusLayout::ArticulatedM + 5.0)
		{
			continue;
		}
		float Schedule = 0.f;
		const double Head = BusHead(A.Line, A.Bus, Now, &Schedule);
		const float Speed = Schedule * Line.Pace[A.Bus];
		for (int32 Body = 0; Body < FMFBusLayout::BodyCount(Line.bArticulated); ++Body)
		{
			const FBodyPose Pose = GetBodyPose(Line, Head, Body);
			if (Pose.bHidden)
			{
				continue;
			}
			const float Length = FMFBusLayout::BackOf(Line.bArticulated, Body) - FMFBusLayout::FrontOf(Line.bArticulated, Body);
			const FVector D = BikeM - Pose.CentreM;
			const FVector Side = FVector(Pose.AxisM.Y, -Pose.AxisM.X, 0.0).GetSafeNormal();
			const double Along = FVector::DotProduct(D, Pose.AxisM);
			const FVector LocalM(Along, FVector::DotProduct(D, Side), D.Z - Along * Pose.AxisM.Z);
			if (FMFBusHazard::Touches(LocalM, Length))
			{
				Hit(A.Line, A.Bus, Pose, Length, LocalM, Speed, Body == 0 && FMFBusHazard::IsFrontHit(LocalM, Length), Bike);
				return;
			}
		}
	}
}

void AMFBusNetwork::Honk(int32 LineIndex, int32 Bus, int32 Blasts, double HeadM)
{
	if (Horns.IsEmpty())
	{
		return;
	}
	const int32 Slot = NextHorn;
	NextHorn = (NextHorn + 1) % Horns.Num();
	Horns[Slot]->Stop();
	HornWaves[Slot]->Honk(Blasts);
	Horns[Slot]->SetRelativeLocation(ToLocal(Lines[LineIndex].Path.Sample(HeadM) + FVector(0.0, 0.0, 1.2)));
	Horns[Slot]->Play();
	HornSlots[Slot] = { LineIndex, Bus, UMFBusHornWave::LengthS(Blasts) + 0.2f };
	if (bQA || HonksLogged < 3)
	{
		++HonksLogged;
		UE_LOG(LogTemp, Display, TEXT("Grenoble buses: line %s bus %d sounds its horn at the bike (%d blasts)"), *Lines[LineIndex].Ref, Bus, Blasts);
	}
}

void AMFBusNetwork::Hit(int32 LineIndex, int32 Bus, const FBodyPose& Pose, float BodyLengthM, const FVector& LocalM, float SpeedMps, bool bFront,
	AMFOpenWorldBike& Bike)
{
	FLine& Line = Lines[LineIndex];
	const FVector Flat = FVector(Pose.AxisM.X, Pose.AxisM.Y, 0.0).GetSafeNormal();
	const FVector Side(Flat.Y, -Flat.X, 0.0);
	const double SideSign = LocalM.Y >= 0.0 ? 1.0 : -1.0;
	if (bFront && SpeedMps > FMFBusHazard::KnockMps)
	{
		// Run into from the front: thrown clear to the side it was on and a little ahead, and down. The bus stops.
		const double Clear = FMFBusLayout::WidthM * 0.5 + FMFBusHazard::ReachAcrossM + 0.8;
		const FVector PushM = Side * (SideSign * Clear - LocalM.Y) + Flat * 2.0;
		Bike.KnockDown(ToWorldVector(PushM), TEXT("PERCUTÉ PAR LE BUS !"));
		ImmuneS = AMFOpenWorldBike::KnockDownTotalS + MFBus::ImmuneAfterS;
		Line.HoldS[Bus] = MFBus::HoldAfterHitS;
		if (const UGameInstance* Game = GetGameInstance())
		{
			if (UMFGarageSubsystem* Garage = Game->GetSubsystem<UMFGarageSubsystem>())
			{
				Garage->PostNotice(TEXT("PERCUTÉ PAR LE BUS"), FString::Printf(TEXT("Ligne %s · un bus de 20 tonnes ne s'arrête pas net"), *Line.Ref), Line.Color);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble buses: line %s bus %d hit the bike at %.0f km/h: knocked down, thrown %.1f m"),
			*Line.Ref, Bus, SpeedMps * 3.6f, PushM.Size2D());
		return;
	}
	// Its side, or standing: a wall. Out the shortest way.
	const double OutAlong = BodyLengthM * 0.5 + FMFBusHazard::ReachAlongM - FMath::Abs(LocalM.X);
	const double OutAcross = FMFBusLayout::WidthM * 0.5 + FMFBusHazard::ReachAcrossM - FMath::Abs(LocalM.Y);
	const FVector PushM = OutAcross <= OutAlong ? Side * (SideSign * (OutAcross + 0.05))
		: Flat * ((LocalM.X >= 0.0 ? 1.0 : -1.0) * (OutAlong + 0.05));
	Bike.BumpInto(ToWorldVector(PushM), 0.3f);
}

void AMFBusNetwork::UpdatePuppets(double Now, const FVector& EyeM)
{
	using namespace MFBus;
	// The buses near the camera, nearest first, rigid and articulated apart; each keeps its puppet while it stays in range.
	struct FNear
	{
		int32 Line;
		int32 Bus;
		double DistanceM;
	};
	TArray<FNear, TInlineAllocator<64>> Near[2];
	for (int32 LineIndex = 0; LineIndex < Lines.Num(); ++LineIndex)
	{
		const FLine& Line = Lines[LineIndex];
		const double Length = FMFBusLayout::LengthM(Line.bArticulated);
		for (int32 Bus = 0; Bus < Line.BusCount; ++Bus)
		{
			const double Head = BusHead(LineIndex, Bus, Now);
			const FVector HeadM = Line.Path.Sample(Head);
			const FVector TailM = Line.Path.Sample(Head - Length);
			if (!InCity(HeadM, CityHalfM) || !InCity(TailM, CityHalfM) || (IsHidden(Line, Head) && IsHidden(Line, Line.Path.Wrap(Head - Length))))
			{
				continue;
			}
			const double Distance = FMath::Min(FVector::Dist2D(HeadM, EyeM), FVector::Dist2D(TailM, EyeM));
			if (Distance < ShowRangeM)
			{
				Near[Line.bArticulated ? 1 : 0].Add({ LineIndex, Bus, Distance });
			}
		}
	}
	for (int32 Pool = 0; Pool < 2; ++Pool)
	{
		TArray<FNear, TInlineAllocator<64>>& List = Near[Pool];
		const bool bArticulated = Pool == 1;
		List.Sort([](const FNear& A, const FNear& B) { return A.DistanceM < B.DistanceM; });
		const int32 Size = bArticulated ? ArticulatedPoolSize : RigidPoolSize;
		if (List.Num() > Size)
		{
			List.SetNum(Size);
		}
		TArray<bool, TInlineAllocator<64>> Taken;
		Taken.Init(false, List.Num());
		for (FPuppet& Puppet : Puppets)
		{
			if (Puppet.bArticulated != bArticulated)
			{
				continue;
			}
			const int32 Found = List.IndexOfByPredicate([&Puppet](const FNear& N) { return N.Line == Puppet.Line && N.Bus == Puppet.Bus; });
			if (Found == INDEX_NONE)
			{
				Puppet.Line = INDEX_NONE;
				Puppet.Bus = INDEX_NONE;
			}
			else
			{
				Taken[Found] = true;
			}
		}
		for (int32 Index = 0; Index < List.Num(); ++Index)
		{
			if (Taken[Index])
			{
				continue;
			}
			if (FPuppet* Free = Puppets.FindByPredicate([bArticulated](const FPuppet& P) { return P.bArticulated == bArticulated && P.Line == INDEX_NONE; }))
			{
				Free->Line = List[Index].Line;
				Free->Bus = List[Index].Bus;
			}
		}
	}

	for (int32 Index = 0; Index < Puppets.Num(); ++Index)
	{
		FPuppet& Puppet = Puppets[Index];
		const int32 BodyCount = FMFBusLayout::BodyCount(Puppet.bArticulated);
		const auto Own = [this, &Puppet](int32 Body) { return Bodies[Puppet.FirstBody + Body].Get(); };
		if (Puppet.Line == INDEX_NONE)
		{
			if (Puppet.bShown)
			{
				Puppet.bShown = false;
				for (int32 Body = 0; Body < BodyCount; ++Body)
				{
					Own(Body)->SetVisibility(false, true);
					Puppet.bBodyShown[Body] = false;
				}
			}
			continue;
		}
		const FLine& Line = Lines[Puppet.Line];
		const double Head = BusHead(Puppet.Line, Puppet.Bus, Now);
		Puppet.bShown = true;
		// A new line: its colours and number. A new way: its destination.
		if (Puppet.ShownLine != Puppet.Line)
		{
			Puppet.ShownLine = Puppet.Line;
			Puppet.ShownTerminus = INDEX_NONE;
			for (int32 Body = 0; Body < BodyCount; ++Body)
			{
				Own(Body)->SetMaterial(SecBand, LineBands[Puppet.Line]);
			}
			Own(0)->SetMaterial(SecSquare, LineSquares[Puppet.Line]);
			UTextRenderComponent* Number = Headsigns[Index * 2 + 1];
			Number->SetText(FText::FromString(Line.Ref));
			Number->SetWorldSize(Line.Ref.Len() <= 2 ? 18.f : 13.f);
		}
		const int32 Terminus = Head < Line.SplitM - 0.01 ? 1 : 0;
		if (Puppet.ShownTerminus != Terminus)
		{
			Puppet.ShownTerminus = Terminus;
			const FString Words = AMFGrenobleMap::Upper(Line.Termini[Terminus]);
			// About 0.62 of a letter's height per letter, on a 1.6 m panel.
			UTextRenderComponent* Destination = Headsigns[Index * 2];
			Destination->SetText(FText::FromString(Words));
			Destination->SetWorldSize(FMath::Min(13.f, 160.f / (0.62f * FMath::Max(Words.Len(), 1))));
		}
		for (int32 Body = 0; Body < BodyCount; ++Body)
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
	}
}

void AMFBusNetwork::UpdateLettering(const FVector& EyeM)
{
	using namespace MFBus;
	if (LetterSlots.IsEmpty())
	{
		return;
	}
	// The stops nearest the camera.
	TArray<TPair<double, int32>, TInlineAllocator<64>> Near;
	for (int32 Index = 0; Index < Stops.Num(); ++Index)
	{
		const double Distance = FVector::Dist2D(Stops[Index].PoleM, EyeM);
		if (Distance < LetterRangeM)
		{
			Near.Emplace(Distance, Index);
		}
	}
	Near.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	if (Near.Num() > LetterSlots.Num())
	{
		Near.SetNum(LetterSlots.Num());
	}
	constexpr int32 PerSlot = 2 + 2 * MaxStopLines;
	TArray<bool, TInlineAllocator<64>> Placed;
	Placed.Init(false, Near.Num());
	for (int32 Slot = 0; Slot < LetterSlots.Num(); ++Slot)
	{
		const int32 Found = Near.IndexOfByPredicate([this, Slot](const TPair<double, int32>& N) { return N.Value == LetterSlots[Slot].Stop; });
		if (Found != INDEX_NONE)
		{
			Placed[Found] = true;
			continue;
		}
		if (LetterSlots[Slot].Stop != INDEX_NONE)
		{
			LetterSlots[Slot].Stop = INDEX_NONE;
			for (int32 k = 0; k < PerSlot; ++k)
			{
				Letters[Slot * PerSlot + k]->SetVisibility(false);
			}
		}
	}
	for (int32 Index = 0; Index < Near.Num(); ++Index)
	{
		if (Placed[Index])
		{
			continue;
		}
		const int32 Slot = LetterSlots.IndexOfByPredicate([](const FLetterSlot& S) { return S.Stop == INDEX_NONE; });
		if (Slot == INDEX_NONE)
		{
			break;
		}
		const FStop& Stop = Stops[Near[Index].Value];
		LetterSlots[Slot].Stop = Near[Index].Value;
		const FTransform Frame = StopFrame(Stop);
		const FVector2D Right(Stop.Direction.Y, -Stop.Direction.X);
		const double O = FVector2D::DotProduct(Stop.Out, Right) >= 0.0 ? 1.0 : -1.0;
		const int32 N = Stop.Lines.Num();
		const double Spacing = FMath::Min(27.0, 78.0 / FMath::Max(N, 1));
		const double Square = FMath::Min(22.0, Spacing - 4.0);
		for (int32 FaceIndex = 0; FaceIndex < 2; ++FaceIndex)
		{
			const double Face = FaceIndex == 0 ? 1.0 : -1.0;
			// The text's +X faces its readers.
			const FRotator Facing(0.f, Face > 0.0 ? 0.f : 180.f, 0.f);
			UTextRenderComponent* Name = Letters[Slot * PerSlot + FaceIndex];
			Name->SetText(FText::FromString(Stop.Name));
			Name->SetWorldSize(FMath::Min(9.f, 74.f / (0.6f * FMath::Max(Stop.Name.Len(), 1))));
			Name->SetRelativeTransform(FTransform(Facing, FVector(Face * 3.7, O * FlagYcm, NameZcm)) * Frame);
			Name->SetVisibility(true);
			for (int32 k = 0; k < MaxStopLines; ++k)
			{
				UTextRenderComponent* Number = Letters[Slot * PerSlot + 2 + FaceIndex * MaxStopLines + k];
				if (k >= N)
				{
					Number->SetVisibility(false);
					continue;
				}
				const FString& Ref = Lines[Stop.Lines[k]].Ref;
				const double Y = O * FlagYcm - Face * (k - (N - 1) * 0.5) * Spacing;
				Number->SetText(FText::FromString(Ref));
				Number->SetWorldSize(FMath::Min(13.f, static_cast<float>(Square - 4.0) / (0.6f * FMath::Max(Ref.Len(), 1))));
				Number->SetRelativeTransform(FTransform(Facing, FVector(Face * 4.2, Y, BadgeZcm)) * Frame);
				Number->SetVisibility(true);
			}
		}
	}
}

void AMFBusNetwork::StartQA(const FString& Mode)
{
	using namespace MFBus;
	bQA = true;
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	if (!Bike || Lines.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble buses QA: no bike or no bus line"));
		return;
	}
	int32 LineIndex = Lines.IndexOfByPredicate([](const FLine& L) { return L.Ref == TEXT("C1"); });
	if (LineIndex == INDEX_NONE)
	{
		LineIndex = 0;
	}
	FLine& Line = Lines[LineIndex];
	for (int32 Bus = 0; Bus < Line.BusCount; ++Bus)
	{
		Line.LagS[Bus] = 0.0;
		Line.Pace[Bus] = 1.f;
		Line.HoldS[Bus] = 0.f;
	}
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

	if (Mode == TEXT("block") || Mode == TEXT("hit"))
	{
		// A time when, LeadS later, bus 0 cruises through town, near the middle, with no stop just before.
		constexpr double LeadS = 9.0;
		const float Cruise = Line.Timetable.TopMps * 0.95f;
		double BestT = -1.0;
		double BestDistance = TNumericLimits<double>::Max();
		for (double T = 0.0; T < Line.Timetable.GetLoopS(); T += 0.5)
		{
			float Speed = 0.f;
			float Before = 0.f;
			const double Head = Line.Timetable.HeadAt(T + LeadS, &Speed);
			Line.Timetable.HeadAt(T + LeadS - 4.0, &Before);
			const FVector P = Line.Path.Sample(Head);
			if (Speed < Cruise || Before < Cruise || !InCity(P, 2500.0) || IsHidden(Line, Head) || IsHidden(Line, Line.Path.Wrap(Head - 60.0)))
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
			UE_LOG(LogTemp, Warning, TEXT("Grenoble buses QA: no stretch where line %s cruises in town"), *Line.Ref);
			return;
		}
		Line.ClockOffsetS = BestT - Now;
		FVector Direction;
		const FVector At = Line.Path.Sample(Line.Timetable.HeadAt(BestT + LeadS), &Direction);
		const FVector Right(Direction.Y, -Direction.X, 0.0);
		if (Mode == TEXT("block"))
		{
			// In the lane, facing the bus: it stops short of the bike and sounds its horn.
			Bike->WarpTo(FTransform(Facing(-Direction), ToWorld(At + Right * 0.3)), false);
		}
		else
		{
			// On the pavement, then into the lane when the bus is 9 m away: too late for it to stop.
			Bike->WarpTo(FTransform(Facing(-Right), ToWorld(At + Right * 3.6)), false);
			QAWarpTo = FTransform(Facing(-Right), ToWorld(At + Right * 0.3));
			QAWarpAtS = Now + LeadS - 9.0 / Line.Timetable.TopMps;
		}
		Film(ToWorld(At - Right * 9.0 + Direction * 7.0 + FVector(0.0, 0.0, 3.0)), ToWorld(At - Direction * 7.0 + FVector(0.0, 0.0, 1.3)), 65.f);
		UE_LOG(LogTemp, Display, TEXT("Grenoble buses QA (%s): the bike at %.0f m E, %.0f m N on line %s; a bus %.0f m away at %.0f km/h is due there in %.1f s"),
			*Mode, At.X, At.Y, *Line.Ref, FVector::Dist(At, Line.Path.Sample(Line.Timetable.HeadAt(BestT))), Line.Timetable.TopMps * 3.6f, LeadS);
		return;
	}

	// The nearest line C1 stop in town with its pole, where the head halts.
	const FVector BikeM = ToMetres(Bike->GetActorLocation());
	int32 BestHalt = INDEX_NONE;
	int32 BestStop = INDEX_NONE;
	double BestDistance = TNumericLimits<double>::Max();
	for (int32 Halt = 0; Halt < Line.Timetable.GetHaltCount(); ++Halt)
	{
		const FMFTramHalt& H = Line.Timetable.GetHalt(Halt);
		const FVector At = Line.Path.Sample(H.AtM);
		if (H.WaitS > 60.f || !InCity(At, 3000.0) || IsHidden(Line, H.AtM))
		{
			continue;
		}
		const FVector Door = Line.Path.Sample(H.AtM - 1.5);
		const int32 Stop = Stops.IndexOfByPredicate([&Door, LineIndex](const FStop& S)
		{
			return FVector::Dist2D(S.PoleM, Door) < 12.0 && S.Lines.Contains(LineIndex);
		});
		if (Stop != INDEX_NONE && FVector::Dist2D(At, BikeM) < BestDistance)
		{
			BestDistance = FVector::Dist2D(At, BikeM);
			BestHalt = Halt;
			BestStop = Stop;
		}
	}
	if (BestHalt == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble buses QA: no line %s stop with a pole in town"), *Line.Ref);
		return;
	}
	// Bus 0 pulls in 12 s from now.
	Line.ClockOffsetS = Line.Timetable.ArrivalS(BestHalt) - (Now + 12.0);
	const FMFTramHalt& Halt = Line.Timetable.GetHalt(BestHalt);
	const FStop& Stop = Stops[BestStop];
	FVector Direction;
	const FVector HaltM = Line.Path.Sample(Halt.AtM, &Direction);
	const FVector Out = FVector(Stop.Out, 0.0);
	// The bike on the pavement just past the pole and where the bus's front will stand, facing the bus to come.
	Bike->WarpTo(FTransform(Facing(-Direction), ToWorld(Stop.PoleM + Out * 1.5 + Direction * 3.5)), false);
	if (Mode == TEXT("aerial"))
	{
		// From above the street, behind the stop: the bus pulls in to the kerb under the camera.
		Film(ToWorld(Stop.PoleM - Out * 4.0 - Direction * 22.0 + FVector(0.0, 0.0, 14.0)), ToWorld(Stop.PoleM - Out * 1.5), 60.f);
	}
	else if (Mode == TEXT("sign"))
	{
		// The sign from the street just past it, the shelter behind it.
		const FVector Flag = Stop.PoleM + Out * (FlagYcm / 100.0) + FVector(0.0, 0.0, 2.62);
		Film(ToWorld(Flag + Direction * 3.2 - Out * 0.8 + FVector(0.0, 0.0, -0.4)), ToWorld(Flag), 45.f);
	}
	else if (Mode != TEXT("view"))
	{
		// Over the lane, ahead of where the bus stops: it comes in face on, the pole and the shelter beside it.
		Film(ToWorld(HaltM + Direction * 18.0 - Out * 0.4 + FVector(0.0, 0.0, 2.6)), ToWorld(HaltM - Direction * 8.0 + Out * 1.0 + FVector(0.0, 0.0, 1.6)), 62.f);
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble buses QA: line %s, stop %s (pole %s, %d lines%s): a bus pulls in 12 s from now"),
		*Line.Ref, *Halt.Name, *Stop.Name, Stop.Lines.Num(), Stop.bShelter ? TEXT(", shelter") : TEXT(""));
}
