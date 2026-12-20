// MotorFighterz — game mode for the open-world city.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MFEchoMission.h"
#include "MFOpenWorldGameMode.generated.h"

/** The player rides the garage's current bike through the city. Spawns a city if the level has none. */
UCLASS()
class MOTORFIGHTERZ_API AMFOpenWorldGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMFOpenWorldGameMode();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	const FMFEchoMission& GetEchoMission() const { return EchoMission; }

private:
	FMFEchoMission EchoMission;
};
