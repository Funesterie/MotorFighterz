// MotorFighterz — rideable bike for the open world (arcade, keyboard or pad).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "MFFreeRideDynamics.h"
#include "MFTrickSystem.h"
#include "MFOpenWorldBike.generated.h"

class AMFDragRider;
class UMFBikeDefinition;
class UBoxComponent;
class AMFGrenobleMap;
struct FMFGrenoblePlace;
class UCameraComponent;
class UAudioComponent;
class USpringArmComponent;
class UInstancedStaticMeshComponent;
class USpotLightComponent;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * The garage's current vehicle (look, parts, stats) ridden freely. FMFFreeRideDynamics computes
 * speed, yaw rate and lean; this pawn integrates them, slides along walls, follows the ground and
 * poses an AMFDragRider (the same puppet as the drag race) on top.
 *
 * Keys (QWERTY and AZERTY): W or Z/Up throttle, S/Down brake then reverse, A or Q/D or Left/Right steer, Shift or N nitrous,
 * F/Ctrl front brake, Space rear brake, R respawn, Enter/E interact, G garage nearby.
 * PS4: R2 throttle, L2 front brake, Square rear brake, L1 reverse, left stick steer,
 * Circle nitrous, Triangle respawn, Cross interact; R2 + right stick back wheelies, L2 + forward stoppies.
 * T + I/K/J/L does the same on keyboard. In the garage D-pad/L1/R1 navigate; C/Triangle paints.
 * Tricks (FMFTrickSystem): L3 / R3 / both (U / O / both on the keyboard), R1 + right stick on one
 * wheel or in the air. Ramps and hills launch the bike: it flies, lands, and bails if a pose is held.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFOpenWorldBike : public APawn
{
	GENERATED_BODY()

public:
	AMFOpenWorldBike();

	virtual void Tick(float DeltaS) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	/** Drives the bike from outside (tests, remote checks) until ClearDebugInput. */
	UFUNCTION(BlueprintCallable, Category = "Ride")
	void SetDebugInput(float Throttle, float Brake, float Steer, bool bNitro);

	UFUNCTION(BlueprintCallable, Category = "Ride")
	void ClearDebugInput();
	UFUNCTION(BlueprintCallable, Category = "Ride")
	void SetDebugBrakes(float Front, float Rear);
	UFUNCTION(BlueprintCallable, Category = "Ride")
	void SetDebugStunt(bool bEnabled, float Pitch, float Lean);
	/** Holds L3 / R3 from outside (tests, remote checks) while debug input is on. */
	UFUNCTION(BlueprintCallable, Category = "Ride")
	void SetDebugTrickButtons(bool bLeft, bool bRight);

	const FMFTrickSystem& GetTricks() const { return Tricks; }
	UFUNCTION(BlueprintPure, Category = "Ride")
	bool IsAirborne() const { return bAirborne; }
	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetAirTime() const { return bAirborne ? AirTimeS : 0.f; }
	UFUNCTION(BlueprintPure, Category = "Ride")
	FString GetRadioDisplayText() const;
	FString GetTrickName() const { return FMFTrickSystem::TrickName(Tricks.GetTrick(), Tricks.IsOnWheelie()); }
	UFUNCTION(BlueprintPure, Category = "Ride")
	int64 GetTrickScore() const { return Tricks.GetTotalScore(); }
	UFUNCTION(BlueprintCallable, Category = "Garage")
	void RefreshFromGarage();
	void SetGarageView(bool bOpen);
	/** Give the taller mounted pilot headroom only while its picker is shown. */
	void SetGaragePilotPickerView(bool bOpen);

	/** Opt-in cosmetic lighting and default kit for the Mission Echo Beta. */
	void EnableNossenVehicleLook();
	bool EnableVivyRide();
	bool TryGarage38MetaPilot(bool bVivy);
	bool PreviewGaragePilot(FName PilotId);
	void SetGarage38GalleryVisible(bool bOpen);
#if !UE_BUILD_SHIPPING
	AActor* GetGarage38MetaPilotForQA() const;
	FName GetMountedMetaHumanPilotIdForQA() const;
	FName GetBikeVisualIdentityForQA() const;
	class UMFLocalRadioComponent* GetRadioForQA() const { return LocalRadio; }
	bool HasEngineAudioForQA() const;
	float GetArrowSteerForQA() const { return float(bArrowRight) - float(bArrowLeft); }
	/** Seed rolling speed only; QA supplies actual PlayerController inputs. */
	void SetLiftTestSpeedForQA(float SpeedMps) { Dynamics.SetSpeed(SpeedMps); }
#endif
	bool IsVivyRide() const { return bVivyRide; }
	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetStoppieDeg() const { return Dynamics.GetStoppieDeg(); }
	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetSlipDeg() const { return Dynamics.GetSlipDeg(); }
	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetWheelieDeg() const { return Dynamics.GetWheelieDeg(); }
	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetRiderPitch() const { return Dynamics.GetRiderPitch(); }
	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetRiderLean() const { return Dynamics.GetRiderLean(); }
	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetStuntBalance() const { return Dynamics.GetStuntBalance(); }
	UFUNCTION(BlueprintPure, Category = "Ride")
	bool IsStuntRecovering() const { return Dynamics.IsStuntRecovering(); }
	bool IsRearLocked() const { return Dynamics.IsRearLocked(); }

	/** Back to the city's start point, standing still. Abandons a race in progress. */
	UFUNCTION(BlueprintCallable, Category = "Ride")
	void Respawn();

	/** Puts the bike here, standing still (race start lines). */
	void PlaceAt(const FTransform& Start);
	/** Places the bike only when a clear rideable surface is found near this expected road position. */
	bool TryPlaceOnRoad(const FTransform& Expected);

	/** Hit by something that does not stop for it (a tram): thrown by PushCm (world, swept), stopped dead, down on its
	 *  side for KnockDownTotalS with the controls dead, the combo lost. Ignored while already down. */
	void KnockDown(const FVector& PushCm, const FString& Reason);
	bool IsKnockedDown() const { return KnockDownS > 0.f; }
	static constexpr float KnockDownTotalS = 2.4f;
	/** Ran into something standing that does not give way: pushed out by PushCm (world, swept), keeping this share of
	 *  the speed. A hard one loses the combo, as a wall does. */
	void BumpInto(const FVector& PushCm, float KeepSpeed);

	/** Grenoble, R / Triangle: the places the bike can jump to, nearest first. Tab 0: dealers and shops; tab 1:
	 *  petrol stations. The entries index AMFGrenobleMap::GetPlaces(). */
	bool IsCityPlanOpen() const { return bCityPlan; }
	bool IsRaceAbandonArmed() const { return bRaceAbandonArmed; }
	bool AreRaceControlsLocked() const { return bControlsLocked; }
	int32 PlanZoom() const { return CityZoom; }
	int32 PlanLayer() const { return CityLayer; }
	float CollisionLengthM() const { return HalfLengthM; }
	bool CanOpenCityTeleport() const;
	bool IsTeleportMenuOpen() const { return bTeleportMenu; }
	bool IsTeleportDestinationBlocked() const { return bTeleportDestinationBlocked; }
	/** Resolves bike-specific arrival geometry and departure clearance without changing gameplay state. */
	bool FindCityArrival(const AMFGrenobleMap& City, const FMFGrenoblePlace& Place, FTransform& Out) const;
	bool ProbeCityArrival(const FTransform& Candidate, FTransform& Out, FString* Obstruction = nullptr, bool bRequirePavement = false) const;
	int32 GetTeleportTab() const { return TeleportTab; }
	int32 GetTeleportIndex() const { return TeleportIndex; }
	const TArray<int32>& GetTeleportEntries() const { return TeleportEntries; }
	static constexpr int32 TeleportTabCount = 2;
	/** Opens the menu as R / Triangle would (QA). */
	void ShowTeleportMenu() { if (!bTeleportMenu) RespawnPressed(); }
#if !UE_BUILD_SHIPPING
	bool SelectTeleportPlaceForQA(int32 PlaceIndex, bool bStation);
#endif

	/** Onto the road at a place, standing still: closes a shop, gives up a race, and a taxi client aboard gets off
	 *  when the rider chose the jump (bByChoice) or only loses the tip (the river). Waits for the ground there. */
	void WarpTo(const FTransform& Where, bool bByChoice = true);

	/** Out of the river at the nearest dealer, shop or petrol station rather than back at the start. */
	void RescueToNearestPlace();

	/** The dealers' catalogue: shows another model on the bike (its look, its make's paint) until RefreshFromGarage. */
	void PreviewBike(const UMFBikeDefinition& Bike);

	/** A taxi client on the back seat. */
	void SetPassenger(bool bOn, FName ClientId = NAME_None);
	AActor* GetTaxiMetaPassengerForQA() const;
	FName GetCurrentMountedPilotId() const;
	bool HasPassenger() const { return bPassenger; }

	/** A delivery: a crate of sugar or herbal tea strapped on the back seat. */
	void SetCargo(bool bOn);
	bool HasCargo() const { return bCargo; }

	/** While locked the bike ignores the rider (countdowns). */
	UFUNCTION(BlueprintCallable, Category = "Ride")
	void SetControlsLocked(bool bLocked) { bControlsLocked = bLocked; if (bLocked) { ResetLiftShortcut(); CancelPadRadioPress(); } }

	const FMFBikeStats& GetStats() const { return Dynamics.GetStats(); }

	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetSpeedKmh() const { return Dynamics.GetSpeedMps() * 3.6f; }

	UFUNCTION(BlueprintPure, Category = "Ride")
	int32 GetGear() const { return Dynamics.GetGear(); }

	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetRpmFraction() const { return Dynamics.GetRpmFraction(); }

	UFUNCTION(BlueprintPure, Category = "Ride")
	bool HasNitro() const { return Dynamics.HasNitro(); }

	UFUNCTION(BlueprintPure, Category = "Ride")
	bool IsNitroActive() const { return Dynamics.IsNitroActive(); }

	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetNitroTank() const { return Dynamics.GetNitroTank(); }

	UFUNCTION(BlueprintPure, Category = "Ride")
	float GetLeanDeg() const { return Dynamics.GetLeanDeg(); }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float BaseFieldOfView = 80.f;

	/** Extra field of view per km/h, for a sense of speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float FieldOfViewPerKmh = 0.1f;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UBoxComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USpringArmComponent> CameraArm;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(Transient)
	TObjectPtr<AMFDragRider> Visual;
	// Remount the chosen pilot if the garage later switches back to their calibrated bike.
	bool bGarage38PilotRequested = false;
	FName RequestedPilotId;
	void RestoreGarage38MetaPilot(const struct FMFBikeLook& Look);
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> SkidMarks;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> EngineIdleAudio;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> EngineMidAudio;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> EngineHighAudio;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> MusicAudio;
	UPROPERTY(Transient)
	TObjectPtr<class UMFLocalRadioComponent> LocalRadio;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> NitroAudio;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> TireSkidAudio;

private:
	void ApplyNossenVehicleLook();
	void UpdateBrakeLight();
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> RiderFill;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> RearGlow;
	bool bBrakeLit = false;
	void RefreshNossenRiderLook();
	void EnsureNossenBikeDetails();
	void EnsureNossenRiderDetails(bool bBasePose);
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> NossenProjectorLenses;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> NossenForkDetails;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> NossenRiderArmor;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> NossenRiderSeams;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> NossenKneePads;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> NossenBikeBody;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> NossenRiderMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> NossenTailLamp;
	UPROPERTY(Transient)
	TObjectPtr<USpotLightComponent> NossenHeadBeam;
	TWeakObjectPtr<UStaticMesh> NossenLastRiderMesh;
	FMFRiderWardrobe NossenWardrobe;
	bool bNossenVehicleLook = false;
	bool bVivyRide = false;
	bool bNossenBetaLook = false;

	FMFFreeRideInput ComposeInput() const;
	FMFTrickInput ComposeTrickInput() const;
	void MoveAndSlide(float DeltaS);
	void FollowGround(float DeltaS);
	void UpdateSkidMarks();
	void UpdateRideAudio(float DeltaS);
	void UpdateTricks(float DeltaS);
	/** Pitches the puppet along the slope on the ground, along the flight path in the air. */
	void UpdateVisualPitch(float DeltaS);
	void Land();
	void LeftClickPressed();
	void LeftClickReleased() { bLeftClick = false; }
	void RightClickPressed();
	void RightClickReleased() { bRightClick = false; }

	void ThrottlePressed();
	void ThrottleReleased() { bKeyThrottle = false; }
	void BrakePressed();
	void PadReversePressed();
	void BrakeReleased() { bKeyBrake = false; }
	void FrontBrakePressed() { bKeyFrontBrake = true; }
	void FrontBrakeReleased() { bKeyFrontBrake = false; }
	void RearBrakePressed() { bKeyRearBrake = true; }
	void PadGaragePilotOrBrakePressed();
	void GaragePilotPressed();
	void RearBrakeReleased() { bKeyRearBrake = false; }
	void LeftPressed();
	void LeftReleased() { bKeyLeft = false; }
	void RightPressed();
	void RightReleased() { bKeyRight = false; }
	void ArrowPressed(int32 Direction);
	void ArrowLeftPressed() { ArrowPressed(-1); }
	void ArrowRightPressed() { ArrowPressed(1); }
	void ArrowLeftReleased() { bArrowLeft = false; }
	void ArrowRightReleased() { bArrowRight = false; }
	void NitroPressed();
	void NitroReleased() { bKeyNitro = false; }
	void PadThrottle(float Value) { PadThrottleValue = Value; }
	void PadBrake(float Value) { PadBrakeValue = Value; }
	void PadSteer(float Value) { PadSteerValue = Value; }
	void PadRiderPitch(float Value) { PadRiderPitchValue = Value; }
	void PadRiderLean(float Value) { PadRiderLeanValue = Value; }
	void UpdateLiftShortcut();
	void ResetLiftShortcut();
	void ToggleRadio();
	void NextRadioStation();
	bool CanUsePadRadio() const;
	void PadRadioUpPressed();
	void PadRadioUpReleased();
	void PadRadioLeftPressed();
	void PadRadioRightPressed();
	void CancelPadRadioPress() { PadRadioUpS = -1.; }
	double PadRadioUpS = -1.;
	void StuntPressed();
	void StuntReleased() { bKeyStunt = false; }
	void RiderForwardPressed() { bRiderForward = true; }
	void RiderForwardReleased() { bRiderForward = false; }
	void RiderBackPressed() { bRiderBack = true; }
	void RiderBackReleased() { bRiderBack = false; }
	void RiderLeftPressed() { bRiderLeft = true; }
	void RiderLeftReleased() { bRiderLeft = false; }
	void RiderRightPressed() { bRiderRight = true; }
	void RiderRightReleased() { bRiderRight = false; }
	void PaintPressed();
	void RiderPaintPressed();
	void SelectHelmetPressed();
	void SelectJacketPressed();
	void SelectPantsPressed();
	void SelectBootsPressed();
	void CycleWardrobeItem();
	void PadTrianglePressed();
	void ActionPressed();
	void RestartRacePressed();
	void AbandonRacePressed();
	void RaceBackOrNitroPressed();
	/** H / Share: street duels with the city's riders on or off. */
	void StreetDuelsPressed();
	void GaragePressed();
	void ToggleCityPlan();
	void PlanIn();
	void PlanOut();
	void PlanNext();
	void PlanPrevious();
	bool bCityPlan = false;
	bool bRaceAbandonArmed = false;
	int32 CityZoom = 0;
	int32 CityLayer = 0;
	float HalfLengthM = 0.95f;
	void FitBikeBox(const FMFBikeLook& Look);
	void MenuUp();
	void MenuDown();
	void MenuLeft();
	void MenuRight();
	void PreviousCategory();
	void NextCategory();
	/** R / Triangle: the teleport menu where the map has places, the start elsewhere; closes what is open. */
	void RespawnPressed();
	void OpenTeleportMenu();
	void CloseTeleportMenu();
	void BuildTeleportEntries();
	void TeleportMove(int32 Direction);
	void TeleportSwitchTab(int32 Direction);
	void TeleportConfirm();
	void CommitWarp(const FTransform& Where, bool bByChoice, bool bGroundVerified);

	bool bTeleportMenu = false;
	bool bTeleportDestinationBlocked = false;
	int32 TeleportTab = 0;
	int32 TeleportIndex = 0;
	TArray<int32> TeleportEntries;
	/** After a jump: where the bike is held until the ground there answers a trace (collision cooks late). */
	FTransform TeleportHold;
	float TeleportHoldS = 0.f;
	bool bPassenger = false;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> PassengerMesh;
	FName PassengerPilotId;
	bool bCargo = false;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> CargoMesh;

	FMFFreeRideDynamics Dynamics;
	FMFTrickSystem Tricks;
	FMFFreeRideInput DebugInput;
	bool bDebugLeftClick = false;
	bool bDebugRightClick = false;
	bool bLeftClick = false;
	bool bRightClick = false;
	bool bAirborne = false;
	float AirTimeS = 0.f;
	/** Up is positive, in the air. */
	float VerticalSpeedCmS = 0.f;
	/** How fast the road under the wheels rises (smoothed); becomes the take-off speed at a lip. */
	float GroundVzCmS = 0.f;
	float VisualPitchDeg = 0.f;
	FVector PreMoveLocation = FVector::ZeroVector;
	float UnderwaterS = 0.f;
	bool bWasRecovering = false;
	/** Banked combos already sent to the garage save. */
	int32 ReportedBankCount = 0;
	/** Garage loadout the dynamics were built from: a reward part changes it on the move. */
	int32 SeenLoadoutSerial = 0;
	bool bUseDebugInput = false;
	bool bControlsLocked = false;
	bool bGarageView = false;
	float GarageOrbitDeg = 130.f;
	/** Knocked down: time left on the ground, and the side it fell to (+1 right). */
	float KnockDownS = 0.f;
	float KnockSide = 1.f;

	bool bKeyThrottle = false;
	bool bKeyBrake = false;
	bool bKeyFrontBrake = false;
	bool bKeyRearBrake = false;
	bool bKeyLeft = false;
	bool bKeyRight = false;
	bool bArrowLeft = false;
	bool bArrowRight = false;
	bool bKeyNitro = false;
	bool bKeyStunt = false;
	bool bRiderForward = false;
	bool bRiderBack = false;
	bool bRiderLeft = false;
	bool bRiderRight = false;
	float PadThrottleValue = 0.f;
	float PadBrakeValue = 0.f;
	float PadSteerValue = 0.f;
	float PadRiderPitchValue = 0.f;
	float PadRiderLeanValue = 0.f;
	enum class ELiftShortcut : uint8 { None, Wheelie, Stoppie };
	ELiftShortcut LiftShortcut = ELiftShortcut::None;
	float LiftShortcutPitch = 0.f;
	bool bLiftShortcutNeedsRelease = false;

	float HeadingDeg = 0.f;
	float WheelbaseCm = 138.f;
	/** Where the delivery crate sits on this bike's back seat (FMFBikeLook::CargoOffset). */
	FVector CargoOffsetCm = FVector(25.f, 0.f, 111.f);
	FVector LastSkidPoint = FVector::ZeroVector;
	bool bWasSkidding = false;
	int32 SkidCursor = 0;
	bool bAudioNitroWasActive = false;
	float EngineStartupBlend = 0.f;
};
