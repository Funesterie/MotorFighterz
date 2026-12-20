// MotorFighterz — the police and the ambulances of Grenoble.

#include "MFEmergencyVehicles.h"
#include "MFGrenoblePilotMount.h"

#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MFBikeDefinition.h"
#include "MFGarageSubsystem.h"

namespace MFEmergencyParts
{
	/** The vehicle template's sports car (Content/Vehicles/SportsCar): origin between the axles, X forward. */
	constexpr TCHAR CarBodyPath[] = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar.SM_SportsCar");
	constexpr TCHAR CarGlassPath[] = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar_Glass.SM_SportsCar_Glass");
	constexpr TCHAR CarWheelPath[] = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar_Wheel.SM_SportsCar_Wheel");
	constexpr TCHAR HeadlampPath[] = TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenHeadlamp.M_NossenHeadlamp");
	constexpr TCHAR TailLampPath[] = TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenTailLamp.M_NossenTailLamp");
	/** The light bar on the roof (cm), and its two blue halves' offset sideways. */
	const FVector BarAt(-20.f, 0.f, 124.f);
	constexpr float BarHalfOffsetCm = 40.f;
	const FLinearColor PoliceWhite(0.82f, 0.84f, 0.88f);
	const FColor PoliceInk(12, 32, 120);
	/** The police motorbike's paint, and its rider's uniform: navy, a white helmet. */
	const FLinearColor MotoWhite(0.8f, 0.82f, 0.86f);
	const FLinearColor MotoBlue(0.02f, 0.06f, 0.34f);
	const FLinearColor MotoDark(0.018f, 0.02f, 0.03f);
	const FLinearColor Navy(0.014f, 0.02f, 0.065f);
	const FLinearColor DarkNavy(0.008f, 0.011f, 0.035f);
	const FLinearColor HelmetWhite(0.86f, 0.87f, 0.9f);
	const FLinearColor BootBlack(0.012f, 0.012f, 0.014f);
	/** The ambulance's box, the tape round it and its lettering. */
	const FLinearColor BoxWhite(0.84f, 0.85f, 0.86f);
	const FLinearColor BandOrange(1.f, 0.35f, 0.05f);
	const FLinearColor LineBlue(0.03f, 0.12f, 0.75f);
	const FColor SamuInk(14, 44, 150);

	/** Makes the parts on their owner: meshes (none colliding), tinted, words, the blue lenses and lamps of a rig. */
	struct FBuilder
	{
		AActor& Owner;
		UStaticMesh* Cube = nullptr;
		UStaticMesh* Sphere = nullptr;
		UMaterialInterface* Plain = nullptr;
		UMaterialInterface* Glow = nullptr;

		explicit FBuilder(AActor& InOwner)
			: Owner(InOwner)
		{
			Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
			Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
		}

		template <class TComponent>
		TComponent* Make(USceneComponent* AttachTo) const
		{
			TComponent* Component = NewObject<TComponent>(&Owner);
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetupAttachment(AttachTo);
			Owner.AddInstanceComponent(Component);
			return Component;
		}

		USceneComponent* Node(USceneComponent* AttachTo, const FVector& At) const
		{
			USceneComponent* Point = Make<USceneComponent>(AttachTo);
			Point->SetRelativeLocation(At);
			Point->RegisterComponent();
			return Point;
		}

		UStaticMeshComponent* Part(USceneComponent* AttachTo, UStaticMesh* Mesh, const FVector& At, const FRotator& Turn, const FVector& Scale, bool bShadow) const
		{
			UStaticMeshComponent* Piece = Make<UStaticMeshComponent>(AttachTo);
			Piece->SetStaticMesh(Mesh);
			// Met by the hazard checks, never by the physics: the bike rides through them.
			Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Piece->SetGenerateOverlapEvents(false);
			Piece->SetCanEverAffectNavigation(false);
			Piece->SetCastShadow(bShadow);
			Piece->bAffectDistanceFieldLighting = false;
			Piece->SetRelativeLocationAndRotation(At, Turn);
			Piece->SetRelativeScale3D(Scale);
			Piece->RegisterComponent();
			return Piece;
		}

		UMaterialInstanceDynamic* Colour(UMaterialInterface* Base, const FLinearColor& Value) const
		{
			if (!Base)
			{
				return nullptr;
			}
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, &Owner);
			Mid->SetVectorParameterValue(TEXT("Color"), Value);
			return Mid;
		}

		UMaterialInstanceDynamic* Tint(UStaticMeshComponent* Piece, UMaterialInterface* Base, const FLinearColor& Value, int32 Slot = 0) const
		{
			UMaterialInstanceDynamic* Mid = Piece ? Colour(Base, Value) : nullptr;
			if (Mid)
			{
				Piece->SetMaterial(Slot, Mid);
			}
			return Mid;
		}

		/** Paints the slots of these names (those the mesh has) with Mid. */
		static void Paint(UStaticMeshComponent* Piece, std::initializer_list<const TCHAR*> Slots, UMaterialInstanceDynamic* Mid)
		{
			for (const TCHAR* Slot : Slots)
			{
				const int32 Index = Piece && Mid ? Piece->GetMaterialIndex(FName(Slot)) : INDEX_NONE;
				if (Index != INDEX_NONE)
				{
					Piece->SetMaterial(Index, Mid);
				}
			}
		}

		void Word(USceneComponent* AttachTo, const TCHAR* Text, const FVector& At, float Yaw, float SizeCm, const FColor& Ink, bool bMirror = false) const
		{
			UTextRenderComponent* Letters = Make<UTextRenderComponent>(AttachTo);
			Letters->SetRelativeLocationAndRotation(At, FRotator(0.f, Yaw, 0.f));
			if (bMirror)
			{
				Letters->SetRelativeScale3D(FVector(1.f, -1.f, 1.f));
			}
			Letters->SetText(FText::FromString(Text));
			Letters->SetHorizontalAlignment(EHTA_Center);
			Letters->SetVerticalAlignment(EVRTA_TextCenter);
			Letters->SetWorldSize(SizeCm);
			Letters->SetTextRenderColor(Ink);
			Letters->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Letters->SetCastShadow(false);
			Letters->RegisterComponent();
		}

		/** A blue lens of the rig, dark until it flashes. */
		void Lens(FMFBeaconRig& Rig, USceneComponent* AttachTo, const FVector& At, const FVector& Scale, bool bLeft) const
		{
			if (!Cube)
			{
				return;
			}
			if (UMaterialInstanceDynamic* Mid = Tint(Part(AttachTo, Cube, At, FRotator::ZeroRotator, Scale, false), Glow ? Glow : Plain, Rig.Off))
			{
				Rig.Lenses.Add(Mid);
				Rig.LensLeft.Add(bLeft);
			}
		}

		/** The blue light a lens throws round, off until it flashes. */
		void Lamp(FMFBeaconRig& Rig, USceneComponent* AttachTo, const FVector& At, float RadiusCm, bool bLeft) const
		{
			UPointLightComponent* Light = Make<UPointLightComponent>(AttachTo);
			Light->SetRelativeLocation(At);
			Light->SetIntensityUnits(ELightUnits::Lumens);
			Light->SetIntensity(0.f);
			Light->SetLightColor(Rig.On);
			Light->SetAttenuationRadius(RadiusCm);
			Light->SetCastShadows(false);
			Light->SetVolumetricScatteringIntensity(0.f);
			Light->RegisterComponent();
			Rig.Lights.Add(Light);
			Rig.LightLeft.Add(bLeft);
		}
	};
}

// ------------------------------------------------------------------------------------------------ the rules

bool FMFPatrolWatch::Sees(const FVector2D& PatrolM, const FVector2D& PatrolDirection, const FVector2D& BikeM)
{
	const FVector2D To = BikeM - PatrolM;
	const double Distance = To.Size();
	if (Distance <= AroundM)
	{
		return true;
	}
	return Distance <= SeeM && FVector2D::DotProduct(To / Distance, PatrolDirection) >= SightCos;
}

bool FMFPatrolWatch::IsSpeeding(float BikeKmh, float LimitKmh)
{
	return BikeKmh > FMath::Max(LimitKmh + MarginKmh, MinKmh);
}

int32 FMFPatrolWatch::FineFor(EMFOffence Offence, float BikeKmh, float LimitKmh)
{
	switch (Offence)
	{
	case EMFOffence::Speeding:
		return BikeKmh - LimitKmh >= WellOverKmh ? 375 : 135;
	case EMFOffence::RedLight:
		return 135;
	case EMFOffence::Wheelie:
		return 500;
	case EMFOffence::Rammed:
		return 750;
	default:
		return 0;
	}
}

FString FMFPatrolWatch::Name(EMFOffence Offence)
{
	switch (Offence)
	{
	case EMFOffence::Speeding:
		return TEXT("EXCÈS DE VITESSE");
	case EMFOffence::RedLight:
		return TEXT("FEU ROUGE GRILLÉ");
	case EMFOffence::Wheelie:
		return TEXT("RODÉO URBAIN");
	case EMFOffence::Rammed:
		return TEXT("PATROUILLE PERCUTÉE");
	default:
		return FString();
	}
}

FString FMFPatrolWatch::Detail(EMFOffence Offence, float BikeKmh, float LimitKmh)
{
	switch (Offence)
	{
	case EMFOffence::Speeding:
		return FString::Printf(TEXT("%.0f km/h en zone %.0f"), BikeKmh, LimitKmh);
	case EMFOffence::RedLight:
		return FString::Printf(TEXT("Passé au rouge à %.0f km/h"), BikeKmh);
	case EMFOffence::Wheelie:
		return FString::Printf(TEXT("En roue arrière à %.0f km/h"), BikeKmh);
	case EMFOffence::Rammed:
		return FString::Printf(TEXT("Dans une voiture de police à %.0f km/h"), BikeKmh);
	default:
		return FString();
	}
}

bool FMFEmergencyWay::MakesWay(const FVector2D& OwnM, const FVector2D& OwnDirection, const FVector2D& UrgentM, const FVector2D& UrgentDirection, float ClearanceM)
{
	const FVector2D D = UrgentM - OwnM;
	const double Along = FVector2D::DotProduct(D, OwnDirection);
	const double Across = FMath::Abs(FVector2D::CrossProduct(OwnDirection, D));
	const double Dot = FVector2D::DotProduct(OwnDirection, UrgentDirection);
	if (Dot > 0.7)
	{
		// Coming up behind, in the same lane.
		return Along < ClearanceM && Along > -BehindM && Across < LaneM;
	}
	if (Dot < -0.7)
	{
		// Coming the other way down the street: both sides pull over, it goes down the middle.
		return Along > 1.0 && Along < AheadM && Across < OtherLaneM;
	}
	return false;
}

float FMFEmergencyWay::PullOverM(float KerbM, float HalfWidthM)
{
	return FMath::Clamp(KerbM - HalfWidthM - 0.3f, 0.f, MaxPullM);
}

float FMFEmergencyWay::PassM(float OwnHalfWidthM, float OtherHalfWidthM, float OtherSideM)
{
	return FMath::Clamp(OwnHalfWidthM + OtherHalfWidthM + 0.35f - OtherSideM, 0.f, MaxPassM);
}

bool FMFBeacon::IsLit(double TimeS, bool bLeft, float PeriodS)
{
	// Two flashes in each half: as the chase car's bar had them, 0.09 s on, 0.06 s off, 0.09 s on in every 0.4 s.
	const double Period = FMath::Max(static_cast<double>(PeriodS), 0.05);
	const double T = FMath::Fmod(FMath::Max(TimeS, 0.0), Period) / Period;
	const double Start = bLeft ? 0.0 : 0.5;
	return (T >= Start && T < Start + 0.1125) || (T >= Start + 0.1875 && T < Start + 0.3);
}

void FMFBeaconRig::Flash(double TimeS, bool bOn, bool bLights)
{
	const int32 LensCount = FMath::Min(Lenses.Num(), 16);
	const int32 LightCount = FMath::Min(Lights.Num(), 16);
	uint32 Mask = 0;
	if (bOn)
	{
		const bool bLeftLit = FMFBeacon::IsLit(TimeS, true, PeriodS);
		const bool bRightLit = FMFBeacon::IsLit(TimeS, false, PeriodS);
		for (int32 i = 0; i < LensCount; ++i)
		{
			if (LensLeft.IsValidIndex(i) && (LensLeft[i] ? bLeftLit : bRightLit))
			{
				Mask |= 1u << i;
			}
		}
		for (int32 i = 0; bLights && i < LightCount; ++i)
		{
			if (LightLeft.IsValidIndex(i) && (LightLeft[i] ? bLeftLit : bRightLit))
			{
				Mask |= 1u << (16 + i);
			}
		}
	}
	const uint32 Changed = Mask ^ LitMask;
	if (Changed == 0)
	{
		return;
	}
	LitMask = Mask;
	for (int32 i = 0; i < LensCount; ++i)
	{
		if ((Changed & (1u << i)) && Lenses[i])
		{
			Lenses[i]->SetVectorParameterValue(TEXT("Color"), (Mask & (1u << i)) ? On * 6.f : Off);
		}
	}
	for (int32 i = 0; i < LightCount; ++i)
	{
		const uint32 Bit = 1u << (16 + i);
		if ((Changed & Bit) && Lights[i])
		{
			Lights[i]->SetIntensity((Mask & Bit) ? Lumens : 0.f);
		}
	}
}

// ------------------------------------------------------------------------------------------------ the vehicles

/** Wheel centres, from the Phys_Wheel bones of SK_SportsCar (cm): front left, front right, rear left, rear right. */
const FVector MFEmergency::PoliceWheelAt[4] = { { 135.f, -90.f, 25.f }, { 135.f, 90.f, 25.f }, { -129.2f, -90.f, 26.5f }, { -129.2f, 90.f, 26.5f } };

bool MFEmergency::BuildPoliceCar(AActor& Owner, USceneComponent& Parent, const FVector& OriginCm, bool bBeams, FMFBeaconRig& Out)
{
	using namespace MFEmergencyParts;
	UStaticMesh* Body = LoadObject<UStaticMesh>(nullptr, CarBodyPath);
	UStaticMesh* Glass = LoadObject<UStaticMesh>(nullptr, CarGlassPath);
	UStaticMesh* Wheel = LoadObject<UStaticMesh>(nullptr, CarWheelPath);
	if (!Body || !Wheel)
	{
		return false;
	}
	UMaterialInterface* Headlamp = LoadObject<UMaterialInterface>(nullptr, HeadlampPath);
	UMaterialInterface* TailLamp = LoadObject<UMaterialInterface>(nullptr, TailLampPath);
	const FBuilder B(Owner);
	USceneComponent* Root = B.Node(&Parent, OriginCm);
	Out.Root = Root;
	Out.PeriodS = FMFBeacon::PolicePeriodS;
	Out.Lumens = 9000.f;

	// The car: the template's body painted white, its glass and wheels.
	UStaticMeshComponent* Shell = B.Part(Root, Body, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, true);
	const int32 PaintSlot = Shell->GetMaterialIndex(TEXT("MI_SportsCarBody"));
	if (UMaterialInstanceDynamic* Paint = Shell->CreateDynamicMaterialInstance(PaintSlot == INDEX_NONE ? 1 : PaintSlot))
	{
		Paint->SetVectorParameterValue(TEXT("Paint Tint"), PoliceWhite);
	}
	if (Glass)
	{
		B.Part(Root, Glass, FVector::ZeroVector, FRotator::ZeroRotator, FVector::OneVector, false);
	}
	for (const FVector& At : PoliceWheelAt)
	{
		// The tyre's outer face looks out on both sides: the left ones are turned round.
		Out.Wheels.Add(B.Part(Root, Wheel, At, FRotator(0.f, At.Y < 0.f ? 180.f : 0.f, 0.f), FVector::OneVector, true));
	}
	// The light bar: a black base, a white box with POLICE front and back, a blue lens at each end.
	if (B.Cube)
	{
		B.Tint(B.Part(Root, B.Cube, BarAt, FRotator::ZeroRotator, FVector(0.36f, 1.24f, 0.07f), true), B.Plain, FLinearColor(0.02f, 0.02f, 0.025f));
		B.Tint(B.Part(Root, B.Cube, BarAt + FVector(0.f, 0.f, 7.f), FRotator::ZeroRotator, FVector(0.3f, 0.42f, 0.11f), false),
			B.Glow ? B.Glow : B.Plain, FLinearColor(0.9f, 0.92f, 1.f) * 0.5f);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector LensAt = BarAt + FVector(0.f, Side * BarHalfOffsetCm, 7.f);
			B.Lens(Out, Root, LensAt, FVector(0.32f, 0.36f, 0.12f), Side < 0.f);
			B.Lamp(Out, Root, LensAt + FVector(0.f, 0.f, 14.f), 1800.f, Side < 0.f);
		}
	}
	B.Word(Root, TEXT("POLICE"), BarAt + FVector(15.6f, 0.f, 7.f), 0.f, 8.5f, PoliceInk);
	B.Word(Root, TEXT("POLICE"), BarAt + FVector(-15.6f, 0.f, 7.f), 180.f, 8.5f, PoliceInk);
	B.Word(Root, TEXT("POLICE"), FVector(-10.f, 104.f, 60.f), 90.f, 26.f, PoliceInk);
	B.Word(Root, TEXT("POLICE"), FVector(-10.f, -104.f, 60.f), -90.f, 26.f, PoliceInk);
	// Headlamps and tail lamps that glow (and two beams down the road). The headlamps sit in the body's lamp housings,
	// where the template puts its own lights (x 200): any further forward and they poke out of the bonnet's corners.
	// The tail lamps lie along the template's rear lamp glass, a strip 56 to 66 cm up that runs from (-216, 41) at
	// its inner end to (-193, 81) at the corner: turned 31 degrees to follow it.
	for (const float Side : { -1.f, 1.f })
	{
		if (B.Sphere && Headlamp)
		{
			B.Part(Root, B.Sphere, FVector(201.f, Side * 68.f, 65.f), FRotator::ZeroRotator, FVector(0.12f, 0.18f, 0.08f), false)->SetMaterial(0, Headlamp);
		}
		if (B.Sphere && TailLamp)
		{
			B.Part(Root, B.Sphere, FVector(-204.f, Side * 61.f, 60.5f), FRotator(0.f, -Side * 31.f, 0.f), FVector(0.05f, 0.42f, 0.075f), false)->SetMaterial(0, TailLamp);
		}
		if (bBeams)
		{
			USpotLightComponent* Beam = B.Make<USpotLightComponent>(Root);
			Beam->SetRelativeLocationAndRotation(FVector(224.f, Side * 66.f, 66.f), FRotator(-5.f, Side * 4.f, 0.f));
			Beam->SetInnerConeAngle(16.f);
			Beam->SetOuterConeAngle(34.f);
			Beam->SetIntensityUnits(ELightUnits::Lumens);
			Beam->SetIntensity(2600.f);
			Beam->SetLightColor(FLinearColor(0.92f, 0.96f, 1.f));
			Beam->SetAttenuationRadius(2600.f);
			Beam->SetCastShadows(false);
			Beam->SetVolumetricScatteringIntensity(0.f);
			Beam->RegisterComponent();
		}
	}
	return true;
}

void MFEmergency::SpinCarWheels(const FMFBeaconRig& Rig, float SpinDeg)
{
	for (int32 i = 0; i < Rig.Wheels.Num() && i < UE_ARRAY_COUNT(PoliceWheelAt); ++i)
	{
		if (Rig.Wheels[i])
		{
			const bool bLeft = PoliceWheelAt[i].Y < 0.f;
			Rig.Wheels[i]->SetRelativeRotation(FRotator(bLeft ? SpinDeg : -SpinDeg, bLeft ? 180.f : 0.f, 0.f));
		}
	}
}

bool MFEmergency::FindPoliceMotoLook(UObject* Outer, FMFBikeLook& OutLook)
{
	for (const TObjectPtr<UMFBikeDefinition>& Bike : UMFGarageSubsystem::MakeCollection(Outer))
	{
		if (Bike && Bike->BikeId == PoliceMotoBikeId)
		{
			OutLook = Bike->Look;
			return true;
		}
	}
	return false;
}

bool MFEmergency::BuildPoliceMoto(AActor& Owner, USceneComponent& Parent, const FMFBikeLook& Look, const FVector& HeadLampCm,
	const FVector& HeadLampSize, const FVector& TailLampCm, FMFBeaconRig& Out)
{
	using namespace MFEmergencyParts;
	UStaticMesh* Body = Look.BodyMesh.LoadSynchronous();
	UStaticMesh* RearWheel = Look.RearWheelMesh.LoadSynchronous();
	UStaticMesh* FrontWheel = Look.FrontWheelMesh.LoadSynchronous();
	UStaticMesh* Rider = Look.RiderMesh.LoadSynchronous();
	if (!Body || !RearWheel || !FrontWheel || !Rider)
	{
		return false;
	}
	UMaterialInterface* Headlamp = LoadObject<UMaterialInterface>(nullptr, HeadlampPath);
	UMaterialInterface* TailLamp = LoadObject<UMaterialInterface>(nullptr, TailLampPath);
	const FBuilder B(Owner);
	USceneComponent* Root = B.Node(&Parent, FVector::ZeroVector);
	Out.Root = Root;
	Out.PeriodS = FMFBeacon::PolicePeriodS;
	// The bike lamps sit only a few centimetres from the rider. Keep the uniform visible during a flash.
	Out.Lumens = 450.f;

	// Body, wheels and rider as the traffic builds its motorbikes: from the rear wheel's foot, half a wheelbase back.
	const FVector RearOrigin(-0.5f * Look.WheelbaseCm, 0.f, 0.f);
	UStaticMeshComponent* Frame = B.Part(Root, Body, RearOrigin, FRotator::ZeroRotator, FVector::OneVector, true);
	Out.Wheels.Add(B.Part(Root, RearWheel, RearOrigin + FVector(0.f, 0.f, Look.RearWheelRadiusCm), FRotator::ZeroRotator, FVector::OneVector, true));
	Out.Wheels.Add(B.Part(Root, FrontWheel, RearOrigin + FVector(Look.WheelbaseCm, 0.f, Look.FrontWheelRadiusCm), FRotator::ZeroRotator,
		FVector(Look.FrontWheelScale), true));
	UStaticMeshComponent* Officer = B.Part(Root, Rider, RearOrigin + Look.RiderOffset, FRotator::ZeroRotator, FVector::OneVector, true);
	// In police colours, by the names of the garage's material slots (the Beta's and Djeff's; another look keeps what it
	// does not have): white fairings with blue graphics; a navy uniform, long sleeves, a white helmet.
	FBuilder::Paint(Frame, { TEXT("B38_Plastic") }, B.Colour(B.Plain, MotoWhite));
	FBuilder::Paint(Frame, { TEXT("B38_Pink") }, B.Colour(B.Plain, MotoBlue));
	FBuilder::Paint(Frame, { TEXT("B38_Red") }, B.Colour(B.Plain, MotoDark));
	FBuilder::Paint(Officer, { TEXT("MF_Tee"), TEXT("MF_Leaf"), TEXT("MF_Gold"), TEXT("MF_Skin"), TEXT("MF_Hair") }, B.Colour(B.Plain, Navy));
	FBuilder::Paint(Officer, { TEXT("MF_Jeans") }, B.Colour(B.Plain, DarkNavy));
	FBuilder::Paint(Officer, { TEXT("MF_Gloss"), TEXT("MF_RedAccent") }, B.Colour(B.Plain, HelmetWhite));
	FBuilder::Paint(Officer, { TEXT("MF_BootsLeather") }, B.Colour(B.Plain, BootBlack));
	Out.LegacyRider = Officer;
	Out.MetaRider = MFGrenoblePilotMount::Spawn(Owner, *Root, Body->GetFName(), TEXT("kenzo"), RearOrigin, true);
	Out.SetMountedPilotVisible(true);
	UE_LOG(LogTemp, Display, TEXT("Grenoble police motorbike pilot: native=%d"), Out.MetaRider.IsValid());
	// Its lamps, and blue ones beside the headlamp and over the tail lamp.
	if (B.Cube && Headlamp)
	{
		B.Part(Root, B.Cube, RearOrigin + HeadLampCm, FRotator::ZeroRotator, HeadLampSize, false)->SetMaterial(0, Headlamp);
	}
	if (B.Cube && TailLamp)
	{
		B.Part(Root, B.Cube, RearOrigin + TailLampCm, FRotator::ZeroRotator, FVector(0.022f, 0.112f, 0.026f), false)->SetMaterial(0, TailLamp);
	}
	for (const float Side : { -1.f, 1.f })
	{
		B.Lens(Out, Root, RearOrigin + HeadLampCm + FVector(-6.f, Side * 9.f, 7.f), FVector(0.035f, 0.06f, 0.04f), Side < 0.f);
		B.Lens(Out, Root, RearOrigin + TailLampCm + FVector(1.f, Side * 5.f, 8.f), FVector(0.03f, 0.05f, 0.035f), Side < 0.f);
	}
	B.Lamp(Out, Root, RearOrigin + HeadLampCm + FVector(10.f, 0.f, 10.f), 1200.f, true);
	B.Lamp(Out, Root, RearOrigin + TailLampCm + FVector(-10.f, 0.f, 12.f), 1200.f, false);
	// POLICE on the side panels under the seat.
	B.Word(Root, TEXT("POLICE"), RearOrigin + FVector(20.f, 16.5f, 72.f), 90.f, 8.f, PoliceInk);
	B.Word(Root, TEXT("POLICE"), RearOrigin + FVector(20.f, -16.5f, 72.f), -90.f, 8.f, PoliceInk);
	return true;
}

bool MFEmergency::BuildAmbulance(AActor& Owner, USceneComponent& Parent, UStaticMesh* Truck, TConstArrayView<TObjectPtr<UMaterialInterface>> Materials,
	FMFBeaconRig& Out)
{
	using namespace MFEmergencyParts;
	if (!Truck)
	{
		return false;
	}
	const FBuilder B(Owner);
	USceneComponent* Root = B.Node(&Parent, FVector::ZeroVector);
	Out.Root = Root;
	Out.PeriodS = FMFBeacon::AmbulancePeriodS;
	Out.Lumens = 9000.f;

	// The truck with its lamps lit, its box painted white. What is added goes on it, in its own measures (cm, before the
	// scale): the box runs from x -366 to 155, its sides at y -115 and 117.5, its roof 319 up, over the cab (x 142 to 366).
	UStaticMeshComponent* Body = B.Part(Root, Truck, FVector::ZeroVector, FRotator::ZeroRotator, FVector(AmbulanceScale), true);
	for (int32 k = 0; k < Materials.Num(); ++k)
	{
		Body->SetMaterial(k, Materials[k]);
	}
	const int32 BoxSlot = Body->GetMaterialIndex(TEXT("M_Truck_Box"));
	if (BoxSlot != INDEX_NONE)
	{
		B.Tint(Body, B.Plain, BoxWhite, BoxSlot);
	}
	if (B.Cube)
	{
		// Orange tape down each side and across the back, a thin blue line over it.
		UMaterialInterface* Tape = B.Glow ? B.Glow : B.Plain;
		for (const float SideY : { -115.7f, 118.3f })
		{
			B.Tint(B.Part(Body, B.Cube, FVector(-106.f, SideY, 150.f), FRotator::ZeroRotator, FVector(5.f, 0.01f, 0.22f), false), Tape, BandOrange * 0.5f);
			B.Tint(B.Part(Body, B.Cube, FVector(-106.f, SideY, 168.f), FRotator::ZeroRotator, FVector(5.f, 0.01f, 0.04f), false), Tape, LineBlue * 0.5f);
		}
		B.Tint(B.Part(Body, B.Cube, FVector(-366.9f, 1.3f, 150.f), FRotator::ZeroRotator, FVector(0.01f, 2.2f, 0.22f), false), Tape, BandOrange * 0.5f);
		// Blue lamps at the four corners of the roof.
		for (const float X : { 150.f, -362.f })
		{
			for (const float Y : { -98.f, 100.f })
			{
				B.Lens(Out, Body, FVector(X, Y, 325.f), FVector(0.16f, 0.26f, 0.12f), Y < 0.f);
			}
		}
	}
	B.Lamp(Out, Body, FVector(165.f, 0.f, 338.f), 2000.f, true);
	B.Lamp(Out, Body, FVector(-375.f, 0.f, 338.f), 2000.f, false);
	// SAMU 38 (the Isère's) on both sides and the back; AMBULANCE backwards over the cab, for the mirrors ahead.
	B.Word(Body, TEXT("SAMU 38"), FVector(-106.f, -117.f, 222.f), -90.f, 44.f, SamuInk);
	B.Word(Body, TEXT("SAMU 38"), FVector(-106.f, 119.6f, 222.f), 90.f, 44.f, SamuInk);
	B.Word(Body, TEXT("SAMU"), FVector(-367.8f, 1.3f, 235.f), 180.f, 50.f, SamuInk);
	B.Word(Body, TEXT("AMBULANCE"), FVector(155.6f, 1.3f, 282.f), 0.f, 24.f, SamuInk, true);
	return true;
}

void FMFBeaconRig::SetMountedPilotVisible(bool bVisible) const
{
	MFGrenoblePilotMount::SetVisible(MetaRider.Get(), bVisible);
	if (UStaticMeshComponent* Legacy = LegacyRider.Get())
		Legacy->SetVisibility(bVisible && !MetaRider.IsValid(), true);
}
