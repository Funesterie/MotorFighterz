// Copyright Epic Games, Inc. All Rights Reserved.

#include "MotorFighterzGameMode.h"
#include "MotorFighterzPlayerController.h"

AMotorFighterzGameMode::AMotorFighterzGameMode()
{
	PlayerControllerClass = AMotorFighterzPlayerController::StaticClass();
}
