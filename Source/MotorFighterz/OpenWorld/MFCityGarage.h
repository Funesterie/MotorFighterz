// A physical workshop in OpenCity, backed by the same collection/save as the drag garage.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MFBikeTypes.h"
#include "MFCityGarage.generated.h"

class AMFOpenWorldBike;
class UMFGarageSubsystem;
class UStaticMeshComponent;
class UMFBikeDefinition;

UENUM(BlueprintType)
enum class EMFCityShopKind : uint8
{
	Garage,
	PartsShop,
	Dealer,
	/** Colour parts (level + rarity), unlocked by progression; ConcessionTier picks which one. */
	Concession
};

UCLASS()
class MOTORFIGHTERZ_API AMFCityGarage : public AActor
{
	GENERATED_BODY()
public:
	AMFCityGarage();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") EMFCityShopKind ShopKind = EMFCityShopKind::Garage;
	/** Reserved city block used by the procedural street layout. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") FIntPoint CityLot = FIntPoint::ZeroValue;
	/** 1-3: DOCKS MOTORS, STUNT PARK PERFORMANCE, COLLINE RACING (UMFGarageSubsystem::GetConcessionInfo). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage", meta=(ClampMin="1", ClampMax="3")) int32 ConcessionTier = 1;
	/** Stand on a lot outside the city instead of a city block (AMFCityGenerator::GetDealerSites). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") bool bUseSite = false;
	/** X, Y: lot centre in the city's local metres; Z: facing (yaw, degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") FVector SiteM = FVector::ZeroVector;
	/** Grenoble: a real shop at its real address (AMFGrenobleMap places). The actor stands on the pavement facing the
	 *  road (+X) and puts up a compact stand instead of the workshop; the bike stops on the road at EntranceWorld. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") bool bPlacedInWorld = false;
	/** Dealer: the make it sells (UMFBikeDefinition::Brand). None: the whole catalogue, like the city's MOTOS 38. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") FName Brand;
	/** The place it stands for in Tools/Grenoble's places file: "yamaha-menduni"... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") FString PlaceId;
	/** "Team Yamaha Menduni", "Dafy Moto"... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") FString DealerName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") FString Address;
	/** On the road in front of the shop, facing the traffic. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Garage") FTransform EntranceWorld;
	bool IsBrandDealer() const { return ShopKind == EMFCityShopKind::Dealer && !Brand.IsNone(); }
	/** The bikes this shop shows, in browsing order: a dealer's range, or the catalogue without the dealers' models. */
	TArray<UMFBikeDefinition*> GetListedBikes() const;
	/** A concession the rider has not unlocked yet: it opens on its requirements only. */
	bool IsLocked() const;
	/** Shelf slot picked in a concession. */
	int32 GetSelectedSlot() const { return SelectedPart; }
	UFUNCTION(BlueprintPure, Category="Garage") bool IsOpen() const { return bOpen; }
	UFUNCTION(BlueprintPure, Category="Garage") bool IsInReach() const;
	UFUNCTION(BlueprintCallable, Category="Garage") bool TryOpen();
	UFUNCTION(BlueprintCallable, Category="Garage") void CloseGarage();
	UFUNCTION(BlueprintCallable, Category="Garage") void ConfirmUpgrade();
	UFUNCTION(BlueprintCallable, Category="Garage") void NavigatePart(int32 Direction);
	UFUNCTION(BlueprintCallable, Category="Garage") void NavigateBike(int32 Direction);
	UFUNCTION(BlueprintCallable, Category="Garage") void NavigateCategory(int32 Direction);
	UFUNCTION(BlueprintCallable, Category="Garage") void NavigatePaint(int32 Direction);
	UFUNCTION(BlueprintCallable, Category="Garage") void NavigateRiderPaint(int32 Direction);
	UFUNCTION(BlueprintCallable, Category="Garage") void NavigateRiderWardrobe(int32 Direction);
	UFUNCTION(BlueprintCallable, Category="Garage") void SelectWardrobeItem(int32 ItemIndex);
	UFUNCTION(BlueprintCallable, Category="Garage") void CycleWardrobeItem(int32 Direction);
	int32 GetSelectedWardrobeItem() const { return SelectedWardrobeItem; }
	bool CanPickPilot() const;
	bool IsPilotPickerOpen() const { return bPilotPicker; }
	bool IsPilotPreviewReady() const { return bPilotPreviewReady; }
	int32 GetPilotSelection() const { return PilotSelection; }
	void TogglePilotPicker();
	void NavigatePilot(int32 Direction);
	/** True when the garage's Back action was consumed by the picker. */
	bool CancelPilotPicker();
	UFUNCTION(BlueprintPure, Category="Garage") UMFBikeDefinition* GetBrowsedBike() const;
	UFUNCTION(BlueprintPure, Category="Garage") bool IsBrowsedOwned() const;
	UFUNCTION(BlueprintPure, Category="Garage") FTransform GetEntranceTransform() const;
	FString GetShopName() const;
	FLinearColor GetMarkerColor() const;
	EMFPartCategory GetSelectedPart() const { return static_cast<EMFPartCategory>(SelectedPart); }
	const FString& GetMessage() const { return Message; }
	static bool CanEnter(float DistanceM, float SpeedKmh, bool bRaceBusy);
	static FString PartName(EMFPartCategory Part);
	static FString CategoryName(EMFVehicleCategory Category);
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
	AMFOpenWorldBike* GetBike() const;
	UMFGarageSubsystem* GetGarage() const;
	void BuildWorkshop();
	/** Grenoble: a lit blade sign with the make on both faces, two bikes on show, a frame on the road to stop in. */
	void BuildStand();
	/** The tiles get their collision in the background: sets the stand and the frame on the ground once it answers. */
	void SettleStand();
	void Box(const FVector& CenterM, const FVector& SizeM, const FLinearColor& Color, bool bCollision, bool bGlow=false, USceneComponent* Parent=nullptr);
	void Sign(const FString& Text, const FLinearColor& Color, float SizeCm, const FVector& AtM, float YawDeg, USceneComponent* Parent);
	void RefreshSelection();
	void ShowPilotPreview();
	void ConfirmPilot();
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> StandRoot;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> EntranceRoot;
	UPROPERTY(Transient) TArray<TObjectPtr<AActor>> DisplayBikes;
	FTimerHandle SettleTimer;
	int32 SettleTries=0;
	bool bStandSettled=false;
	bool bEntranceSettled=false;
	bool bOpen=false;
	int32 SelectedPart=0;
	int32 SelectedWardrobeItem=0;
	int32 PilotSelection=0;
	bool bPilotPicker=false;
	bool bPilotPreviewReady=false;
	FName PilotPickerBike;
	FName BrowsedBikeId;
	FString Message;
};
