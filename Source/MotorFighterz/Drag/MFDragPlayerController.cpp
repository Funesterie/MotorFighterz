// MotorFighterz — input for the garage screen and the drag race.

#include "MFDragPlayerController.h"

#include "Kismet/GameplayStatics.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"
#include "MFBikeDefinition.h"
#include "MFDragRaceManager.h"
#include "MFDragRider.h"
#include "MFGarageSubsystem.h"

AMFDragPlayerController::AMFDragPlayerController()
{
	bShowMouseCursor = false;
}

void AMFDragPlayerController::BeginPlay()
{
	Super::BeginPlay();
	SetInputMode(FInputModeGameOnly());
	FindRaceManager();
	// Without a garage there is nothing to show before racing.
	bInGarage = GetGarage() != nullptr;
}

bool AMFDragPlayerController::FindRaceManager()
{
	if (!RaceManager)
	{
		TActorIterator<AMFDragRaceManager> It(GetWorld());
		RaceManager = It ? *It : nullptr;
	}
	return RaceManager != nullptr;
}

UMFGarageSubsystem* AMFDragPlayerController::GetGarage() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UMFGarageSubsystem>() : nullptr;
}

bool AMFDragPlayerController::IsBetweenRaces() const
{
	if (!RaceManager)
	{
		return true;
	}
	const EMFRaceState State = RaceManager->GetRaceState();
	return State == EMFRaceState::Idle || State == EMFRaceState::Finished;
}

void AMFDragPlayerController::PlayerTick(float DeltaS)
{
	Super::PlayerTick(DeltaS);

	// Riders spawn in the manager's BeginPlay, which may run after ours.
	if (!bViewTargetSet && FindRaceManager() && RaceManager->GetPlayerRider())
	{
		RaceManager->SetGarageView(bInGarage);
		if (bInGarage && EnsureGarageCamera())
		{
			UpdateGarageCamera(0.f);
			SetViewTarget(GarageCamera);
		}
		else
		{
			SetViewTarget(RaceManager->GetPlayerRider());
		}
		bViewTargetSet = true;
	}
	if (bInGarage)
	{
		UpdateGarageCamera(DeltaS);
	}
}

bool AMFDragPlayerController::EnsureGarageCamera()
{
	if (!GarageCamera)
	{
		FActorSpawnParameters Params;
		Params.Owner = this;
		GarageCamera = GetWorld()->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (GarageCamera)
		{
			GarageCamera->GetCameraComponent()->SetFieldOfView(GarageFieldOfView);
			GarageCamera->GetCameraComponent()->bConstrainAspectRatio = false;
		}
	}
	return GarageCamera != nullptr;
}

void AMFDragPlayerController::UpdateGarageCamera(float DeltaS)
{
	const AActor* Bike = RaceManager ? RaceManager->GetPlayerRider() : nullptr;
	if (!Bike || !EnsureGarageCamera())
	{
		return;
	}
	GarageOrbitDeg = FMath::Fmod(GarageOrbitDeg + GarageOrbitSpeedDeg * DeltaS, 360.f);

	// Orbit the middle of the bike (the rider origin is the rear contact patch).
	const FVector Up = FVector::UpVector;
	const FVector Forward = Bike->GetActorForwardVector();
	const UMFGarageSubsystem* Garage = GetGarage();
	const UMFBikeDefinition* Definition = Garage ? Garage->GetCurrentBike() : nullptr;
	const float HalfWheelbase = Definition ? Definition->Look.WheelbaseCm * 0.5f : 69.f;
	const FVector Center = Bike->GetActorLocation() + Forward * HalfWheelbase + Up * 65.f;
	const FVector Around = Forward.RotateAngleAxis(GarageOrbitDeg, Up);
	const FVector CameraLocation = Center + Around * GarageOrbitRadius + Up * GarageCameraHeight;

	// Aim left of and below the bike so it sits in the upper right, clear of the garage panels.
	const FRotationMatrix LookAtBike((Center - CameraLocation).Rotation());
	const FVector Aim = Center
		- LookAtBike.GetUnitAxis(EAxis::Y) * GarageFramingOffset.X
		- LookAtBike.GetUnitAxis(EAxis::Z) * GarageFramingOffset.Y;
	GarageCamera->SetActorLocationAndRotation(CameraLocation, (Aim - CameraLocation).Rotation());
}

void AMFDragPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	for (const FKey& Key : { EKeys::SpaceBar, EKeys::Gamepad_RightTrigger })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::ThrottlePressed);
		InputComponent->BindKey(Key, IE_Released, this, &AMFDragPlayerController::ThrottleReleased);
	}
	for (const FKey& Key : { EKeys::E, EKeys::Right, EKeys::Gamepad_FaceButton_Bottom })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::ShiftPressed);
	}
	for (const FKey& Key : { EKeys::N, EKeys::Gamepad_FaceButton_Right })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::NitroPressed);
	}
	for (const FKey& Key : { EKeys::Enter, EKeys::Gamepad_Special_Right })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::ConfirmPressed);
	}
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AMFDragPlayerController::RematchPressed);
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AMFDragPlayerController::CityPressed);
	InputComponent->BindKey(EKeys::Gamepad_FaceButton_Top, IE_Pressed, this, &AMFDragPlayerController::CityPressed);
	for (const FKey& Key : { EKeys::G, EKeys::Gamepad_Special_Left })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::GaragePressed);
	}
	for (const FKey& Key : { EKeys::Up, EKeys::W, EKeys::Gamepad_DPad_Up })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::NavUp);
	}
	for (const FKey& Key : { EKeys::Down, EKeys::S, EKeys::Gamepad_DPad_Down })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::NavDown);
	}
	for (const FKey& Key : { EKeys::Left, EKeys::Q, EKeys::A, EKeys::Gamepad_DPad_Left })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::PreviousBike);
	}
	for (const FKey& Key : { EKeys::D, EKeys::Gamepad_DPad_Right })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &AMFDragPlayerController::NextBike);
	}
	InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AMFDragPlayerController::SelectSupermotard);
	InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AMFDragPlayerController::SelectScooter);
	InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AMFDragPlayerController::SelectCross);
	InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AMFDragPlayerController::BuyNextVehicle);
	InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AMFDragPlayerController::CycleRiderPaint);
	InputComponent->BindKey(EKeys::X, IE_Pressed, this, &AMFDragPlayerController::CycleBikePaint);
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AMFDragPlayerController::NextCategory);
	InputComponent->BindKey(EKeys::Gamepad_LeftShoulder, IE_Pressed, this, &AMFDragPlayerController::PreviousCategory);
	InputComponent->BindKey(EKeys::Gamepad_RightShoulder, IE_Pressed, this, &AMFDragPlayerController::NextCategory);
}

void AMFDragPlayerController::OpenGarage()
{
	if (GetGarage() && IsBetweenRaces())
	{
		bInGarage = true;
		bLastPurchaseFailed = false;
		if (FindRaceManager())
		{
			RaceManager->ResetRace();
			RaceManager->SetGarageView(true);
			if (EnsureGarageCamera())
			{
				UpdateGarageCamera(0.f);
				SetViewTargetWithBlend(GarageCamera, GarageBlendS, VTBlend_Cubic);
			}
		}
	}
}

void AMFDragPlayerController::LeaveGarage()
{
	bInGarage = false;
	if (FindRaceManager())
	{
		RaceManager->ResetRace(); // pick up the parts just bought
		RaceManager->SetGarageView(false);
		if (RaceManager->GetPlayerRider())
		{
			SetViewTargetWithBlend(RaceManager->GetPlayerRider(), GarageBlendS, VTBlend_Cubic);
		}
	}
}

void AMFDragPlayerController::ThrottlePressed()
{
	if (bInGarage)
	{
		LeaveGarage();
		return;
	}
	if (FindRaceManager())
	{
		RaceManager->SetPlayerThrottle(true);
	}
}

void AMFDragPlayerController::ThrottleReleased()
{
	if (FindRaceManager())
	{
		RaceManager->SetPlayerThrottle(false);
	}
}

void AMFDragPlayerController::ShiftPressed()
{
	if (bInGarage)
	{
		NextBike();
		return;
	}
	if (!bInGarage && FindRaceManager())
	{
		RaceManager->PlayerShiftUp();
	}
}

void AMFDragPlayerController::NitroPressed()
{
	if (!bInGarage && FindRaceManager())
	{
		RaceManager->PlayerNitro();
	}
}

void AMFDragPlayerController::ConfirmPressed()
{
	if (bInGarage)
	{
		UMFGarageSubsystem* Garage = GetGarage();
		bLastPurchaseFailed = !Garage || !Garage->BuyUpgrade(GetSelectedPart());
		return;
	}
	if (FindRaceManager() && RaceManager->GetRaceState() == EMFRaceState::Idle)
	{
		RaceManager->StartCountdown();
	}
}

void AMFDragPlayerController::RematchPressed()
{
	if (!bInGarage && FindRaceManager())
	{
		RaceManager->StartCountdown();
	}
}

void AMFDragPlayerController::GaragePressed()
{
	if (!bInGarage)
	{
		OpenGarage();
	}
}

void AMFDragPlayerController::CityPressed()
{
	// V takes riders back to the city (30/09/2026). OpenCity was retired on 17/12/2026: Grenoble is the only city left.
	UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/MotorFighterz/Maps/Grenoble")), true);
}

void AMFDragPlayerController::NavUp()
{
	if (bInGarage)
	{
		const int32 Count = static_cast<int32>(EMFPartCategory::Count);
		SelectedPart = (SelectedPart + Count - 1) % Count;
		bLastPurchaseFailed = false;
	}
}

void AMFDragPlayerController::NavDown()
{
	if (bInGarage)
	{
		SelectedPart = (SelectedPart + 1) % static_cast<int32>(EMFPartCategory::Count);
		bLastPurchaseFailed = false;
	}
}

void AMFDragPlayerController::RefreshGarageSelection()
{
	bLastPurchaseFailed = false;
	if (FindRaceManager())
	{
		RaceManager->ResetRace();
		RaceManager->SetGarageView(true);
		UpdateGarageCamera(0.f);
	}
}

void AMFDragPlayerController::SelectCollectionCategory(EMFVehicleCategory Category)
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (bInGarage && Garage && Garage->SelectCategory(Category))
	{
		RefreshGarageSelection();
	}
}

void AMFDragPlayerController::SelectSupermotard() { SelectCollectionCategory(EMFVehicleCategory::Supermotard); }
void AMFDragPlayerController::SelectScooter() { SelectCollectionCategory(EMFVehicleCategory::Scooter); }
void AMFDragPlayerController::SelectCross() { SelectCollectionCategory(EMFVehicleCategory::Cross); }

void AMFDragPlayerController::BuyNextVehicle()
{
	UMFGarageSubsystem* Garage = GetGarage();
	const UMFBikeDefinition* Current = Garage ? Garage->GetCurrentBike() : nullptr;
	UMFBikeDefinition* Offer = Current ? Garage->GetNextUnownedBike(Current->VehicleCategory) : nullptr;
	if (bInGarage && Offer && Garage->BuyBike(Offer->BikeId)) { RefreshGarageSelection(); }
	else { bLastPurchaseFailed = true; }
}

void AMFDragPlayerController::CycleRiderPaint()
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (bInGarage && Garage && Garage->SetCurrentRiderPaint((Garage->GetCurrentRiderPaintIndex() + 1) % UMFGarageSubsystem::RiderWardrobeStyleCount))
	{
		RefreshGarageSelection();
	}
}

void AMFDragPlayerController::CycleBikePaint()
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (bInGarage && Garage && Garage->SetCurrentPaint((Garage->GetCurrentPaintIndex() + 1) % UMFGarageSubsystem::PaintCount))
	{
		RefreshGarageSelection();
	}
}

void AMFDragPlayerController::PreviousBike()
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (bInGarage && Garage && Garage->CycleBike(-1)) { RefreshGarageSelection(); }
}

void AMFDragPlayerController::NextBike()
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (bInGarage && Garage && Garage->CycleBike(1)) { RefreshGarageSelection(); }
}

void AMFDragPlayerController::PreviousCategory()
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (bInGarage && Garage && Garage->CycleCategory(-1)) { RefreshGarageSelection(); }
}

void AMFDragPlayerController::NextCategory()
{
	UMFGarageSubsystem* Garage = GetGarage();
	if (bInGarage && Garage && Garage->CycleCategory(1)) { RefreshGarageSelection(); }
}
