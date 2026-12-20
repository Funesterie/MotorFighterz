#include "MFCityGenerator.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Materials/MaterialInterface.h"

void AMFCityGenerator::AddNossenStreetLighting()
{
	if (bNossenStreetLightingApplied || !Lamps || !GetWorld()) return;
	static const TCHAR* Asset = TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenStreetlamp.M_NossenStreetlamp");
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, Asset);
	if (!Material)
	{
		UE_LOG(LogTemp, Warning, TEXT("NOSSEN street lamps: missing emissive material"));
		return;
	}
	bNossenStreetLightingApplied = true;
	Lamps->SetMaterial(0, Material);
	int32 Enabled = 0;
	for (int32 I=0; I < Lamps->GetInstanceCount(); ++I)
	{
		FTransform Lamp;
		if (!Lamps->GetInstanceTransform(I, Lamp, false)) continue;

		// One fixed, shadowless spot per existing luminaire, independent of player/streaming radius.
		// A short physical attenuation radius limits overlap. The renderer still frustum-culls
		// lights that don't contribute to the view, without changing their state in the world.
		auto* Projector = NewObject<USpotLightComponent>(this);
		Projector->SetupAttachment(Root);
		Projector->SetMobility(EComponentMobility::Movable);
		Projector->SetRelativeLocation(Lamp.GetLocation() - FVector(0., 0., 13.));
		Projector->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		Projector->SetCastShadows(false);
		Projector->SetIntensityUnits(ELightUnits::Lumens);
		Projector->SetIntensity(5800.0f);
		Projector->SetAttenuationRadius(1320.0f);
		Projector->SetInnerConeAngle(28.0f);
		Projector->SetOuterConeAngle(51.0f);
		Projector->SetLightColor(FLinearColor(1.0f, 0.79f, 0.59f));
		Projector->SetVolumetricScatteringIntensity(0.0f);
		Projector->SetMaxDrawDistance(0.f);
		AddInstanceComponent(Projector);
		Projector->RegisterComponent();
		++Enabled;
	}
	UE_LOG(LogTemp, Display, TEXT("NOSSEN street lamps: %d emissive heads, %d permanently active projectors"),
		Lamps->GetInstanceCount(), Enabled);
}
