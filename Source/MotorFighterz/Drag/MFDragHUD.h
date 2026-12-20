// MotorFighterz — prototype HUD drawn on the canvas: garage screen, tacho, lights, shift rating, result.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MFDragHUD.generated.h"

class AMFDragPlayerController;
class AMFDragRaceManager;
class UMFGarageSubsystem;

UCLASS()
class MOTORFIGHTERZ_API AMFDragHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	/** Race time predictions shown in the garage, recomputed only when money, parts or selection change. */
	struct FGarageCache
	{
		bool bValid = false;
		uint32 Key = 0;
		float BestTimeS = 0.f;
		float OpponentTimeS = 0.f;
		float PreviewTimeS = -1.f;
		float TopSpeedKmh = 0.f;
		float PreviewTopSpeedKmh = 0.f;
	};

	AMFDragRaceManager* GetRaceManager() const;

	void DrawGarage(const AMFDragPlayerController& PC, const UMFGarageSubsystem& Garage);
	void RefreshGarageCache(const AMFDragPlayerController& PC, const UMFGarageSubsystem& Garage);
	void DrawTacho(const AMFDragRaceManager& Race, float X, float Y, float W, float H);
	void DrawLights(const AMFDragRaceManager& Race, float CenterX, float Y);
	void DrawProgress(const AMFDragRaceManager& Race, float X, float Y, float W);
	void DrawShiftRating(const AMFDragRaceManager& Race, float CenterX, float Y);
	void DrawResult(const AMFDragRaceManager& Race);
	void DrawCentered(const FString& Text, const FLinearColor& Color, float CenterX, float Y, UFont* Font, float Scale = 1.f, bool bPanel = false);

	FGarageCache GarageCache;
};
