// Mission Echo optics: cosmetic-only, attached to the existing Beta 38 puppet.
#include "MFOpenWorldBike.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "MFGrenobleGameMode.h"
#include "UObject/UObjectGlobals.h"
#include "MFDragRider.h"
#include "MFGarageSubsystem.h"

namespace MFNightRide
{
	bool UsesGrenobleFinish(const AActor& Owner)
	{
		return Owner.GetWorld() && Owner.GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>();
	}

	UInstancedStaticMeshComponent* StoryPart(AActor* Owner, const TCHAR* Name)
	{
		return FindObjectFast<UInstancedStaticMeshComponent>(Owner, FName(Name));
	}

	void ShowStoryPart(AActor* Owner, const TCHAR* Name, bool bShow)
	{
		if (UInstancedStaticMeshComponent* Part = StoryPart(Owner, Name)) Part->SetVisibility(bShow);
	}

	UMaterialInterface* LoadLens(UObject* Outer, const TCHAR* AssetPath, const FLinearColor& FallbackColor)
	{
		if (AssetPath && *AssetPath)
		{
			if (UMaterialInterface* Authored = LoadObject<UMaterialInterface>(nullptr, AssetPath, nullptr, LOAD_Quiet | LOAD_NoWarn))
			{
				return Authored;
			}
		}
		// Also used by the stock motorcycle exhaust. Keep the lamp luminous when an
		// optional Mission Echo art asset is not present in the current target.
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
		if (!Base) return nullptr;

		UMaterialInstanceDynamic* Lens = UMaterialInstanceDynamic::Create(Base, Outer);
		Lens->SetVectorParameterValue(TEXT("Color"), FallbackColor);
		if (UTexture* White = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture")))
		{
			Lens->SetTextureParameterValue(TEXT("LinearColor"), White);
		}
		return Lens;
	}

	// Unreal's basic shapes have 100 cm diameter/height. These transforms use
	// artist-space centimeters in the *existing* mesh component, not pawn space.
	FTransform Detail(const FVector& CenterCm, const FVector& SizeCm, const FQuat& Orientation = FQuat::Identity)
	{
		return FTransform(Orientation, CenterCm, SizeCm * 0.01);
	}

	FTransform Sleeve(const FVector& Start, const FVector& End, float AcrossCm, float DepthCm)
	{
		const FVector Seg = End - Start;
		return Detail((Start + End) * 0.5, FVector(AcrossCm, DepthCm, Seg.Length() + 6.f),
			FQuat::FindBetweenNormals(FVector::UpVector, Seg.GetSafeNormal()));
	}

	UMaterialInstanceDynamic* GearMaterial(AActor* Owner, const FLinearColor& Color, float Roughness)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!Base) return nullptr;

		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Owner);
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		return Material;
	}

	UInstancedStaticMeshComponent* MountDetails(AActor* Owner, USceneComponent* Parent, const TCHAR* Name,
		UStaticMesh* Mesh, UMaterialInterface* Material, const TArray<FTransform>& Instances)
	{
		if (!Mesh || !Material || Instances.IsEmpty()) return nullptr;

		UInstancedStaticMeshComponent* Parts = NewObject<UInstancedStaticMeshComponent>(Owner, FName(Name));
		Owner->AddInstanceComponent(Parts);
		Parts->SetMobility(EComponentMobility::Movable);
		Parts->SetStaticMesh(Mesh);
		Parts->SetMaterial(0, Material);
		Parts->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Parts->SetGenerateOverlapEvents(false);
		Parts->SetCanEverAffectNavigation(false);
		Parts->SetCastShadow(false);
		Parts->SetLightingChannels(true,true,false);
		Parts->SetupAttachment(Parent);
		for (const FTransform& Instance : Instances) Parts->AddInstance(Instance);
		Parts->RegisterComponent();
		return Parts;
	}

	void DetailSlot(UStaticMeshComponent* Rider, const TCHAR* Name, const FLinearColor& Color, float Roughness)
	{
		const int32 Slot = Rider->GetMaterialIndex(FName(Name));
		if (Slot == INDEX_NONE) return;
		// The stock puppet's Djeff slots already use separate dynamic instances.
		// Change only their tint/roughness; never replace the mesh or pose.
		if (UMaterialInstanceDynamic* Detail = Cast<UMaterialInstanceDynamic>(Rider->GetMaterial(Slot)))
		{
			Detail->SetVectorParameterValue(TEXT("Color"), Color);
			Detail->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		}
	}
}

void AMFOpenWorldBike::EnableNossenVehicleLook()
{
	bNossenVehicleLook = true;
	ApplyNossenVehicleLook();
}

void AMFOpenWorldBike::ApplyNossenVehicleLook()
{
	if (!Visual) return;
	const bool bStory = MFNightRide::UsesGrenobleFinish(*this);
	if (!NossenBikeBody || !NossenRiderMesh)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes;
		Visual->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh->GetFName() == TEXT("Body")) NossenBikeBody = Mesh;
			else if (Mesh->GetFName() == TEXT("RiderMesh")) NossenRiderMesh = Mesh;
		}
	}

	// Separate fill channel for the player's outfit and chassis; leave the street lighting intact.
	if (!RiderFill)
	{
		RiderFill = NewObject<UPointLightComponent>(this, TEXT("RiderFill"));
		AddInstanceComponent(RiderFill);
		RiderFill->SetupAttachment(GetRootComponent());
		RiderFill->SetRelativeLocation(bStory ? FVector(-104.f, -95.f, 181.f) : FVector(-136.f, -82.f, 167.f));
		RiderFill->SetIntensityUnits(ELightUnits::Lumens);
		RiderFill->SetIntensity(bStory ? 285.f : 245.f);
		RiderFill->SetLightColor(bStory ? FLinearColor(0.59f, 0.75f, 1.f) : FLinearColor(0.74f, 0.86f, 1.f));
		RiderFill->SetSourceRadius(42.f);
		RiderFill->SetAttenuationRadius(370.f);
		RiderFill->SetLightingChannels(false, true, false);
		RiderFill->SetCastShadows(false);
		RiderFill->SetVolumetricScatteringIntensity(0.f);
		RiderFill->RegisterComponent();
	}
	if (!RearGlow && NossenBikeBody)
	{
		RearGlow = NewObject<UPointLightComponent>(this, TEXT("RearBrakeGlow"));
		AddInstanceComponent(RearGlow);
		RearGlow->SetupAttachment(NossenBikeBody);
		RearGlow->SetLightColor(FLinearColor(1.f, .018f, .006f));
		RearGlow->SetIntensityUnits(ELightUnits::Lumens);
		RearGlow->SetIntensity(6.f);
		RearGlow->SetSourceRadius(8.f);
		RearGlow->SetAttenuationRadius(128.f);
		RearGlow->SetCastShadows(false);
		RearGlow->SetVolumetricScatteringIntensity(0.f);
		RearGlow->RegisterComponent();
	}
	TInlineComponentArray<UStaticMeshComponent*> Surfaces;
	Visual->GetComponents(Surfaces);
	for (UStaticMeshComponent* Part : Surfaces) Part->SetLightingChannels(true,true,false);

	const UStaticMesh* BodyMesh = NossenBikeBody ? NossenBikeBody->GetStaticMesh() : nullptr;
	bNossenBetaLook = BodyMesh && BodyMesh->GetFName() == TEXT("SM_Beta38_Body");
	if (RearGlow)
	{
		RearGlow->SetVisibility(bNossenBetaLook);
		RearGlow->SetRelativeLocation(FVector(-57.f, 0.f, 87.f));
	}
	if (NossenTailLamp) NossenTailLamp->SetVisibility(bNossenBetaLook);
	if (NossenHeadBeam) NossenHeadBeam->SetVisibility(bNossenBetaLook);
	if (NossenProjectorLenses) NossenProjectorLenses->SetVisibility(bNossenBetaLook);
	if (NossenForkDetails) NossenForkDetails->SetVisibility(bNossenBetaLook);
	if (bStory)
	{
		MFNightRide::ShowStoryPart(this, TEXT("Garage38SplitTail"), bNossenBetaLook);
		MFNightRide::ShowStoryPart(this, TEXT("Garage38AmberFork"), bNossenBetaLook);
	}
	if (!bNossenBetaLook) EnsureNossenRiderDetails(false);
	NossenLastRiderMesh.Reset();
	if (!bNossenBetaLook) return; // A different collection bike keeps its authored geometry and lamps.

	if (const UGameInstance* Game = GetGameInstance())
	{
		if (const UMFGarageSubsystem* Garage = Game->GetSubsystem<UMFGarageSubsystem>())
		{
			NossenWardrobe = Garage->GetCurrentRiderWardrobe();
		}
	}

	EnsureNossenBikeDetails();
	if (!NossenTailLamp)
	{
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			NossenTailLamp = NewObject<UStaticMeshComponent>(this, TEXT("NossenBetaTailLens"));
			AddInstanceComponent(NossenTailLamp);
			NossenTailLamp->SetMobility(EComponentMobility::Movable);
			NossenTailLamp->SetStaticMesh(Cube);
			NossenTailLamp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			NossenTailLamp->SetGenerateOverlapEvents(false);
			NossenTailLamp->SetCastShadow(false);
			NossenTailLamp->SetupAttachment(NossenBikeBody);
			// Slim visible outer lens over the authored rear housing.
			NossenTailLamp->SetRelativeLocation(FVector(-44.15f, 0.f, 89.2f));
			NossenTailLamp->SetRelativeScale3D(FVector(0.008f, 0.112f, 0.021f));
			if (UMaterialInterface* Lens = MFNightRide::LoadLens(NossenTailLamp,
				TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenTailLamp.M_NossenTailLamp"), FLinearColor(6.f, 0.025f, 0.05f)))
			{
				NossenTailLamp->SetMaterial(0, Lens);
				NossenTailLamp->RegisterComponent();
			}
			else
			{
				NossenTailLamp->DestroyComponent();
				NossenTailLamp = nullptr; // The stock red tail lens remains in place.
			}
		}
	}
	// Keep the previous lens if an optional story detail could not be mounted.
	if (bStory && NossenTailLamp)
	{
		NossenTailLamp->SetVisibility(!MFNightRide::StoryPart(this, TEXT("Garage38SplitTail")));
	}
	if (!NossenHeadBeam)
	{
		NossenHeadBeam = NewObject<USpotLightComponent>(this, TEXT("NossenBetaHeadBeam"));
		AddInstanceComponent(NossenHeadBeam);
		NossenHeadBeam->SetMobility(EComponentMobility::Movable);
		NossenHeadBeam->SetupAttachment(NossenBikeBody);
		// In front of the authored lens at (117.3, 0, 87.8), aimed down the road.
		NossenHeadBeam->SetRelativeLocation(FVector(126.f, 0.f, 88.f));
		NossenHeadBeam->SetRelativeRotation(FRotator(-6.f, 0.f, 0.f));
		NossenHeadBeam->SetInnerConeAngle(bStory ? 16.f : 14.f);
		NossenHeadBeam->SetOuterConeAngle(bStory ? 32.f : 31.f);
		NossenHeadBeam->SetIntensityUnits(ELightUnits::Lumens);
		NossenHeadBeam->SetIntensity(bStory ? 3550.f : 3100.f);
		NossenHeadBeam->SetLightColor(bStory ? FLinearColor(0.83f, 0.92f, 1.f) : FLinearColor(0.90f, 0.96f, 1.f));
		NossenHeadBeam->SetAttenuationRadius(bStory ? 2520.f : 2400.f);
		if (bStory) NossenHeadBeam->SetVolumetricScatteringIntensity(0.20f);
		NossenHeadBeam->SetCastShadows(true);
		NossenHeadBeam->RegisterComponent();
	}
	RefreshNossenRiderLook();
}

void AMFOpenWorldBike::RefreshNossenRiderLook()
{
	if (!NossenRiderMesh) return;
	UStaticMesh* RiderAsset = NossenRiderMesh->GetStaticMesh();
	if (RiderAsset && NossenLastRiderMesh.Get() == RiderAsset) return;
	EnsureNossenRiderDetails(RiderAsset && RiderAsset->GetFName() == TEXT("SM_MF_RiderDjeff"));
	if (!RiderAsset) return;
	NossenLastRiderMesh = RiderAsset;
	if (!RiderAsset->GetName().StartsWith(TEXT("SM_MF_RiderDjeff"))) return;

	using namespace MFNightRide;
	if (NossenWardrobe.HelmetStyle == 0)
	{
		DetailSlot(NossenRiderMesh, TEXT("MF_Gloss"), FLinearColor(0.036f, 0.042f, 0.054f), 0.23f);
		DetailSlot(NossenRiderMesh, TEXT("MF_Visor"), UsesGrenobleFinish(*this) ? FLinearColor(0.030f, 0.067f, 0.091f) : FLinearColor(0.028f, 0.047f, 0.068f), 0.13f);
	}
	if (NossenWardrobe.JacketStyle == 0)
	{
		DetailSlot(NossenRiderMesh, TEXT("MF_Tee"), FLinearColor(0.049f, 0.061f, 0.082f), 0.76f);
		DetailSlot(NossenRiderMesh, TEXT("MF_Leaf"), FLinearColor(0.22f, 0.036f, 0.118f), 0.65f);
	}
	if (NossenWardrobe.PantsStyle == 0)
	{
		DetailSlot(NossenRiderMesh, TEXT("MF_Jeans"), FLinearColor(0.027f, 0.034f, 0.051f), 0.81f);
	}
	if (NossenWardrobe.BootsStyle == 0)
	{
		DetailSlot(NossenRiderMesh, TEXT("MF_BootsLeather"), FLinearColor(0.047f, 0.039f, 0.042f), 0.59f);
	}
}

void AMFOpenWorldBike::EnsureNossenBikeDetails()
{
	using namespace MFNightRide;
	const int32 HeadSlot = NossenBikeBody->GetMaterialIndex(TEXT("B38_Glass"));
	if (HeadSlot != INDEX_NONE)
	{
		UMaterialInterface* DarkGlass = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenBlackGlass.M_NossenBlackGlass"), nullptr, LOAD_Quiet | LOAD_NoWarn);
		if (!NossenProjectorLenses && DarkGlass)
		{
			UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			UMaterialInterface* Beam = LoadLens(NossenBikeBody,
				TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenHeadlamp.M_NossenHeadlamp"), FLinearColor(10.f, 12.f, 15.f));
			// Angled outer face of the stock 9.5 x 7 cm headlight: two distinct inset optics.
			const FQuat Face = FRotator(23.f, 0.f, 0.f).Quaternion();
			const FVector GlasCenter(117.3, 0.0, 87.8);
			TArray<FTransform> Optics;
			for (const double Side : { -1.0, 1.0 })
			{
				Optics.Add(Detail(GlasCenter + Face.RotateVector(FVector(0.52, Side * 2.22, 0.55)),
					FVector(0.95, 3.85, 2.5), Face));
			}
			NossenProjectorLenses = MountDetails(this, NossenBikeBody, TEXT("NossenTwinOptics"), Sphere, Beam, Optics);
		}
		if (NossenProjectorLenses && DarkGlass)
		{
			NossenBikeBody->SetMaterial(HeadSlot, DarkGlass);
		}
		else if (UMaterialInterface* Lens = LoadLens(NossenBikeBody,
			TEXT("/Game/MotorFighterz/Art/NossenLook/M_NossenHeadlamp.M_NossenHeadlamp"), FLinearColor(10.f, 12.f, 15.f)))
		{
			NossenBikeBody->SetMaterial(HeadSlot, Lens); // Keep the earlier lamp if a detail asset is missing.
		}
	}
	if (!NossenForkDetails)
	{
		UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		const int32 MetalSlot = NossenBikeBody->GetMaterialIndex(TEXT("B38_Bronze"));
		UMaterialInterface* Bronze = MetalSlot == INDEX_NONE ? nullptr : NossenBikeBody->GetMaterial(MetalSlot);
		const FVector ForkAxis = FVector(-30.0, 0.0, 68.0).GetSafeNormal();
		const FQuat ForkRotation = FQuat::FindBetweenNormals(FVector::UpVector, ForkAxis);
		TArray<FTransform> Collars;
		for (const double Side : { -1.0, 1.0 })
		{
			const FVector Axle(138.0, Side * 8.4, 30.0);
			Collars.Add(Detail(Axle + ForkAxis * 44.6, FVector(5.35, 5.35, 1.75), ForkRotation));
			Collars.Add(Detail(Axle + ForkAxis * 47.2, FVector(4.85, 4.85, 1.15), ForkRotation));
		}
		NossenForkDetails = MountDetails(this, NossenBikeBody, TEXT("NossenBronzeForkCollars"), Cylinder, Bronze, Collars);
	}
	if (!UsesGrenobleFinish(*this)) return;

	// Use the original Beta 38 lamp face and fork coordinates. These trims
	// use the existing visual-only component builder: no collision/nav/shadow.
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube && !StoryPart(this, TEXT("Garage38SplitTail")))
	{
		UMaterialInterface* Red = LoadLens(NossenBikeBody, nullptr, FLinearColor(4.2f, 0.022f, 0.036f));
		TArray<FTransform> Segments;
		for (double Side : {-1., 1.})
		{
			Segments.Add(Detail(FVector(-44.48, Side * 3.40, 89.23), FVector(0.86, 4.35, 1.32),
				FRotator(Side * 2.0, 0., Side * 7.0).Quaternion()));
		}
		MountDetails(this, NossenBikeBody, TEXT("Garage38SplitTail"), Cube, Red, Segments);
	}
	if (Cube && !StoryPart(this, TEXT("Garage38AmberFork")))
	{
		UMaterialInterface* Amber = LoadLens(NossenBikeBody, nullptr, FLinearColor(1.7f, 0.36f, 0.022f));
		const FVector ForkAxis = FVector(-30., 0., 68.).GetSafeNormal();
		const FQuat ForkRotation = FQuat::FindBetweenNormals(FVector::UpVector, ForkAxis);
		TArray<FTransform> Markers;
		for (double Side : {-1., 1.})
		{
			const FVector Axle(138., Side * 8.4, 30.);
			Markers.Add(Detail(Axle + ForkAxis * 39.0 + FVector(0., Side * 2.34, 0.),
				FVector(2.1, 0.77, 5.2), ForkRotation));
		}
		MountDetails(this, NossenBikeBody, TEXT("Garage38AmberFork"), Cube, Amber, Markers);
	}
}

void AMFOpenWorldBike::EnsureNossenRiderDetails(bool bBasePose)
{
	using namespace MFNightRide;
	const bool bJacket = bNossenBetaLook && bBasePose && NossenWardrobe.JacketStyle == 0;
	const bool bPants = bNossenBetaLook && bBasePose && NossenWardrobe.PantsStyle == 0;
	UStaticMesh* Sphere = (bJacket && (!NossenRiderArmor || !NossenRiderSeams)) || (bPants && !NossenKneePads)
		? LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")) : nullptr;
	if (Sphere && bJacket && (!NossenRiderArmor || !NossenRiderSeams))
	{
		// Coordinates come from the Djeff artist mesh's shoulders and torso.
		const FVector Torso = FVector(22.0, 0.0, 38.0).GetSafeNormal();
		const FQuat TorsoRotation = FQuat::FindBetweenNormals(FVector::UpVector, Torso);
		if (!NossenRiderArmor)
		{
			TArray<FTransform> Pads = {
				Detail(FVector(59.3, 0.0, 137.0), FVector(6.6, 25.0, 23.0), TorsoRotation),
				Detail(FVector(54.5, 0.0, 126.0), FVector(5.2, 20.0, 16.0), TorsoRotation)
			};
			for (const double Side : { -1.0, 1.0 })
			{
				Pads.Add(Detail(FVector(77.8, Side * 21.3, 143.3), FVector(16.2, 14.1, 14.0)));
				Pads.Add(Sleeve(FVector(76.,Side*10.,141.),FVector(78.,Side*19.,143.),13.f,12.f));
				Pads.Add(Sleeve(FVector(95.,Side*30.,121.),FVector(101.,Side*34.,115.),10.8f,10.4f));
				Pads.Add(Sleeve(FVector(81.0, Side * 22.8, 139.8),
					FVector(94.4, Side * 30.6, 121.8), 11.6f, 10.6f));
			}
			NossenRiderArmor = MountDetails(this, NossenRiderMesh, TEXT("NossenRiderArmor"), Sphere,
				GearMaterial(this, FLinearColor(0.088f, 0.126f, 0.185f), 0.48f), Pads);
		}
		if (!NossenRiderSeams)
		{
			TArray<FTransform> Seams;
			// A shallow chevron across the back protector, following the seated torso.
			for (double SegSide : {-1., 1.})
			{
				Seams.Add(Sleeve(FVector(54.9, SegSide * 1.5, 135.), FVector(58., SegSide * 9., 140.), 1.7f, 1.8f));
			}
			for (const double Side : { -1.0, 1.0 })
			{
				Seams.Add(Detail(FVector(74.8, Side*24., 147.8), FVector(6.6, 5., 1.8), FRotator(0.,0.,Side*36.).Quaternion()));
				Seams.Add(Sleeve(FVector(58.3, Side * 10.3, 138.5),
					FVector(55.2, Side * 8.4, 131.5), 1.6f, 1.9f));
				Seams.Add(Detail(FVector(76.5, Side * 27.1, 146.9),
					FVector(6.5, 1.8, 1.5), FRotator(-12.f, 0.f, 0.f).Quaternion()));
			}
			NossenRiderSeams = MountDetails(this, NossenRiderMesh, TEXT("NossenRiderBurgundyPiping"), Sphere,
				GearMaterial(this, FLinearColor(0.82f, 0.17f, 0.045f), 0.36f), Seams);
		}
	}
	if (Sphere && bPants && !NossenKneePads)
	{
		TArray<FTransform> Knees;
		for (const double Side : { -1.0, 1.0 })
		{
			Knees.Add(Detail(FVector(86.7, Side * 25.0, 81.8), FVector(9.2, 7.1, 14.0),
				FRotator(-18.f, 0.f, Side * 12.0).Quaternion()));
		}
		NossenKneePads = MountDetails(this, NossenRiderMesh, TEXT("NossenRiderKneeProtectors"), Sphere,
			GearMaterial(this, FLinearColor(0.061f, 0.073f, 0.086f), 0.40f), Knees);
	}
	if (UsesGrenobleFinish(*this))
	{
		if (bJacket && !StoryPart(this, TEXT("Garage38RiderReflectors")))
		{
			UStaticMesh* SphereTrim = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			// Two discreet back chevrons above the existing armor. Hidden in
			// trick poses or with another jacket, like the stock shell.
			TArray<FTransform> Trims;
			for (double Side : {-1., 1.})
			{
				const FVector Inner(54.35, Side * 3.3, 137.0);
				const FVector Outer(57.55, Side * 10.1, 142.5);
				const FVector Segment = Outer - Inner;
				Trims.Add(Detail((Inner + Outer) * 0.5, FVector(0.88, 1.06, Segment.Length()),
					FQuat::FindBetweenNormals(FVector::UpVector, Segment.GetSafeNormal())));
			}
			MountDetails(this, NossenRiderMesh, TEXT("Garage38RiderReflectors"), SphereTrim,
				LoadLens(NossenRiderMesh, nullptr, FLinearColor(0.53f, 0.59f, 0.72f)), Trims);
		}
		ShowStoryPart(this, TEXT("Garage38RiderReflectors"), bJacket);
	}
	if (NossenRiderArmor) NossenRiderArmor->SetVisibility(bJacket);
	if (NossenRiderSeams) NossenRiderSeams->SetVisibility(bJacket);
	if (NossenKneePads) NossenKneePads->SetVisibility(bPants);
}

void AMFOpenWorldBike::UpdateBrakeLight()
{
	const bool bBrake = !bGarageView && (bKeyFrontBrake || bKeyRearBrake || bKeyBrake || PadBrakeValue > 0.12f);
	if (!RearGlow || bBrakeLit == bBrake) return;
	bBrakeLit = bBrake;
	RearGlow->SetIntensity(MFNightRide::UsesGrenobleFinish(*this) ? (bBrake ? 96.f : 6.f) : (bBrake ? 70.f : 6.f));
}
