// Copyright Epic Games, Inc. All Rights Reserved.

#include "MotorFighterzWheelRear.h"
#include "UObject/ConstructorHelpers.h"

UMotorFighterzWheelRear::UMotorFighterzWheelRear()
{
	AxleType = EAxleType::Rear;
	bAffectedByHandbrake = true;
	bAffectedByEngine = true;
}