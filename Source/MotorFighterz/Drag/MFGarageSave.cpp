// MotorFighterz — persisted garage progress.

#include "MFGarageSave.h"

bool UMFGarageSave::EnsureCollection(const TArray<FName>& BikeIds, FName FallbackBikeId)
{
	const int32 OldVersion = Version;
	bool bChanged = Version < 6;
	for (const FName Id : BikeIds)
	{
		if (!Id.IsNone() && !Bikes.ContainsByPredicate([Id](const FMFOwnedBike& Bike) { return Bike.BikeId == Id; }))
		{
			FMFOwnedBike& Bike = Bikes.AddDefaulted_GetRef();
			Bike.BikeId = Id;
			bChanged = true;
		}
	}
	if (!Bikes.ContainsByPredicate([this](const FMFOwnedBike& Bike) { return Bike.BikeId == CurrentBikeId; }) && BikeIds.Contains(FallbackBikeId))
	{
		CurrentBikeId = FallbackBikeId;
		bChanged = true;
	}
	// Version 4 adds part rarities, version 5 pilot colour, version 6 independent wardrobe items.
	if (OldVersion < 6)
	{
		for (FMFOwnedBike& Bike : Bikes) { Bike.RiderWardrobe.JacketStyle = FMath::Clamp(Bike.RiderPaintIndex, 0, 4); }
	}
	Version = FMath::Max(Version, 6);
	return bChanged;
}

bool UMFGarageSave::SelectOwnedBike(FName BikeId)
{
	if (!Bikes.ContainsByPredicate([BikeId](const FMFOwnedBike& Bike) { return Bike.BikeId == BikeId; }))
	{
		return false;
	}
	CurrentBikeId = BikeId;
	return true;
}

bool UMFGarageSave::PurchaseBike(FName BikeId, int32 Price)
{
	if (BikeId.IsNone() || Price <= 0 || Money < Price
		|| Bikes.ContainsByPredicate([BikeId](const FMFOwnedBike& Bike) { return Bike.BikeId == BikeId; }))
	{
		return false;
	}
	FMFOwnedBike& Purchased = Bikes.AddDefaulted_GetRef();
	Purchased.BikeId = BikeId;
	Money -= Price;
	CurrentBikeId = BikeId;
	return true;
}

bool UMFGarageSave::PurchaseUpgrade(EMFPartCategory Category, int32 Price, int32 MaxLevel)
{
	FMFOwnedBike* Owned = Bikes.FindByPredicate([this](const FMFOwnedBike& Bike) { return Bike.BikeId == CurrentBikeId; });
	if (!Owned || static_cast<uint8>(Category) >= static_cast<uint8>(EMFPartCategory::Count)
		|| Price <= 0 || Money < Price || MaxLevel <= 0 || Owned->Loadout.GetLevel(Category) >= MaxLevel)
	{
		return false;
	}
	Money -= Price;
	++Owned->Loadout.Levels.FindOrAdd(Category);
	return true;
}

bool UMFGarageSave::SetPaint(int32 PaintIndex, int32 PaintCount)
{
	FMFOwnedBike* Owned = Bikes.FindByPredicate([this](const FMFOwnedBike& Bike) { return Bike.BikeId == CurrentBikeId; });
	if (!Owned || PaintIndex < 0 || PaintIndex >= PaintCount) { return false; }
	Owned->PaintIndex = PaintIndex;
	return true;
}

bool UMFGarageSave::SetRiderPaint(int32 PaintIndex, int32 PaintCount)
{
	FMFOwnedBike* Owned = Bikes.FindByPredicate([this](const FMFOwnedBike& Bike) { return Bike.BikeId == CurrentBikeId; });
	if (!Owned || PaintIndex < 0 || PaintIndex >= PaintCount) { return false; }
	Owned->RiderPaintIndex = PaintIndex;
	Owned->RiderWardrobe.JacketStyle = FMath::Clamp(PaintIndex, 0, 4);
	return true;
}

bool UMFGarageSave::SetRiderWardrobeStyle(EMFRiderWardrobeItem Item, int32 Style, int32 StyleCount)
{
	FMFOwnedBike* Owned = Bikes.FindByPredicate([this](const FMFOwnedBike& Bike) { return Bike.BikeId == CurrentBikeId; });
	if (!Owned || static_cast<uint8>(Item) >= static_cast<uint8>(EMFRiderWardrobeItem::Count)
		|| Style < 0 || Style >= StyleCount) { return false; }
	Owned->RiderWardrobe.SetStyle(Item, Style);
	if (Item == EMFRiderWardrobeItem::Jacket) { Owned->RiderPaintIndex = Style; }
	return true;
}

int32 UMFGarageSave::RecordCityRace(FName EventId, bool bWon, float TimeS, int32 WinReward, int32 FinishReward)
{
	if (EventId.IsNone() || !FMath::IsFinite(TimeS) || TimeS <= 0.f || WinReward < 0 || FinishReward < 0)
	{
		return 0;
	}
	// Caller dispatches only on the race's single finish transition. Keep drag history separate.
	const int32 Requested = bWon ? WinReward : FinishReward;
	const int32 Earned = static_cast<int32>(FMath::Min<int64>(Requested, static_cast<int64>(MAX_int32) - Money));
	Money += Earned;
	CityRacesRun = FMath::Min(CityRacesRun, MAX_int32 - 1) + 1;
	if (bWon) { CityRacesWon = FMath::Min(CityRacesWon, MAX_int32 - 1) + 1; }
	float& Best = CityBestTimes.FindOrAdd(EventId);
	if (!FMath::IsFinite(Best) || Best <= 0.f || TimeS < Best) { Best = TimeS; }
	return Earned;
}

int32 UMFGarageSave::RecordStreetDuel(FName RacerId, bool bWon, int32 WinReward, int32 FinishReward)
{
	if (RacerId.IsNone() || WinReward < 0 || FinishReward < 0)
	{
		return 0;
	}
	const int32 Earned = AddMoney(bWon ? WinReward : FinishReward);
	StreetDuelsRun = FMath::Min(StreetDuelsRun, MAX_int32 - 1) + 1;
	if (bWon)
	{
		int32& Wins = StreetDuelWins.FindOrAdd(RacerId);
		Wins = FMath::Min(Wins, MAX_int32 - 1) + 1;
	}
	return Earned;
}

int32 UMFGarageSave::RecordDelivery(int32 Pay, int32 SugarKg, int32 TeaPacks, bool bPolice)
{
	if (Pay < 0 || SugarKg < 0 || TeaPacks < 0)
	{
		return 0;
	}
	const int32 Earned = AddMoney(Pay);
	DeliveriesDone = FMath::Min(DeliveriesDone, MAX_int32 - 1) + 1;
	SugarKgDelivered = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(SugarKgDelivered) + SugarKg, MAX_int32));
	TeaPacksDelivered = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(TeaPacksDelivered) + TeaPacks, MAX_int32));
	if (bPolice)
	{
		if (bOperationDonutDone)
		{
			DonutRuns = FMath::Min(DonutRuns, MAX_int32 - 1) + 1;
		}
		bOperationDonutDone = true;
	}
	return Earned;
}

bool UMFGarageSave::InstallPart(const FMFPartOffer& Part, int32 Price, int32 MaxLevel)
{
	FMFOwnedBike* Owned = Bikes.FindByPredicate([this](const FMFOwnedBike& Bike) { return Bike.BikeId == CurrentBikeId; });
	if (!Owned || !Part.IsValid() || Part.Level > MaxLevel || Price < 0 || Money < Price)
	{
		return false;
	}
	Money -= Price;
	Owned->Loadout.Levels.FindOrAdd(Part.Category) = Part.Level;
	Owned->Loadout.Rarities.FindOrAdd(Part.Category) = Part.Rarity;
	return true;
}

void UMFGarageSave::RecordTrickCombo(int64 Points)
{
	if (Points <= 0)
	{
		return;
	}
	TrickPoints += Points;
	BestCombo = FMath::Max(BestCombo, Points);
	CombosBanked = FMath::Min(CombosBanked, MAX_int32 - 1) + 1;
}

int32 UMFGarageSave::AddMoney(int32 Amount)
{
	const int32 Added = static_cast<int32>(FMath::Clamp<int64>(Amount, 0, static_cast<int64>(MAX_int32) - Money));
	Money += Added;
	return Added;
}

int32 UMFGarageSave::TakeMoney(int32 Amount)
{
	const int32 Taken = FMath::Clamp(Amount, 0, FMath::Max(Money, 0));
	Money -= Taken;
	return Taken;
}

int32 UMFGarageSave::GetRestocks(int32 Tier) const
{
	return ConcessionRestocks.IsValidIndex(Tier) ? ConcessionRestocks[Tier] : 0;
}

void UMFGarageSave::Restock(int32 Tier)
{
	if (Tier < 0 || Tier > 16)
	{
		return;
	}
	if (ConcessionRestocks.Num() <= Tier)
	{
		ConcessionRestocks.SetNumZeroed(Tier + 1);
	}
	ConcessionRestocks[Tier] = FMath::Min(ConcessionRestocks[Tier], MAX_int32 - 1) + 1;
}

FMFBikeLoadout UMFGarageSave::GetCurrentLoadout() const
{
	const FMFOwnedBike* Owned = Bikes.FindByPredicate([this](const FMFOwnedBike& Bike) { return Bike.BikeId == CurrentBikeId; });
	return Owned ? Owned->Loadout : FMFBikeLoadout();
}
