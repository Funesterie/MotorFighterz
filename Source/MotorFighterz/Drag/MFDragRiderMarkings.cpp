// Optional livery accents fitted in centimetres to the genuine authored body, not the dealer placeholders.
#include "MFDragRider.h"
#include "MFDealerSilhouettes.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

void AMFDragRider::ClearBikeVisualIdentity()
{
	for (USceneComponent* Part : BikeIdentityComponents)
	{
		if (IsValid(Part)) Part->DestroyComponent();
	}
	BikeIdentityComponents.Reset();
	BikeIdentityId = NAME_None;
}

void AMFDragRider::SetBikeVisualIdentity(FName BikeId)
{
	if (BikeId == BikeIdentityId && !BikeIdentityComponents.IsEmpty()) return;
	ClearBikeVisualIdentity();
	if (!Body || !Body->GetStaticMesh() || !GetWorld() || BikeId.IsNone()) return;
	const FName Mesh = Body->GetStaticMesh()->GetFName();
	const bool bBeta = BikeId == TEXT("beta-rr-80") && Mesh == TEXT("SM_Beta38_Body");
	// The dealer's WR is an explicitly identified approximation using the Beta-derived body.
	const bool bWRPlaceholder = BikeId == TEXT("yamaha-wr125x") && Mesh == TEXT("SM_Beta38_Body");
	const bool bStunt = BikeId == TEXT("mbk-stunt-38") && Mesh == TEXT("SM_Scooter38_Body");
	const bool bMint = BikeId == TEXT("booster-pre04-mint") && Mesh == TEXT("SM_ScooterMint_Body");
	const bool bPearl = BikeId == TEXT("booster-pre04-pearl") && Mesh == TEXT("SM_ScooterPearl_Body");
	const bool bOrange = BikeId == TEXT("booster-post04-orange") && Mesh == TEXT("SM_ScooterOrange_Body");
	const bool bSuzuki = BikeId == TEXT("suzuki-rm-1991") && Mesh == TEXT("SM_RM91_Body");
	const bool bCustomDealer = MFDealerSilhouettes::Supports(BikeId, Mesh);
	if (!bBeta && !bWRPlaceholder && !bStunt && !bMint && !bPearl && !bOrange && !bSuzuki && !bCustomDealer) return;

	const auto Mount = [this](USceneComponent* Mark, const FVector& Position, const FRotator& Rotation)
	{
		Mark->SetupAttachment(Body);
		Mark->SetMobility(EComponentMobility::Movable);
		Mark->SetRelativeLocationAndRotation(Position, Rotation);
		AddInstanceComponent(Mark);
		Mark->RegisterComponent();
		BikeIdentityComponents.Add(Mark);
	};
	const auto Lettering = [this, &Mount](const TCHAR* Legend, const FVector& Position, const FRotator& Rotation,
		float Height, float WidthScale, const FColor& Ink)
	{
		UTextRenderComponent* Mark = NewObject<UTextRenderComponent>(this);
		Mark->SetText(FText::FromString(Legend));
		Mark->SetHorizontalAlignment(EHTA_Center);
		Mark->SetVerticalAlignment(EVRTA_TextCenter);
		Mark->SetWorldSize(Height);
		Mark->SetXScale(WidthScale);
		Mark->SetTextRenderColor(Ink);
		Mark->SetCastShadow(false);
		Mark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mark->SetGenerateOverlapEvents(false);
		Mark->SetCanEverAffectNavigation(false);
		Mark->SetCullDistance(3500.f);
		Mount(Mark, Position, Rotation);
	};

	MFDealerSilhouettes::FWordmark Custom;
	if (bCustomDealer && MFDealerSilhouettes::Build(*this, *Body, BikeId, BikeIdentityComponents, Custom))
	{
		const bool bBrightPaint = BikeId.ToString().StartsWith(TEXT("suzuki-"))
			|| BikeId.ToString().StartsWith(TEXT("triumph-")) || BikeId.ToString().StartsWith(TEXT("bmw-"));
		const FColor Ink = bBrightPaint && !Custom.bLightInk ? FColor(29,39,48) : FColor(231,233,238);
		for (double Side : {-1.0, 1.0})
		{
			const FRotator Facing(0.0, Side * 90.0, 0.0);
			const FVector At(Custom.BodyPosition.X, Side * Custom.BodyPosition.Y, Custom.BodyPosition.Z);
			Lettering(Custom.Make, At + FVector(0.0, 0.0, 2.8), Facing, Custom.LetterHeight * 0.76f, .89f, Ink);
			Lettering(Custom.Model, At + FVector(0.0, 0.0, -2.0), Facing, Custom.LetterHeight, .93f, Ink);
		}
		BikeIdentityId = BikeId;
		return;
	}

	if (bWRPlaceholder)
	{
		// The stock Beta, RR and 38 are raised geometry with shared white/pink paint slots.
		// Mask only those lettering footprints; globally changing those slots would remove unrelated trim.
		UStaticMesh* Panel = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		const int32 PaintSlot = Body->GetMaterialIndex(TEXT("B38_Plastic"));
		UMaterialInterface* Paint = PaintSlot != INDEX_NONE ? Body->GetMaterial(PaintSlot) : nullptr;
		if (!Panel || !Paint) return;
		const auto Cover = [this, &Mount, Panel, Paint](const FVector& Centre, const FRotator& Angle, const FVector& SizeCm)
		{
			UStaticMeshComponent* Patch = NewObject<UStaticMeshComponent>(this);
			Patch->SetStaticMesh(Panel);
			Patch->SetMaterial(0, Paint);
			Patch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Patch->SetGenerateOverlapEvents(false);
			Patch->SetCanEverAffectNavigation(false);
			Patch->SetCastShadow(false);
			Patch->bAffectDistanceFieldLighting = false;
			Patch->SetRelativeScale3D(SizeCm * 0.01);
			Mount(Patch, Centre, Angle);
		};
		for (double Side : {-1.0, 1.0})
		{
			const FRotator Outward(0.0, Side * 90.0, 0.0);
			Cover(FVector(7.5, Side * 14.6, 77.3), Outward, FVector(0.20, 32.0, 20.0));
			Cover(FVector(88.5, Side * 15.62, 78.9), Outward, FVector(0.22, 30.0, 12.4));
			Lettering(TEXT("WR125X"), FVector(7.5, Side * 14.85, 77.3), Outward, 8.0f, .98f, FColor(229,234,242));
			Lettering(TEXT("YAMAHA"), FVector(88.5, Side * 15.9, 78.9), Outward, 5.5f, .98f, FColor(229,234,242));
		}
		BikeIdentityId = BikeId;
		UE_LOG(LogTemp, Display,
			TEXT("Garage38BikeMarkings: %s (%d body-attached markers; shared silhouette, donor lettering covered)."),
			*BikeId.ToString(), BikeIdentityComponents.Num());
		return;
	}

	// Lacquer-color trim follows the authored painted panels, not the rider or the race kit.
	UStaticMesh* Cube = nullptr;
	UMaterialInstanceDynamic* Finish = nullptr;
	if (bBeta || bStunt)
	{
		Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			Finish = UMaterialInstanceDynamic::Create(Material, this);
			Finish->SetVectorParameterValue(TEXT("Color"), bBeta ? FLinearColor(0.64f, 0.030f, 0.17f)
				: FLinearColor(0.69f, 0.72f, 0.75f));
			Finish->SetScalarParameterValue(TEXT("Roughness"), 0.38f);
		}
	}
	const auto PinStripe = [this, &Mount, Cube, Finish](const FVector& Position, const FRotator& Rotation, const FVector& SizeCm)
	{
		if (!Cube || !Finish) return;
		UStaticMeshComponent* Accent = NewObject<UStaticMeshComponent>(this);
		Accent->SetStaticMesh(Cube);
		Accent->SetMaterial(0, Finish);
		Accent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Accent->SetGenerateOverlapEvents(false);
		Accent->SetCanEverAffectNavigation(false);
		Accent->SetCastShadow(false);
		Accent->bAffectDistanceFieldLighting = false;
		Accent->SetCullDistance(3500.f);
		Accent->SetRelativeScale3D(SizeCm * 0.01);
		Mount(Accent, Position, Rotation);
	};

	const FColor Ivory(225, 228, 230);
	const FColor Graphite(30, 43, 55);
	for (double Side : {-1.0, 1.0})
	{
		// TextRender's +X normal faces out, -Y is the reading direction on both body flanks.
		const FRotator SideView(0.0, Side * 90.0, 0.0);
		if (bBeta)
		{
			// Radiator shroud below the existing photographic Beta mark; the pink/white 38 remains bare.
			Lettering(TEXT("RR 80"), FVector(87.8, Side * 14.8, 74.4), SideView, 5.2f, .96f, Ivory);
			PinStripe(FVector(87.8, Side * 14.4, 71.5), SideView, FVector(0.13, 15.0, 0.48));
		}
		else if (bStunt)
		{
			// Above the existing 38 on the rear cowl, in the unlettered upper black band.
			Lettering(TEXT("MBK"), FVector(8.0, Side * 18.8, 66.0), SideView, 4.25f, .93f, Ivory);
			Lettering(TEXT("STUNT"), FVector(8.0, Side * 18.8, 62.6), SideView, 4.8f, .98f, Ivory);
			PinStripe(FVector(8.0, Side * 18.35, 59.4), SideView, FVector(0.12, 14.8, 0.40));
		}
		else if (bMint || bPearl || bOrange)
		{
			// Small brand header above the baked Booster badge, with contrast matched to the actual color family.
			Lettering(TEXT("MBK"), FVector(8.0, Side * 19.7, bOrange ? 64.9 : 57.8), SideView,
				4.2f, 1.0f, bOrange ? Ivory : Graphite);
		}
	}
	if (bSuzuki)
	{
		// Small type on the stock white front board, leaving the raised cobalt RM fairing art unchanged.
		// The source confirms 1991 but not displacement; do not infer 125/250 from the silhouette.
		Lettering(TEXT("RM 1991"), FVector(125.1, 0.0, 103.5), FRotator(20.0, 0.0, 0.0), 5.9f, .96f, Graphite);
	}
	BikeIdentityId = BikeId;
	UE_LOG(LogTemp, Display, TEXT("Garage38BikeMarkings: %s %s (%d body-attached visual markers)."),
		*BikeId.ToString(), *Mesh.ToString(), BikeIdentityComponents.Num());
}