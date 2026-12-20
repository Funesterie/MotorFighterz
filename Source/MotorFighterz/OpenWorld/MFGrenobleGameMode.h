// MotorFighterz — free ride through the real Grenoble.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MFGrenobleGameMode.generated.h"

class AMFGrenobleMap;
class AMFOpenWorldBike;
class ACameraActor;
class AMFDragRider;

struct FMFGarage38Card
{
	FString Kicker, Title, LineA, LineB, OptionA, OptionB, OptionC, Hint;
	int32 Selection = INDEX_NONE;
	bool bLetterbox = false;
	bool bPilotGallery = false;
	bool bStartup = false;
};

/** Same bike and HUD as the city, on Grenoble rebuilt from open data (AMFGrenobleMap). Works on any level,
 *  an empty one included: the map, the sun and the sky are spawned if the level has none. The real places come
 *  with it: brand dealers, the Garage 38 and the parts shop at their addresses, the petrol stations, and the taxi
 *  service between the city's landmarks. */
UCLASS(Config=Game)
class MOTORFIGHTERZ_API AMFGrenobleGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMFGrenobleGameMode();

	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	bool Garage38Input(int32 Direction);
	bool Garage38Card(FMFGarage38Card& Out) const;
	bool Garage38Racing() const;
	void Garage38AbandonRace();
	bool Garage38Modal() const;
	bool Garage38HasVivy() const;

private:
	/** A shop stand (AMFCityGarage) at every dealer, the garage and the parts shop, and the taxi service. */
	void SpawnPlaces(AMFGrenobleMap& Map);
	/** The races on the real streets (AMFRaceDirector) and the city's riders (AMFStreetRacers). */
	void SpawnRaces(AMFGrenobleMap& Map);

	enum class EGarage38 : uint8 { Off, Boot, Intro, Pilot, Route, Racing, Ending, FreeRide };
	enum class EEntryProfile : uint8 { Menu, Libre, Histoire, Fluide };
	EEntryProfile ResolveEntryProfile() const;
	void EnterCity(EEntryProfile Profile, AMFOpenWorldBike& Bike);
	static const TCHAR* EntryProfileName(EEntryProfile Profile);
	bool UsesMetaHumanPilots() const;
	UPROPERTY(Config, EditDefaultsOnly, Category="Grenoble Startup")
	FString StartupProfile = TEXT("menu");
	UPROPERTY(Config, EditDefaultsOnly, Category="Grenoble Startup")
	bool bUseMetaHumanPilots = true;
	UPROPERTY(Config, EditDefaultsOnly, Category="Grenoble Startup", meta=(ClampMin="50", ClampMax="100"))
	float FluideScreenPercentage = 82.f;
	EEntryProfile EntryProfile = EEntryProfile::Menu;
	int32 BootChoice = 1;
	FName FluideOverrideTag;
#if !UE_BUILD_SHIPPING
	void TickNativeEntryQA(AMFOpenWorldBike& Bike);
	int32 NativeEntryQAStep = 0;
	double NativeEntryQATime = 0.;
#endif
	void BeginGarage38(AMFOpenWorldBike& Bike);
	void TickGarage38(float DeltaSeconds, AMFOpenWorldBike& Bike);
	int32 GetGarage38Shot() const;
	void UpdateGarage38Camera(float DeltaSeconds, AMFOpenWorldBike& Bike);
	void SpawnGarage38Previews(const AMFOpenWorldBike& Bike);
	void ClearGarage38Previews();
	EGarage38 Story = EGarage38::Off;
	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Garage38Camera;
	UPROPERTY(Transient)
	TArray<TObjectPtr<AMFDragRider>> Garage38Previews;
	FVector Garage38PreviewFocus = FVector::ZeroVector;
	float StorySeconds = 0.f;
	float StoryChoiceCooldown = 0.f;
	int32 StoryChoice = 0;
	int32 StoryShot = 0;
	bool bStoryVivy = false;
	bool bStoryWon = false;
	bool bStoryRouteQuais = false;
	FString StoryError;
	FString StoryQA;
	int32 StoryQAStops = 0;
	float StoryQAWait = 0.f;

	float UnderwaterS = 0.f;
	/** The tiles get their collision in the background: the rider is held on the start until the road answers. */
	bool bGroundReady = false;
	float WaitForGroundS = 0.f;
	/** Where the ride starts: near place Victor-Hugo, or the drag meeting point back from the drag game (Spot=). */
	FTransform StartTransform = FTransform::Identity;
};
