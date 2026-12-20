// MotorFighterz — open-world HUD: speed, gear, rev bar, nitrous tank and controls.

#include "MFOpenWorldHUD.h"
#include "MFOpenWorldGameMode.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "MFBikeDefinition.h"
#include "MFGarageSubsystem.h"
#include "MFOpenWorldBike.h"
#include "MFRaceDirector.h"
#include "MFCityGenerator.h"
#include "MFGrenobleMap.h"
#include "MFGrenobleTraffic.h"
#include "MFCityGarage.h"
#include "MFStreetRacers.h"
#include "MFTaxiService.h"
#include "MFPoliceChase.h"
#include "MFTramNetwork.h"
#include "MFBusNetwork.h"
#include "GameFramework/Pawn.h"
#include "EngineUtils.h"

namespace MFOpenHud
{
	/** "640 m", "1,8 km". */
	FString Metres(float M)
	{
		return M >= 1000.f ? FString::Printf(TEXT("%.1f km"), M / 1000.f).Replace(TEXT("."), TEXT(",")) : FString::Printf(TEXT("%.0f m"), M);
	}
	/** "1:05". */
	FString Clock(float Seconds)
	{
		const int32 Whole = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), Whole / 60, Whole % 60);
	}
	const FLinearColor Panel(0.f, 0.f, 0.f, 0.55f);
	const FLinearColor Text(0.95f, 0.95f, 0.95f);
	const FLinearColor Dim(0.6f, 0.6f, 0.6f);
	const FLinearColor Green(0.15f, 0.85f, 0.25f);
	const FLinearColor Red(0.9f, 0.12f, 0.1f);
	const FLinearColor Orange(0.95f, 0.45f, 0.05f);
	const FLinearColor Nitro(0.3f, 0.8f, 1.f);
	AMFCityGarage* Workshop(UWorld* World, bool bOpen)
	{
		for (TActorIterator<AMFCityGarage> It(World); It; ++It)
		{
			if (bOpen ? It->IsOpen() : It->IsInReach()) return *It;
		}
		return nullptr;
	}
}

void AMFOpenWorldHUD::DrawHUD()
{
	Super::DrawHUD();
	const APlayerController* PC = GetOwningPlayerController();
	const AMFOpenWorldBike* Bike = PC ? Cast<AMFOpenWorldBike>(PC->GetPawn()) : nullptr;
	if (!Bike || !Canvas)
	{
		return;
	}

	if (DrawGarage38Story()) return;
	CheckPlanInput(*Bike);
	if (Bike->IsCityPlanOpen())
	{
		DrawCityPlan(*Bike);
		return;
	}
	const float SX = Canvas->SizeX;
	const float SY = Canvas->SizeY;
	const float U = FMath::Min(SX / 1920.f, SY / 1080.f);
	const float FontU = FMath::Max(U, 0.68f);
	UFont* Big = GEngine->GetLargeFont();
	UFont* Small = GEngine->GetMediumFont();
	const UGameInstance* GameInstance = GetGameInstance();
	const UMFGarageSubsystem* Garage = GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	if (const AMFCityGarage* Workshop = MFOpenHud::Workshop(GetWorld(), true))
	{
		DrawGarage(FontU,Big,Small);
		if (Garage && !Workshop->IsPilotPickerOpen()) DrawNotices(*Garage, FontU, Big, Small);
		return;
	}

	// Bike name, top left.
	const UMFBikeDefinition* Definition = Garage ? Garage->GetCurrentBike() : nullptr;
	const float Margin = 30.f * U;
	DrawRect(MFOpenHud::Panel, Margin, Margin, 460.f * FontU, 102.f * FontU);
	DrawText(TEXT("MOTOR FIGHTERZ  /  VILLE"), MFOpenHud::Dim, Margin + 16.f * FontU, Margin + 8.f * FontU, Small, 1.1f * FontU);
	DrawText(Bike->IsVivyRide() ? TEXT("Vivy  /  MBK Stunt 38") : (Definition ? Definition->DisplayName.ToString() : TEXT("")), MFOpenHud::Text,
		Margin + 16.f * FontU, Margin + 30.f * FontU, Small, 1.2f * FontU);
	if (TActorIterator<AMFCityGenerator> City(GetWorld()); City)
	{
		DrawText(City->GetDistrictNameAt(Bike->GetActorLocation()),MFOpenHud::Nitro,
			Margin+16.f*FontU,Margin+54.f*FontU,Small,1.f*FontU);
	}
	else if (TActorIterator<AMFGrenobleMap> Grenoble(GetWorld()); Grenoble)
	{
		const int32 CityMinutes = FMath::Clamp(FMath::FloorToInt(Grenoble->GetGameHour() * 60.f), 0, 1439);
		DrawText(FString::Printf(TEXT("GRENOBLE   /   %02d:%02d"), CityMinutes / 60, CityMinutes % 60),
			MFOpenHud::Nitro, Margin + 16.f * FontU, Margin + 54.f * FontU, Small, 1.f * FontU);
	}
	DrawText(Bike->IsVivyRide() ? FString(TEXT("Essai libre - hors progression")) : FString::Printf(TEXT("%s €  ·  concessions, stations, taxi"),
		*UMFGarageSubsystem::FormatThousands(Garage ? Garage->GetMoney() : 0)),
		MFOpenHud::Dim,Margin+16.f*FontU,Margin+78.f*FontU,Small,0.86f*FontU);

	// Speedo, bottom right: speed, gear, rev bar, nitrous tank.
	const float W = 380.f * FontU;
	const float H = 190.f * FontU;
	const float X = SX - W - Margin;
	const float Y = SY - H - Margin;
	DrawRect(MFOpenHud::Panel, X, Y, W, H);
	const float Pad = 18.f * FontU;
	if (TActorIterator<AMFGrenobleTraffic> Traffic(GetWorld()); Traffic && Traffic->GetBikeLimitKmh() > 0.f)
	{
		const float Limit = Traffic->GetBikeLimitKmh();
		const float RedM = Traffic->GetRedAheadM();
		if (RedM >= 0.f && RedM <= 90.f)
		{
			DrawRect(FLinearColor(0.52f, 0.008f, 0.012f, 0.95f), X, Y - 34.f * FontU, W, 32.f * FontU);
			DrawCentred(FString::Printf(TEXT("FEU ROUGE  ·  %.0f m"), RedM), FLinearColor::White, X + W * 0.5f, Y - 29.f * FontU, Small, 1.15f * FontU);
		}
		const FVector2D Sign(X + 219.f * FontU, Y + 32.f * FontU);
		Canvas->K2_DrawPolygon(nullptr, Sign, FVector2D(27., 27.) * FontU, 40, FLinearColor(0.85f, 0.015f, 0.02f));
		Canvas->K2_DrawPolygon(nullptr, Sign, FVector2D(21., 21.) * FontU, 40, FLinearColor::White);
		DrawCentred(FString::FromInt(FMath::RoundToInt(Limit)), FLinearColor::Black, Sign.X, Sign.Y - 10.f * FontU, Small, 1.15f * FontU);
	}
	DrawText(FString::Printf(TEXT("%3.0f"), FMath::Abs(Bike->GetSpeedKmh())), MFOpenHud::Text, X + Pad, Y + 6.f * FontU, Big, 3.2f * FontU);
	DrawText(TEXT("km/h"), MFOpenHud::Dim, X + 190.f * FontU, Y + 60.f * FontU, Small, 1.2f * FontU);
	const FString Gear = Bike->GetSpeedKmh() < -0.5f ? TEXT("R") : FString::FromInt(Bike->GetGear());
	DrawText(Gear, MFOpenHud::Orange, X + W - 80.f * FontU, Y + 6.f * FontU, Big, 3.2f * FontU);

	const float BarX = X + Pad;
	const float BarW = W - Pad * 2.f;
	const float RevY = Y + 108.f * FontU;
	const float Rev = FMath::Clamp(Bike->GetRpmFraction(), 0.f, 1.1f);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.08f), BarX, RevY, BarW, 18.f * FontU);
	DrawRect(Rev >= 0.95f ? MFOpenHud::Red : MFOpenHud::Green, BarX, RevY, BarW * FMath::Min(Rev, 1.f), 18.f * FontU);

	const float NosY = RevY + 34.f * FontU;
	if (Bike->HasNitro())
	{
		DrawText(TEXT("NOS"), Bike->IsNitroActive() ? MFOpenHud::Nitro : MFOpenHud::Dim, BarX, NosY - 4.f * FontU, Small, 1.1f * FontU);
		const float TankX = BarX + 60.f * FontU;
		const float TankW = BarW - 60.f * FontU;
		DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.08f), TankX, NosY, TankW, 14.f * FontU);
		DrawRect(MFOpenHud::Nitro, TankX, NosY, TankW * Bike->GetNitroTank(), 14.f * FontU);
	}
	else
	{
		DrawText(TEXT("Pas de nitro (atelier)"), MFOpenHud::Dim, BarX, NosY - 4.f * FontU, Small, 1.f * FontU);
	}

	// Controls, bottom left.
	const float HelpY = SY - Margin - 208.f * FontU;
	const float HelpW = FMath::Min(1100.f*FontU,X-Margin-12.f);
	DrawRect(MFOpenHud::Panel, Margin, HelpY, HelpW, 208.f * FontU);
	const float HelpScale=FMath::Min(FontU,HelpW/1100.f);
	DrawText(TEXT("Z/W gaz · Q/D ou ←/→ tourner · S frein/recul · Ctrl/F avant · Espace arrière"),MFOpenHud::Text,Margin+12.f*FontU,HelpY+7.f*FontU,Small,HelpScale);
	DrawText(TEXT("PS4 : R2 gaz · stick tourner · L2 avant · Carré arrière · L1 recul"),MFOpenHud::Text,Margin+12.f*FontU,HelpY+31.f*FontU,Small,HelpScale);
	DrawText(TEXT("E/Croix : action · G : garage · M/Start : carte · R clavier / Triangle–Y manette : TP · H/Share : duels"),MFOpenHud::Dim,Margin+12.f*FontU,HelpY+55.f*FontU,Small,HelpScale);
	DrawText(TEXT("Wheeling : R2 + stick droit bas (Z/W + K) | Stoppie : L2 + stick droit haut (F + I)"),MFOpenHud::Nitro,Margin+12.f*FontU,HelpY+79.f*FontU,Small,HelpScale);
	DrawText(TEXT("En wheeling : R1 + droite = genou, gauche = highchair | En l'air : R1 + stick, relâcher avant le sol"),MFOpenHud::Nitro,Margin+12.f*FontU,HelpY+103.f*FontU,Small,HelpScale);
	DrawText(TEXT("L3 pieds | R3 mains | L3+R3 debout | T figures, U/O pieds/mains | Alt gauche + ←/→ : pistes radio"),MFOpenHud::Nitro,Margin+12.f*FontU,HelpY+127.f*FontU,Small,HelpScale);
	DrawText(Bike->GetRadioDisplayText(), MFOpenHud::Text, Margin+12.f*FontU, HelpY+151.f*FontU, Small, HelpScale);
	DrawText(TEXT("Radio manette en balade : ↑ activer/pause · ↑ maintenu 0,65 s station · ←/→ piste"),
		MFOpenHud::Dim, Margin+12.f*FontU, HelpY+175.f*FontU, Small, HelpScale);

	// Trick score, under the bike panel.
	const FMFTrickSystem& Tricks = Bike->GetTricks();
	const float ScoreY = Margin + 108.f * FontU;
	DrawRect(MFOpenHud::Panel, Margin, ScoreY, 460.f * FontU, 34.f * FontU);
	DrawText(FString::Printf(TEXT("FIGURES  %s pts   ·   meilleur combo %s"),
		*FMFTrickSystem::FormatPoints(Tricks.GetTotalScore()), *FMFTrickSystem::FormatPoints(Tricks.GetBestCombo())),
		MFOpenHud::Orange, Margin + 16.f * FontU, ScoreY + 6.f * FontU, Small, 1.f * FontU);
	DrawTricks(Bike, FontU, Big, Small);

	DrawMinimap(FontU, Small);
	DrawGrenobleRadar(*Bike, FontU, Small);
	DrawRace(FontU, Big, Small);
	DrawEcho(*Bike, FontU, Small);
	DrawTaxi(*Bike, FontU, Small);
	DrawPolice(*Bike, FontU, Small);
	if (Bike->IsTeleportMenuOpen())
	{
		DrawTeleportMenu(*Bike, FontU, Big, Small);
	}
	else if(AMFCityGarage* Workshop=MFOpenHud::Workshop(GetWorld(),false))
	{
		const float YG=SY*0.62f;
		DrawRect(MFOpenHud::Panel,SX*0.5f-350.f*FontU,YG,700.f*FontU,92.f*FontU);
		DrawCentred(Workshop->GetShopName(),Workshop->GetMarkerColor(),SX*0.5f,YG+10.f*FontU,Small,1.4f*FontU);
		if(Workshop->IsLocked())
		{
			DrawCentred(FString::Printf(TEXT("FERMÉE · ouvre avec %s"),*UMFGarageSubsystem::ConcessionRequirement(Workshop->ConcessionTier)),
				MFOpenHud::Red,SX*0.5f,YG+48.f*FontU,Small,1.05f*FontU);
		}
		else
		{
			DrawCentred(TEXT("ENTRÉE / CROIX pour entrer"),MFOpenHud::Text,SX*0.5f,YG+48.f*FontU,Small,1.3f*FontU);
		}
	}
	if (Garage) DrawNotices(*Garage, FontU, Big, Small);
}

void AMFOpenWorldHUD::DrawNotices(const UMFGarageSubsystem& Garage, float FontU, UFont* Big, UFont* Small)
{
	// Newest at the top; each one stays 5 s and fades over its last second. Between the trick
	// popups (above) and the shop and race prompts (below).
	constexpr double ShowS = 6.0;
	const double Now = FPlatformTime::Seconds();
	const float CX = Canvas->SizeX * 0.5f;
	const float W = 900.f * FontU;
	const float H = 78.f * FontU;
	float Y = Canvas->SizeY * 0.40f;
	// After a race the results panel holds that spot: go under it.
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->GetPhase() == EMFRacePhase::Finished)
	{
		Y = Canvas->SizeY * 0.34f + 262.f * FontU;
	}
	const TArray<FMFGarageNotice>& Notices = Garage.GetNotices();
	for (int32 Index = Notices.Num() - 1; Index >= 0; --Index)
	{
		const FMFGarageNotice& Notice = Notices[Index];
		const double Age = Now - Notice.TimeS;
		if (Age < 0.0 || Age > ShowS)
		{
			continue;
		}
		const float Alpha = FMath::Clamp(static_cast<float>(ShowS - Age), 0.f, 1.f);
		const float Slide = FMath::Clamp(1.f - static_cast<float>(Age) / 0.25f, 0.f, 1.f) * 30.f * FontU;
		DrawRect(FLinearColor(0.01f, 0.015f, 0.02f, 0.85f * Alpha), CX - W * 0.5f, Y - Slide, W, H);
		DrawRect(Notice.Color.CopyWithNewOpacity(Alpha), CX - W * 0.5f, Y - Slide, 8.f * FontU, H);
		DrawCentred(Notice.Title, Notice.Color.CopyWithNewOpacity(Alpha), CX, Y - Slide + 6.f * FontU, Big, 1.15f * FontU);
		DrawCentred(Notice.Detail, MFOpenHud::Text.CopyWithNewOpacity(Alpha), CX, Y - Slide + 46.f * FontU, Small, 0.95f * FontU);
		Y += H + 8.f * FontU;
	}
}

void AMFOpenWorldHUD::DrawTricks(const AMFOpenWorldBike* Bike, float FontU, UFont* Big, UFont* Small)
{
	const FMFTrickSystem& Tricks = Bike->GetTricks();
	const float SX = Canvas->SizeX;
	const float SY = Canvas->SizeY;
	const float CX = SX * 0.5f;
	const float Y = SY * 0.66f;

	// The trick in progress, or what the bike is doing.
	const EMFTrick Trick = Tricks.GetTrick();
	FString Title;
	FLinearColor Colour = MFOpenHud::Nitro;
	if (Bike->IsStuntRecovering())
	{
		Title = TEXT("REPRENDS L'ÉQUILIBRE");
		Colour = MFOpenHud::Red;
	}
	else if (Trick != EMFTrick::None)
	{
		Title = FMFTrickSystem::TrickName(Trick, Tricks.IsOnWheelie());
	}
	else if (Bike->IsAirborne() && Bike->GetAirTime() > 0.3f)
	{
		Title = FString::Printf(TEXT("EN L'AIR  %.1f s"), Bike->GetAirTime());
		Colour = MFOpenHud::Text;
	}
	else if (Bike->IsRearLocked())
	{
		Title = TEXT("DÉRAPAGE");
	}
	if (!Title.IsEmpty())
	{
		DrawCentred(Title, Colour, CX, Y, Big, 1.5f * FontU);
		if (Trick != EMFTrick::None)
		{
			DrawCentred(TEXT("+") + FMFTrickSystem::FormatPoints(FMath::RoundToInt64(Tricks.GetTrickPoints())),
				MFOpenHud::Text, CX, Y + 44.f * FontU, Small, 1.3f * FontU);
		}
	}
	if (Bike->GetWheelieDeg() > 8.f || Bike->GetStoppieDeg() > 8.f)
	{
		// Balance on one wheel: keep the marker in the green.
		const float Balance = FMath::Clamp(Bike->GetStuntBalance(), -1.f, 1.f);
		const float BX = CX - 100.f * FontU;
		const float BY = Y + 76.f * FontU;
		DrawRect(MFOpenHud::Panel, BX, BY, 200.f * FontU, 12.f * FontU);
		DrawRect(MFOpenHud::Green, BX + 70.f * FontU, BY, 60.f * FontU, 12.f * FontU);
		DrawRect(FMath::Abs(Balance) > 0.7f ? MFOpenHud::Red : FLinearColor::White, BX + (Balance + 1.f) * 96.f * FontU, BY - 2.f, 8.f * FontU, 16.f * FontU);
	}

	// Running combo, top centre: points x multiplier, the chain, the time left before it is banked.
	const TArray<FMFComboEntry>& Chain = Tricks.GetComboEntries();
	if (Chain.Num() > 0 || Tricks.GetPendingAirPoints() > 0.f)
	{
		const float CY = SY * 0.17f;
		DrawRect(MFOpenHud::Panel, CX - 340.f * FontU, CY, 680.f * FontU, 96.f * FontU);
		const int64 Points = FMath::RoundToInt64(Tricks.GetComboPoints() + Tricks.GetPendingAirPoints());
		DrawCentred(FString::Printf(TEXT("COMBO  %s  x%d"), *FMFTrickSystem::FormatPoints(Points), FMath::Max(1, Tricks.GetMultiplier())),
			MFOpenHud::Orange, CX, CY + 6.f * FontU, Big, 1.2f * FontU);
		FString Names;
		const int32 First = FMath::Max(0, Chain.Num() - 4);
		for (int32 Index = First; Index < Chain.Num(); ++Index)
		{
			Names += (Names.IsEmpty() ? FString() : FString(TEXT(" + "))) + FMFTrickSystem::TrickName(Chain[Index].Trick, Chain[Index].bOnWheelie);
		}
		if (First > 0)
		{
			Names = TEXT("... + ") + Names;
		}
		if (Tricks.GetPendingAirPoints() > 0.f)
		{
			Names += TEXT("  (à valider à la réception)");
		}
		DrawCentred(Names, MFOpenHud::Dim, CX, CY + 54.f * FontU, Small, 0.95f * FontU);
		if (Trick == EMFTrick::None && !Bike->IsAirborne() && Chain.Num() > 0)
		{
			const float Left = FMath::Clamp(Tricks.GetComboTimeLeft() / FMFTrickSystem::ComboWindowS, 0.f, 1.f);
			DrawRect(MFOpenHud::Orange, CX - 320.f * FontU, CY + 86.f * FontU, 640.f * FontU * Left, 5.f * FontU);
		}
	}

	// Banked or lost combo, rising and fading for a moment.
	const float Age = Tricks.GetLastEventAge();
	if (Age < FMFTrickSystem::EventShowS && !Tricks.GetLastEvent().IsEmpty())
	{
		FLinearColor EventColour = Tricks.LastEventWasBail() ? MFOpenHud::Red : MFOpenHud::Green;
		EventColour.A = FMath::Clamp(1.4f - Age / FMFTrickSystem::EventShowS, 0.f, 1.f);
		DrawCentred(Tricks.GetLastEvent(), EventColour, CX, SY * 0.31f - Age * 24.f * FontU, Big, 1.7f * FontU);
	}
}

void AMFOpenWorldHUD::DrawGarage(float FontU,UFont* Big,UFont* Small)
{
	const AMFCityGarage* Workshop=MFOpenHud::Workshop(GetWorld(),true);
	const UMFGarageSubsystem* Garage=GetGameInstance()?GetGameInstance()->GetSubsystem<UMFGarageSubsystem>():nullptr;
	const UMFBikeDefinition* Bike=Workshop?Workshop->GetBrowsedBike():nullptr;
	if(!Workshop || !Garage || !Bike) return;
	if(Workshop->ShopKind==EMFCityShopKind::Concession)
	{
		DrawConcession(*Workshop,*Garage,Big,Small);
		return;
	}
	if (Workshop->IsPilotPickerOpen())
	{
		DrawGaragePilotPicker(*Workshop, *Garage, Big, Small);
		return;
	}
	const bool Owned=Workshop->IsBrowsedOwned();
	const FMFBikeLoadout Loadout=Garage->GetBikeLoadout(Bike->BikeId);
	const float SX=Canvas->SizeX,SY=Canvas->SizeY;
	const float U=FMath::Min(SX/1600.f,SY/900.f);
	const float X=32.f*U,Y=110.f*U,W=720.f*U;
	const FLinearColor Opaque(0.018f,0.028f,0.035f,0.96f);
	DrawRect(Opaque,0,0,SX,84.f*U);
	DrawText(Workshop->GetShopName(),Workshop->GetMarkerColor(),32.f*U,12.f*U,Big,1.2f*U);
	if(Workshop->bPlacedInWorld && !Workshop->Address.IsEmpty())
	{
		DrawText(Workshop->Address,MFOpenHud::Dim,32.f*U,54.f*U,Small,0.82f*U);
	}
	DrawText(FString::Printf(TEXT("%s €"),*UMFGarageSubsystem::FormatThousands(Garage->GetMoney())),MFOpenHud::Text,SX-250.f*U,22.f*U,Big,1.3f*U);
	DrawRect(Opaque,X,Y,W,615.f*U);
	const TArray<UMFBikeDefinition*> Listed=Workshop->GetListedBikes();
	const int32 ListedIndex=Listed.IndexOfByKey(Bike);
	DrawText(AMFCityGarage::CategoryName(Bike->VehicleCategory)+(Workshop->IsBrandDealer()&&ListedIndex!=INDEX_NONE
		?FString::Printf(TEXT("  ·  %d / %d"),ListedIndex+1,Listed.Num()):FString()),MFOpenHud::Nitro,X+20.f*U,Y+14.f*U,Small,1.2f*U);
	DrawText(Bike->DisplayName.ToString(),MFOpenHud::Text,X+20.f*U,Y+48.f*U,Small,1.5f*U);
	DrawText(Owned?TEXT("DANS TA COLLECTION"):FString::Printf(TEXT("À ACHETER  ·  %s €%s"),*UMFGarageSubsystem::FormatThousands(Bike->Price),
		Bike->BrandPaint>0?*FString::Printf(TEXT("  ·  livrée %s"),*UMFGarageSubsystem::PaintName(Bike->BrandPaint).ToLower()):TEXT("")),
		Owned?MFOpenHud::Green:MFOpenHud::Orange,X+20.f*U,Y+78.f*U,Small,1.05f*U);
	DrawText(Workshop->IsBrandDealer()
		?FString::Printf(TEXT("Gauche/droite : la gamme %s   Tab ou L1/R1 : catégorie"),*AMFGrenobleMap::BrandLabel(Workshop->Brand.ToString()))
		:FString(TEXT("Gauche/droite : modèle   Tab ou L1/R1 : catégorie")),MFOpenHud::Dim,X+20.f*U,Y+108.f*U,Small,0.86f*U);
	// A brand dealer sells bikes: until the browsed model is yours, list its range (left/right moves through it).
	const bool bRangeList=Workshop->IsBrandDealer() && !Owned;
	for(int32 I=0;bRangeList && I<FMath::Min(Listed.Num(),7);++I)
	{
		const UMFBikeDefinition* Model=Listed[I];
		const float RowY=Y+(149.f+I*50.f)*U;
		if(Model==Bike) DrawRect(FLinearColor(0.03f,0.32f,0.36f,0.95f),X+12.f*U,RowY-5.f*U,W-24.f*U,49.f*U);
		DrawRect(Workshop->GetMarkerColor(),X+16.f*U,RowY,4.f*U,34.f*U);
		DrawText(Model->DisplayName.ToString(),MFOpenHud::Text,X+30.f*U,RowY,Small,1.05f*U);
		DrawText(AMFCityGarage::CategoryName(Model->VehicleCategory),MFOpenHud::Dim,X+30.f*U,RowY+23.f*U,Small,0.75f*U);
		const bool bHave=Garage->OwnsBike(Model->BikeId);
		DrawText(bHave?FString(TEXT("À TOI")):FString::Printf(TEXT("%s €"),*UMFGarageSubsystem::FormatThousands(Model->Price)),
			bHave?MFOpenHud::Green:(Model->Price>Garage->GetMoney()?MFOpenHud::Red:MFOpenHud::Nitro),X+540.f*U,RowY,Small,U);
	}
	for(int32 I=0;!bRangeList && I<static_cast<int32>(EMFPartCategory::Count);++I)
	{
		const EMFPartCategory Part=static_cast<EMFPartCategory>(I);
		const bool Selected=Part==Workshop->GetSelectedPart();
		const float RowY=Y+(149.f+I*50.f)*U;
		if(Selected) DrawRect(FLinearColor(0.03f,0.32f,0.36f,0.95f),X+12.f*U,RowY-5.f*U,W-24.f*U,49.f*U);
		const int32 Level=Loadout.GetLevel(Part);
		const EMFPartRarity Grade=Loadout.GetRarity(Part);
		const FLinearColor Rarity=UMFBikeDefinition::PartGradeColor(Level,Grade);
		DrawRect(Rarity,X+16.f*U,RowY,4.f*U,34.f*U);
		DrawText(AMFCityGarage::PartName(Part),MFOpenHud::Text,X+30.f*U,RowY,Small,1.05f*U);
		DrawText(UMFBikeDefinition::PartGradeText(Level,Grade),Rarity,X+282.f*U,RowY,Small,0.95f*U);
		const int32 Cost=UMFGarageSubsystem::UpgradeCost(*Bike,Loadout,Part);
		DrawText(Cost<0?TEXT("MAX"):FString::Printf(TEXT("%d €"),Cost),Cost>=0&&Cost>Garage->GetMoney()?MFOpenHud::Red:MFOpenHud::Nitro,X+572.f*U,RowY,Small,U);
		if(Selected && Cost>=0)
			DrawText(FString::Printf(TEXT("Suivant : %s  ·  même rareté, prix x%.1f"),*UMFBikeDefinition::PartGradeText(Level+1,Grade),
				UMFBikeDefinition::RarityPriceFactor(Grade)),UMFBikeDefinition::RarityColor(Grade),X+30.f*U,RowY+23.f*U,Small,0.75f*U);
	}
	DrawText(Owned?TEXT("Haut/bas : pièce · Entrée/Croix : améliorer · C/Triangle : peinture"):
		TEXT("ENTRÉE / CROIX : acheter cette moto et la sélectionner"),MFOpenHud::Text,X+20.f*U,Y+520.f*U,Small,0.84f*U);
	if (Workshop->CanPickPilot())
	{
		DrawText(FString::Printf(TEXT("PILOTE : %s    |    V / Carré : choisir"), *UMFGarageSubsystem::GetGaragePilotName(Garage->GetBikePilotId(Bike->BikeId))),
			MFOpenHud::Green,X+20.f*U,Y+547.f*U,Small,0.9f*U);
		DrawText(Workshop->GetMessage(),MFOpenHud::Nitro,X+20.f*U,Y+569.f*U,Small,0.73f*U);
	}
	else DrawText(Workshop->GetMessage(),MFOpenHud::Nitro,X+20.f*U,Y+555.f*U,Small,0.80f*U);
	// The five grades in their colours: rarer parts come from the concessions and from rewards.
	float GradeX=X+20.f*U;
	for(EMFPartRarity Grade:TEnumRange<EMFPartRarity>())
	{
		if(bRangeList) break;
		const FString Name=UMFBikeDefinition::RarityName(Grade);
		float TW=0.f,TH=0.f;
		GetTextSize(Name,TW,TH,Small,0.8f*U);
		DrawText(Name,UMFBikeDefinition::RarityColor(Grade),GradeX,Y+588.f*U,Small,0.8f*U);
		GradeX+=TW+14.f*U;
	}
	if(!bRangeList) DrawText(TEXT("· concessions et récompenses"),MFOpenHud::Dim,GradeX,Y+588.f*U,Small,0.8f*U);
	const FMFBikeStats Stats=Bike->ComputeStats(Loadout);
	const float RX=SX*0.53f,RY=SY-205.f*U,RW=SX-RX-32.f*U;
	DrawRect(Opaque,RX,RY,RW,130.f*U);
	DrawText(Owned?TEXT("TA CONFIGURATION"):TEXT("FICHE DU MODÈLE À ACHETER"),MFOpenHud::Nitro,RX+20.f*U,RY+10.f*U,Small,1.1f*U);
	DrawText(FString::Printf(TEXT("Couple %.1f Nm   ·   Masse %.0f kg"),Stats.PeakTorqueNm,Stats.MassKg),MFOpenHud::Text,RX+20.f*U,RY+40.f*U,Small,1.05f*U);
	DrawText(FString::Printf(TEXT("Adhérence %.2f   ·   %d rapports"),Stats.TireGrip,Stats.GearRatios.Num()),MFOpenHud::Text,RX+20.f*U,RY+69.f*U,Small,1.05f*U);
	DrawText(Stats.HasNitro()?TEXT("Kit nitro installé"):TEXT("Nitro : à installer"),MFOpenHud::Dim,RX+20.f*U,RY+98.f*U,Small,U);
	if(Owned)
	{
		DrawRect(Opaque,RX,RY-160.f*U,RW,72.f*U);
		DrawText(TEXT("DRESSING  ·  1–4 / L3 choisir  ·  P / R3 changer le style"),
			MFOpenHud::Text,RX+20.f*U,RY-153.f*U,Small,0.86f*U);
		const FMFRiderWardrobe Wardrobe=Garage->GetCurrentRiderWardrobe();
		for(int32 I=0;I<static_cast<int32>(EMFRiderWardrobeItem::Count);++I)
		{
			const EMFRiderWardrobeItem Item=static_cast<EMFRiderWardrobeItem>(I);
			const float PX=RX+(18.f+I*178.f)*U;
			const int32 Style=Wardrobe.GetStyle(Item);
			if(I==Workshop->GetSelectedWardrobeItem()) DrawRect(FLinearColor(0.12f,0.62f,0.65f,0.38f),PX-4.f*U,RY-130.f*U,166.f*U,38.f*U);
			DrawText(FString::Printf(TEXT("%d  %s"),I+1,*UMFGarageSubsystem::WardrobeItemName(Item)),
				I==Workshop->GetSelectedWardrobeItem()?MFOpenHud::Nitro:MFOpenHud::Dim,PX,RY-128.f*U,Small,0.68f*U);
			DrawRect(UMFGarageSubsystem::RiderStyleColor(Item,Style),PX,RY-108.f*U,18.f*U,13.f*U);
			DrawText(UMFGarageSubsystem::RiderStyleName(Item,Style),MFOpenHud::Text,PX+24.f*U,RY-111.f*U,Small,0.63f*U);
		}
		DrawRect(Opaque,RX,RY-80.f*U,RW,72.f*U);
		DrawText(FString::Printf(TEXT("Peinture : %s · C / Triangle"),*UMFGarageSubsystem::PaintName(Garage->GetPaintIndex(Bike->BikeId))),
			MFOpenHud::Text,RX+20.f*U,RY-73.f*U,Small,0.92f*U);
		for(int32 I=0;I<UMFGarageSubsystem::PaintCount;++I)
		{
			const float PX=RX+(20.f+I*43.f)*U;
			if(I==Garage->GetPaintIndex(Bike->BikeId)) DrawRect(FLinearColor::White,PX-3.f*U,RY-43.f*U,38.f*U,29.f*U);
			DrawRect(UMFGarageSubsystem::PaintColor(I),PX,RY-40.f*U,32.f*U,23.f*U);
		}
	}
	DrawRect(Opaque,0,SY-62.f*U,SX,62.f*U);
	DrawCentred(Owned?TEXT("G / Retour arrière / Rond / Options : sortir avec ce véhicule"):
		TEXT("Aperçu catalogue · G / Rond / Options : sortir avec ton véhicule possédé"),MFOpenHud::Text,SX*0.5f,SY-45.f*U,Small,1.05f*U);
}

void AMFOpenWorldHUD::DrawConcession(const AMFCityGarage& Shop, const UMFGarageSubsystem& Garage, UFont* Big, UFont* Small)
{
	const float SX=Canvas->SizeX,SY=Canvas->SizeY;
	const float U=FMath::Min(SX/1600.f,SY/900.f);
	const FLinearColor Opaque(0.018f,0.028f,0.035f,0.96f);
	const FLinearColor Accent=Shop.GetMarkerColor();
	const int32 Tier=Shop.ConcessionTier;
	const FMFConcessionInfo& Info=UMFGarageSubsystem::GetConcessionInfo(Tier);
	const UMFBikeDefinition* Bike=Garage.GetCurrentBike();
	const FMFBikeLoadout Loadout=Garage.GetCurrentLoadout();

	DrawRect(Opaque,0,0,SX,84.f*U);
	DrawText(Shop.GetShopName(),Accent,32.f*U,16.f*U,Big,1.2f*U);
	DrawText(FString::Printf(TEXT("%s €"),*UMFGarageSubsystem::FormatThousands(Garage.GetMoney())),MFOpenHud::Text,SX-240.f*U,22.f*U,Big,1.3f*U);

	const float X=32.f*U,Y=110.f*U,W=760.f*U,H=615.f*U;
	DrawRect(Opaque,X,Y,W,H);
	DrawRect(Accent,X,Y,5.f*U,H);
	DrawText(FString::Printf(TEXT("CONCESSION  ·  pièces %s et %s  ·  Lv%d à Lv%d"),*UMFBikeDefinition::RarityName(Info.MinRarity),
		*UMFBikeDefinition::RarityName(Info.MaxRarity),Info.MinLevel,Info.MaxLevel),Accent,X+22.f*U,Y+14.f*U,Small,1.05f*U);
	DrawText(Bike?FString::Printf(TEXT("Pour ta moto : %s"),*Bike->DisplayName.ToString()):FString(),MFOpenHud::Text,X+22.f*U,Y+44.f*U,Small,1.15f*U);

	if(Shop.IsLocked())
	{
		// What it takes to open, with both roads to it.
		DrawText(TEXT("FERMÉE"),MFOpenHud::Red,X+22.f*U,Y+100.f*U,Big,2.2f*U);
		DrawText(FString::Printf(TEXT("Ouvre avec %s"),*UMFGarageSubsystem::ConcessionRequirement(Tier)),MFOpenHud::Text,X+22.f*U,Y+190.f*U,Small,1.1f*U);
		const float BarW=W-44.f*U;
		const auto Bar=[&](float BarY,const FString& Label,float Share,const FLinearColor& Fill)
		{
			DrawText(Label,MFOpenHud::Dim,X+22.f*U,BarY,Small,0.95f*U);
			DrawRect(FLinearColor(1.f,1.f,1.f,0.08f),X+22.f*U,BarY+28.f*U,BarW,14.f*U);
			DrawRect(Fill,X+22.f*U,BarY+28.f*U,BarW*FMath::Clamp(Share,0.f,1.f),14.f*U);
		};
		Bar(Y+240.f*U,FString::Printf(TEXT("Victoires en course  %d / %d"),FMath::Min(Garage.GetTotalWins(),Info.WinsNeeded),Info.WinsNeeded),
			static_cast<float>(Garage.GetTotalWins())/FMath::Max(1,Info.WinsNeeded),MFOpenHud::Green);
		Bar(Y+310.f*U,FString::Printf(TEXT("Points de figures  %s / %s"),*UMFGarageSubsystem::FormatThousands(FMath::Min(Garage.GetTrickPoints(),Info.PointsNeeded)),
			*UMFGarageSubsystem::FormatThousands(Info.PointsNeeded)),
			static_cast<float>(static_cast<double>(Garage.GetTrickPoints())/FMath::Max<int64>(1,Info.PointsNeeded)),MFOpenHud::Orange);
		DrawText(TEXT("La première condition remplie ouvre la porte."),MFOpenHud::Text,X+22.f*U,Y+390.f*U,Small,0.95f*U);
		DrawText(TEXT("Courses en ville ou sur la piste de drag, combos encaissés partout."),MFOpenHud::Dim,X+22.f*U,Y+420.f*U,Small,0.9f*U);
		DrawText(FString::Printf(TEXT("Ton meilleur combo : %s pts"),*UMFGarageSubsystem::FormatThousands(Garage.GetBestCombo())),
			MFOpenHud::Dim,X+22.f*U,Y+450.f*U,Small,0.9f*U);
	}
	else
	{
		const TArray<FMFPartOffer> Stock=Garage.GetConcessionStock(Tier);
		for(int32 Slot=0;Slot<Stock.Num();++Slot)
		{
			const FMFPartOffer& Offer=Stock[Slot];
			const bool bSelected=Slot==Shop.GetSelectedSlot();
			const float RowY=Y+(88.f+Slot*98.f)*U;
			if(bSelected) DrawRect(FLinearColor(Accent.R*0.22f,Accent.G*0.22f,Accent.B*0.22f,0.95f),X+12.f*U,RowY-8.f*U,W-24.f*U,88.f*U);
			const FLinearColor Grade=UMFBikeDefinition::RarityColor(Offer.Rarity);
			DrawRect(Grade,X+18.f*U,RowY-2.f*U,7.f*U,74.f*U);
			DrawText(UMFBikeDefinition::PartName(Offer.Category),MFOpenHud::Text,X+38.f*U,RowY,Small,1.2f*U);
			DrawText(UMFBikeDefinition::PartGradeText(Offer.Level,Offer.Rarity),Grade,X+300.f*U,RowY,Small,1.2f*U);
			DrawText(FString::Printf(TEXT("%s €"),*UMFGarageSubsystem::FormatThousands(Offer.Price)),
				Garage.GetMoney()>=Offer.Price?MFOpenHud::Nitro:MFOpenHud::Red,X+600.f*U,RowY,Small,1.1f*U);
			const int32 Level=Loadout.GetLevel(Offer.Category);
			const EMFPartRarity Rarity=Loadout.GetRarity(Offer.Category);
			DrawText(FString::Printf(TEXT("Sur ta moto : %s"),*UMFBikeDefinition::PartGradeText(Level,Rarity)),
				UMFBikeDefinition::PartGradeColor(Level,Rarity),X+38.f*U,RowY+38.f*U,Small,0.9f*U);
			const float Gain=UMFBikeDefinition::PartPower(Offer.Level,Offer.Rarity)/FMath::Max(0.5f,UMFBikeDefinition::PartPower(Level,Rarity));
			DrawText(Garage.IsBetterThanInstalled(Offer)
				?(Level>0?FString::Printf(TEXT("mieux  ·  x%.1f d'effet"),Gain):FString(TEXT("mieux  ·  ta moto est de série ici")))
				:FString(TEXT("pas mieux que la tienne")),
				Garage.IsBetterThanInstalled(Offer)?MFOpenHud::Green:MFOpenHud::Dim,X+300.f*U,RowY+38.f*U,Small,0.9f*U);
		}

		// Right: what the part under the cursor changes on the bike.
		if(Bike && Stock.IsValidIndex(Shop.GetSelectedSlot()))
		{
			const FMFPartOffer& Offer=Stock[Shop.GetSelectedSlot()];
			const FString Key=FString::Printf(TEXT("%s/%d/%d/%d/%d"),*Bike->BikeId.ToString(),Garage.GetLoadoutSerial(),
				static_cast<int32>(Offer.Category),Offer.Level,static_cast<int32>(Offer.Rarity));
			if(Key!=ConcessionPreviewKey)
			{
				FMFBikeLoadout With=Loadout;
				With.Levels.FindOrAdd(Offer.Category)=Offer.Level;
				With.Rarities.FindOrAdd(Offer.Category)=Offer.Rarity;
				ConcessionNow=Bike->ComputeStats(Loadout);
				ConcessionAfter=Bike->ComputeStats(With);
				ConcessionPreviewKey=Key;
			}
			const float RX=SX*0.53f,RY=SY-262.f*U,RW=SX-RX-32.f*U;
			DrawRect(Opaque,RX,RY,RW,186.f*U);
			DrawRect(UMFBikeDefinition::RarityColor(Offer.Rarity),RX,RY,RW,4.f*U);
			DrawText(FString::Printf(TEXT("Avec : %s %s"),*UMFBikeDefinition::PartName(Offer.Category),
				*UMFBikeDefinition::PartGradeText(Offer.Level,Offer.Rarity)),UMFBikeDefinition::RarityColor(Offer.Rarity),
				RX+20.f*U,RY+12.f*U,Small,1.05f*U);
			const auto Number=[](float Value,int32 Decimals)
			{
				return Decimals<=0?FString::Printf(TEXT("%.0f"),Value):Decimals==1?FString::Printf(TEXT("%.1f"),Value):FString::Printf(TEXT("%.2f"),Value);
			};
			const auto Line=[&](float LineY,const FString& Label,float Before,float After,int32 Decimals,bool bLowerIsBetter)
			{
				const float Delta=After-Before;
				const bool bBetter=bLowerIsBetter?Delta<-1e-3f:Delta>1e-3f;
				const bool bWorse=bLowerIsBetter?Delta>1e-3f:Delta<-1e-3f;
				DrawText(Label,MFOpenHud::Dim,RX+20.f*U,LineY,Small,0.95f*U);
				DrawText(Number(Before,Decimals),MFOpenHud::Text,RX+230.f*U,LineY,Small,0.95f*U);
				DrawText(Number(After,Decimals),bBetter?MFOpenHud::Green:bWorse?MFOpenHud::Red:MFOpenHud::Text,RX+400.f*U,LineY,Small,0.95f*U);
			};
			Line(RY+48.f*U,TEXT("Couple (Nm)"),ConcessionNow.PeakTorqueNm,ConcessionAfter.PeakTorqueNm,1,false);
			Line(RY+76.f*U,TEXT("Régime max"),ConcessionNow.RedlineRpm,ConcessionAfter.RedlineRpm,0,false);
			Line(RY+104.f*U,TEXT("Masse (kg)"),ConcessionNow.MassKg,ConcessionAfter.MassKg,1,true);
			Line(RY+132.f*U,TEXT("Adhérence"),ConcessionNow.TireGrip,ConcessionAfter.TireGrip,2,false);
			Line(RY+160.f*U,TEXT("Nitro (s)"),ConcessionNow.NitroDurationS,ConcessionAfter.NitroDurationS,1,false);
		}
	}

	DrawText(Shop.GetMessage(),MFOpenHud::Nitro,X+22.f*U,Y+H-60.f*U,Small,0.8f*U);
	DrawText(FString::Printf(TEXT("Figures : %s pts au total  ·  pièces gagnées : %d"),*UMFGarageSubsystem::FormatThousands(Garage.GetTrickPoints()),
		Garage.GetPartsWon()),MFOpenHud::Dim,X+22.f*U,Y+H-32.f*U,Small,0.8f*U);
	DrawRect(Opaque,0,SY-62.f*U,SX,62.f*U);
	DrawCentred(Shop.IsLocked()?TEXT("G / Retour arrière / Rond / Options : sortir"):
		TEXT("Haut/bas : pièce  ·  Entrée/Croix : acheter et monter  ·  G / Rond / Options : sortir"),
		MFOpenHud::Text,SX*0.5f,SY-45.f*U,Small,1.05f*U);
}

void AMFOpenWorldHUD::DrawMinimap(float FontU, UFont* Small)
{
	const AMFCityGenerator* City = TActorIterator<AMFCityGenerator>(GetWorld()) ? *TActorIterator<AMFCityGenerator>(GetWorld()) : nullptr;
	const AMFRaceDirector* Director = TActorIterator<AMFRaceDirector>(GetWorld()) ? *TActorIterator<AMFRaceDirector>(GetWorld()) : nullptr;
	const APlayerController* PC = GetOwningPlayerController();
	const APawn* Bike = PC ? PC->GetPawn() : nullptr;
	if (!City || !Director || !Bike)
	{
		return;
	}

	// North-up map of the whole playable area, top right: +X to the right, +Y down, like the grid itself.
	const float Pitch = City->BlockSizeM + City->RoadWidthM;
	const float SpanX = City->BlocksX * Pitch;
	const float SpanY = City->BlocksY * Pitch;
	const FBox2D World = City->GetWorldBoundsM();
	const FVector2D WorldSize = World.GetSize();
	const float Size = 340.f * FontU;
	const float Margin = 30.f * FMath::Min(Canvas->SizeX / 1920.f, Canvas->SizeY / 1080.f);
	const float Pad = 14.f * FontU;
	const float X0 = Canvas->SizeX - Size - Margin;
	const float Y0 = Margin;
	const float Scale = (Size - 2.f * Pad) / FMath::Max(WorldSize.X, WorldSize.Y);
	const auto ToMap = [&](const FVector2D& M)
	{
		return FVector2D(X0 + Pad + (M.X - World.Min.X) * Scale, Y0 + Pad + (M.Y - World.Min.Y) * Scale);
	};

	DrawRect(MFOpenHud::Panel, X0, Y0, Size, Size);
	// Outskirts: hills, stunt park, beach and sea, then the ring road.
	TArray<FBox2D> Zones;
	TArray<FLinearColor> ZoneColours;
	City->GetMapZones(Zones, ZoneColours);
	for (int32 Index = 0; Index < Zones.Num(); ++Index)
	{
		const FVector2D A = ToMap(Zones[Index].Min);
		const FVector2D B = ToMap(Zones[Index].Max);
		DrawRect(ZoneColours[Index], A.X, A.Y, B.X - A.X, B.Y - A.Y);
	}
	TArray<FVector2D> RingRoad;
	City->GetRingRoadM(RingRoad);
	const FLinearColor Highway(0.62f, 0.6f, 0.52f, 0.95f);
	for (int32 Index = 0; Index < RingRoad.Num(); ++Index)
	{
		const FVector2D A = ToMap(RingRoad[Index]);
		const FVector2D B = ToMap(RingRoad[(Index + 1) % RingRoad.Num()]);
		DrawLine(A.X, A.Y, B.X, B.Y, Highway, FMath::Max(City->RingRoadWidthM * Scale, 2.f));
	}
	TArray<FVector2D> Track;
	City->GetDirtTrackM(Track);
	for (int32 Index = 0; Index < Track.Num(); Index += 2)
	{
		const FVector2D A = ToMap(Track[Index]);
		const FVector2D B = ToMap(Track[(Index + 2) % Track.Num()]);
		DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor(0.45f, 0.28f, 0.12f, 0.95f), 2.f);
	}
	const FLinearColor Road(0.42f, 0.44f, 0.47f, 0.95f);
	const float RoadPx = FMath::Max(City->RoadWidthM * Scale, 2.f);
	for (int32 i = 0; i <= City->BlocksX; ++i)
	{
		const FVector2D A = ToMap(FVector2D(i * Pitch, 0.f));
		const FVector2D B = ToMap(FVector2D(i * Pitch, SpanY));
		DrawLine(A.X, A.Y, B.X, B.Y, Road, RoadPx);
	}
	for (int32 j = 0; j <= City->BlocksY; ++j)
	{
		const FVector2D A = ToMap(FVector2D(0.f, j * Pitch));
		const FVector2D B = ToMap(FVector2D(SpanX, j * Pitch));
		DrawLine(A.X, A.Y, B.X, B.Y, Road, RoadPx);
	}

	TArray<FVector2D> Route;
	FVector2D Next;
	FVector2D Rival;
	if (Director->GetRaceMap(Route, Next, Rival))
	{
		// Racing: the route, the next checkpoint and the rival.
		for (int32 i = 1; i < Route.Num(); ++i)
		{
			const FVector2D A = ToMap(Route[i - 1]);
			const FVector2D B = ToMap(Route[i]);
			DrawLine(A.X, A.Y, B.X, B.Y, MFOpenHud::Nitro, 3.f * FontU);
		}
		const FVector2D N = ToMap(Next);
		const float Ring = 7.f * FontU;
		DrawRect(FLinearColor::White, N.X - Ring, N.Y - Ring, Ring * 2.f, Ring * 2.f);
		DrawRect(MFOpenHud::Nitro, N.X - Ring + 2.f, N.Y - Ring + 2.f, Ring * 2.f - 4.f, Ring * 2.f - 4.f);
		const FVector2D R = ToMap(Rival);
		DrawRect(MFOpenHud::Red, R.X - 5.f * FontU, R.Y - 5.f * FontU, 10.f * FontU, 10.f * FontU);
	}
	else
	{
		// Riding around: the meeting points, in their event colours.
		for (const FMFRaceEventDef& Event : Director->GetEvents())
		{
			const FLinearColor Color = Event.Kind == EMFRaceKind::Drag ? MFOpenHud::Orange
				: Event.Kind == EMFRaceKind::Circuit ? MFOpenHud::Green : MFOpenHud::Nitro;
			const FVector2D P = ToMap(Event.PointsM[0]);
			const float Dot = 8.f * FontU;
			DrawRect(FLinearColor::Black, P.X - Dot - 1.f, P.Y - Dot - 1.f, Dot * 2.f + 2.f, Dot * 2.f + 2.f);
			DrawRect(Color, P.X - Dot, P.Y - Dot, Dot * 2.f, Dot * 2.f);
		}
	}

	for(TActorIterator<AMFCityGarage> Workshop(GetWorld());Workshop;++Workshop)
	{
		const FVector2D G=ToMap(Director->ToCityM(Workshop->GetEntranceTransform().GetLocation()));
		DrawRect(FLinearColor::Black,G.X-7.f*FontU,G.Y-7.f*FontU,14.f*FontU,14.f*FontU);
		// Concessions still closed show grey with a padlock-like dash.
		const bool bLocked=Workshop->IsLocked();
		DrawRect(bLocked?MFOpenHud::Dim*0.6f:Workshop->GetMarkerColor(),G.X-5.f*FontU,G.Y-5.f*FontU,10.f*FontU,10.f*FontU);
		const FString Label=Workshop->ShopKind==EMFCityShopKind::PartsShop?FString(TEXT("P")):
			Workshop->ShopKind==EMFCityShopKind::Dealer?FString(TEXT("M")):
			Workshop->ShopKind==EMFCityShopKind::Concession?FString::Printf(TEXT("C%d%s"),Workshop->ConcessionTier,bLocked?TEXT("-"):TEXT("")):
			FString(TEXT("G"));
		DrawText(Label,bLocked?MFOpenHud::Dim:FLinearColor::White,G.X+7.f*FontU,G.Y-10.f*FontU,Small,0.88f*FontU);
	}
	DrawText(TEXT("G garage · P pièces · M motos · C concessions"),MFOpenHud::Nitro,X0+Pad,Y0+Size+4.f*FontU,Small,0.84f*FontU);
	DrawText(FString::Printf(TEXT("%d rendez-vous · drag / sprint / circuit"),Director->GetEventCount()),MFOpenHud::Dim,
		X0+Pad,Y0+Size+23.f*FontU,Small,0.76f*FontU);
	if (const AMFOpenWorldGameMode* Mode = GetWorld()->GetAuthGameMode<AMFOpenWorldGameMode>())
	{
		if (const FVector* Target = Mode->GetEchoMission().GetTarget())
		{
			const FVector2D T = ToMap(Director->ToCityM(*Target));
			const float R = 8.f * FontU;
			const FLinearColor Pink(0.96f, 0.34f, 0.69f);
			DrawLine(T.X, T.Y - R, T.X + R, T.Y, Pink, 2.f * FontU);
			DrawLine(T.X + R, T.Y, T.X, T.Y + R, Pink, 2.f * FontU);
			DrawLine(T.X, T.Y + R, T.X - R, T.Y, Pink, 2.f * FontU);
			DrawLine(T.X - R, T.Y, T.X, T.Y - R, Pink, 2.f * FontU);
		}
	}
	// The rider: an arrow pointing where the bike faces.
	const FVector2D B = ToMap(Director->ToCityM(Bike->GetActorLocation()));
	const float Yaw = FMath::DegreesToRadians(Bike->GetActorRotation().Yaw - City->GetActorRotation().Yaw);
	const FVector2D F(FMath::Cos(Yaw), FMath::Sin(Yaw));
	const FVector2D Side(-F.Y, F.X);
	const float L = 11.f * FontU;
	const FVector2D Tip = B + F * L;
	const FVector2D Left = B - F * L * 0.7f - Side * L * 0.65f;
	const FVector2D Right = B - F * L * 0.7f + Side * L * 0.65f;
	const float Thick = 3.f * FontU;
	DrawLine(Tip.X, Tip.Y, Left.X, Left.Y, MFOpenHud::Orange, Thick);
	DrawLine(Tip.X, Tip.Y, Right.X, Right.Y, MFOpenHud::Orange, Thick);
	DrawLine(Left.X, Left.Y, B.X - F.X * L * 0.3f, B.Y - F.Y * L * 0.3f, MFOpenHud::Orange, Thick);
	DrawLine(Right.X, Right.Y, B.X - F.X * L * 0.3f, B.Y - F.Y * L * 0.3f, MFOpenHud::Orange, Thick);
	DrawText(TEXT("N"), MFOpenHud::Dim, X0 + Size * 0.5f - 5.f * FontU, Y0 + 1.f, Small, 0.9f * FontU);
}

FString AMFOpenWorldHUD::FormatTime(float Seconds)
{
	if (Seconds < 0.f)
	{
		return TEXT("--");
	}
	const int32 Minutes = FMath::FloorToInt(Seconds / 60.f);
	const float Rest = Seconds - Minutes * 60.f;
	return FString::Printf(TEXT("%d:%05.2f"), Minutes, Rest).Replace(TEXT("."), TEXT(","));
}

void AMFOpenWorldHUD::DrawCentred(const FString& Text, const FLinearColor& Color, float CentreX, float Y, UFont* Font, float Scale)
{
	float W = 0.f;
	float H = 0.f;
	GetTextSize(Text, W, H, Font, Scale);
	DrawText(Text, Color, CentreX - W * 0.5f, Y, Font, Scale);
}

void AMFOpenWorldHUD::DrawRace(float FontU, UFont* Big, UFont* Small)
{
	const AMFRaceDirector* Director = TActorIterator<AMFRaceDirector>(GetWorld()) ? *TActorIterator<AMFRaceDirector>(GetWorld()) : nullptr;
	if (!Director)
	{
		return;
	}
	FMFRaceHudInfo Info;
	Director->FillHud(Info);
	const float SX = Canvas->SizeX;
	const float SY = Canvas->SizeY;
	const float CX = SX * 0.5f;

	if (Info.Phase == EMFRacePhase::Idle)
	{
		if (!Info.bPromptVisible)
		{
			// Grenoble: a city rider in reach offers a duel.
			TActorIterator<AMFStreetRacers> Racers(GetWorld());
			FMFStreetRacerView Rider;
			if (Racers && Racers->GetRacerView(Racers->GetPromptIndex(), Rider))
			{
				const float W = 820.f * FontU;
				const float H = 118.f * FontU;
				const float Y = SY * 0.62f;
				DrawRect(MFOpenHud::Panel, CX - W * 0.5f, Y, W, H);
				DrawRect(AMFGrenobleMap::BrandColor(Rider.Brand), CX - W * 0.5f, Y, W, 3.f * FontU);
				DrawCentred(FString::Printf(TEXT("DUEL DE RUE  ·  %s  ·  %s"), *Rider.Name, *AMFGrenobleMap::BrandLabel(Rider.Brand)),
					MFOpenHud::Orange, CX, Y + 10.f * FontU, Small, 1.5f * FontU);
				FString Detail = FString::Printf(TEXT("%s  ·  1,8 km d'ici  ·  victoire +%d €"), *Rider.LoopName, Rider.WinReward);
				if (Rider.Wins > 0)
				{
					Detail += FString::Printf(TEXT("  ·  déjà battu %d fois"), Rider.Wins);
				}
				DrawCentred(Detail, MFOpenHud::Dim, CX, Y + 46.f * FontU, Small, 1.1f * FontU);
				DrawCentred(TEXT("CROIX / A / E / ENTRÉE   ·   Lancer le duel     |     H / Share   ·   Désactiver"), MFOpenHud::Text, CX, Y + 76.f * FontU, Small, 1.2f * FontU);
			}
			return;
		}
		// The meeting point in reach: what it is and how to start it.
		const float W = 760.f * FontU;
		const float H = 118.f * FontU;
		const float Y = SY * 0.62f;
		DrawRect(MFOpenHud::Panel, CX - W * 0.5f, Y, W, H);
		DrawCentred(FString::Printf(TEXT("%s  ·  %s"), *Info.PromptKind, *Info.PromptName), MFOpenHud::Orange, CX, Y + 10.f * FontU, Small, 1.6f * FontU);
		const FString Detail = Info.PromptBestS > 0.f
			? FString::Printf(TEXT("%.0f m  ·  record %s"), Info.PromptLengthM, *FormatTime(Info.PromptBestS))
			: FString::Printf(TEXT("%.0f m  ·  %s  ·  victoire +%d €"), Info.PromptLengthM,*Info.Difficulty,Info.PromptReward);
		DrawCentred(Detail, MFOpenHud::Dim, CX, Y + 46.f * FontU, Small, 1.2f * FontU);
		DrawCentred(TEXT("ENTRÉE / CROIX pour lancer la course"), MFOpenHud::Text, CX, Y + 76.f * FontU, Small, 1.3f * FontU);
		return;
	}

	// Event name, top centre.
	const float TopW = 640.f * FontU;
	const float TopY = 24.f * FontU;
	DrawRect(MFOpenHud::Panel, CX - TopW * 0.5f, TopY, TopW, 118.f * FontU);
	DrawCentred(FString::Printf(TEXT("%s  ·  %s"), *Info.Kind, *Info.Name), MFOpenHud::Orange, CX, TopY + 8.f * FontU, Small, 1.3f * FontU);
	DrawCentred(FormatTime(Info.ElapsedS), MFOpenHud::Text, CX, TopY + 34.f * FontU, Big, 2.2f * FontU);

	if (Info.Phase == EMFRacePhase::Countdown)
	{
		const int32 Count = FMath::CeilToInt(Info.CountdownS);
		DrawCentred(Count > 0 ? FString::FromInt(Count) : TEXT("GO"), Count > 0 ? MFOpenHud::Orange : MFOpenHud::Green,
			CX, SY * 0.32f, Big, 7.f * FontU);
		return;
	}

	if (Info.Phase == EMFRacePhase::Racing)
	{
		if (Info.ElapsedS < 1.f)
		{
			DrawCentred(TEXT("GO"), MFOpenHud::Green, CX, SY * 0.32f, Big, 7.f * FontU);
		}
		// Position, checkpoint and lap under the clock.
		const FString Position = Info.Position == 1 ? TEXT("1er") : TEXT("2e");
		FString Line = FString::Printf(TEXT("%s   ·   point %d/%d"), *Position, Info.Checkpoint, Info.Checkpoints);
		if (Info.Laps > 1)
		{
			Line += FString::Printf(TEXT("   ·   tour %d/%d"), Info.Lap, Info.Laps);
		}
		DrawCentred(Line, Info.Position == 1 ? MFOpenHud::Green : MFOpenHud::Red, CX, TopY + 90.f * FontU, Small, 1.15f * FontU);

		if (Info.bCanRestart)
		{
			DrawCentred(Info.bCanRecover ? TEXT("R / TRIANGLE : se replacer a l'arret    |    F5 / BAS : recommencer")
				: TEXT("F5 / BAS : recommencer"), MFOpenHud::Dim, CX, TopY + 126.f * FontU, Small, 0.9f * FontU);
		}

		// Arrow towards the next checkpoint, with the distance.
		const float AX = CX;
		const float AY = TopY + 118.f * FontU + 60.f * FontU;
		const float R = 34.f * FontU;
		const float A = FMath::DegreesToRadians(Info.BearingDeg);
		const FVector2D Tip(AX + R * FMath::Sin(A), AY - R * FMath::Cos(A));
		const FVector2D Tail(AX - R * 0.6f * FMath::Sin(A), AY + R * 0.6f * FMath::Cos(A));
		const float Wing = FMath::DegreesToRadians(150.f);
		const FVector2D Left(Tip.X + R * 0.7f * FMath::Sin(A - Wing), Tip.Y - R * 0.7f * FMath::Cos(A - Wing));
		const FVector2D Right(Tip.X + R * 0.7f * FMath::Sin(A + Wing), Tip.Y - R * 0.7f * FMath::Cos(A + Wing));
		const float Thick = 5.f * FontU;
		DrawLine(Tail.X, Tail.Y, Tip.X, Tip.Y, MFOpenHud::Nitro, Thick);
		DrawLine(Tip.X, Tip.Y, Left.X, Left.Y, MFOpenHud::Nitro, Thick);
		DrawLine(Tip.X, Tip.Y, Right.X, Right.Y, MFOpenHud::Nitro, Thick);
		DrawCentred(MFOpenHud::Metres(Info.DistanceToNextM), MFOpenHud::Text, AX, AY + R + 8.f * FontU, Small, 1.1f * FontU);
		if (!Info.NextStreet.IsEmpty())
		{
			// Real streets: the one the next checkpoint stands in.
			DrawCentred(Info.bMissedCheckpoint ? FString(TEXT("POINT MANQUE : ")) + Info.NextStreet : Info.NextStreet,
				Info.bMissedCheckpoint ? MFOpenHud::Red : MFOpenHud::Nitro, AX, AY + R + 34.f * FontU, Small, 1.05f * FontU);
		}
		return;
	}

	// Results.
	const float W = 720.f * FontU;
	const float H = 248.f * FontU;
	const float Y = SY * 0.34f;
	DrawRect(MFOpenHud::Panel, CX - W * 0.5f, Y, W, H);
	DrawCentred(Info.bWon ? TEXT("VICTOIRE !") : TEXT("2e place"), Info.bWon ? MFOpenHud::Green : MFOpenHud::Red, CX, Y + 12.f * FontU, Big, 3.f * FontU);
	DrawCentred(FString::Printf(TEXT("Ton temps %s   ·   %s %s"), *FormatTime(Info.ElapsedS), Info.bDuel ? *Info.RivalName : TEXT("rival"),
		Info.RivalTimeS > 0.f ? *FormatTime(Info.RivalTimeS) : TEXT("pas arrivé")), MFOpenHud::Text, CX, Y + 96.f * FontU, Small, 1.3f * FontU);
	if (Info.bDuel)
	{
		DrawCentred(Info.bWon ? FString::Printf(TEXT("%s ira un peu plus vite au prochain duel"), *Info.RivalName)
			: FString::Printf(TEXT("Retrouve %s dans les rues pour la revanche"), *Info.RivalName),
			MFOpenHud::Dim, CX, Y + 132.f * FontU, Small, 1.2f * FontU);
	}
	else
	{
		DrawCentred(Info.bNewBest ? TEXT("Nouveau record !") : FString::Printf(TEXT("Record %s"), *FormatTime(Info.BestS)),
			Info.bNewBest ? MFOpenHud::Orange : MFOpenHud::Dim, CX, Y + 132.f * FontU, Small, 1.2f * FontU);
	}
	DrawCentred(FString::Printf(TEXT("+%d € · %s"), Info.MoneyEarned, Info.bDuel ? TEXT("duel de rue sauvegardé") : TEXT("récompense et record sauvegardés")),
		MFOpenHud::Green, CX, Y + 168.f * FontU, Small, 1.15f * FontU);
	DrawCentred(TEXT("ENTRÉE / CROIX pour continuer"), MFOpenHud::Dim, CX, Y + 207.f * FontU, Small, 1.1f * FontU);
}


void AMFOpenWorldHUD::DrawEcho(const AMFOpenWorldBike& Bike, float FontU, UFont* Small)
{
	const AMFOpenWorldGameMode* Mode = GetWorld()->GetAuthGameMode<AMFOpenWorldGameMode>();
	if (!Mode) return;
	const FMFEchoMission& Mission = Mode->GetEchoMission();
	if (!Mission.IsStarted()) return;

	static const TCHAR* Names[] = {
		TEXT("Garage 38 : répondre à Vivy"), TEXT("Relais 1 : récupérer le fragment"),
		TEXT("Relais 2 : capter la réponse"), TEXT("Retour au Garage 38") };
	static const TCHAR* Lines[] = {
		TEXT("VIVY : « Jeff Rei ? Quelqu'un rêve encore derrière le brouillage. »"),
		TEXT("VIVY : « Le premier signal vient de l'avenue. Suis mon repère. »"),
		TEXT("VIVY : « Ce n'est pas un SOS. C'est quelqu'un qui nous répond. »"),
		TEXT("VIVY : « Ramène l'écho au garage. Ne le laisse pas s'éteindre. »") };

	const FLinearColor Signal(0.96f, 0.34f, 0.69f);
	const float CX = Canvas->SizeX * 0.5f;
	const float U = FMath::Min(FontU, Canvas->SizeX / 950.f);
	const float W = FMath::Min(660.f * U, Canvas->SizeX - 36.f);
	const float Y = 163.f * U;
	const float X = CX - W * 0.5f;
	DrawRect(FLinearColor(0.025f, 0.014f, 0.042f, 0.91f), X, Y, W, 122.f * U);
	DrawRect(Signal, X, Y, W, 3.f * U);
	if (Mission.IsComplete())
	{
		DrawCentred(TEXT("NOSSEN  /  L'ÉCHO DU GARAGE 38"), Signal, CX, Y + 10.f * U, Small, 1.12f * U);
		DrawCentred(TEXT("4/4  ·  Mission terminée"), MFOpenHud::Text, CX, Y + 38.f * U, Small, 1.12f * U);
		DrawCentred(TEXT("VIVY : « La ville rêve encore. Laisse la radio allumée. »"), MFOpenHud::Text,
			CX, Y + 68.f * U, Small, U);
		DrawCentred(TEXT("Tu peux continuer à rouler librement."), MFOpenHud::Dim, CX, Y + 95.f * U, Small, 0.86f * U);
		return;
	}

	const FVector* Target = Mission.GetTarget();
	if (!Target) return;
	const int32 Stage = Mission.GetStage();
	DrawCentred(TEXT("NOSSEN  /  L'ÉCHO DU GARAGE 38"), Signal, CX, Y + 10.f * U, Small, 1.12f * U);
	DrawCentred(FString::Printf(TEXT("%d/4  ·  %s"), Stage + 1, Names[Stage]), MFOpenHud::Text,
		CX, Y + 36.f * U, Small, 1.08f * U);
	DrawCentred(Lines[Stage], MFOpenHud::Text, CX, Y + 62.f * U, Small, 0.93f * U);

	const FVector Delta = *Target - Bike.GetActorLocation();
	const double DistanceM = Delta.Size2D() / 100.0;
	const double Forward = FVector::DotProduct(Delta, Bike.GetActorForwardVector());
	const double Right = FVector::DotProduct(Delta, Bike.GetActorRightVector());
	const TCHAR* Direction = Forward < -FMath::Abs(Right) ? TEXT("Demi-tour")
		: FMath::Abs(Right) > FMath::Max(Forward * 0.35, 0.0) ? (Right > 0 ? TEXT("À droite") : TEXT("À gauche"))
		: TEXT("Tout droit");
	const FString Guide = Mission.IsClose(Bike.GetActorLocation())
		? TEXT("Ralentis sous 12 km/h et reste dans la zone pour capter.")
		: FString::Printf(TEXT("%s  ·  %d m  ·  repère rose sur la carte"), Direction, static_cast<int32>(FMath::RoundToInt(DistanceM)));
	DrawCentred(Guide, Signal, CX, Y + 89.f * U, Small, 0.9f * U);
	if (Mission.GetProgress() > 0.f)
	{
		DrawRect(Signal, X, Y + 118.f * U, W * FMath::Clamp(Mission.GetProgress(), 0.f, 1.f), 4.f * U);
	}
}

void AMFOpenWorldHUD::DrawArrow(float BearingDeg, float CentreX, float CentreY, float Radius, const FLinearColor& Color, float Thick)
{
	const float A = FMath::DegreesToRadians(BearingDeg);
	const FVector2D Tip(CentreX + Radius * FMath::Sin(A), CentreY - Radius * FMath::Cos(A));
	const FVector2D Tail(CentreX - Radius * 0.6f * FMath::Sin(A), CentreY + Radius * 0.6f * FMath::Cos(A));
	const float Wing = FMath::DegreesToRadians(150.f);
	const FVector2D Left(Tip.X + Radius * 0.7f * FMath::Sin(A - Wing), Tip.Y - Radius * 0.7f * FMath::Cos(A - Wing));
	const FVector2D Right(Tip.X + Radius * 0.7f * FMath::Sin(A + Wing), Tip.Y - Radius * 0.7f * FMath::Cos(A + Wing));
	DrawLine(Tail.X, Tail.Y, Tip.X, Tip.Y, Color, Thick);
	DrawLine(Tip.X, Tip.Y, Left.X, Left.Y, Color, Thick);
	DrawLine(Tip.X, Tip.Y, Right.X, Right.Y, Color, Thick);
}

void AMFOpenWorldHUD::DrawTaxi(const AMFOpenWorldBike& Bike, float FontU, UFont* Small)
{
	TActorIterator<AMFTaxiService> It(GetWorld());
	const AMFTaxiService* Taxi = It ? *It : nullptr;
	if (!Taxi || Taxi->GetPhase() == EMFTaxiPhase::Off || Bike.IsTeleportMenuOpen())
	{
		return;
	}
	// A race or a duel holds the top of the screen.
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->GetPhase() != EMFRacePhase::Idle)
	{
		return;
	}
	const bool bRiding = Taxi->GetPhase() == EMFTaxiPhase::Riding;
	const bool bOrder = Taxi->GetJob() != EMFTaxiJob::Passenger;
	const FLinearColor Accent = Taxi->GetAccentColor();
	const float CX = Canvas->SizeX * 0.5f;
	const float W = FMath::Min(840.f * FontU, Canvas->SizeX - 40.f);
	const float H = 128.f * FontU;
	const float X = CX - W * 0.5f;
	const float Y = 22.f * FontU;
	// Darker than the other panels: four lines of text over the light columns and race banners.
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.82f), X, Y, W, H);
	DrawRect(Accent, X, Y, W, 3.f * FontU);
	const float DistanceM = Taxi->GetDistanceToTargetM();
	// What, from where, to where.
	FString Title;
	if (!bOrder)
	{
		Title = bRiding ? FString::Printf(TEXT("TAXI  ·  %s  →  %s"), *Taxi->GetClientName(), *Taxi->GetToName())
			: FString::Printf(TEXT("TAXI  ·  %s attend : %s"), *Taxi->GetClientName(), *Taxi->GetFromName());
	}
	else
	{
		const FString Kind = Taxi->GetJob() == EMFTaxiJob::Delivery ? FString(TEXT("LIVRAISON"))
			: Taxi->IsOperationDonut() ? FString(TEXT("OPÉRATION DONUT")) : FString(TEXT("COMMISSARIAT"));
		Title = bRiding ? FString::Printf(TEXT("%s  ·  %s  →  %s"), *Kind, *Taxi->GetCargoText(), *Taxi->GetToName())
			: FString::Printf(TEXT("%s  ·  à charger : %s"), *Kind, *Taxi->GetFromName());
	}
	DrawText(Title, Accent, X + 18.f * FontU, Y + 10.f * FontU, Small, 1.12f * FontU);
	// The money and the clock.
	FString Night = Taxi->GetNightBonus() > 0 ? FString::Printf(TEXT(" (nuit +%d €)"), Taxi->GetNightBonus()) : FString();
	if (Taxi->GetEscapeBonus() > 0)
	{
		Night += FString::Printf(TEXT(" (fuite +%d €)"), Taxi->GetEscapeBonus());
	}
	FString Detail;
	if (bRiding)
	{
		const bool bTip = !Taxi->IsTipLost() && Taxi->GetRideTimeS() <= Taxi->GetTipTimeS();
		const int32 Tip = FMath::RoundToInt(Taxi->GetFare() * AMFTaxiService::TipShare);
		Detail = FString::Printf(TEXT("%s  ·  %d €%s  ·  "), *MFOpenHud::Clock(Taxi->GetRideTimeS()), Taxi->GetFare(), *Night)
			+ (bTip ? FString::Printf(TEXT("+%d € de pourboire avant %s"), Tip, *MFOpenHud::Clock(Taxi->GetTipTimeS()))
				: FString(TEXT("plus de pourboire")));
	}
	else if (bOrder)
	{
		Detail = FString::Printf(TEXT("%s pour %s  ·  %s  ·  %d €%s"), *Taxi->GetCargoText(), *Taxi->GetToName(),
			*MFOpenHud::Metres(Taxi->GetRideDistanceM()), Taxi->GetFare(), *Night);
	}
	else
	{
		Detail = FString::Printf(TEXT("Rejoins le repère jaune  ·  course de %s  ·  %d €%s"), *MFOpenHud::Metres(Taxi->GetRideDistanceM()), Taxi->GetFare(), *Night);
	}
	DrawText(Detail, MFOpenHud::Text, X + 18.f * FontU, Y + 42.f * FontU, Small, 0.95f * FontU);
	// The client's reason to hurry, or the order's story and the courier's reputation.
	FString Story;
	if (!bOrder)
	{
		Story = Taxi->GetClientName() + TEXT(" ") + Taxi->GetStory();
	}
	else if (!Taxi->GetStory().IsEmpty())
	{
		Story = Taxi->GetStory();
	}
	else
	{
		const UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
		const int32 Done = Garage ? Garage->GetDeliveriesDone() : 0;
		Story = FString::Printf(TEXT("%s  ·  réputation : %s (%d %s)"), *Taxi->GetToStreet(), *UMFGarageSubsystem::CourierTitle(Done),
			Done, Done > 1 ? TEXT("livraisons") : TEXT("livraison"));
	}
	DrawText(Story, FLinearColor(1.f, 0.86f, 0.6f), X + 18.f * FontU, Y + 70.f * FontU, Small, 0.88f * FontU);
	DrawText(DistanceM <= 60.f ? FString(TEXT("Arrête-toi dans l'octogone, sous 12 km/h"))
		: bRiding ? (bOrder ? FString(TEXT("Livre la commande à la colonne de lumière"))
			: FString::Printf(TEXT("Dépose %s au repère vert"), *Taxi->GetClientName()))
		: (bOrder ? FString(TEXT("La colonne orange marque l'entrepôt"))
			: FString::Printf(TEXT("La colonne de lumière marque l'arrêt : %s y attend"), *Taxi->GetClientName())),
		MFOpenHud::Dim, X + 18.f * FontU, Y + 98.f * FontU, Small, 0.85f * FontU);
	// Arrow towards the marker, from where the bike faces.
	const FVector Delta = Taxi->GetGoalLocation() - Bike.GetActorLocation();
	const float Bearing = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Delta, Bike.GetActorRightVector()),
		FVector::DotProduct(Delta, Bike.GetActorForwardVector())));
	DrawArrow(Bearing, X + W - 52.f * FontU, Y + 46.f * FontU, 24.f * FontU, Accent, 4.f * FontU);
	DrawCentred(MFOpenHud::Metres(DistanceM), MFOpenHud::Text, X + W - 52.f * FontU, Y + 80.f * FontU, Small, 0.85f * FontU);
}

void AMFOpenWorldHUD::DrawPolice(const AMFOpenWorldBike& Bike, float FontU, UFont* Small)
{
	TActorIterator<AMFPoliceChase> It(GetWorld());
	const AMFPoliceChase* Police = It ? *It : nullptr;
	if (!Police || !Police->IsChasing())
	{
		return;
	}
	const FLinearColor Blue(0.2f, 0.45f, 1.f);
	const bool bLeftLit = Police->IsBarLit(true);
	const bool bRightLit = Police->IsBarLit(false);
	const float GapM = Police->GetGapM();
	// Blue flashes at the edges of the screen while the car is close, each side with its half of the light bar.
	const float Near = FMath::Clamp(1.f - GapM / 60.f, 0.f, 1.f);
	if (Near > 0.f)
	{
		const float EdgeW = 34.f * FontU;
		if (bLeftLit) DrawRect(Blue.CopyWithNewOpacity(0.35f * Near), 0.f, 0.f, EdgeW, Canvas->SizeY);
		if (bRightLit) DrawRect(Blue.CopyWithNewOpacity(0.35f * Near), Canvas->SizeX - EdgeW, 0.f, EdgeW, Canvas->SizeY);
	}
	if (Bike.IsTeleportMenuOpen())
	{
		return;
	}
	// Under the delivery's panel.
	const float W = FMath::Min(840.f * FontU, Canvas->SizeX - 40.f);
	const float X = Canvas->SizeX * 0.5f - W * 0.5f;
	const float Y = (22.f + 128.f + 8.f) * FontU;
	const float H = 92.f * FontU;
	const bool bLit = bLeftLit || bRightLit;
	DrawRect(FLinearColor(0.f, 0.01f, 0.04f, 0.85f), X, Y, W, H);
	DrawRect(bLit ? Blue : FLinearColor(0.05f, 0.1f, 0.3f), X, Y, W, 3.f * FontU);
	const bool bPatrol = Police->IsPatrolChase();
	DrawText(bPatrol ? FString::Printf(TEXT("%s AUX TROUSSES  ·  %s  ·  à %s"), Police->IsMotoPatrol() ? TEXT("MOTARD") : TEXT("POLICE"),
			*Police->GetOffenceName(), *MFOpenHud::Metres(GapM))
		: FString::Printf(TEXT("POLICE AUX TROUSSES  ·  à %s"), *MFOpenHud::Metres(GapM)),
		bLit ? FLinearColor(0.45f, 0.7f, 1.f) : MFOpenHud::Text, X + 18.f * FontU, Y + 8.f * FontU, Small, 1.1f * FontU);
	// The two meters: stopped close to the car, CONTRÔLE fills; far enough away, FUITE does.
	const FMFChaseMeters& Meters = Police->GetMeters();
	const float BarY = Y + 44.f * FontU;
	const float BarH = 12.f * FontU;
	const float LabelW = 112.f * FontU;
	const float BarW = W * 0.5f - LabelW - 36.f * FontU;
	const auto Meter = [&](const FString& Label, float Value, const FLinearColor& Colour, float X0)
	{
		DrawText(Label, Colour, X0, BarY - 5.f * FontU, Small, 0.85f * FontU);
		DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.12f), X0 + LabelW, BarY, BarW, BarH);
		DrawRect(Colour, X0 + LabelW, BarY, BarW * FMath::Clamp(Value, 0.f, 1.f), BarH);
	};
	Meter(TEXT("CONTRÔLE"), Meters.Catch, MFOpenHud::Red, X + 18.f * FontU);
	Meter(TEXT("FUITE"), Meters.Escape, MFOpenHud::Green, X + W * 0.5f + 8.f * FontU);
	const FString Footer = bPatrol
		? FString::Printf(TEXT("Semée à plus de %.0f m pendant %.0f s  ·  arrêté tout près d'elle : amende de %d €"),
			FMFChaseMeters::EscapeGapM, FMFChaseMeters::EscapeS, Police->GetFine())
		: FString::Printf(TEXT("Semée à plus de %.0f m pendant %.0f s  ·  arrêté tout près d'elle : contrôle  ·  pas de livraison avant"),
			FMFChaseMeters::EscapeGapM, FMFChaseMeters::EscapeS);
	DrawText(Footer, MFOpenHud::Dim, X + 18.f * FontU, Y + 66.f * FontU, Small, 0.8f * FontU);
}

void AMFOpenWorldHUD::DrawGrenobleRadar(const AMFOpenWorldBike& Bike, float FontU, UFont* Small)
{
	TActorIterator<AMFGrenobleMap> It(GetWorld());
	const AMFGrenobleMap* City = It ? *It : nullptr;
	if (!City || !City->IsLoaded())
	{
		return;
	}
	constexpr float RangeM = 1500.f;
	const float Size = 300.f * FontU;
	const float Margin = 30.f * FMath::Min(Canvas->SizeX / 1920.f, Canvas->SizeY / 1080.f);
	const float X0 = Canvas->SizeX - Size - Margin;
	const float Y0 = Margin;
	const FVector2D Centre(X0 + Size * 0.5f, Y0 + Size * 0.5f);
	const float Half = Size * 0.5f - 10.f * FontU;
	const float Scale = Half / RangeM;
	// Metres east and north in the map's own frame, whatever its rotation in the level.
	const FVector Origin = City->ToWorld(0.0, 0.0, 0.0);
	const FVector East = City->ToWorld(1.0, 0.0, 0.0) - Origin;
	const FVector North = City->ToWorld(0.0, 1.0, 0.0) - Origin;
	const FVector Here = Bike.GetActorLocation();
	const auto ToRadar = [&](const FVector& World, bool bClampToEdge, bool& bInside)
	{
		const FVector D = World - Here;
		FVector2D P(FVector::DotProduct(D, East) / East.SizeSquared(), -FVector::DotProduct(D, North) / North.SizeSquared());
		P *= Scale;
		bInside = FMath::Abs(P.X) <= Half && FMath::Abs(P.Y) <= Half;
		if (!bInside && bClampToEdge)
		{
			P *= Half / FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y));
		}
		return Centre + P;
	};

	DrawRect(MFOpenHud::Panel, X0, Y0, Size, Size);
	const FLinearColor Faint(1.f, 1.f, 1.f, 0.07f);
	DrawLine(Centre.X, Y0 + 8.f, Centre.X, Y0 + Size - 8.f, Faint, 1.f);
	DrawLine(X0 + 8.f, Centre.Y, X0 + Size - 8.f, Centre.Y, Faint, 1.f);
	bool bInside = false;
	// The tram tracks, faint, under everything else.
	TActorIterator<AMFTramNetwork> TramIt(GetWorld());
	const AMFTramNetwork* Trams = TramIt ? *TramIt : nullptr;
	if (Trams)
	{
		const FLinearColor Rail(0.8f, 0.82f, 0.86f, 0.16f);
		bool bFrom = false;
		bool bTo = false;
		for (const TArray<FVector>& Track : Trams->GetRadarTracks())
		{
			for (int32 i = 1; i < Track.Num(); ++i)
			{
				const FVector2D A = ToRadar(Track[i - 1], false, bFrom);
				const FVector2D B = ToRadar(Track[i], false, bTo);
				if (bFrom && bTo)
				{
					DrawLine(A.X, A.Y, B.X, B.Y, Rail, 1.5f * FontU);
				}
			}
		}
	}
	for (const FMFGrenoblePlace& Place : City->GetPlaces())
	{
		if (Place.Kind != EMFGrenoblePlaceKind::Station) continue;
		const FVector2D P = ToRadar(City->GetRoadTransform(Place).GetLocation(), false, bInside);
		if (!bInside) continue;
		const float S = 4.f * FontU;
		DrawRect(FLinearColor::Black, P.X - S - 1.f, P.Y - S - 1.f, S * 2.f + 2.f, S * 2.f + 2.f);
		DrawRect(AMFGrenobleMap::BrandColor(Place.Brand), P.X - S, P.Y - S, S * 2.f, S * 2.f);
	}
	for (TActorIterator<AMFCityGarage> Shop(GetWorld()); Shop; ++Shop)
	{
		const FVector2D P = ToRadar(Shop->GetEntranceTransform().GetLocation(), false, bInside);
		if (!bInside) continue;
		DrawRect(FLinearColor::Black, P.X - 7.f * FontU, P.Y - 7.f * FontU, 14.f * FontU, 14.f * FontU);
		DrawRect(Shop->GetMarkerColor(), P.X - 5.f * FontU, P.Y - 5.f * FontU, 10.f * FontU, 10.f * FontU);
		const FString Letter = Shop->ShopKind == EMFCityShopKind::Garage ? FString(TEXT("G"))
			: Shop->ShopKind == EMFCityShopKind::PartsShop ? FString(TEXT("P"))
			: AMFGrenobleMap::BrandLabel(Shop->Brand.ToString()).Left(1);
		DrawText(Letter, FLinearColor::White, P.X + 7.f * FontU, P.Y - 11.f * FontU, Small, 0.8f * FontU);
	}
	if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Taxi && Taxi->GetPhase() != EMFTaxiPhase::Off)
	{
		// Pinned to the edge while it is further than the radar reaches.
		const FVector2D T = ToRadar(Taxi->GetGoalLocation(), true, bInside);
		const FLinearColor Mark = Taxi->GetAccentColor();
		const float R = 8.f * FontU;
		const float Thick = 3.f * FontU;
		DrawLine(T.X, T.Y - R, T.X + R, T.Y, Mark, Thick);
		DrawLine(T.X + R, T.Y, T.X, T.Y + R, Mark, Thick);
		DrawLine(T.X, T.Y + R, T.X - R, T.Y, Mark, Thick);
		DrawLine(T.X - R, T.Y, T.X, T.Y - R, Mark, Thick);
	}
	// Races: the route on now with its next checkpoint and the rival, otherwise the meeting points (hollow squares).
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->IsGrenoble())
	{
		TArray<FVector> Route;
		FVector Next = FVector::ZeroVector;
		FVector RivalAt = FVector::ZeroVector;
		if (Director->GetRaceMapWorld(Route, Next, RivalAt))
		{
			bool bFrom = false;
			bool bTo = false;
			for (int32 i = 1; i < Route.Num(); ++i)
			{
				const FVector2D A = ToRadar(Route[i - 1], false, bFrom);
				const FVector2D B = ToRadar(Route[i], false, bTo);
				if (bFrom && bTo)
				{
					DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor(0.3f, 0.8f, 1.f, 0.8f), 2.5f * FontU);
				}
			}
			const FVector2D N = ToRadar(Next, true, bInside);
			DrawRect(FLinearColor::Black, N.X - 7.f * FontU, N.Y - 7.f * FontU, 14.f * FontU, 14.f * FontU);
			DrawRect(MFOpenHud::Orange, N.X - 5.f * FontU, N.Y - 5.f * FontU, 10.f * FontU, 10.f * FontU);
			const FVector2D Opponent = ToRadar(RivalAt, true, bInside);
			DrawRect(MFOpenHud::Red, Opponent.X - 4.f * FontU, Opponent.Y - 4.f * FontU, 8.f * FontU, 8.f * FontU);
		}
		else if (Director->GetPhase() == EMFRacePhase::Idle)
		{
			for (const FMFRaceEventDef& Event : Director->GetEvents())
			{
				const FVector2D P = ToRadar(Director->ToWorld(Event.PointsM[0]), false, bInside);
				if (!bInside) continue;
				const FLinearColor Mark = Event.Kind == EMFRaceKind::Drag ? MFOpenHud::Orange
					: Event.Kind == EMFRaceKind::Circuit ? MFOpenHud::Green : MFOpenHud::Nitro;
				const float S = 6.f * FontU;
				const float Thick = 2.5f * FontU;
				DrawLine(P.X - S, P.Y - S, P.X + S, P.Y - S, Mark, Thick);
				DrawLine(P.X + S, P.Y - S, P.X + S, P.Y + S, Mark, Thick);
				DrawLine(P.X + S, P.Y + S, P.X - S, P.Y + S, Mark, Thick);
				DrawLine(P.X - S, P.Y + S, P.X - S, P.Y - S, Mark, Thick);
			}
		}
	}
	// The city's riders: a ring in their make's colour and their initial.
	if (TActorIterator<AMFStreetRacers> Racers(GetWorld()); Racers)
	{
		for (int32 i = 0; i < Racers->GetRacerCount(); ++i)
		{
			FMFStreetRacerView Rider;
			if (!Racers->GetRacerView(i, Rider) || Rider.bDueling) continue;
			const FVector2D P = ToRadar(Rider.World, false, bInside);
			if (!bInside) continue;
			const FLinearColor Ring = AMFGrenobleMap::BrandColor(Rider.Brand);
			const float R = 6.f * FontU;
			for (int32 k = 0; k < 8; ++k)
			{
				const float A0 = UE_TWO_PI * k / 8.f;
				const float A1 = UE_TWO_PI * (k + 1) / 8.f;
				DrawLine(P.X + R * FMath::Cos(A0), P.Y + R * FMath::Sin(A0), P.X + R * FMath::Cos(A1), P.Y + R * FMath::Sin(A1), Ring, 3.f * FontU);
			}
			DrawText(Rider.Name.Left(1), FLinearColor::White, P.X + 8.f * FontU, P.Y - 12.f * FontU, Small, 0.8f * FontU);
		}
	}
	// The trams: a bar from head to tail in their line's colour, outlined in black.
	if (Trams)
	{
		TArray<FMFTramView> Views;
		Trams->GetTramViews(Here, RangeM * 1.42f, Views);
		for (const FMFTramView& View : Views)
		{
			bool bHead = false;
			bool bTail = false;
			const FVector2D H = ToRadar(View.HeadWorld, false, bHead);
			const FVector2D T = ToRadar(View.TailWorld, false, bTail);
			if (!bHead || !bTail) continue;
			// 43 m is a few pixels at this range: drawn 12 px long at least.
			const FVector2D Mid = (H + T) * 0.5f;
			const FVector2D Along = (H - T).GetSafeNormal();
			const float Long = FMath::Max(FVector2D::Distance(H, T), 12.f * FontU) * 0.5f;
			const FVector2D A = Mid + (Along.IsNearlyZero() ? FVector2D(1.f, 0.f) : Along) * Long;
			const FVector2D B = Mid * 2.f - A;
			DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor::Black, 6.5f * FontU);
			DrawLine(A.X, A.Y, B.X, B.Y, View.Color, 3.5f * FontU);
		}
	}
	// The buses: thinner, shorter bars in their line's colour, outlined in black.
	TActorIterator<AMFBusNetwork> BusIt(GetWorld());
	const AMFBusNetwork* Buses = BusIt ? *BusIt : nullptr;
	if (Buses)
	{
		TArray<FMFBusView> Views;
		Buses->GetBusViews(Here, RangeM * 1.42f, Views);
		for (const FMFBusView& View : Views)
		{
			bool bHead = false;
			bool bTail = false;
			const FVector2D H = ToRadar(View.HeadWorld, false, bHead);
			const FVector2D T = ToRadar(View.TailWorld, false, bTail);
			if (!bHead || !bTail) continue;
			const FVector2D Mid = (H + T) * 0.5f;
			const FVector2D Along = (H - T).GetSafeNormal();
			const float Long = FMath::Max(FVector2D::Distance(H, T), 7.f * FontU) * 0.5f;
			const FVector2D A = Mid + (Along.IsNearlyZero() ? FVector2D(1.f, 0.f) : Along) * Long;
			const FVector2D B = Mid * 2.f - A;
			DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor::Black, 4.5f * FontU);
			DrawLine(A.X, A.Y, B.X, B.Y, View.Color, 2.5f * FontU);
		}
	}
	// A patrol car on the bike's tail: a blinking blue square, pinned to the edge when it is far.
	if (TActorIterator<AMFPoliceChase> Police(GetWorld()); Police && Police->IsChasing())
	{
		const FVector2D P = ToRadar(Police->GetActorLocation(), true, bInside);
		const bool bLit = Police->IsBarLit(true) || Police->IsBarLit(false);
		const float S = 6.f * FontU;
		DrawRect(FLinearColor::Black, P.X - S - 2.f, P.Y - S - 2.f, S * 2.f + 4.f, S * 2.f + 4.f);
		DrawRect(bLit ? FLinearColor(0.3f, 0.55f, 1.f) : FLinearColor::White, P.X - S, P.Y - S, S * 2.f, S * 2.f);
	}
	// The rider, in the middle: an arrow pointing where the bike faces.
	const FVector Facing = Bike.GetActorForwardVector();
	const FVector2D F = FVector2D(FVector::DotProduct(Facing, East) / East.Size(), -FVector::DotProduct(Facing, North) / North.Size()).GetSafeNormal();
	const FVector2D Side(-F.Y, F.X);
	const float L = 11.f * FontU;
	const FVector2D Tip = Centre + F * L;
	const FVector2D Left = Centre - F * L * 0.7f - Side * L * 0.65f;
	const FVector2D Right = Centre - F * L * 0.7f + Side * L * 0.65f;
	const FVector2D Notch = Centre - F * L * 0.3f;
	const float Thick = 3.f * FontU;
	DrawLine(Tip.X, Tip.Y, Left.X, Left.Y, MFOpenHud::Orange, Thick);
	DrawLine(Tip.X, Tip.Y, Right.X, Right.Y, MFOpenHud::Orange, Thick);
	DrawLine(Left.X, Left.Y, Notch.X, Notch.Y, MFOpenHud::Orange, Thick);
	DrawLine(Right.X, Right.Y, Notch.X, Notch.Y, MFOpenHud::Orange, Thick);
	DrawText(TEXT("N"), MFOpenHud::Dim, Centre.X - 5.f * FontU, Y0 + 1.f, Small, 0.9f * FontU);
	DrawText(TEXT("1,5 km"), MFOpenHud::Dim, X0 + 8.f * FontU, Y0 + Size - 22.f * FontU, Small, 0.72f * FontU);
	DrawText(TEXT("carrés : concessions, garage G, pièces P"), MFOpenHud::Nitro, X0 + 8.f * FontU, Y0 + Size + 4.f * FontU, Small, 0.76f * FontU);
	DrawText(TEXT("points : stations-service · losange : taxi, livraison"), MFOpenHud::Dim, X0 + 8.f * FontU, Y0 + Size + 22.f * FontU, Small, 0.72f * FontU);
	DrawText(TEXT("carrés vides : courses · ronds : pilotes (duel)"), MFOpenHud::Dim, X0 + 8.f * FontU, Y0 + Size + 40.f * FontU, Small, 0.72f * FontU);
	if (Trams)
	{
		DrawText(TEXT("barres : trams (A à E) sur leurs voies"), MFOpenHud::Dim, X0 + 8.f * FontU, Y0 + Size + 58.f * FontU, Small, 0.72f * FontU);
	}
	if (Buses)
	{
		DrawText(TEXT("petites barres : bus (Chrono, Proximo)"), MFOpenHud::Dim, X0 + 8.f * FontU, Y0 + Size + (Trams ? 76.f : 58.f) * FontU, Small, 0.72f * FontU);
	}
}

void AMFOpenWorldHUD::DrawTeleportMenu(const AMFOpenWorldBike& Bike, float FontU, UFont* Big, UFont* Small)
{
	TActorIterator<AMFGrenobleMap> It(GetWorld());
	const AMFGrenobleMap* City = It ? *It : nullptr;
	if (!City)
	{
		return;
	}
	const TArray<FMFGrenoblePlace>& Places = City->GetPlaces();
	const TArray<int32>& Entries = Bike.GetTeleportEntries();
	constexpr int32 Visible = 9;
	const float SX = Canvas->SizeX;
	const float SY = Canvas->SizeY;
	const float CX = SX * 0.5f;
	const float W = FMath::Min(900.f * FontU, SX - 40.f);
	const float RowH = 46.f * FontU;
	const float H = (116.f + Visible * 46.f + 84.f) * FontU;
	const float X = CX - W * 0.5f;
	const float Y = FMath::Max(16.f, (SY - H) * 0.5f);
	const FLinearColor Highlight(0.03f, 0.32f, 0.36f, 0.95f);
	DrawRect(FLinearColor(0.012f, 0.018f, 0.024f, 0.94f), X, Y, W, H);
	DrawRect(MFOpenHud::Nitro, X, Y, W, 3.f * FontU);
	DrawCentred(TEXT("TÉLÉPORTATION"), MFOpenHud::Nitro, CX, Y + 10.f * FontU, Big, 1.2f * FontU);
	static const TCHAR* const Tabs[AMFOpenWorldBike::TeleportTabCount] = { TEXT("CONCESSIONS ET BOUTIQUES"), TEXT("STATIONS-SERVICE") };
	const float TabW = (W - 60.f * FontU) * 0.5f;
	for (int32 Tab = 0; Tab < AMFOpenWorldBike::TeleportTabCount; ++Tab)
	{
		const float TX = X + 20.f * FontU + Tab * (TabW + 20.f * FontU);
		const bool bOn = Tab == Bike.GetTeleportTab();
		DrawRect(bOn ? Highlight : FLinearColor(1.f, 1.f, 1.f, 0.05f), TX, Y + 58.f * FontU, TabW, 40.f * FontU);
		DrawCentred(Tabs[Tab], bOn ? MFOpenHud::Text : MFOpenHud::Dim, TX + TabW * 0.5f, Y + 66.f * FontU, Small, FontU);
	}
	const int32 Selected = Bike.GetTeleportIndex();
	const int32 First = FMath::Clamp(Selected - Visible / 2, 0, FMath::Max(0, Entries.Num() - Visible));
	const float ListY = Y + 116.f * FontU;
	for (int32 Row = 0; Row < Visible && First + Row < Entries.Num(); ++Row)
	{
		const int32 Entry = First + Row;
		if (!Places.IsValidIndex(Entries[Entry])) continue;
		const FMFGrenoblePlace& Place = Places[Entries[Entry]];
		const float RY = ListY + Row * RowH;
		if (Entry == Selected)
		{
			DrawRect(Highlight, X + 14.f * FontU, RY - 4.f * FontU, W - 28.f * FontU, RowH - 4.f * FontU);
		}
		FLinearColor Colour = AMFGrenobleMap::BrandColor(Place.Brand);
		FString Sub;
		switch (Place.Kind)
		{
		case EMFGrenoblePlaceKind::Dealer: Sub = TEXT("Concession ") + AMFGrenobleMap::BrandLabel(Place.Brand); break;
		case EMFGrenoblePlaceKind::Garage: Sub = TEXT("Garage NOSSEN : atelier, peinture, dressing"); break;
		case EMFGrenoblePlaceKind::Parts:
			Sub = TEXT("Pièces et équipement");
			Colour = UMFBikeDefinition::RarityColor(EMFPartRarity::Epic);
			break;
		default: Sub = TEXT("Station ") + AMFGrenobleMap::BrandLabel(Place.Brand); break;
		}
		if (!Place.Address.IsEmpty()) Sub += TEXT("  ·  ") + Place.Address;
		DrawRect(FLinearColor::Black, X + 23.f * FontU, RY + 3.f * FontU, 24.f * FontU, 24.f * FontU);
		DrawRect(Colour, X + 25.f * FontU, RY + 5.f * FontU, 20.f * FontU, 20.f * FontU);
		DrawText(Place.Name, MFOpenHud::Text, X + 60.f * FontU, RY - 1.f * FontU, Small, 1.02f * FontU);
		DrawText(Sub, MFOpenHud::Dim, X + 60.f * FontU, RY + 21.f * FontU, Small, 0.74f * FontU);
		const float DistanceM = FVector::Dist2D(Bike.GetActorLocation(), City->GetRoadTransform(Place).GetLocation()) / 100.f;
		DrawText(MFOpenHud::Metres(DistanceM), MFOpenHud::Nitro, X + W - 124.f * FontU, RY + 4.f * FontU, Small, FontU);
	}
	if (Entries.Num() > Visible)
	{
		DrawText(FString::Printf(TEXT("%d / %d"), Selected + 1, Entries.Num()), MFOpenHud::Dim, X + W - 96.f * FontU, Y + 20.f * FontU, Small, 0.85f * FontU);
	}
	const float FootY = Y + H - 70.f * FontU;
	if (Bike.IsTeleportDestinationBlocked())
	{
		DrawCentred(TEXT("Arrivée dégagée introuvable. Tu restes ici : réessaie ou choisis un autre lieu."), MFOpenHud::Orange,
			CX, FootY - 6.f * FontU, Small, 0.92f * FontU);
	}
	else if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Taxi && Taxi->GetPhase() == EMFTaxiPhase::Riding)
	{
		DrawCentred(Taxi->GetJob() == EMFTaxiJob::Passenger ? FString::Printf(TEXT("%s est à bord : la téléportation annule la course"), *Taxi->GetClientName())
			: FString(TEXT("La commande est à bord : la téléportation l'annule")), MFOpenHud::Red,
			CX, FootY - 6.f * FontU, Small, 0.92f * FontU);
	}
	DrawCentred(TEXT("Haut / bas : choisir  ·  Gauche / droite, L1 / R1 : onglet  ·  Entrée / Croix : y aller"), MFOpenHud::Text,
		CX, FootY + 22.f * FontU, Small, 0.9f * FontU);
	DrawCentred(TEXT("R / Triangle / Rond : fermer"), MFOpenHud::Dim, CX, FootY + 46.f * FontU, Small, 0.84f * FontU);
}
