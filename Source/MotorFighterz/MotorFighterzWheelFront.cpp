// Copyright Epic Games, Inc. All Rights Reserved.

#include "MotorFighterzWheelFront.h"
#include "UObject/ConstructorHelpers.h"

UMotorFighterzWheelFront::UMotorFighterzWheelFront()
{
	AxleType = EAxleType::Front;
	bAffectedBySteering = true;
	MaxSteerAngle = 40.f;
}