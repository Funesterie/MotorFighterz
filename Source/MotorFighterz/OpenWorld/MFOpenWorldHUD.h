// MotorFighterz — open-world HUD: speed, gear, rev bar, nitrous tank and controls.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MFBikeTypes.h"
#include "MFOpenWorldHUD.generated.h"

class AMFCityGarage;
class UMFGarageSubsystem;

UCLASS()
class MOTORFIGHTERZ_API AMFOpenWorldHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	bool DrawGarage38Story();

private:
	void DrawCityPlan(const class AMFOpenWorldBike& Bike);
	void CheckPlanInput(const class AMFOpenWorldBike& Bike);
	UPROPERTY(Transient)
	TObjectPtr<class UTexture2D> CityPlanTexture;
	bool bPlanLoaded = false;
	double PlanTestTime = -1.;
#if !UE_BUILD_SHIPPING
	void CheckRaceAbandonInput(const class AMFOpenWorldBike& Bike, bool bDuel, bool bStory);
	int32 AbandonTestStep = 0;
	double AbandonTestTime = 0.;
	int32 AbandonTestMoney = 0;
	int32 AbandonTestStats = 0;
	float AbandonTestBest = 0.f;
	FVector AbandonTestPosition = FVector::ZeroVector;
	void CheckLocalRadioQA(const class AMFOpenWorldBike& Bike, const FString& Mode);
	void CheckControllerRadioQA(const class AMFOpenWorldBike& Bike);
	int32 RadioQAStep = 0;
	double RadioQANext = 0.;
	double RadioQADeadline = 0.;
	int64 RadioQABytes = 0;
	void CheckDirectionalLiftQA(const class AMFOpenWorldBike& Bike);
	int32 LiftQACase = 0;
	int32 LiftQAPhase = 0;
	int32 LiftQAPassed = 0;
	FTransform LiftQARoad;
	double LiftQANext = 0.;
	float LiftQAWheel = 0.f;
	float LiftQAStop = 0.f;
	float LiftQAMinKmh = 0.f;
	bool bLiftQAPose = false;
	bool bLiftQAAir = false;
	bool bLiftQAMenu = false;
	void CheckGaragePilotQA(const FString& Mode);
	int32 PilotQAStage = 0;
	int32 PilotQARosterIndex = 0;
	int32 PilotQARosterPassed = 0;
	int32 PilotQACash = 0;
	int32 PilotQALevel = 0;
	double PilotQANext = 0.;
	void CheckTeleportArrivalQA(const FString& Mode);
	TArray<int32> TeleportQAPlaces;
	TWeakObjectPtr<AActor> TeleportQABlocker;
	FTransform TeleportQAExpected;
	FVector TeleportQAStart = FVector::ZeroVector;
	int32 TeleportQAStep = 0;
	int32 TeleportQAPosition = 0;
	int32 TeleportQAPassed = 0;
	int32 TeleportQAAdjusted = 0;
	int32 TeleportQACash = 0;
	float TeleportQAPeakKmh = 0.f;
	double TeleportQANext = 0.;
	double TeleportQATimeout = 0.;
	bool bTeleportQAArrival = false;
	bool bTeleportQABlocked = false;
	bool bTeleportQARealPole = false;
#endif
	int32 PlanTestStep = 0;
	FVector PlanTeleportTarget = FVector::ZeroVector;
	void DrawEcho(const class AMFOpenWorldBike& Bike, float FontU, UFont* Small);
	void DrawGarage(float FontU, UFont* Big, UFont* Small);
	void DrawGaragePilotPicker(const AMFCityGarage& Workshop, const UMFGarageSubsystem& Garage, UFont* Big, UFont* Small);
	/** Colour-part dealer: its shelf against the parts on the bike, or what it takes to open it. */
	void DrawConcession(const AMFCityGarage& Shop, const UMFGarageSubsystem& Garage, UFont* Big, UFont* Small);
	/** Parts won and concessions unlocked, for a few seconds at the top of the screen. */
	void DrawNotices(const UMFGarageSubsystem& Garage, float FontU, UFont* Big, UFont* Small);
	/** Trick in progress, running combo (points x multiplier, chain, time left), banked or lost combo. */
	void DrawTricks(const class AMFOpenWorldBike* Bike, float FontU, UFont* Big, UFont* Small);
	/** Meeting-point prompt, countdown, race clock and arrow, results. */
	void DrawRace(float FontU, UFont* Big, UFont* Small);
	/** North-up map of the city: roads, meeting points, the rider; during a race the route, next checkpoint and rival. */
	void DrawMinimap(float FontU, UFont* Small);
	/** Grenoble: north-up radar 1.5 km around the bike with the dealers, the garage, the stations and the taxi target. */
	void DrawGrenobleRadar(const class AMFOpenWorldBike& Bike, float FontU, UFont* Small);
	/** Grenoble, R / Triangle: the places to jump to, nearest first, dealers and shops or petrol stations. */
	void DrawTeleportMenu(const class AMFOpenWorldBike& Bike, float FontU, UFont* Big, UFont* Small);
	/** The taxi client: who, where to, how far, the time for the tip, an arrow towards the marker. */
	void DrawTaxi(const class AMFOpenWorldBike& Bike, float FontU, UFont* Small);
	/** A patrol car on a delivery's tail: how far, the CONTRÔLE and FUITE meters, blue flashes at the screen's edges. */
	void DrawPolice(const class AMFOpenWorldBike& Bike, float FontU, UFont* Small);
	/** Arrow centred here, pointing BearingDeg from straight up (clockwise). */
	void DrawArrow(float BearingDeg, float CentreX, float CentreY, float Radius, const FLinearColor& Color, float Thick);
	void DrawCentred(const FString& Text, const FLinearColor& Color, float CentreX, float Y, UFont* Font, float Scale);
	static FString FormatTime(float Seconds);

	/** Stats with and without the concession part under the cursor: worked out once per change. */
	FString ConcessionPreviewKey;
	FMFBikeStats ConcessionNow;
	FMFBikeStats ConcessionAfter;
};
