#include "MFCityGarage.h"
#include "MFOpenWorldHUD.h"

#include "Engine/Canvas.h"
#include "MFBikeDefinition.h"
#include "MFGarageSubsystem.h"
#include "MFOpenWorldBike.h"

bool AMFCityGarage::CanPickPilot() const
{
	const UMFGarageSubsystem* Garage = GetGarage();
	const UMFBikeDefinition* Browsed = GetBrowsedBike();
	const UMFBikeDefinition* Equipped = Garage ? Garage->GetCurrentBike() : nullptr;
	return bOpen && ShopKind == EMFCityShopKind::Garage && Garage && Browsed && Equipped
		&& Browsed->BikeId == Equipped->BikeId && Garage->OwnsBike(Browsed->BikeId);
}

void AMFCityGarage::TogglePilotPicker()
{
	if (CancelPilotPicker()) return;
	if (!CanPickPilot())
	{
		if (bOpen) Message = TEXT("Choisis un véhicule possédé au Garage 38 pour changer son pilote.");
		return;
	}
	const UMFGarageSubsystem* Garage = GetGarage();
	const auto Ids = UMFGarageSubsystem::GetGaragePilotIds();
	PilotPickerBike = GetBrowsedBike()->BikeId;
	PilotSelection = FMath::Max(0, Ids.Find(Garage->GetBikePilotId(PilotPickerBike)));
	bPilotPicker = true;
	if (AMFOpenWorldBike* Bike = GetBike()) Bike->SetGaragePilotPickerView(true);
	ShowPilotPreview();
}

void AMFCityGarage::NavigatePilot(int32 Direction)
{
	if (!bPilotPicker || Direction == 0) return;
	const int32 Count = UMFGarageSubsystem::GetGaragePilotIds().Num();
	if (Count == 0) return;
	PilotSelection = (PilotSelection + Count + (Direction > 0 ? 1 : -1)) % Count;
	ShowPilotPreview();
}

void AMFCityGarage::ShowPilotPreview()
{
	const auto Ids = UMFGarageSubsystem::GetGaragePilotIds();
	AMFOpenWorldBike* Bike = GetBike();
	bPilotPreviewReady = CanPickPilot() && Bike && GetBrowsedBike()->BikeId == PilotPickerBike && Ids.IsValidIndex(PilotSelection)
		&& Bike->PreviewGaragePilot(Ids[PilotSelection]);
	Message = bPilotPreviewReady ? TEXT("Aperçu uniquement. Entrée / Croix pour équiper.")
		: TEXT("Aperçu indisponible. Ce pilote ne peut pas être équipé ici.");
}

bool AMFCityGarage::CancelPilotPicker()
{
	if (!bPilotPicker) return false;
	bPilotPicker = false;
	bPilotPreviewReady = false;
	PilotPickerBike = NAME_None;
	if (AMFOpenWorldBike* Bike = GetBike())
	{
		Bike->SetGaragePilotPickerView(false);
		if (const UMFGarageSubsystem* Garage = GetGarage())
			Bike->PreviewGaragePilot(Garage->GetCurrentPilotId());
	}
	Message = TEXT("Aperçu annulé : le pilote équipé est inchangé.");
	return true;
}

void AMFCityGarage::ConfirmPilot()
{
	UMFGarageSubsystem* Garage = GetGarage();
	const auto Ids = UMFGarageSubsystem::GetGaragePilotIds();
	if (!bPilotPicker || !bPilotPreviewReady || !CanPickPilot()
		|| GetBrowsedBike()->BikeId != PilotPickerBike || !Ids.IsValidIndex(PilotSelection)) return;
	const FName Candidate = Ids[PilotSelection];
	if (!Garage->SetBikePilot(PilotPickerBike, Candidate))
	{
		Message = TEXT("Impossible d'équiper ce pilote. Aucun changement.");
		return;
	}
	const FString DisplayName = UMFGarageSubsystem::GetGaragePilotName(Candidate);
	Message = FString::Printf(TEXT("%s équipe ce véhicule. Choix enregistré, sans frais."), *DisplayName);
	UE_LOG(LogTemp, Display, TEXT("Garage38 pilot equipped: bike=%s pilot=%s"),
		*PilotPickerBike.ToString(), *Candidate.ToString());
	if (AMFOpenWorldBike* Bike = GetBike()) Bike->SetGaragePilotPickerView(false);
	bPilotPicker = false;
	bPilotPreviewReady = false;
	PilotPickerBike = NAME_None;
}

void AMFOpenWorldHUD::DrawGaragePilotPicker(const AMFCityGarage& Workshop, const UMFGarageSubsystem& Garage, UFont* Big, UFont* Small)
{
	const UMFBikeDefinition* Bike = Workshop.GetBrowsedBike();
	if (!Bike) return;
	const float SX = Canvas->SizeX, SY = Canvas->SizeY;
	const float U = FMath::Min(SX / 1600.f, SY / 900.f);
	const float X = 32.f * U, Y = 68.f * U, W = 490.f * U;
	const FLinearColor Background(.025f,.037f,.053f,.96f);
	const FLinearColor Active(.23f,.84f,.87f);
	const FLinearColor Text(.94f,.95f,.97f);
	const FLinearColor Quiet(.61f,.69f,.76f);
	const FLinearColor Selected(.13f,.29f,.34f,.95f);
	const FLinearColor Green(.38f,.94f,.65f);
	const FLinearColor Warning(1.f,.67f,.36f);
	const auto Ids = UMFGarageSubsystem::GetGaragePilotIds();
	const FName Equipped = Garage.GetBikePilotId(Bike->BikeId);
	const float EndList = 128.f + 45.f * Ids.Num();
	DrawRect(Background, X, Y, W, (EndList + 155.f) * U);
	DrawRect(Active, X, Y, W, 3.f * U);
	DrawText(TEXT("GARAGE 38 / PILOTES"), Active, X + 20.f*U, Y + 17.f*U, Small, 1.03f*U);
	DrawText(Bike->DisplayName.ToString(), Text, X + 20.f*U, Y + 41.f*U, Big, 1.16f*U);
	DrawText(TEXT("Le choix est gratuit et propre à cette moto."), Quiet, X+20.f*U, Y+87.f*U, Small, .88f*U);
	for (int32 I=0; I<Ids.Num(); ++I)
	{
		const float RowY = Y + (115.f + 45.f * I) * U;
		const bool bPreview = I == Workshop.GetPilotSelection();
		const bool bSaved = Ids[I] == Equipped;
		if (bPreview)
		{
			DrawRect(Selected,X+11.f*U,RowY,W-22.f*U,40.f*U);
			DrawRect(Active,X+11.f*U,RowY,3.f*U,40.f*U);
		}
		DrawText(UMFGarageSubsystem::GetGaragePilotName(Ids[I]), bPreview ? Active : Text, X+31.f*U, RowY+8.f*U, Small, 1.13f*U);
		if (bSaved) DrawText(TEXT("ÉQUIPÉ"), Green, X+366.f*U, RowY+10.f*U, Small, .82f*U);
		else if (bPreview) DrawText(TEXT("APERÇU"), Active, X+366.f*U, RowY+10.f*U, Small, .82f*U);
	}
	DrawText(Workshop.IsPilotPreviewReady() ? TEXT("Aperçu actif, choix non enregistré.") : TEXT("Aperçu indisponible pour ce montage."),
		Workshop.IsPilotPreviewReady() ? Quiet : Warning, X+20.f*U, Y+(EndList+14.f)*U, Small,.91f*U);
	DrawText(TEXT("Q / D ou croix directionnelle : parcourir"), Text, X+20.f*U, Y+(EndList+53.f)*U, Small,.9f*U);
	DrawText(TEXT("Entrée / Croix : équiper"), Text, X+20.f*U, Y+(EndList+80.f)*U, Small,.9f*U);
	DrawText(TEXT("V / Carré / Rond : revenir"), Quiet, X+20.f*U, Y+(EndList+107.f)*U, Small,.87f*U);
}
