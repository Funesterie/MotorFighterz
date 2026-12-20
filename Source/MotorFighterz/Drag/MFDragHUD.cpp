// MotorFighterz — prototype race HUD drawn on the canvas (tacho, lights, shift rating, result).

#include "MFDragHUD.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "MFBikeDefinition.h"
#include "MFDragPlayerController.h"
#include "MFDragRaceManager.h"
#include "MFDragSimulator.h"
#include "MFGarageSubsystem.h"

namespace MFHud
{
	const FLinearColor Panel(0.f, 0.f, 0.f, 0.55f);
	const FLinearColor Text(0.95f, 0.95f, 0.95f);
	const FLinearColor Dim(0.6f, 0.6f, 0.6f);
	const FLinearColor Green(0.15f, 0.85f, 0.25f);
	const FLinearColor Yellow(0.95f, 0.8f, 0.15f);
	const FLinearColor Red(0.9f, 0.12f, 0.1f);
	const FLinearColor Orange(0.95f, 0.45f, 0.05f);
	const FLinearColor Blue(0.2f, 0.45f, 0.95f);
	const FLinearColor Nitro(0.3f, 0.8f, 1.f);

	constexpr float ShiftPopupS = 1.2f;

	void RatingText(EMFShiftQuality Quality, FString& OutText, FLinearColor& OutColor)
	{
		switch (Quality)
		{
		case EMFShiftQuality::Perfect: OutText = TEXT("PARFAIT !"); OutColor = Green; break;
		case EMFShiftQuality::Good: OutText = TEXT("BON"); OutColor = Yellow; break;
		case EMFShiftQuality::Early: OutText = TEXT("TROP TÔT"); OutColor = Orange; break;
		case EMFShiftQuality::Late: OutText = TEXT("TROP TARD"); OutColor = Red; break;
		default: OutText.Reset(); OutColor = Text; break;
		}
	}

	/** What each family improves (matches MakeDefaultPartTracks). */
	const TCHAR* PartRole(EMFPartCategory Category)
	{
		switch (Category)
		{
		case EMFPartCategory::Engine: return TEXT("Couple sur toute la plage");
		case EMFPartCategory::Exhaust: return TEXT("Couple et régime maximal");
		case EMFPartCategory::Intake: return TEXT("Reprise et accélération");
		case EMFPartCategory::Nitrous: return TEXT("Accélération et pointe temporaires");
		case EMFPartCategory::Chassis: return TEXT("Moins de poids, un peu moins de grip");
		case EMFPartCategory::Tires: return TEXT("Adhérence et départ");
		case EMFPartCategory::Gearbox: return TEXT("Allonge et passages plus rapides");
		default: return TEXT("");
		}
	}

	const TCHAR* PartLabel(EMFPartCategory Category)
	{
		switch (Category)
		{
		case EMFPartCategory::Engine: return TEXT("Moteur");
		case EMFPartCategory::Exhaust: return TEXT("Échappement");
		case EMFPartCategory::Intake: return TEXT("Admission");
		case EMFPartCategory::Nitrous: return TEXT("Nitro");
		case EMFPartCategory::Chassis: return TEXT("Châssis");
		case EMFPartCategory::Tires: return TEXT("Pneus");
		case EMFPartCategory::Gearbox: return TEXT("Boîte");
		default: return TEXT("?");
		}
	}
}

void AMFDragHUD::RefreshGarageCache(const AMFDragPlayerController& PC, const UMFGarageSubsystem& Garage)
{
	const FMFLadderRung Rung = Garage.GetCurrentRung();
	const FMFBikeLoadout Loadout = Garage.GetCurrentLoadout();
	uint32 Key = GetTypeHash(Garage.GetMoney());
	Key = HashCombine(Key, GetTypeHash(Garage.GetCurrentBike() ? Garage.GetCurrentBike()->BikeId : NAME_None));
	Key = HashCombine(Key, GetTypeHash(static_cast<int32>(PC.GetSelectedPart())));
	Key = HashCombine(Key, GetTypeHash(Rung.Index));
	for (EMFPartCategory Category : TEnumRange<EMFPartCategory>())
	{
		Key = HashCombine(Key, GetTypeHash(Loadout.GetLevel(Category)));
	}
	if (GarageCache.bValid && GarageCache.Key == Key)
	{
		return;
	}

	// A few whole-race simulations: cheap, but not every frame.
	const UMFBikeDefinition* Bike = Garage.GetCurrentBike();
	const FMFBikeStats Stats = Garage.GetCurrentStats();
	GarageCache.BestTimeS = UMFGarageSubsystem::PredictTime(Stats, true);
	GarageCache.TopSpeedKmh = FMFDragSimulator::SimulateTopSpeedMps(Stats, false) * 3.6f;

	const FMFBikeStats OpponentStats = Bike ? Bike->ComputeStats(Rung.Loadout) : FMFBikeStats();
	GarageCache.OpponentTimeS = UMFGarageSubsystem::PredictTime(OpponentStats, Rung.Profile.bUsesNitro,
		Rung.Profile.ShiftRpmFraction, Rung.Profile.LaunchRpmError * 0.5f);

	GarageCache.PreviewTimeS = -1.f;
	const EMFPartCategory Selected = PC.GetSelectedPart();
	if (Bike && Garage.GetNextUpgradeCost(Selected) >= 0)
	{
		FMFBikeLoadout Next = Loadout;
		Next.Levels.FindOrAdd(Selected) += 1;
		const FMFBikeStats NextStats = Bike->ComputeStats(Next);
		GarageCache.PreviewTimeS = UMFGarageSubsystem::PredictTime(NextStats, true);
		GarageCache.PreviewTopSpeedKmh = FMFDragSimulator::SimulateTopSpeedMps(NextStats, false) * 3.6f;
	}
	GarageCache.Key = Key;
	GarageCache.bValid = true;
}

void AMFDragHUD::DrawGarage(const AMFDragPlayerController& PC, const UMFGarageSubsystem& Garage)
{
	RefreshGarageCache(PC, Garage);
	const float SX = Canvas->SizeX;
	const float SY = Canvas->SizeY;
	const float U = FMath::Min(SX / 1920.f, SY / 1080.f);
	const float FontU = FMath::Max(U, 0.68f);
	UFont* Big = GEngine->GetLargeFont();
	UFont* Small = GEngine->GetMediumFont();
	const FLinearColor Surface(0.018f, 0.025f, 0.035f, 0.90f);
	const FLinearColor Muted(0.66f, 0.72f, 0.78f);
	const FLinearColor Accent(0.32f, 0.90f, 0.78f);
	const UMFBikeDefinition* Bike = Garage.GetCurrentBike();
	const EMFVehicleCategory SelectedCategory = Bike ? Bike->VehicleCategory : EMFVehicleCategory::Supermotard;
	const TArray<UMFBikeDefinition*> Vehicles = Garage.GetBikesInCategory(SelectedCategory);
	const int32 VehicleIndex = Vehicles.IndexOfByKey(Bike);
	const float X = 40.f * U;
	const float W = 520.f * U;
	const float Pad = 24.f * U;

	// The collection has a consistent top bar; the large open centre is reserved for the vehicle.
	DrawRect(Surface, X, 28.f * U, SX - X * 2.f, 220.f * U);
	DrawRect(Accent, X, 28.f * U, 5.f * U, 220.f * U);
	DrawText(TEXT("MOTOR FIGHTERZ  /  COLLECTION"), Muted, X + Pad, 46.f * U, Small, 1.3f * FontU);
	DrawText(FString::Printf(TEXT("%d €"), Garage.GetMoney()), MFHud::Text, SX - 230.f * U, 48.f * U, Big, 1.65f * FontU);
	const TCHAR* Categories[] = { TEXT("1  SUPERMOTARD"), TEXT("2  SCOOTER"), TEXT("3  CROSS") };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const bool Active = Index == static_cast<int32>(SelectedCategory);
		const float TabX = X + Pad + Index * 286.f * U;
		DrawRect(Active ? Accent.CopyWithNewOpacity(0.17f) : FLinearColor(1.f, 1.f, 1.f, 0.025f), TabX, 94.f * U, 270.f * U, 46.f * U);
		DrawText(Categories[Index], Active ? Accent : Muted, TabX + 14.f * U, 103.f * U, Small, 1.3f * FontU);
		if (Active) { DrawRect(Accent, TabX, 139.f * U, 270.f * U, 3.f * U); }
	}
	DrawText(Bike ? Bike->DisplayName.ToString() : TEXT(""), MFHud::Text, X + Pad, 157.f * U, Big, 2.f * FontU);
	DrawText(Bike ? Bike->EditionName.ToString() : TEXT(""), Muted, X + Pad, 207.f * U, Small, 1.25f * FontU);
	DrawText(FString::Printf(TEXT("<  %d / %d  >"), VehicleIndex + 1, Vehicles.Num()), Accent,
		SX - 235.f * U, 194.f * U, Big, 1.4f * FontU);
	const UMFBikeDefinition* DealerOffer = Bike ? Garage.GetNextUnownedBike(Bike->VehicleCategory) : nullptr;
	DrawText(FString::Printf(TEXT("PILOTE : %s  [P] tenue  ·  MOTO : %s  [X] peinture"),
		*UMFGarageSubsystem::RiderPaintName(Garage.GetCurrentRiderPaintIndex()), *UMFGarageSubsystem::PaintName(Garage.GetCurrentPaintIndex())),
		Accent, X + Pad, 230.f * U, Small, 1.05f * FontU);
	if (DealerOffer)
	{
		DrawText(FString::Printf(TEXT("CONCESSION  /  %s  ·  %d €  ·  [B] acheter"), *DealerOffer->DisplayName.ToString(), DealerOffer->Price),
			DealerOffer->Price <= Garage.GetMoney() ? MFHud::Text : MFHud::Red, SX - 690.f * U, 230.f * U, Small, 1.05f * FontU);
	}

	// Upgrade card: compact names, clear selection and enough room for prices.
	const float Top = 274.f * U;
	DrawRect(Surface, X, Top, W, 620.f * U);
	DrawText(TEXT("ATELIER"), Accent, X + Pad, Top + 22.f * U, Big, 1.5f * FontU);
	DrawText(Bike && Bike->bAutomaticTransmission && PC.GetSelectedPart() == EMFPartCategory::Gearbox
		? TEXT("Rendement de la transmission") : MFHud::PartRole(PC.GetSelectedPart()),
		Muted, X + Pad, Top + 61.f * U, Small, 1.15f * FontU);
	float RowY = Top + 111.f * U;
	for (int32 Index = 0; Index < static_cast<int32>(EMFPartCategory::Count); ++Index)
	{
		const EMFPartCategory Category = static_cast<EMFPartCategory>(Index);
		const bool Active = Category == PC.GetSelectedPart();
		if (Active)
		{
			DrawRect(Accent.CopyWithNewOpacity(0.13f), X + 10.f * U, RowY - 8.f * U, W - 20.f * U, 50.f * U);
			DrawRect(Accent, X + 10.f * U, RowY - 8.f * U, 3.f * U, 50.f * U);
		}
		const TCHAR* Label = Category == EMFPartCategory::Gearbox ? TEXT("Transmission") : MFHud::PartLabel(Category);
		DrawText(Label, Active ? MFHud::Text : Muted, X + Pad, RowY, Small, 1.25f * FontU);
		const int32 Level = Garage.GetPartLevel(Category);
		const int32 Max = Bike ? Bike->GetMaxLevel(Category) : 0;
		// Filled pips take the colour of the part's rarity (common parts stay white).
		const FLinearColor Grade = UMFBikeDefinition::RarityColor(Garage.GetPartRarity(Category));
		for (int32 Pip = 0; Pip < Max; ++Pip)
		{
			DrawRect(Pip < Level ? Grade : FLinearColor(0.15f, 0.19f, 0.22f),
				X + 225.f * U + Pip * 24.f * U, RowY + 6.f * U, 18.f * U, 13.f * U);
		}
		const int32 Cost = Garage.GetNextUpgradeCost(Category);
		DrawText(Cost < 0 ? TEXT("MAX") : FString::Printf(TEXT("%d €"), Cost),
			Cost < 0 ? Accent : (Cost <= Garage.GetMoney() ? MFHud::Text : MFHud::Red),
			X + 380.f * U, RowY, Small, 1.2f * FontU);
		RowY += 56.f * U;
	}
	DrawRect(Muted.CopyWithNewOpacity(0.2f), X + Pad, Top + 512.f * U, W - Pad * 2.f, 1.f * U);
	if (GarageCache.PreviewTimeS > 0.f)
	{
		DrawText(FString::Printf(TEXT("Prochaine pièce : %+.2f s sur 402 m"), GarageCache.PreviewTimeS - GarageCache.BestTimeS),
			Muted, X + Pad, Top + 536.f * U, Small, 1.12f * FontU);
	}
	DrawText(PC.DidLastPurchaseFail() ? TEXT("Achat impossible : solde insuffisant ou offre indisponible") : TEXT("Entrée : installer la pièce sélectionnée"),
		PC.DidLastPurchaseFail() ? MFHud::Red : MFHud::Text, X + Pad, Top + 576.f * U, Small, 1.12f * FontU);

	// Two short cards under the vehicle: race information and transmission, with no wall of stats.
	const float CardW = 550.f * U;
	const float CardX = SX - CardW - X;
	const float CardY = SY - 355.f * U;
	DrawRect(Surface, CardX, CardY, CardW, 240.f * U);
	const FMFLadderRung Rung = Garage.GetCurrentRung();
	DrawText(Garage.IsLadderComplete() ? TEXT("COLLECTION DE CHAMPION") : FString::Printf(TEXT("PROCHAIN DUEL  /  %02d SUR %02d"), Rung.Index + 1, UMFGarageSubsystem::LadderLength),
		Accent, CardX + Pad, CardY + 20.f * U, Small, 1.2f * FontU);
	DrawText(Rung.OpponentName.ToString(), MFHud::Text, CardX + Pad, CardY + 58.f * U, Big, 1.7f * FontU);
	DrawText(FString::Printf(TEXT("Objectif %.2f s   /   Victoire +%d €"), GarageCache.OpponentTimeS, Rung.WinReward),
		Muted, CardX + Pad, CardY + 103.f * U, Small, 1.17f * FontU);
	DrawText(FString::Printf(TEXT("402 m : %.2f s   /   Pointe : %.0f km/h"), GarageCache.BestTimeS, GarageCache.TopSpeedKmh),
		MFHud::Text, CardX + Pad, CardY + 145.f * U, Small, 1.17f * FontU);
	DrawText(Bike && Bike->bAutomaticTransmission ? TEXT("AUTOMATIQUE  /  Gaz + nitro") : TEXT("BOÎTE MANUELLE  /  Passages au bon régime"),
		Accent, CardX + Pad, CardY + 188.f * U, Small, 1.12f * FontU);

	DrawCentered(TEXT("1 / 2 / 3 ou Tab : catégorie     Gauche / Droite : véhicule     Haut / Bas : pièce     B : concession"),
		MFHud::Text, SX * 0.5f, SY - 79.f * U, Small, 1.12f * FontU, true);
	DrawCentered(TEXT("Entrée : améliorer     P : tenue pilote     X : couleur moto     Espace : piste     V : ville"),
		Accent, SX * 0.5f, SY - 39.f * U, Small, 1.22f * FontU, true);
}

AMFDragRaceManager* AMFDragHUD::GetRaceManager() const
{
	const AMFDragPlayerController* PC = Cast<AMFDragPlayerController>(GetOwningPlayerController());
	return PC ? PC->GetRaceManager() : nullptr;
}

void AMFDragHUD::DrawCentered(const FString& Text, const FLinearColor& Color, float CenterX, float Y, UFont* Font, float Scale, bool bPanel)
{
	float W = 0.f, H = 0.f;
	GetTextSize(Text, W, H, Font, Scale);
	if (bPanel)
	{
		const float Pad = 10.f * Canvas->SizeY / 1080.f;
		DrawRect(MFHud::Panel, CenterX - W * 0.5f - Pad, Y - Pad * 0.5f, W + Pad * 2.f, H + Pad);
	}
	DrawText(Text, Color, CenterX - W * 0.5f, Y, Font, Scale);
}

void AMFDragHUD::DrawHUD()
{
	Super::DrawHUD();

	const AMFDragRaceManager* Race = GetRaceManager();
	if (!Race || !Canvas)
	{
		return;
	}

	const float SX = Canvas->SizeX;
	const float SY = Canvas->SizeY;
	const float U = SY / 1080.f; // UI unit, 1 px at 1080p
	// Layout follows the screen, text never drops below 68 % (same rule as the garage): at 960x540
	// a straight 50 % left the timer, badges and prompts unreadable.
	const float FontU = FMath::Max(U, 0.68f);
	UFont* Big = GEngine->GetLargeFont();
	UFont* Small = GEngine->GetMediumFont();

	const AMFDragPlayerController* PC = Cast<AMFDragPlayerController>(GetOwningPlayerController());
	const UMFGarageSubsystem* Garage = PC ? PC->GetGarage() : nullptr;
	if (PC && Garage && PC->IsInGarage())
	{
		DrawGarage(*PC, *Garage);
		return;
	}

	DrawLights(*Race, SX * 0.5f, 40.f * U);
	DrawProgress(*Race, SX * 0.25f, 140.f * U, SX * 0.5f);

	// Bottom block: gear + speed, tacho.
	const float TachoW = SX * 0.5f;
	const float TachoX = (SX - TachoW) * 0.5f;
	const float TachoY = SY - 110.f * U;
	DrawTacho(*Race, TachoX, TachoY, TachoW, 34.f * U);

	const UMFBikeDefinition* CurrentBike = Garage ? Garage->GetCurrentBike() : nullptr;
	const bool bAutomatic = CurrentBike && CurrentBike->bAutomaticTransmission;
	const FString Gear = bAutomatic ? TEXT("A") : FString::Printf(TEXT("%d"), Race->GetPlayerGear());
	DrawText(Gear, MFHud::Text, TachoX - 70.f * U, TachoY - 30.f * U, Big, 3.f * FontU);
	DrawText(FString::Printf(TEXT("%3.0f km/h"), Race->GetPlayerSpeedKmh()), MFHud::Text,
		TachoX + TachoW + 20.f * U, TachoY - 4.f * U, Big, 1.6f * FontU);

	// Status badges above the tacho.
	float BadgeX = TachoX;
	const float BadgeY = TachoY - 44.f * U;
	auto Badge = [&](const FString& Label, const FLinearColor& Color)
	{
		float W = 0.f, H = 0.f;
		GetTextSize(Label, W, H, Small, 1.2f * FontU);
		DrawRect(MFHud::Panel, BadgeX - 6.f * U, BadgeY - 2.f * U, W + 12.f * U, H + 4.f * U);
		DrawText(Label, Color, BadgeX, BadgeY, Small, 1.2f * FontU);
		BadgeX += W + 24.f * U;
	};
	if (Race->IsPlayerNitroActive())
	{
		Badge(TEXT("NITRO !"), MFHud::Nitro);
	}
	else if (Race->IsPlayerNitroAvailable())
	{
		Badge(TEXT("NITRO [N]"), MFHud::Nitro);
	}
	if (Race->IsPlayerWheelie())
	{
		Badge(TEXT("WHEELIE"), MFHud::Yellow);
	}
	if (Race->IsPlayerWheelspin())
	{
		Badge(TEXT("PATINAGE"), MFHud::Orange);
	}

	DrawShiftRating(*Race, SX * 0.5f, SY * 0.3f);

	switch (Race->GetRaceState())
	{
	case EMFRaceState::Idle:
		DrawCentered(TEXT("Entrée : lancer la course"), MFHud::Text, SX * 0.5f, 200.f * U, Big, 1.4f * FontU, true);
		DrawCentered(bAutomatic ? TEXT("Espace : gaz (zone verte au départ)   Transmission auto   N : nitro")
			: TEXT("Espace : gaz (garde l'aiguille dans le vert au départ)   E : passer   N : nitro"),
			MFHud::Text, SX * 0.5f, 260.f * U, Small, 1.1f * FontU, true);
		if (Garage)
		{
			DrawCentered(FString::Printf(TEXT("Adversaire %d/%d : %s      G : garage"),
				Garage->GetCurrentRung().Index + 1,
				UMFGarageSubsystem::LadderLength, *Race->GetOpponentName().ToString()),
				MFHud::Blue, SX * 0.5f, 300.f * U, Small, 1.1f * FontU, true);
		}
		break;
	case EMFRaceState::Countdown:
		DrawCentered(TEXT("Tiens l'aiguille dans le vert !"), MFHud::Green, SX * 0.5f, 200.f * U, Big, 1.3f * FontU, true);
		break;
	case EMFRaceState::Racing:
		DrawText(FString::Printf(TEXT("%.2f s"), Race->GetPlayerElapsedS()), MFHud::Text, SX - 30.f * U - 120.f * FontU, 40.f * U, Big, 1.4f * FontU);
		if (Race->IsPlayerLaunchInGreen() && Race->GetPlayerElapsedS() < 1.5f)
		{
			DrawCentered(TEXT("DÉPART CANON !"), MFHud::Green, SX * 0.5f, 200.f * U, Big, 2.2f * FontU, true);
		}
		break;
	case EMFRaceState::Finished:
		DrawResult(*Race);
		break;
	}
}

void AMFDragHUD::DrawTacho(const AMFDragRaceManager& Race, float X, float Y, float W, float H)
{
	DrawRect(MFHud::Panel, X - 4.f, Y - 4.f, W + 8.f, H + 8.f);
	const AMFDragPlayerController* PC = Cast<AMFDragPlayerController>(GetOwningPlayerController());
	const UMFGarageSubsystem* Garage = PC ? PC->GetGarage() : nullptr;
	const UMFBikeDefinition* Bike = Garage ? Garage->GetCurrentBike() : nullptr;
	const bool bAutomatic = Bike && Bike->bAutomaticTransmission;

	const bool bStaging = Race.GetRaceState() == EMFRaceState::Idle || Race.GetRaceState() == EMFRaceState::Countdown;
	auto Zone = [&](float From, float To, const FLinearColor& Color)
	{
		From = FMath::Clamp(From, 0.f, 1.f);
		To = FMath::Clamp(To, 0.f, 1.f);
		DrawRect(Color.CopyWithNewOpacity(0.45f), X + W * From, Y, W * (To - From), H);
	};
	if (bStaging)
	{
		const float Center = Race.GetLaunchZoneCenter();
		const float Half = Race.GetLaunchZoneHalfWidth();
		Zone(Center - Half, Center + Half, MFHud::Green);
	}
	else if (!bAutomatic)
	{
		Zone(0.86f, 0.93f, MFHud::Yellow);
		Zone(0.93f, 0.985f, MFHud::Green);
		Zone(0.985f, 1.f, MFHud::Red);
	}

	const float Rpm = FMath::Clamp(Race.GetPlayerRpmFraction(), 0.f, 1.f);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.35f), X, Y + H * 0.3f, W * Rpm, H * 0.4f);
	DrawRect(MFHud::Text, X + W * Rpm - 2.f, Y - 6.f, 4.f, H + 12.f);

	// Shift light: flashes in the perfect window.
	if (!bStaging && !bAutomatic && FMFDragSimulator::RateShift(Rpm) == EMFShiftQuality::Perfect)
	{
		DrawRect(MFHud::Green, X + W + 10.f, Y - 40.f, 26.f, 26.f);
	}
}

void AMFDragHUD::DrawLights(const AMFDragRaceManager& Race, float CenterX, float Y)
{
	const float U = Canvas->SizeY / 1080.f;
	const float Size = 44.f * U;
	const float Gap = 16.f * U;
	const float TotalW = Size * 3.f + Gap * 2.f;
	float X = CenterX - TotalW * 0.5f;
	DrawRect(MFHud::Panel, X - Gap, Y - Gap, TotalW + Gap * 2.f, Size + Gap * 2.f);

	const bool bGreen = Race.IsGreenLight();
	for (int32 Index = 0; Index < 3; ++Index)
	{
		FLinearColor Color(0.15f, 0.15f, 0.15f);
		if (bGreen)
		{
			Color = MFHud::Green;
		}
		else if (Race.GetRaceState() == EMFRaceState::Countdown && Index < Race.GetRedLightsLit())
		{
			Color = MFHud::Red;
		}
		DrawRect(Color, X, Y, Size, Size);
		X += Size + Gap;
	}
}

void AMFDragHUD::DrawProgress(const AMFDragRaceManager& Race, float X, float Y, float W)
{
	const float U = Canvas->SizeY / 1080.f;
	const float Distance = FMath::Max(1.f, Race.GetRaceDistanceM());
	DrawRect(MFHud::Panel, X, Y, W, 6.f * U);
	DrawRect(MFHud::Red, X + W - 3.f * U, Y - 8.f * U, 6.f * U, 22.f * U);

	auto Marker = [&](float DistanceM, const FLinearColor& Color, float OffsetY)
	{
		const float T = FMath::Clamp(DistanceM / Distance, 0.f, 1.f);
		DrawRect(Color, X + W * T - 6.f * U, Y + OffsetY, 12.f * U, 12.f * U);
	};
	Marker(Race.GetOpponentDistanceM(), MFHud::Blue, 8.f * U);
	Marker(Race.GetPlayerDistanceM(), MFHud::Orange, -14.f * U);
}

void AMFDragHUD::DrawShiftRating(const AMFDragRaceManager& Race, float CenterX, float Y)
{
	const float Age = Race.GetTimeSinceLastShift();
	if (Age > MFHud::ShiftPopupS || Race.GetRaceState() != EMFRaceState::Racing)
	{
		return;
	}
	FString Label;
	FLinearColor Color;
	MFHud::RatingText(Race.GetLastShiftQuality(), Label, Color);
	const float Fade = 1.f - Age / MFHud::ShiftPopupS;
	DrawCentered(Label, Color.CopyWithNewOpacity(Fade), CenterX, Y, GEngine->GetLargeFont(),
		(2.2f + 0.6f * Fade) * FMath::Max(Canvas->SizeY / 1080.f, 0.68f));
}

void AMFDragHUD::DrawResult(const AMFDragRaceManager& Race)
{
	const float U = Canvas->SizeY / 1080.f;
	const float CX = Canvas->SizeX * 0.5f;
	const float FontU = FMath::Max(U, 0.68f);
	const float PanelW = FMath::Min(760.f * FontU, Canvas->SizeX - 20.f);
	const float Top = Canvas->SizeY * 0.22f;
	DrawRect(MFHud::Panel, CX - PanelW * 0.5f, Top, PanelW, 430.f * U);

	UFont* Big = GEngine->GetLargeFont();
	UFont* Small = GEngine->GetMediumFont();
	const FMFRaceResult R = Race.GetResult();

	DrawCentered(R.bPlayerWon ? TEXT("GAGNÉ !") : TEXT("PERDU"), R.bPlayerWon ? MFHud::Green : MFHud::Red,
		CX, Top + 24.f * U, Big, 2.6f * FontU);

	const float Margin = FMath::Abs(R.PlayerTimeS - R.OpponentTimeS);
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("Toi : %.3f s   Adversaire : %.3f s   (écart %.3f s)"), R.PlayerTimeS, R.OpponentTimeS, Margin));
	const AMFDragPlayerController* PC = Cast<AMFDragPlayerController>(GetOwningPlayerController());
	const UMFGarageSubsystem* Garage = PC ? PC->GetGarage() : nullptr;
	const UMFBikeDefinition* Bike = Garage ? Garage->GetCurrentBike() : nullptr;
	Lines.Add(Bike && Bike->bAutomaticTransmission
		? FString::Printf(TEXT("Départ : %.0f %%   Transmission automatique"), R.LaunchQuality * 100.f)
		: FString::Printf(TEXT("Départ : %.0f %%   Passages parfaits : %d / %d"), R.LaunchQuality * 100.f, R.PerfectShifts, R.TotalShifts));
	Lines.Add(FString::Printf(TEXT("Vitesse max : %.0f km/h"), R.PlayerTopSpeedKmh));
	if (R.MoneyEarned > 0)
	{
		Lines.Add(FString::Printf(TEXT("Gain : +%d €"), R.MoneyEarned));
	}
	Lines.Add(R.bPlayerWon ? TEXT("R : adversaire suivant      G : garage      V / Triangle : ville") : TEXT("R : revanche      G : garage      V / Triangle : ville"));

	float LineY = Top + 130.f * U;
	for (const FString& Line : Lines)
	{
		DrawCentered(Line, MFHud::Text, CX, LineY, Small, 1.25f * FontU);
		LineY += 52.f * U;
	}
}
