// MotorFighterz — taxi rides and deliveries through the real Grenoble: clients who missed their bus, sugar and herbal
// tea for the shops, and Opération Donut.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Misc/Optional.h"
#include "MFTaxiService.generated.h"

class AMFGrenobleMap;
class AMFOpenWorldBike;
class AMFPoliceChase;
class UMaterialInstanceDynamic;
class UMFGarageSubsystem;
class UStaticMeshComponent;
class UTextRenderComponent;

enum class EMFTaxiPhase : uint8
{
	/** Between two jobs. */
	Off,
	/** A client waits at a taxi stop, or an order at a warehouse: ride there and stop by them. */
	Waiting,
	/** The client is on the back seat, or the boxes on the rack: take them where they go and stop there. */
	Riding
};

enum class EMFTaxiJob : uint8
{
	/** A client from one taxi stop to another: a missed bus, a train to catch... */
	Passenger,
	/** Sugar or herbal tea from a warehouse to a shop that sells it. */
	Delivery,
	/** Sugar for the police headquarters: Opération Donut the first time, the night shift's orders after it. */
	Police
};

/**
 * One job at a time, all over the real Grenoble of AMFGrenobleMap: a client at a taxi stop (the station, the squares,
 * the stadium...) or an order of sugar or herbal tea at a warehouse, for the imaginary shops of the city. A column of
 * light marks where to go: yellow then green for a client, orange then the goods' colour for an order (pink sugar,
 * green tea, amber both, blue for the police). Stop within 12 m, under 12 km/h, to pick up and to drop off.
 * Fares: 30 € plus 8 € per 100 m for a client, 40 € plus 9 € per 100 m for an order, as the crow flies; +50 % at
 * night (22:00 to 6:00 on the Grenoble game clock); 30 % tip when the ride beats the time shown, and not after a jump or a
 * swim. Five deliveries in, the shops' sugar mystery ends with Opération Donut: 3 kg of sugar for the Hôtel de police.
 * A load of sugar or tea may get a patrol car on its tail (AMFPoliceChase): the shop stays shut until it is shaken off
 * (+25 % on the fare); a stop costs the load before Opération Donut, a kilo and a fifth of the fare after it.
 */
UCLASS()
class MOTORFIGHTERZ_API AMFTaxiService : public AActor
{
	GENERATED_BODY()

public:
	AMFTaxiService();

	virtual void Tick(float DeltaSeconds) override;

	static constexpr float StopRadiusM = 12.f;
	static constexpr float StopSpeedKmh = 12.f;
	static constexpr float TipShare = 0.3f;
	/** Deliveries done before Opération Donut is offered. */
	static constexpr int32 DonutAfterDeliveries = 5;
	static constexpr int32 DonutPay = 600;
	static constexpr int32 DonutSugarKg = 3;
	/** Shaking the police off adds this share to the fare... */
	static constexpr float EscapeShare = 0.25f;
	/** ...and a stop after Opération Donut takes this share away. */
	static constexpr float StopShare = 0.2f;

	/** Fare for a ride of this length (straight line), in euros. */
	static int32 FareFor(float DistanceM) { return 30 + FMath::RoundToInt(DistanceM * 0.08f); }
	/** A delivery: 40 € plus 9 € per 100 m, the boxes weigh more than a client. */
	static int32 DeliveryFareFor(float DistanceM) { return 40 + FMath::RoundToInt(DistanceM * 0.09f); }
	/** The tip is earned under this time: an easy 40 km/h along the streets, plus a little. */
	static float TipTimeFor(float DistanceM) { return DistanceM * 1.35f / 11.f + 20.f; }
	/** Night rates from 22:00 to 5:59. */
	static bool IsNightHour(int32 Hour) { return Hour >= 22 || Hour < 6; }
	/** The night premium on a fare: +50 %. */
	static int32 NightBonusFor(int32 Fare) { return FMath::RoundToInt(Fare * 0.5f); }
	/** What a shop says on delivery, after this many deliveries (0: the first one): the sugar mystery thickens, until
	 *  Opération Donut; after it, the donut jokes (Pick chooses one). */
	static FString DeliveryLine(int32 DeliveriesBefore, bool bDonutDone, int32 Pick);
	/** Why a client needs a taxi now, from where they go ("gare", "stade-des-alpes"...): "a raté le dernier bus"... */
	static FString PassengerStory(const FString& ToId, int32 Pick);
	/** "3 kg de sucre", "12 boîtes de tisane", "4 kg de sucre et 10 boîtes de tisane". */
	static FString CargoText(int32 SugarKg, int32 TeaPacks);

	EMFTaxiPhase GetPhase() const { return Phase; }
	EMFTaxiJob GetJob() const { return Job; }
	/** The police order on now is Opération Donut itself, not one of the orders after it. */
	bool IsOperationDonut() const { return Job == EMFTaxiJob::Police && bDonutJob; }
	/** World location of where to go now: the client or the warehouse, then the destination. */
	FVector GetGoalLocation() const;
	FString GetTargetName() const;
	FString GetFromName() const;
	FString GetToName() const;
	/** The destination's street, for an order ("cours Jean-Jaurès"). */
	FString GetToStreet() const;
	const FString& GetClientName() const { return ClientName; }
	/** A client's reason to hurry, or the order's line. */
	const FString& GetStory() const { return Story; }
	/** From the bike to the target, as the crow flies. */
	float GetDistanceToTargetM() const;
	float GetRideDistanceM() const { return RideDistanceM; }
	float GetRideTimeS() const { return RideS; }
	float GetTipTimeS() const { return TipTimeS; }
	/** What the job pays without the tip, night premium included. */
	int32 GetFare() const { return Fare; }
	int32 GetNightBonus() const { return NightBonus; }
	/** The escape bonus earned on this order, already in the fare. */
	int32 GetEscapeBonus() const { return EscapeBonus; }
	bool IsTipLost() const { return bTipLost; }
	int32 GetSugarKg() const { return SugarKg; }
	int32 GetTeaPacks() const { return TeaPacks; }
	FString GetCargoText() const { return CargoText(SugarKg, TeaPacks); }
	/** The colour of the marker, the radar's diamond and the panel. */
	FLinearColor GetAccentColor() const;
	/** Night rates on now (the Grenoble game clock, or -GrenobleNight). */
	bool IsNightNow() const;

	/** The bike jumped: a client or an order aboard gets off when the rider chose the jump, only the tip is lost
	 *  otherwise. */
	void NotifyTeleport(bool bByChoice);

	/** The police stopped the bike (AMFPoliceChase). Before Opération Donut the load is seized and the order lost;
	 *  after it the officers keep a kilo "for the donuts" and a fifth of the fare. AfterDonut, set for QA, overrides
	 *  the save. */
	void PoliceCaught(TOptional<bool> AfterDonut);
	/** The police lost the bike, or were called back (bGaveUp): +25 % on the fare. */
	void PoliceShakenOff(bool bGaveUp);

	/** QA (-GrenobleTaxiQA): the next client at the stop nearest to the bike, already aboard if bAboard. */
	void StartQAClient(bool bAboard, const FString& AtStop = FString());
#if !UE_BUILD_SHIPPING
	void RunMetaPassengerQA();
#endif
	/** QA (-GrenobleDeliveryQA): an order at the warehouse nearest to the bike, already loaded if bAboard. */
	void StartQAOrder(EMFTaxiJob Kind, bool bAboard);
	/** QA: the bike is put down at the order's shop, which takes it. */
	void DeliverForQA();
	/** QA (-GrenobleNight): night rates whatever the clock says. */
	void SetForceNight(bool bOn) { bForceNight = bOn; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** The next job: a client, an order, or Opération Donut when its time has come. */
	bool NewJob(const FVector& Near, float MinM, float MaxM);
	/** A new client at a stop 250 m to 1.8 km from this point, going 0.8 to 4 km away. */
	bool NewClient(const FVector& Near, float MinM, float MaxM);
	/** An order at the warehouse nearest to this point, for a shop that sells it (or the police). */
	bool NewOrder(EMFTaxiJob Kind, const FVector& Near);
	/** The fare and its night premium. */
	void SetFare(int32 Base);
	int32 GetServiceHour() const;
	void PickUp();
	void Deliver();
	void EndRide(const FString& Title, const FString& Detail, const FLinearColor& Color);
	void ShowMarker();
	AMFGrenobleMap* GetMap() const;
	AMFOpenWorldBike* GetBike() const;
	UMFGarageSubsystem* GetGarage() const;
	/** The patrol car of the deliveries (spawned with the taxi by the game mode), if any. */
	AMFPoliceChase* GetChase() const;
	FVector PlaceRoad(int32 Index) const;

	UPROPERTY(VisibleAnywhere, Category = "Taxi")
	TObjectPtr<USceneComponent> Root;

	/** The column of light and the ring on the road, moved to the client or the destination. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Marker;

	/** The waiting client on the pavement, or the warehouse's worker, with a sign over the head. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Client;
	UPROPERTY(Transient)
	TObjectPtr<AActor> WaitingMetaClient;
	FName ClientPilotId;

	/** A pallet of boxes by the worker while an order waits at its warehouse. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Crates;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> Hail;

	/** The glowing board behind the sign's letters. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HailBoard;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HailBoardMaterial;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> MarkerMaterials;

	EMFTaxiPhase Phase = EMFTaxiPhase::Off;
	EMFTaxiJob Job = EMFTaxiJob::Passenger;
	int32 FromPlace = INDEX_NONE;
	int32 ToPlace = INDEX_NONE;
	FString ClientName;
	FString Story;
	int32 Fare = 0;
	int32 JobHour = 12;
	int32 NightBonus = 0;
	int32 EscapeBonus = 0;
	/** World time of the last "shop shut, police behind" notice. */
	float ShopShutNoticeS = -100.f;
	mutable TWeakObjectPtr<AMFPoliceChase> ChaseCache;
	int32 SugarKg = 0;
	int32 TeaPacks = 0;
	float RideDistanceM = 0.f;
	float RideS = 0.f;
	float TipTimeS = 0.f;
	float WaitS = 0.f;
	/** Off: the next job in this long. */
	float NextClientS = 4.f;
	FVector NextClientNear = FVector::ZeroVector;
	bool bNextNearBike = true;
	bool bTipLost = false;
	bool bDonutJob = false;
	bool bForceNight = false;
	/** Jobs offered since the map loaded. */
	int32 JobsOffered = 0;
};
