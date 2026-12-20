// MotorFighterz — input for the garage screen and the drag race.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "MFBikeTypes.h"
#include "MFDragPlayerController.generated.h"

class ACameraActor;
class AMFDragRaceManager;
class UMFGarageSubsystem;

/**
 * Keys are bound directly (no input assets needed for the prototype).
 *   Garage : Up/Down or W/S choose a part, Enter buy, B buy next vehicle, P/X recolour pilot/bike, Space race.
 *   Race   : Space hold throttle (keep the needle in the green before the lights), E / Right shift up,
 *            N nitrous, Enter start, R rematch, G back to the garage (between races).
 */
UCLASS()
class MOTORFIGHTERZ_API AMFDragPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AMFDragPlayerController();

	UFUNCTION(BlueprintPure, Category = "Race")
	AMFDragRaceManager* GetRaceManager() const { return RaceManager; }

	UFUNCTION(BlueprintPure, Category = "Garage")
	bool IsInGarage() const { return bInGarage; }

	UFUNCTION(BlueprintPure, Category = "Garage")
	EMFPartCategory GetSelectedPart() const { return static_cast<EMFPartCategory>(SelectedPart); }

	/** Result of the last purchase attempt, for HUD feedback. */
	UFUNCTION(BlueprintPure, Category = "Garage")
	bool DidLastPurchaseFail() const { return bLastPurchaseFailed; }

	UFUNCTION(BlueprintCallable, Category = "Garage")
	void OpenGarage();

	UFUNCTION(BlueprintCallable, Category = "Garage")
	void LeaveGarage();

	UMFGarageSubsystem* GetGarage() const;

	/** Garage camera: slow orbit around the player's bike. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Garage|Camera")
	float GarageOrbitSpeedDeg = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Garage|Camera", meta = (ClampMin = "100"))
	float GarageOrbitRadius = 620.f;

	/** Above the middle of the bike (which is ~75 cm off the ground). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Garage|Camera")
	float GarageCameraHeight = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Garage|Camera", meta = (ClampMin = "20", ClampMax = "120"))
	float GarageFieldOfView = 55.f;

	/** How far (cm) the camera aims left of / below the bike, pushing it to the upper right of the screen. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Garage|Camera")
	FVector2D GarageFramingOffset = FVector2D(115.f, 25.f);

	/** Seconds of camera blend when entering or leaving the garage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Garage|Camera", meta = (ClampMin = "0"))
	float GarageBlendS = 0.9f;

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaS) override;

private:
	void ThrottlePressed();
	void ThrottleReleased();
	void ShiftPressed();
	void NitroPressed();
	void ConfirmPressed();
	void RematchPressed();
	void GaragePressed();
	/** V: back to the open-world city, at the drag meeting point. */
	void CityPressed();
	void NavUp();
	void NavDown();
	void PreviousBike();
	void NextBike();
	void PreviousCategory();
	void NextCategory();
	void SelectSupermotard();
	void SelectScooter();
	void SelectCross();
	void BuyNextVehicle();
	void CycleRiderPaint();
	void CycleBikePaint();
	void SelectCollectionCategory(EMFVehicleCategory Category);
	void RefreshGarageSelection();
	bool FindRaceManager();
	bool IsBetweenRaces() const;
	bool EnsureGarageCamera();
	void UpdateGarageCamera(float DeltaS);

	UPROPERTY(Transient)
	TObjectPtr<AMFDragRaceManager> RaceManager;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> GarageCamera;

	/** Starts on the front-right three-quarter, exhaust side. */
	float GarageOrbitDeg = 40.f;

	bool bViewTargetSet = false;
	bool bInGarage = true;
	bool bLastPurchaseFailed = false;
	int32 SelectedPart = 0;
};
