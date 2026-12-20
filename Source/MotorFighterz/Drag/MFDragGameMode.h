// MotorFighterz — game mode for a drag strip level.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MFDragGameMode.generated.h"

/** No pawn: the camera follows the player's bike. Spawns a race manager if the level has none. */
UCLASS()
class MOTORFIGHTERZ_API AMFDragGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMFDragGameMode();

	virtual void StartPlay() override;
};
