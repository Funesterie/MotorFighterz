#include "MFOpenWorldBike.h"

#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Materials/MaterialInterface.h"
#include "MFDragRider.h"
#include "MFBikeDefinition.h"
#include "MFGarageSubsystem.h"

namespace MFVivy
{
	UMaterialInterface* Material(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/MotorFighterz/Art/NossenLook/%s.%s"), Name, Name);
		return LoadObject<UMaterialInterface>(nullptr, *Path);
	}
}

bool AMFOpenWorldBike::TryGarage38MetaPilot(bool bVivy)
{
	bGarage38PilotRequested = true;
	RequestedPilotId = bVivy ? TEXT("vivy") : TEXT("djeff-rei");
	return Visual && Visual->TryGaragePilot(RequestedPilotId);
}

bool AMFOpenWorldBike::PreviewGaragePilot(FName PilotId)
{
	if (!Visual || !Visual->TryGaragePilot(PilotId)) return false;
	bGarage38PilotRequested = false;
	RequestedPilotId = PilotId;
	return true;
}

void AMFOpenWorldBike::SetGarage38GalleryVisible(bool bOpen)
{
	// The gallery has separate puppets; keep the parked gameplay puppet out of the picture.
	if (Visual) Visual->SetActorHiddenInGame(bOpen);
}

void AMFOpenWorldBike::RestoreGarage38MetaPilot(const FMFBikeLook& Look)
{
	if (!Visual || !Look.BodyMesh.Get()) return;
	const auto* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	const FName Selected = !RequestedPilotId.IsNone() ? RequestedPilotId :
		(Garage ? Garage->GetCurrentPilotId() : FName(TEXT("djeff-rei")));
	Visual->TryGaragePilot(Selected);
}

#if !UE_BUILD_SHIPPING
FName AMFOpenWorldBike::GetMountedMetaHumanPilotIdForQA() const
{
	return Visual && IsValid(Visual->GetGarage38MetaPilot()) ? Visual->GetStreetPilotId() : NAME_None;
}

AActor* AMFOpenWorldBike::GetGarage38MetaPilotForQA() const
{
	return Visual ? Visual->GetGarage38MetaPilot() : nullptr;
}
#endif

bool AMFOpenWorldBike::EnableVivyRide()
{
	if (bVivyRide) return true;
	UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	const UMFBikeDefinition* Stunt = Garage ? Garage->GetBikeDefinition(TEXT("mbk-stunt-38")) : nullptr;
	UStaticMesh* Rider = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/MotorFighterz/Art/Vivy/SM_VivyStunt_Rider.SM_VivyStunt_Rider"), nullptr, LOAD_NoWarn);
	if (!Visual || !Stunt || !Rider)
	{
		UE_LOG(LogTemp, Warning, TEXT("NOSSEN Vivy: preview unavailable (bike or rider missing)"));
		return false;
	}

	FMFBikeLook Look = Stunt->Look;
	Look.RiderMesh = Rider;
	// Ride the stock Stunt for this session without selecting, purchasing or saving it in the garage.
	Dynamics.Reset(Stunt->ComputeStats(FMFBikeLoadout()));
	FVector Anchor = Visual->GetRootComponent()->GetRelativeLocation();
	WheelbaseCm = Look.WheelbaseCm;
	FitBikeBox(Look);
	CargoOffsetCm = Look.CargoOffset;
	Anchor.X = -WheelbaseCm * 0.5f;
	Visual->SetActorRelativeLocation(Anchor);
	Visual->ApplyLook(Look);
	Visual->SetBodyPaintColor(false, FLinearColor::White);
	Visual->SetBikeVisualIdentity(Stunt->BikeId);
	Visual->SetRiderVisible(true);
	bVivyRide = true;

	TInlineComponentArray<UStaticMeshComponent*> Meshes;
	Visual->GetComponents(Meshes);
	UStaticMeshComponent* Body = nullptr;
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		if (Mesh && Mesh->GetFName() == TEXT("Body")) { Body = Mesh; break; }
	}
	if (Body)
	{
		const auto Lens = [Body](const FName Slot, const TCHAR* Material)
		{
			const int32 Index = Body->GetMaterialIndex(Slot);
			if (Index != INDEX_NONE)
			{
				if (UMaterialInterface* Emissive = MFVivy::Material(Material)) Body->SetMaterial(Index, Emissive);
			}
		};
		Lens(TEXT("GAR_Headlight"), TEXT("M_NossenHeadlamp"));
		Lens(TEXT("GAR_RedLens"), TEXT("M_NossenTailLamp"));

		auto* Beam = NewObject<USpotLightComponent>(this, TEXT("StuntHeadBeam"));
		Beam->SetupAttachment(Body);
		Beam->SetMobility(EComponentMobility::Movable);
		Beam->SetRelativeLocation(FVector(109.f, 0.f, 70.5f));
		Beam->SetRelativeRotation(FRotator(-6.f, 0.f, 0.f));
		Beam->SetIntensityUnits(ELightUnits::Lumens);
		Beam->SetIntensity(2600.f);
		Beam->SetLightColor(FLinearColor(0.90f, 0.96f, 1.f));
		Beam->SetInnerConeAngle(14.f);
		Beam->SetOuterConeAngle(29.f);
		Beam->SetAttenuationRadius(2250.f);
		Beam->SetCastShadows(true);
		AddInstanceComponent(Beam);
		Beam->RegisterComponent();

		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			UMaterialInterface* Accent = MFVivy::Material(TEXT("M_NossenNeonMagenta"));
			if (Accent)
			{
				for (int32 Side : {-1, 1})
				{
					auto* Strip = NewObject<UStaticMeshComponent>(this);
					Strip->SetupAttachment(Body);
					Strip->SetMobility(EComponentMobility::Movable);
					Strip->SetStaticMesh(Cube);
					Strip->SetMaterial(0, Accent);
					Strip->SetRelativeLocation(FVector(49.f, Side * 16.4f, 25.8f));
					Strip->SetRelativeScale3D(FVector(0.39f, 0.012f, 0.018f));
					Strip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Strip->SetCastShadow(false);
					Strip->SetGenerateOverlapEvents(false);
					Strip->SetCanEverAffectNavigation(false);
					AddInstanceComponent(Strip);
					Strip->RegisterComponent();
				}
			}
		}
		auto* Glow = NewObject<USpotLightComponent>(this, TEXT("VivyFloorGlow"));
		Glow->SetupAttachment(Body);
		Glow->SetMobility(EComponentMobility::Movable);
		Glow->SetRelativeLocation(FVector(53.f, 0.f, 19.f));
		Glow->SetIntensityUnits(ELightUnits::Lumens);
		Glow->SetIntensity(115.f);
		Glow->SetAttenuationRadius(135.f);
		Glow->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		Glow->SetInnerConeAngle(28.f);
		Glow->SetOuterConeAngle(70.f);
		Glow->SetLightColor(FLinearColor(1.f, 0.065f, 0.43f));
		Glow->SetCastShadows(false);
		AddInstanceComponent(Glow);
		Glow->RegisterComponent();
	}
	UE_LOG(LogTemp, Display, TEXT("NOSSEN Vivy: %s seated on %s; stock handling, no garage selection"),
		*Rider->GetName(), *Stunt->BikeId.ToString());
	if (bPassenger) SetPassenger(true); // the new rider mesh: re-seat a client or a crate behind it
	if (bCargo) SetCargo(true);
	return true;
}
