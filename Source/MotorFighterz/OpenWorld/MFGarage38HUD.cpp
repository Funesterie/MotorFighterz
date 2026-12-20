#include "MFOpenWorldHUD.h"
#include "MFGrenobleGameMode.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

bool AMFOpenWorldHUD::DrawGarage38Story()
{
	const AMFGrenobleGameMode* Mode = GetWorld()->GetAuthGameMode<AMFGrenobleGameMode>();
	FMFGarage38Card Card;
	if (!Mode || !Mode->Garage38Card(Card)) return false;
	const float X = Canvas->SizeX, Y = Canvas->SizeY;
	const float U = FMath::Max(0.35f, FMath::Min(X / 1280.f, Y / 720.f));
	const float C = X * 0.5f;
	const FLinearColor Ink(0.025f, 0.035f, 0.062f, 0.94f);
	const FLinearColor Cyan(0.31f, 0.83f, 1.0f);
	const FLinearColor Pink(0.96f, 0.27f, 0.55f);
	const FLinearColor White(0.94f, 0.94f, 0.99f);
	const FLinearColor Dim(0.62f, 0.67f, 0.78f);
	UFont* Big = GEngine->GetLargeFont();
	UFont* Small = GEngine->GetMediumFont();
	if (Card.bStartup)
	{
		const float W = FMath::Min(X - 36.f * U, 920.f * U);
		const float H = 250.f * U;
		const float At = (Y - H) * .55f;
		DrawRect(FLinearColor(.01f,.018f,.035f,.46f), 0.f, 0.f, X, Y);
		DrawRect(Ink, C - W * .5f, At, W, H);
		DrawRect(Cyan, C - W * .5f, At, W, 2.f * U);
		DrawCentred(Card.Kicker, Cyan, C, At + 15.f * U, Small, 1.02f * U);
		DrawCentred(Card.Title, White, C, At + 36.f * U, Big, 2.4f * U);
		DrawCentred(Card.LineA, White, C, At + 92.f * U, Small, 1.14f * U);
		DrawCentred(Card.LineB, Dim, C, At + 121.f * U, Small, .94f * U);
		const FString Options[] = {Card.OptionA, Card.OptionB, Card.OptionC};
		for (int32 I = 0; I < UE_ARRAY_COUNT(Options); ++I)
		{
			const bool bSelected = I == Card.Selection;
			const float CW = W * .295f, Mid = C + (I - 1) * W * .31f;
			DrawRect(bSelected ? FLinearColor(.12f,.29f,.37f,.98f) : FLinearColor(.075f,.10f,.15f,.96f),
				Mid - CW * .5f, At + 157.f * U, CW, 45.f * U);
			if (bSelected) DrawRect(Cyan, Mid - CW * .5f, At + 157.f * U, 3.f * U, 45.f * U);
			DrawCentred(Options[I], bSelected ? Cyan : Dim, Mid, At + 169.f * U, Small, 1.05f * U);
		}
		DrawCentred(Card.Hint, Cyan, C, At + 221.f * U, Small, .91f * U);
		DrawCentred(TEXT("Carte : © OpenStreetMap contributors · Overture Maps Foundation"),
			White, C, Y - 47.f * U, Small, .92f * U);
		DrawCentred(TEXT("openstreetmap.org/copyright · Relief Copernicus DEM · Détails dans CREDITS.md"),
			Dim, C, Y - 26.f * U, Small, .82f * U);
		return true;
	}
	if (Card.bLetterbox)
	{
		DrawRect(FLinearColor::Black, 0, 0, X, 56.f * U);
		DrawRect(FLinearColor::Black, 0, Y - 64.f * U, X, 64.f * U);
	}
	if (Card.bPilotGallery)
	{
		// Reserve only the bottom strip for the selector; faces and bikes stay in the shot above it.
		const float W = FMath::Min(X - 36.f * U, 760.f * U);
		const float H = (Card.LineB.IsEmpty() ? 116.f : 139.f) * U;
		const float At = Y - H - 19.f * U;
		const bool bVivy = Card.Selection == 1;
		const FLinearColor Active = bVivy ? Pink : Cyan;
		DrawRect(Ink, C - W * .5f, At, W, H);
		DrawRect(Active, C - W * .5f, At, W, 2.f * U);
		DrawCentred(Card.Title, Dim, C, At + 7.f * U, Small, 0.8f * U);
		DrawCentred(Card.LineA, White, C, At + 24.f * U, Big, 1.15f * U);
		for (int32 I = 0; I < 2; ++I)
		{
			const bool bSelected = I == Card.Selection;
			const float CW = W * 0.46f, Mid = C + (I == 0 ? -1.f : 1.f) * W * .24f;
			DrawRect(bSelected ? FLinearColor(0.17f, 0.15f, 0.24f, 1.f) : FLinearColor(0.07f, 0.09f, 0.13f, .96f),
				Mid - CW * .5f, At + 53.f * U, CW, 35.f * U);
			if (bSelected) DrawRect(Active, Mid - CW * .5f, At + 53.f * U, 3.f * U, 35.f * U);
			DrawCentred(I == 0 ? Card.OptionA : Card.OptionB, bSelected ? Active : Dim, Mid, At + 61.f * U, Small, .94f * U);
		}
		if (!Card.LineB.IsEmpty()) DrawCentred(Card.LineB, Pink, C, At + 92.f * U, Small, .86f * U);
		DrawCentred(Card.Hint, Dim, C, At + H - 20.f * U, Small, .83f * U);
		return true;
	}
	const bool bChoice = Card.Selection != INDEX_NONE;
	const float W = FMath::Min(X - 36.f * U, 760.f * U);
	const float H = (bChoice ? 218.f : 164.f) * U;
	const float At = Y - H - (Card.bLetterbox ? 69.f : 29.f) * U;
	DrawRect(Ink, C - W * 0.5f, At, W, H);
	DrawRect(Pink, C - W * 0.5f, At, W, 2.f * U);
	DrawCentred(Card.Kicker, Cyan, C, At + 13.f * U, Small, 0.9f * U);
	DrawCentred(Card.Title, White, C, At + 37.f * U, Big, 1.7f * U);
	DrawCentred(Card.LineA, White, C, At + 79.f * U, Small, 1.02f * U);
	DrawCentred(Card.LineB, Dim, C, At + 105.f * U, Small, 0.96f * U);
	if (bChoice)
	{
		for (int32 I = 0; I < 2; ++I)
		{
			const bool bSelected = I == Card.Selection;
			const float CW = W * 0.46f, Mid = C + (I == 0 ? -1.f : 1.f) * W * 0.24f;
			DrawRect(bSelected ? FLinearColor(0.12f, 0.27f, 0.34f, 0.98f) : FLinearColor(0.07f, 0.09f, 0.13f, 0.96f),
				Mid - CW * 0.5f, At + 139.f * U, CW, 40.f * U);
			if (bSelected) DrawRect(Cyan, Mid - CW * 0.5f, At + 139.f * U, 3.f * U, 40.f * U);
			DrawCentred(I == 0 ? Card.OptionA : Card.OptionB, bSelected ? Cyan : Dim, Mid, At + 149.f * U, Small, 0.99f * U);
		}
	}
	DrawCentred(Card.Hint, Cyan, C, At + H - 25.f * U, Small, 0.83f * U);
	return true;
}
