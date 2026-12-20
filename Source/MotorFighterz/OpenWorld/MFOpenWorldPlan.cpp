// MotorFighterz — Grenoble in local metres. The plan is drawn once by build_grenoble_plan.py.
#include "MFOpenWorldHUD.h"
#include "MFOpenWorldBike.h"
#include "MFGrenobleMap.h"
#include "MFGrenobleGameMode.h"
#include "MFRaceDirector.h"
#include "MFGarageSubsystem.h"
#include "Drag/MFDragRider.h"
#include "MFStreetRacers.h"
#include "MFTaxiService.h"
#include "MFPoliceChase.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "InputKeyEventArgs.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
void AMFOpenWorldHUD::CheckRaceAbandonInput(const AMFOpenWorldBike& Bike, bool bDuel, bool bStory)
{
	UWorld* World = GetWorld();
	const double Now = FPlatformTime::Seconds();
	if (World->GetRealTimeSeconds() < 12.f || Now < AbandonTestTime || AbandonTestStep >= 10) return;

	APlayerController* PC = GetOwningPlayerController();
	TActorIterator<AMFRaceDirector> Director(World);
	TActorIterator<AMFStreetRacers> Street(World);
	const UMFGarageSubsystem* Garage = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
	if (!PC || !Director || !Street || !Garage) return;

	const FName Course(bStory ? TEXT("grenoble-sprint-quais") : TEXT("grenoble-sprint-grands-cours"));
	const int32 RaceIndex = Director->FindEvent(Course.ToString());
	const auto* Story = World->GetAuthGameMode<AMFGrenobleGameMode>();
	const EMFRacePhase Expected = bDuel || bStory ? EMFRacePhase::Racing : EMFRacePhase::Countdown;
	if (bStory && AbandonTestStep == 0 && Director->GetPhase() == EMFRacePhase::Countdown) return;
	const FKey Pause = bDuel ? EKeys::Gamepad_Special_Right : EKeys::M;
	const FKey Abandon = bDuel ? EKeys::Gamepad_FaceButton_Right : EKeys::Delete;
	const AMFDragRider* Rival = Director->GetRivalForQA();
	const AMFDragRider* RoadPilot = Street->GetPuppetForQA(0);
	const auto SameResults = [&]()
	{
		return Garage->GetMoney() == AbandonTestMoney && Garage->GetCityBestTime(Course) == AbandonTestBest
			&& Garage->GetRacesRun() + Garage->GetStreetDuelWinsTotal() == AbandonTestStats
			&& Director->GetLastReward() == 0;
	};
	const auto Paused = [&](bool bArmed)
	{
		return Bike.IsCityPlanOpen() && World->IsPaused() && Bike.IsRaceAbandonArmed() == bArmed
			&& Director->GetPhase() == Expected;
	};
	bool bOk = true;
	FKey Key;
	double Wait = .36;
	switch (AbandonTestStep)
	{
	case 0:
		AbandonTestMoney = Garage->GetMoney();
		AbandonTestBest = Garage->GetCityBestTime(Course);
		AbandonTestStats = Garage->GetRacesRun() + Garage->GetStreetDuelWinsTotal();
		bOk = bStory ? Story && Story->Garage38Racing() && Story->Garage38HasVivy() && Bike.IsVivyRide() && Director->GetPhase() == Expected
			: !Director->CanAbandonEvent() && (bDuel ? Street->StartDuelForQA(0) : Director->StartEvent(RaceIndex));
		Wait = bDuel ? 4.5 : .12;
		break;
	case 1:
		bOk = !World->IsPaused() && Director->GetPhase() == Expected
			&& Bike.AreRaceControlsLocked() == (!bDuel && !bStory);
		Key = Abandon; // Never abandon in play, even if the same key is pressed.
		break;
	case 2:
		bOk = Director->GetPhase() == Expected && !Bike.IsRaceAbandonArmed();
		Key = Pause;
		break;
	case 3:
		bOk = Paused(false) && Rival && !Rival->IsHidden() && (!bDuel || (RoadPilot && RoadPilot->IsHidden()));
		Key = Abandon;
		break;
	case 4:
		bOk = Paused(true) && SameResults();
		Key = Pause; // Resuming without confirmation must keep the event.
		break;
	case 5:
		bOk = !World->IsPaused() && !Bike.IsCityPlanOpen() && !Bike.IsRaceAbandonArmed()
			&& Director->GetPhase() == Expected;
		Key = Pause;
		break;
	case 6:
		bOk = Paused(false);
		Key = Abandon;
		break;
	case 7:
		bOk = Paused(true);
		AbandonTestPosition = Bike.GetActorLocation();
		FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir() / TEXT("Grenoble-Abandon-Confirmation.png"), true, false);
		Key = Abandon;
		break;
	case 8:
		{
			TArray<FVector> Route;
			FVector Gate, NextRival;
			bOk = !World->IsPaused() && !Bike.IsCityPlanOpen() && !Bike.AreRaceControlsLocked()
				&& Director->GetPhase() == EMFRacePhase::Idle && !Director->CanAbandonEvent()
				&& Director->GetDuelRacerId().IsNone() && Rival && Rival->IsHidden()
				&& !Director->GetRaceMapWorld(Route, Gate, NextRival) && SameResults()
				&& FVector::Dist2D(Bike.GetActorLocation(), AbandonTestPosition) < 70.
				&& (!bDuel || (RoadPilot && !RoadPilot->IsHidden()));
			if (bStory)
			{
				bOk &= Story && !Story->Garage38Modal() && !Story->Garage38Racing() && Story->Garage38HasVivy() && Bike.IsVivyRide();
			}
			else if (bDuel && bOk) bOk = Street->StartDuelForQA(0);
			else if (bOk)
			{
				bOk = Director->HasPrompt();
				if (bOk) Key = EKeys::Enter;
			}
			break;
		}
	case 9:
		bOk = SameResults() && (bStory
			? Story && !Story->Garage38Modal() && Story->Garage38HasVivy() && Bike.IsVivyRide() && Director->GetPhase() == EMFRacePhase::Idle
				&& !Bike.AreRaceControlsLocked()
			: Director->GetPhase() == EMFRacePhase::Countdown && Bike.AreRaceControlsLocked());
		break;
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble abandon QA %s step %d: %s map=%d paused=%d armed=%d phase=%d locked=%d"),
		bStory ? TEXT("story-vivy") : bDuel ? TEXT("duel-pad") : TEXT("countdown-keyboard"), AbandonTestStep, bOk ? TEXT("PASS") : TEXT("FAIL"),
		Bike.IsCityPlanOpen(), World->IsPaused(), Bike.IsRaceAbandonArmed(), static_cast<int32>(Director->GetPhase()),
		Bike.AreRaceControlsLocked());
	if (bOk && Key.IsValid())
	{
		for (EInputEvent Event : { IE_Pressed, IE_Released })
		{
			PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, Event,
				Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}
	}
	AbandonTestStep = bOk ? AbandonTestStep + 1 : 10;
	AbandonTestTime = Now + Wait;
}
#endif
void AMFOpenWorldHUD::CheckPlanInput(const AMFOpenWorldBike& Bike)
{
#if !UE_BUILD_SHIPPING
	static FString RadioQA;
	static const bool bRadioQA = FParse::Value(FCommandLine::Get(), TEXT("GrenobleRadioQA="), RadioQA);
	if (bRadioQA)
	{
		CheckLocalRadioQA(Bike, RadioQA);
		return;
	}
	static const bool bLiftQA = FParse::Param(FCommandLine::Get(), TEXT("GrenobleDirectionalLiftQA"));
	if (bLiftQA)
	{
		CheckDirectionalLiftQA(Bike);
		return;
	}
	static FString GaragePilotQA;
	static const bool bGaragePilotQA = FParse::Value(FCommandLine::Get(), TEXT("Garage38PilotSaveQA="), GaragePilotQA);
	if (bGaragePilotQA)
	{
		CheckGaragePilotQA(GaragePilotQA);
		return;
	}
	static FString SafeTeleportQA;
	static const bool bSafeTeleportQA = FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Value(FCommandLine::Get(), TEXT("GrenobleTeleportArrivalQA="), SafeTeleportQA);
	if (bSafeTeleportQA)
	{
		CheckTeleportArrivalQA(SafeTeleportQA);
		return;
	}
	static FString AbandonQA;
	static const bool bAbandonQA = FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"))
		&& FParse::Value(FCommandLine::Get(), TEXT("GrenobleAbandonQA="), AbandonQA);
	if (bAbandonQA)
	{
		CheckRaceAbandonInput(Bike, AbandonQA.Equals(TEXT("duel"), ESearchCase::IgnoreCase),
			AbandonQA.Equals(TEXT("story"), ESearchCase::IgnoreCase));
		return;
	}
	static const bool bTeleportQA = FParse::Param(FCommandLine::Get(), TEXT("GrenobleTeleportFromPlanQA"));
	if (bTeleportQA)
	{
		if (GetWorld()->GetRealTimeSeconds() < 5.f || PlanTestStep > 6) return;
		if (const auto* StoryMode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>(); StoryMode
			&& (StoryMode->Garage38Modal() || StoryMode->Garage38Racing())) return;
		const double Now = FPlatformTime::Seconds();
		if (Now < PlanTestTime) return;

		bool bOK = true;
		FKey Key;
		switch (PlanTestStep)
		{
		case 0: Key = EKeys::Gamepad_Special_Right; break;
		case 1:
			bOK = Bike.IsCityPlanOpen() && GetWorld()->IsPaused();
			Key = EKeys::Gamepad_FaceButton_Top;
			break;
		case 2:
			bOK = !Bike.IsCityPlanOpen() && !GetWorld()->IsPaused() && Bike.IsTeleportMenuOpen()
				&& Bike.GetTeleportEntries().Num() > 1;
			Key = EKeys::Gamepad_DPad_Down;
			break;
		case 3:
			if (TActorIterator<AMFGrenobleMap> Map(GetWorld()); Map && Bike.GetTeleportEntries().IsValidIndex(Bike.GetTeleportIndex()))
			{
				const int32 P = Bike.GetTeleportEntries()[Bike.GetTeleportIndex()];
				bOK = Map->GetPlaces().IsValidIndex(P);
				if (bOK)
				{
					FTransform Resolved;
					bOK = Bike.FindCityArrival(**Map, Map->GetPlaces()[P], Resolved);
					if (bOK) PlanTeleportTarget = Resolved.GetLocation();
				}
			}
			else bOK = false;
			bOK &= FVector::Dist2D(Bike.GetActorLocation(), PlanTeleportTarget) > 500.f;
			Key = EKeys::Gamepad_FaceButton_Bottom;
			break;
		case 4:
			bOK = !Bike.IsTeleportMenuOpen() && FVector::Dist2D(Bike.GetActorLocation(), PlanTeleportTarget) < 70.f;
			Key = EKeys::Gamepad_FaceButton_Top;
			break;
		case 5:
			bOK = Bike.IsTeleportMenuOpen() && !GetWorld()->IsPaused();
			Key = EKeys::Gamepad_FaceButton_Top;
			break;
		case 6:
			bOK = !Bike.IsTeleportMenuOpen() && !Bike.IsCityPlanOpen() && !GetWorld()->IsPaused();
			break;
		}
		UE_LOG(LogTemp, Display, TEXT("Plan teleport QA step %d: %s map=%d paused=%d picker=%d"),
			PlanTestStep, bOK ? TEXT("PASS") : TEXT("FAIL"), Bike.IsCityPlanOpen(), GetWorld()->IsPaused(), Bike.IsTeleportMenuOpen());
		PlanTestStep = bOK ? PlanTestStep + 1 : 7;
		PlanTestTime = Now + 0.4;
		if (bOK && Key.IsValid())
		{
			for (EInputEvent Event : { IE_Pressed, IE_Released })
			{
				GetOwningPlayerController()->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, Event,
					Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
			}
		}
		return;
	}
#endif
	// Use real time so the same test can also close the paused map.
	static const bool bQA = FParse::Param(FCommandLine::Get(), TEXT("GrenobleMapQA"));
	if (!bQA || GetWorld()->GetRealTimeSeconds() < 5.f || PlanTestStep >= 7) return;
	const double Now = FPlatformTime::Seconds();
	if (Now < PlanTestTime) return;
	const FKey Keys[] = { EKeys::Gamepad_Special_Right, EKeys::Invalid, EKeys::Gamepad_DPad_Up,
		EKeys::Gamepad_DPad_Right, EKeys::Invalid, EKeys::Gamepad_Special_Right, EKeys::Invalid };
	UE_LOG(LogTemp, Display, TEXT("Plan QA step %d: open=%d paused=%d zoom=%d layer=%d"), PlanTestStep,
		Bike.IsCityPlanOpen(), GetWorld()->IsPaused(), Bike.PlanZoom(), Bike.PlanLayer());
	const FKey Key = Keys[PlanTestStep];
	if (Key.IsValid())
	{
		for (EInputEvent Event : { IE_Pressed, IE_Released })
		{
			GetOwningPlayerController()->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, Event,
				Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
		}
	}
	else if (PlanTestStep != 6) FScreenshotRequest::RequestScreenshot(false);
	++PlanTestStep;
	PlanTestTime = Now + 1.;
}

void AMFOpenWorldHUD::DrawCityPlan(const AMFOpenWorldBike& Bike)
{
	TActorIterator<AMFGrenobleMap> City(GetWorld());
	if (!City) return;
	if (!bPlanLoaded)
	{
		bPlanLoaded = true;
		CityPlanTexture = FImageUtils::ImportFileAsTexture2D(FPaths::ProjectContentDir() / TEXT("NossenData/Grenoble/grenoble_plan.png"));
	}
	const float W = Canvas->SizeX, H = Canvas->SizeY;
	const float U = FMath::Min(W / 1100.f, H / 740.f);
	const float Size = FMath::Min(H, W - 362.f * U);
	const float X = (W - Size + 362.f * U) * 0.5f;
	const float Y = (H - Size) * 0.5f;
	const float L = X - 338.f * U;
	const float Zoom = 1 << Bike.PlanZoom();
	const int32 Layer = Bike.PlanLayer();
	const FLinearColor Ink(0.005f, 0.011f, 0.023f), Text(0.91f, 0.95f, 1.f), Muted(0.4f, 0.55f, 0.7f);
	const FLinearColor Mint(0.08f, 0.96f, 0.74f), Gold(1.f, 0.65f, 0.08f), Blue(0.18f, 0.63f, 1.f), Pink(1.f, 0.21f, 0.34f);
	const FLinearColor Colors[] = { Mint, Pink, Blue, Gold, FLinearColor(.72f,.32f,1.f) };
	const TCHAR* Titles[] = { TEXT("Tout afficher"), TEXT("Départs de course"), TEXT("Garages et concessions"), TEXT("Stations-service"), TEXT("Pilotes de duel") };
	UFont* Font = GEngine->GetMediumFont();
	const auto Label = [&](const FString& S, float Row, FLinearColor Color, float Scale = 1.12f)
	{
		DrawText(S, Color, L, Y + U * Row, Font, U * Scale);
	};
	const FVector O = City->ToWorld(0.,0.,0.);
	const FVector E = (City->ToWorld(1.,0.,0.) - O).GetSafeNormal();
	const FVector N = (City->ToWorld(0.,1.,0.) - O).GetSafeNormal();
	const auto UV = [&](const FVector& World)
	{
		const FVector D = World - O;
		return FVector2D(0.5 + D.Dot(E) / 740000., 0.5 - D.Dot(N) / 740000.);
	};
	const FVector Here = Bike.GetActorLocation();
	const FVector2D Me = UV(Here);
	const double Span = 1. / Zoom;
	const FVector2D Corner(FMath::Clamp(Me.X - Span/2, 0., 1.-Span), FMath::Clamp(Me.Y - Span/2, 0., 1.-Span));
	const auto Point = [&](FVector World) { return FVector2D(X,Y) + (UV(World) - Corner) * (Size * Zoom); };
	const auto Inside = [&](FVector2D P) { return P.X > X+8*U && P.Y > Y+8*U && P.X < X+Size-8*U && P.Y < Y+Size-8*U; };
	const auto Disc = [&](FVector2D P, float R, FLinearColor Color)
	{
		Canvas->K2_DrawPolygon(nullptr, P, FVector2D(R*U, R*U), 24, Color);
	};
	const auto Pin = [&](FVector2D P, int32 Category)
	{
		Disc(P, 8, Ink);
		Disc(P, 6, Colors[Category]);
		if (Category == 4) Disc(P, 4.f, Ink);
		if (Category == 1) Disc(P, 2.8f, Ink);
		if (Category == 2) DrawRect(Ink,P.X-2.6*U,P.Y-2.6*U,5.2*U,5.2*U);
	};
	DrawRect(Ink,0,0,W,H);
	if (CityPlanTexture)
		DrawTexture(CityPlanTexture,X,Y,Size,Size,Corner.X,Corner.Y,Span,Span,FLinearColor::White,BLEND_Opaque);
	else DrawCentred(TEXT("Plan absent · build_grenoble_plan.py"), Text, X+Size/2, Y+Size*.2f, Font, U);
	for (int32 i=1;i<6;++i)
	{
		const float D = Size*i/6.f;
		DrawRect(FLinearColor(.35f,.48f,.65f,.14f), X+D,Y,1,Size);
		DrawRect(FLinearColor(.35f,.48f,.65f,.14f), X,Y+D,Size,1);
	}
	FString Nearest;
	double Best = TNumericLimits<double>::Max();
	TArray<FBox2D> Labels;
	Labels.Emplace(FVector2D(X+Size-62*U,Y), FVector2D(X+Size,Y+79*U));
	Labels.Emplace(FVector2D(X,Y+Size-58*U), FVector2D(X+Size/7+45*U,Y+Size));
	const FVector2D PlayerPoint = Point(Here);
	Labels.Emplace(PlayerPoint - FVector2D(19,19)*U,PlayerPoint + FVector2D(19,19)*U);
	const auto Place = [&](FVector World, int32 Category, const FString& Name)
	{
		if (Layer && Layer != Category) return;
		const FVector2D P = Point(World);
		if (Inside(P)) Pin(P,Category);
		if (Layer && Inside(P) && !Name.IsEmpty())
		{
			float TW=0.f, TH=0.f;
			GetTextSize(Name, TW, TH, Font, U*.96f);
			for (double DX : {11.*U, -TW-21.*U})
			{
				const FVector2D At = P + FVector2D(DX,-TH*.5-3*U);
				const FBox2D Box(At, At + FVector2D(TW+10*U, TH+6*U));
				if (!Inside(Box.Min) || !Inside(Box.Max) ||
					Labels.ContainsByPredicate([&](const FBox2D& Other){ return Other.Intersect(Box); })) continue;
				Labels.Add(Box);
				DrawRect(Ink,At.X,At.Y,TW+10*U,TH+6*U);
				DrawText(Name,Text,At.X+5*U,At.Y+3*U,Font,U*.96f);
				break;
			}
		}
		const double Dist = FVector::Dist2D(Here,World)/100.;
		if (Dist < Best) { Best=Dist; Nearest=Name; }
	};
	for (const FMFGrenoblePlace& P : City->GetPlaces())
	{
		if (P.Kind == EMFGrenoblePlaceKind::Station) Place(City->GetRoadTransform(P).GetLocation(),3,P.Name);
		else if (P.Kind == EMFGrenoblePlaceKind::Garage || P.Kind == EMFGrenoblePlaceKind::Dealer || P.Kind == EMFGrenoblePlaceKind::Parts)
			Place(City->GetRoadTransform(P).GetLocation(),2,P.Name);
	}
	FString Goal;
	const auto Target = [&](FVector World, FLinearColor Color)
	{
		FVector2D P = Point(World);
		P.X = FMath::Clamp(P.X, X+12.*U, X+Size-12.*U);
		P.Y = FMath::Clamp(P.Y, Y+12.*U, Y+Size-12.*U);
		Disc(P,12,Ink); Disc(P,10,Color); Disc(P,6,Ink); Disc(P,3,Color);
	};
	if (TActorIterator<AMFRaceDirector> Director(GetWorld()); Director && Director->IsGrenoble())
	{
		TArray<FVector> Route;
		FVector Next, Rival;
		if (Director->GetRaceMapWorld(Route,Next,Rival))
		{
			for (int32 i=1;i<Route.Num();++i)
			{
				const FVector2D A=Point(Route[i-1]), B=Point(Route[i]);
				if (Inside(A) && Inside(B)) DrawLine(A.X,A.Y,B.X,B.Y,Mint,3*U);
			}
			Target(Next,Mint);
			Goal=TEXT("Prochain point de contrôle");
		}
		else for (const auto& Event : Director->GetEvents())
			if (Event.PointsM.Num()) Place(Director->ToWorld(Event.PointsM[0]),1,Event.Name);
	}
	if (TActorIterator<AMFStreetRacers> Street(GetWorld()); Street && (!Layer || Layer == 4))
	{
		for (int32 i=0; i<Street->GetRacerCount(); ++i)
		{
			FMFStreetRacerView Rider;
			if (Street->GetRacerView(i,Rider) && !Rider.bDueling) Place(Rider.World,4,Rider.Name);
		}
		if (Layer == 4)
			Label(!Street->AreDuelsOn() ? TEXT("Duels désactivés · H / Share") :
				(Bike.HasPassenger() || Bike.HasCargo()) ? TEXT("Termine ton service") :
				TEXT("Approche puis Croix / A / E"),561,Mint,1.f);
	}
	if (TActorIterator<AMFTaxiService> Taxi(GetWorld()); Goal.IsEmpty() && Taxi && Taxi->GetPhase()!=EMFTaxiPhase::Off)
	{
		Target(Taxi->GetGoalLocation(),Mint);
		Goal=Taxi->GetTargetName();
	}
	if (TActorIterator<AMFPoliceChase> Patrol(GetWorld()); Patrol && Patrol->IsChasing())
		Target(Patrol->GetActorLocation(),Pink);
	FVector2D P = Point(Here);
	P.X = FMath::Clamp(P.X,X+16.*U,X+Size-16.*U);
	P.Y = FMath::Clamp(P.Y,Y+16.*U,Y+Size-16.*U);
	Disc(P,17,Ink); Disc(P,14,Mint);
	const FVector F=Bike.GetActorForwardVector();
	DrawArrow(FMath::RadiansToDegrees(FMath::Atan2(F.Dot(E),F.Dot(N))),P.X,P.Y,10*U,Ink,2.7f*U);
	DrawRect(Ink,X+Size-57*U,Y+14*U,42*U,60*U);
	DrawArrow(0,X+Size-36*U,Y+31*U,11*U,Text,2*U);
	DrawCentred(TEXT("N"),Text,X+Size-36*U,Y+44*U,Font,U);
	const int32 Metres = 1000 / static_cast<int32>(Zoom);
	const float Bar = Size * Metres * Zoom / 7400.f;
	DrawRect(Ink,X+14*U,Y+Size-52*U,Bar+28*U,40*U);
	DrawText(FString::Printf(TEXT("%d m"),Metres),Text,X+27*U,Y+Size-50*U,Font,U);
	DrawRect(Text,X+27*U,Y+Size-25*U,Bar,2*U);
	Label(TEXT("MOTORFIGHTERZ   /   PAUSE"),38,Mint,1.f);
	DrawText(TEXT("Grenoble"),Text,L,Y+74*U,GEngine->GetLargeFont(),U*2.15f);
	Label(FString::Printf(TEXT("PLAN DE VILLE     /     ZOOM  ×%d"),static_cast<int>(Zoom)),144,Muted,1.f);
	for (int32 i=0;i<5;++i)
	{
		const float Row=201.f+i*43.f;
		if (Layer==i) DrawRect(FLinearColor(.025f,.055f,.087f),L-10*U,Y+(Row-8)*U,309*U,39*U);
		Pin(FVector2D(L+12*U,Y+(Row+10)*U),i);
		DrawText(Titles[i],Layer==i ? Text : Muted,L+34*U,Y+Row*U,Font,U*1.14f);
	}
	const auto NameLine=[&](FString Name,float Row)
	{
		float A=0,B=0;
		GetTextSize(Name,A,B,Font,1.f);
		DrawText(Name,Text,L,Y+Row*U,Font,U*FMath::Min(1.22f,298.f/FMath::Max(1.f,A)));
	};
	Label(TEXT("OBJECTIF"),407,Mint,.96f);
	NameLine(Goal.IsEmpty() ? FString(TEXT("Balade libre")) : Goal,431);
	if (!Nearest.IsEmpty())
	{
		Label(FString::Printf(TEXT("À PROXIMITÉ     /     %.0f m"),Best),489,Muted,.96f);
		NameLine(Nearest,513);
	}
	Label(TEXT("Haut / bas    ·    Molette     Zoom"),603,Muted,1.02f);
	Label(TEXT("Gauche / droite    ·    Début / Fin     Filtre"),633,Muted,.95f);
	if (Bike.CanOpenCityTeleport()) Label(TEXT("TRIANGLE / Y / R : destinations"),660,Mint,1.f);
	Label(TEXT("START   /   M      Reprendre"),690,Mint,1.1f);
	const FString Sources(TEXT("© OpenStreetMap contributors · Overture Maps Foundation · openstreetmap.org/copyright"));
	float SW = 0.f, SH = 0.f;
	GetTextSize(Sources, SW, SH, Font, 1.f);
	const float SU = FMath::Min(0.90f * U, (Size - 24.f * U) / FMath::Max(1.f, SW));
	const float SY = Y + Size - 22.f * U;
	DrawRect(FLinearColor(.005f, .011f, .023f, .94f), X, SY - 2.f * U, Size, 24.f * U);
	DrawText(Sources, Text, X + 10.f * U, SY, Font, SU);
	if (TActorIterator<AMFRaceDirector> Race(GetWorld()); Race && Race->CanAbandonEvent())
	{
		const bool bConfirm = Bike.IsRaceAbandonArmed();
		const FLinearColor Background = bConfirm ? FLinearColor(.29f,.07f,.04f) : FLinearColor(.082f,.035f,.043f);
		DrawRect(Background, L-10*U, Y+543*U, 309*U, 49*U);
		Label(bConfirm ? TEXT("Confirmer l'abandon ?") : TEXT("Abandonner la course"), 546, bConfirm ? Gold : Text, 1.12f);
		Label(bConfirm ? TEXT("ROND / B / SUPPR : confirmer") : TEXT("ROND / B / SUPPR"), 569, bConfirm ? Gold : Pink, .9f);
	}
}
