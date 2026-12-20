// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MotorFighterzPawn.h"
#include "MotorFighterzSportsCar.generated.h"

/**
 *  Sports car wheeled vehicle implementation
 */
UCLASS(abstract)
class AMotorFighterzSportsCar : public AMotorFighterzPawn
{
	GENERATED_BODY()
	
public:

	AMotorFighterzSportsCar();
};
