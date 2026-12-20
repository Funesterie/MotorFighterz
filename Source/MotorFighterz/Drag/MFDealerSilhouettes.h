#pragma once
#include "CoreMinimal.h"

class AActor;
class USceneComponent;
class UStaticMeshComponent;

namespace MFDealerSilhouettes
{
	struct FWordmark
	{
		const TCHAR* Make = nullptr;
		const TCHAR* Model = nullptr;
		FVector BodyPosition = FVector::ZeroVector; // positive Y side; reflected on the other flank
		float LetterHeight = 5.f;
		bool bLightInk = false;
	};

	bool Supports(FName BikeId, FName NativeBody);
	bool Build(AActor& Owner, UStaticMeshComponent& Body, FName BikeId,
		TArray<TObjectPtr<USceneComponent>>& Out, FWordmark& Wordmark);
}
