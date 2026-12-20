#include "MFCityGenerator.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "Materials/MaterialInterface.h"

namespace MFNight
{
	UMaterialInterface* Material(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/MotorFighterz/Art/NossenLook/%s.%s"), Name, Name);
		return LoadObject<UMaterialInterface>(nullptr, *Path);
	}
}

void AMFCityGenerator::ApplyNossenLook()
{
	UWorld* World = GetWorld();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Road = MFNight::Material(TEXT("M_NossenWetRoad"));
	UMaterialInterface* Pink = MFNight::Material(TEXT("M_NossenNeonMagenta"));
	UMaterialInterface* Blue = MFNight::Material(TEXT("M_NossenNeonCyan"));
	UMaterialInterface* WindowGlow = MFNight::Material(TEXT("M_NossenNeonWindow"));
	UMaterialInterface* Dark = MFNight::Material(TEXT("M_NossenDarkFacade"));
	UMaterialInterface* GlassLook = MFNight::Material(TEXT("M_NossenBlackGlass"));
	if (!World || !Cube || !Road || !Pink || !Blue || !WindowGlow || !Dark || !GlassLook)
	{
		UE_LOG(LogTemp, Warning, TEXT("NOSSEN look: missing asset, keeping original visuals"));
		return;
	}

	Ground->SetMaterial(0, Road);
	AddNossenStreetLighting();
	Highway->SetMaterial(0, Road);
	Windows->SetMaterial(0, GlassLook);
	for (UInstancedStaticMeshComponent* Facade : Facades) Facade->SetMaterial(0, Dark);

	ADirectionalLight* Sun = nullptr;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (!Sun) Sun = *It;
		else It->GetLightComponent()->SetIntensity(0.0f);
	}
	if (!Sun) Sun = World->SpawnActor<ADirectionalLight>();
	if (Sun)
	{
		// Looking up the first avenue (local +Y), the sun sits just left of the vanishing point.
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sun->SetActorRotation(GetActorRotation() + FRotator(-7.3, -102.0, 0.0));
		UDirectionalLightComponent* Light = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
		Light->SetIntensity(5.2f);
		Light->SetLightColor(FLinearColor(1.0f, 0.58f, 0.32f));
		Light->SetAtmosphereSunLight(true);
		Light->SetAtmosphereSunLightIndex(0);
		Light->SetLightSourceAngle(1.3f);
	}
	if (!TActorIterator<ASkyAtmosphere>(World)) World->SpawnActor<ASkyAtmosphere>();
	ASkyLight* Sky = nullptr;
	if (TActorIterator<ASkyLight> It(World); It) Sky = *It;
	if (!Sky) Sky = World->SpawnActor<ASkyLight>();
	if (Sky)
	{
		USkyLightComponent* Light = Sky->GetLightComponent();
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensity(0.68f);
		Light->SetLightColor(FLinearColor(0.59f, 0.59f, 1.0f));
		Light->SetRealTimeCaptureEnabled(true);
	}
	AExponentialHeightFog* Fog = nullptr;
	if (TActorIterator<AExponentialHeightFog> It(World); It) Fog = *It;
	if (!Fog) Fog = World->SpawnActor<AExponentialHeightFog>();
	if (Fog)
	{
		UExponentialHeightFogComponent* Haze = Fog->GetComponent();
		Haze->SetFogDensity(0.024f);
		Haze->SetFogHeightFalloff(0.22f);
		Haze->SetFogMaxOpacity(0.72f);
		Haze->SetFogInscatteringColor(FLinearColor(0.225f, 0.095f, 0.20f));
		Haze->SetDirectionalInscatteringColor(FLinearColor(0.59f, 0.235f, 0.12f));
		Haze->SetDirectionalInscatteringStartDistance(2100.0f);
		Haze->SetVolumetricFog(false);
	}
	auto& PP = Exposure->Settings;
	Exposure->Priority = 30.0f;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = -0.65f;
	PP.bOverride_BloomIntensity = true;
	PP.BloomIntensity = 0.62f;
	PP.bOverride_BloomThreshold = true;
	PP.BloomThreshold = 0.85f;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.19f;
	PP.bOverride_ColorGainShadows = true;
	PP.ColorGainShadows = FVector4(0.93, 0.78, 1.23, 1.0);
	PP.bOverride_ColorGainHighlights = true;
	PP.ColorGainHighlights = FVector4(1.13, 0.96, 0.84, 1.0);

	const auto Make = [this, Cube](UMaterialInterface* Mat)
	{
		auto* Inst = NewObject<UInstancedStaticMeshComponent>(this);
		Inst->SetupAttachment(Root);
		Inst->SetMobility(EComponentMobility::Movable);
		Inst->SetStaticMesh(Cube);
		Inst->SetMaterial(0, Mat);
		Inst->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Inst->SetGenerateOverlapEvents(false);
		Inst->SetCastShadow(false);
		Inst->SetCanEverAffectNavigation(false);
		AddInstanceComponent(Inst);
		Inst->RegisterComponent();
		return Inst;
	};
	auto* Shell = Make(Dark);
	auto* PinkBars = Make(Pink);
	auto* BlueBars = Make(Blue);
	auto* LitWindows = Make(WindowGlow);
	const float Axis = Pitch();
	const float Edge = RoadWidthM * 0.5f + 2.0f;

	// Garage apron practicals separate the silhouette from the dark road without washing out neon.
	const auto GarageFill = [this](const FVector& LocalM, const FLinearColor& Colour, float Lumens, float RadiusCm)
	{
		auto* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRelativeLocation(LocalM * 100.0);
		Light->SetCastShadows(false);
		Light->SetIntensity(Lumens);
		Light->SetLightColor(Colour);
		Light->SetAttenuationRadius(RadiusCm);
		Light->SetVolumetricScatteringIntensity(0.0f);
		AddInstanceComponent(Light);
		Light->RegisterComponent();
	};
	GarageFill(FVector(Axis - 1.0, Pitch()*0.5 - 2.5, 3.9), FLinearColor(0.72f, 0.63f, 1.00f), 4600.f, 1060.f);
	GarageFill(FVector(Axis - 6.3, Pitch()*0.5 + 2.2, 2.9), FLinearColor(1.0f, 0.26f, 0.53f), 3200.f, 920.f);

	// Non-colliding fixtures stay on the pavements: the racing surface and bike traces are unchanged.
	for (int32 Side : {-1, 1})
	{
		for (int32 I = 0; I < 11; ++I)
		{
			const float X = Axis + Side * Edge;
			const float Y = 48.0f + I * 21.0f;
			AddBox(Shell, FVector(X, Y, 4.0), FVector(0.45, 0.45, 8.0));
			auto* Colour = (Side == 1 || I % 4 != 0) ? PinkBars : BlueBars;
			AddBox(Colour, FVector(X - Side * 0.25f, Y, 4.15), FVector(0.10, 0.42, 7.30));
			if (I % 3 == 0)
			{
				auto* Spill = NewObject<UPointLightComponent>(this);
				Spill->SetupAttachment(Root);
				Spill->SetRelativeLocation(FVector((X - Side * 0.6f) * 100.0f, Y * 100.0f, 245.0f));
				Spill->SetMobility(EComponentMobility::Movable);
				Spill->SetCastShadows(false);
				Spill->SetAttenuationRadius(1150.f);
				Spill->SetIntensity(2150.f);
				Spill->SetLightColor(Colour == PinkBars ? FLinearColor(1.0f, 0.055f, 0.44f) : FLinearColor(0.11f, 0.43f, 1.0f));
				Spill->SetVolumetricScatteringIntensity(0.0f);
				AddInstanceComponent(Spill);
				Spill->RegisterComponent();
			}
		}

		// Three narrow lit facade stacks on each side, beyond the playable curb.
		for (int32 I = 0; I < 4; ++I)
		{
			const double X = Axis + Side * (14.0 + 1.8 * (I % 2));
			const double Y = 108.0 + I * Pitch() * 0.90;
			const double Height = 41.0 + 7.0 * ((I + (Side == 1)) % 4);
			AddBox(Shell, FVector(X + Side*3.0, Y, Height*0.5), FVector(7.5, 14.0, Height));
			AddBox(Shell, FVector(X + Side*3.0, Y, Height+3.0), FVector(4.0, 9.0, 6.0));
			AddBox(I % 3 ? PinkBars : BlueBars, FVector(X - Side*0.86, Y-6.0, Height*0.53), FVector(0.2, 0.38, Height*0.88));
			for (int32 Floor = 0; Floor < 10; ++Floor)
			{
				const double Z = 5.2 + Floor * 3.2;
				if (Z > Height - 2.0) break;
				for (int32 Column = 0; Column < 3; ++Column)
				{
					if ((I + Floor * 2 + Column) % 4 == 0) continue;
					AddBox(LitWindows, FVector(X-Side*0.78, Y-3.1+Column*2.7, Z), FVector(0.14, 1.62, 0.74));
				}
			}
		}
	}

	const auto Sign = [&](const TCHAR* Caption, FVector LocalMetres, float Width, float Size)
	{
		AddBox(Shell, LocalMetres + FVector(0.0, 0.13, 0.0), FVector(Width, 0.26, 2.8));
		AddBox(PinkBars, LocalMetres + FVector(0.0, -0.06, 1.34), FVector(Width, 0.12, 0.10));
		AddBox(PinkBars, LocalMetres + FVector(0.0, -0.06, -1.34), FVector(Width, 0.12, 0.10));
		auto* Text = NewObject<UTextRenderComponent>(this);
		Text->SetupAttachment(Root);
		Text->SetRelativeLocation((LocalMetres - FVector(0.f, 0.09f, 0.f)) * 100.0);
		Text->SetRelativeRotation(FRotator(0.f, -90.0f, 0.0f));
		Text->SetText(FText::FromString(Caption));
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextCenter);
		Text->SetTextRenderColor(FColor(255, 171, 224));
		Text->SetWorldSize(Size);
		AddInstanceComponent(Text);
		Text->RegisterComponent();
	};
	Sign(TEXT("GARAGE 38"), FVector(Axis - Edge - 3.8, 63.0, 8.6), 7.2f, 92.0f);
	Sign(TEXT("NOSSEN"), FVector(Axis + Edge + 6.0, 105.0, 15.0), 9.0f, 155.0f);
	Sign(TEXT("SIGNAL / 38"), FVector(Axis + Edge + 7.0, 143.0, 24.0), 10.1f, 140.0f);

	// Remember the sunset so the dusk cycle can slide away from it. The street lamps are not part of it.
	DuskSun = Sun;
	DuskSky = Sky;
	DuskFog = Fog;
	DuskSunSunsetRotation = GetActorRotation() + FRotator(-7.3, -102.0, 0.0);
	DuskPhase = 0.0f;
	SetActorTickEnabled(DuskMinutes > 0.0f);

	UE_LOG(LogTemp, Display, TEXT("NOSSEN look: wet road, sunset, %d emissive instances, 10 local spills, dusk cycle %.1f min"),
		PinkBars->GetInstanceCount() + BlueBars->GetInstanceCount() + LitWindows->GetInstanceCount(), DuskMinutes);
}

void AMFCityGenerator::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (DuskMinutes <= 0.0f)
	{
		SetActorTickEnabled(false);
		return;
	}
	// Move towards deep dusk and stay there: the evening never turns into a pitch-black night.
	DuskPhase = FMath::Min(1.0f, DuskPhase + DeltaSeconds / (DuskMinutes * 60.0f));
	UpdateNossenDusk();
	if (DuskPhase >= 1.0f) SetActorTickEnabled(false);
}

void AMFCityGenerator::UpdateNossenDusk()
{
	// Sunset (phase 0) is exactly the look ApplyNossenLook sets; every value below slides from it to deep dusk (phase 1).
	const float S = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(DuskPhase, 0.0f, 1.0f));

	if (ADirectionalLight* Sun = DuskSun.Get())
	{
		// The sun slips below the horizon: its pitch climbs from -7.3 (above) to +5.2 degrees (below).
		Sun->SetActorRotation(DuskSunSunsetRotation + FRotator(FMath::Lerp(0.0f, 12.5f, S), 0.0f, 0.0f));
		if (UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			// Fully gone once it is clearly below the horizon, so nothing is lit from underneath.
			Light->SetIntensity(5.2f * FMath::Square(1.0f - FMath::Clamp(S / 0.7f, 0.0f, 1.0f)));
			Light->SetLightColor(FMath::Lerp(FLinearColor(1.0f, 0.58f, 0.32f), FLinearColor(1.0f, 0.38f, 0.22f), S));
		}
	}
	if (ASkyLight* Sky = DuskSky.Get())
	{
		USkyLightComponent* Light = Sky->GetLightComponent();
		// Floor kept high enough that the avenue stays readable at the end of the evening.
		Light->SetIntensity(FMath::Lerp(0.68f, 0.52f, S));
		Light->SetLightColor(FMath::Lerp(FLinearColor(0.59f, 0.59f, 1.0f), FLinearColor(0.34f, 0.44f, 1.0f), S));
	}
	if (AExponentialHeightFog* Fog = DuskFog.Get())
	{
		UExponentialHeightFogComponent* Haze = Fog->GetComponent();
		Haze->SetFogInscatteringColor(FMath::Lerp(FLinearColor(0.225f, 0.095f, 0.20f), FLinearColor(0.055f, 0.07f, 0.18f), S));
		Haze->SetDirectionalInscatteringColor(FMath::Lerp(FLinearColor(0.59f, 0.235f, 0.12f), FLinearColor(0.05f, 0.04f, 0.09f), S));
	}
	// A touch more exposure as the sky darkens, so the lamps and neon keep carrying the scene.
	Exposure->Settings.AutoExposureBias = FMath::Lerp(-0.65f, -0.30f, S);
}
