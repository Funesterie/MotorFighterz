// MotorFighterz — game mode for a drag strip level.

#include "MFDragGameMode.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "MFDragHUD.h"
#include "MFDragPlayerController.h"
#include "MFDragRaceManager.h"

AMFDragGameMode::AMFDragGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AMFDragPlayerController::StaticClass();
	HUDClass = AMFDragHUD::StaticClass();
}

void AMFDragGameMode::StartPlay()
{
	// Spawned before Super so it gets BeginPlay with the rest of the level.
	if (!TActorIterator<AMFDragRaceManager>(GetWorld()))
	{
		GetWorld()->SpawnActor<AMFDragRaceManager>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	Super::StartPlay();
}
