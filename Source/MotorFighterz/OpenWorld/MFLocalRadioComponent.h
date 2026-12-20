#pragma once

#include "Async/Future.h"
#include "Components/ActorComponent.h"
#include "MFLocalRadioComponent.generated.h"

class IFileHandle;
class UAudioComponent;
class USoundWaveProcedural;

UCLASS()
class MOTORFIGHTERZ_API UMFLocalRadioComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMFLocalRadioComponent();
	void SetChannel(UAudioComponent* NewChannel);
	void Toggle();
	void NextStation();
	void SkipTrack(int32 Direction);
	FString GetDisplayText() const;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFn) override;

#if !UE_BUILD_SHIPPING
	int32 GetTrackForQA() const { return TrackIndex + 1; }
	FString GetStationForQA() const { return Stations.IsValidIndex(StationIndex) ? Stations[StationIndex].Folder : FString(); }
	int32 GetStationCountForQA() const { return Stations.Num(); }
	bool IsBuiltInStationForQA() const { return Stations.IsValidIndex(StationIndex) && Stations[StationIndex].bBuiltIn; }
	void UseBuiltInFixtureForQA();
	int64 GetConsumedForQA();
	bool IsPlayingForQA() const;
	bool IsPausedForQA() const;
#endif

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	struct FStation
	{
		FString Folder;
		FString Display;
		FString Directory;
		TArray<FString> Titles;
		bool bBuiltIn = false;
	};

	void DiscoverStations();
	bool SelectTrack(int32 Direction = 1);
	void StopCurrentTrack();
	void Fail(const TCHAR* Reason);
	void RequestData();

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Channel;
	UPROPERTY(Transient)
	TObjectPtr<USoundWaveProcedural> Wave;
	TSharedPtr<IFileHandle, ESPMode::ThreadSafe> File;
	TFuture<TArray<uint8>> ReadTask;
	int64 DataOffset = 0;
	int64 DataLength = 0;
	int64 BytesQueued = 0;
	int32 BlockAlign = 0;
	int32 BytesPerSecond = 0;
	TArray<FStation> Stations;
	int32 StationIndex = 0;
	int32 TrackIndex = INDEX_NONE;
	float DrainS = 0.f;
	bool bUserOn = false;
	bool bStarted = false;
	FString Status;
#if !UE_BUILD_SHIPPING
	bool bBuiltInFixture = false;
#endif
};
