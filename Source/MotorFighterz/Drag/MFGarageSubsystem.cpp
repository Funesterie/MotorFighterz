// MotorFighterz — garage: money, part purchases, opponent ladder, save/load.

#include "MFGarageSubsystem.h"

#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Math/RandomStream.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MFBikeDefinition.h"
#include "MFDragSimulator.h"
#include "MFGarageSave.h"

#define LOCTEXT_NAMESPACE "MFGarage"

const TCHAR* UMFGarageSubsystem::SaveSlot = TEXT("MotorFighterz_Garage");

namespace MFGarage
{
	const FName StarterBikeId(TEXT("beta-rr-80"));

	/** Order in which ladder opponents stack their upgrades. */
	const EMFPartCategory UpgradeOrder[] = {
		EMFPartCategory::Engine, EMFPartCategory::Exhaust, EMFPartCategory::Intake, EMFPartCategory::Gearbox,
		EMFPartCategory::Tires, EMFPartCategory::Chassis, EMFPartCategory::Nitrous
	};

	FText OpponentName(int32 Index)
	{
		static const FText Names[] = {
			LOCTEXT("Opp0", "Le Voisin"),
			LOCTEXT("Opp1", "Titi 103"),
			LOCTEXT("Opp2", "La Bande du Parking"),
			LOCTEXT("Opp3", "Le Facteur Pressé"),
			LOCTEXT("Opp4", "Mob Fantôme"),
			LOCTEXT("Opp5", "Les Frères Cross"),
			LOCTEXT("Opp6", "Le Kiteur"),
			LOCTEXT("Opp7", "Roi de la Nationale"),
			LOCTEXT("Opp8", "Le Contrôleur"),
			LOCTEXT("Opp9", "Le Boss du Circuit"),
		};
		return Names[FMath::Clamp(Index, 0, static_cast<int32>(UE_ARRAY_COUNT(Names)) - 1)];
	}
}

UMFBikeDefinition* UMFGarageSubsystem::MakeStarterBike(UObject* Outer)
{
	UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>(Outer);
	Bike->BikeId = MFGarage::StarterBikeId;
	Bike->Brand = TEXT("Beta");
	Bike->DisplayName = LOCTEXT("StarterBike2007", "Beta RR · 2007");
	Bike->EditionName = LOCTEXT("BetaEdition", "Supermotard 38 / AM6 kit 80");
	Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();

	// Djeff's own bike in supermoto trim (SourceArt/Beta38/build_beta38.py). Looks only: the
	// stats keep the kitted 80 cc numbers so the ladder balance is unchanged.
	FMFBikeLook& Look = Bike->Look;
	Look.BodyMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Art/Beta38/SM_Beta38_Body.SM_Beta38_Body")));
	Look.FrontWheelMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Art/Beta38/SM_Beta38_Front.SM_Beta38_Front")));
	Look.RearWheelMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Art/Beta38/SM_Beta38_Rear.SM_Beta38_Rear")));
	Look.RearWheelRadiusCm = 30.f;
	Look.FrontWheelRadiusCm = 30.f;
	Look.FrontWheelScale = 1.f;
	Look.ExhaustTip = FVector(-8.73f, 15.f, 60.21f); // SourceArt/Beta38/beta38_manifest.json, Blender Y flipped by FBX.
	Look.ExhaustDirection = FRotator(33.f, 180.f, 0.f);
	Look.RiderOffset = FVector(0.f, 0.f, -3.5f);    // DROP in make_supermoto.py
	// Djeff in his own outfit: palm-leaf tee, dark jeans, moto boots, gold chain, black full-face helmet.
	Look.RiderMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Bike/SM_MF_RiderDjeff.SM_MF_RiderDjeff")));
	return Bike;
}

TArray<TObjectPtr<UMFBikeDefinition>> UMFGarageSubsystem::MakeCollection(UObject* Outer)
{
	TArray<TObjectPtr<UMFBikeDefinition>> Bikes;
	Bikes.Add(MakeStarterBike(Outer));

	auto SetMeshes = [](FMFBikeLook& Look, const TCHAR* Folder, const TCHAR* Prefix)
	{
		auto Mesh = [Folder, Prefix](const TCHAR* Part)
		{
			const FString Name = FString::Printf(TEXT("%s_%s"), Prefix, Part);
			return TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/MotorFighterz/Art/%s/%s.%s"), Folder, *Name, *Name)));
		};
		Look.BodyMesh = Mesh(TEXT("Body"));
		Look.FrontWheelMesh = Mesh(TEXT("Front"));
		Look.RearWheelMesh = Mesh(TEXT("Rear"));
		Look.FrontWheelScale = 1.f;
	};

	auto Scooter = [&](const TCHAR* Id, const FText& Name, const FText& Edition, const TCHAR* Prefix)
	{
		UMFBikeDefinition* Bike = NewObject<UMFBikeDefinition>(Outer);
		Bike->BikeId = FName(Id);
		Bike->Brand = TEXT("MBK");
		Bike->DisplayName = Name;
		Bike->EditionName = Edition;
		Bike->VehicleCategory = EMFVehicleCategory::Scooter;
		Bike->bAutomaticTransmission = true;
		Bike->bProvisionalTuning = true;
		Bike->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
		for (FMFPartTrack& Track : Bike->PartTracks)
		{
			if (Track.Category == EMFPartCategory::Gearbox)
			{
				for (FMFPartStage& Stage : Track.Stages)
				{
					// The shared race solver approximates the automatic drive with short ratios.
					// No chain-kit upgrades are offered on the scooter's belt transmission.
					Stage.Modifier.FrontSprocketUnlock = 0;
					Stage.Modifier.RearSprocketUnlock = 0;
					Stage.Modifier.DrivetrainEfficiencyDelta = 0.012f;
				}
			}
		}
		FMFBikeStats& Stats = Bike->BaseStats;
		// Provisional arcade balance only; these are not measured specifications of the user's scooters.
		Stats.PeakTorqueNm = 7.5f;
		Stats.RedlineRpm = 10500.f;
		Stats.MassKg = 155.f;
		Stats.WheelRadiusM = 0.235f;
		Stats.GearRatios = { 3.f, 2.3f, 1.85f, 1.52f, 1.28f, 1.1f, 0.96f, 0.84f };
		Stats.PrimaryRatio = 2.5f;
		Stats.ShiftTimeS = 0.025f;
		Stats.WheelieAccelLimit = 7.8f;
		Stats.UpdateFinalDrive();
		SetMeshes(Bike->Look, TEXT("Scooters"), Prefix);
		const bool bOrange = Bike->BikeId == FName(TEXT("booster-post04-orange"));
		Bike->Look.WheelbaseCm = bOrange ? 120.5f : 122.f;
		Bike->Look.RearWheelRadiusCm = bOrange ? 23.6f : 22.4f;
		Bike->Look.FrontWheelRadiusCm = bOrange ? 23.4f : 22.4f;
		Stats.WheelRadiusM = Bike->Look.RearWheelRadiusCm / 100.f;
		Bike->Look.ExhaustTip = FVector(-19.9f, 20.1f, 39.1f);
		Bike->Look.ExhaustDirection = FRotator(15.f, 180.f, 0.f);
		Bike->Look.RiderMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/MotorFighterz/Art/Scooters/%s_Rider.%s_Rider"), Prefix, Prefix)));
		// A delivery crate rides on the back of the long saddle (build_scooters.py: seat tops 0.74 / 0.80 / 0.785 m).
		const bool bSport = Bike->BikeId == FName(TEXT("mbk-stunt-38"));
		Bike->Look.CargoOffset = FVector(-16.f, 0.f, bOrange ? 88.f : (bSport ? 94.f : 92.5f));
		Bikes.Add(Bike);
	};
	Scooter(TEXT("booster-pre04-mint"), LOCTEXT("BoosterPre04", "MBK Booster · avant 2004"), LOCTEXT("MintEdition", "Vert nacré"), TEXT("SM_ScooterMint"));
	Scooter(TEXT("booster-pre04-pearl"), LOCTEXT("BoosterPre04", "MBK Booster · avant 2004"), LOCTEXT("PearlEdition", "Blanc nacré"), TEXT("SM_ScooterPearl"));
	Scooter(TEXT("mbk-stunt-38"), LOCTEXT("Stunt", "MBK Stunt"), LOCTEXT("Stunt38Edition", "Noir / blanc · 38"), TEXT("SM_Scooter38"));
	Scooter(TEXT("booster-post04-orange"), LOCTEXT("BoosterPost04", "MBK Booster · après 2004"), LOCTEXT("OrangeEdition", "Gris / orange"), TEXT("SM_ScooterOrange"));

	UMFBikeDefinition* Cross = NewObject<UMFBikeDefinition>(Outer);
	Cross->BikeId = TEXT("suzuki-rm-1991");
	Cross->Brand = TEXT("Suzuki");
	Cross->DisplayName = LOCTEXT("SuzukiRM1991", "Suzuki RM · 1991");
	Cross->EditionName = LOCTEXT("RMEdition", "Jaune Suzuki / cross vintage");
	Cross->VehicleCategory = EMFVehicleCategory::Cross;
	Cross->bProvisionalTuning = true;
	Cross->PartTracks = UMFBikeDefinition::MakeDefaultPartTracks();
	Cross->BaseStats.PeakTorqueNm = 18.f;
	Cross->BaseStats.RedlineRpm = 11000.f;
	Cross->BaseStats.MassKg = 165.f;
	Cross->BaseStats.WheelRadiusM = 0.34f;
	Cross->BaseStats.GearRatios = { 2.2f, 1.6f, 1.25f, 1.f, 0.85f };
	Cross->BaseStats.UpdateFinalDrive();
	SetMeshes(Cross->Look, TEXT("Cross"), TEXT("SM_RM91"));
	Cross->Look.WheelbaseCm = 144.5f;
	Cross->Look.RearWheelRadiusCm = 34.f;
	Cross->Look.FrontWheelRadiusCm = 35.5f;
	Cross->Look.ExhaustTip = FVector(-27.f, 15.7f, 92.7f); // Blender (-.270,-.157,.927) metres; FBX flips Y.
	Cross->Look.ExhaustDirection = FRotator(9.7f, 180.f, 0.f);
	Cross->Look.RiderMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/MotorFighterz/Art/Cross/SM_RM91_Rider.SM_RM91_Rider")));
	Bikes.Add(Cross);

	// Fictional tuned editions reuse the existing visual families. Original personal bikes stay free.
	auto Edition = [&](const UMFBikeDefinition* Source, const TCHAR* Id, const TCHAR* Name, int32 Price, float Torque, float Mass)
	{
		UMFBikeDefinition* Bike = DuplicateObject<UMFBikeDefinition>(Source, Outer);
		Bike->BikeId = FName(Id);
		Bike->Brand = TEXT("NOSSEN");
		Bike->DisplayName = FText::FromString(Name);
		Bike->EditionName = LOCTEXT("NossenEdition", "Préparation NOSSEN · équilibre arcade");
		Bike->bProvisionalTuning = true;
		Bike->Price = Price;
		Bike->BaseStats.PeakTorqueNm = Torque;
		Bike->BaseStats.MassKg = Mass;
		Bikes.Add(Bike);
	};
	UMFBikeDefinition* const Supermotard = Bikes[0];
	UMFBikeDefinition* const ScooterModern = Bikes[4]; // the post-2004 Booster (twin of the BW'S): its orange and blue panels take a dealer's paint
	Edition(Bikes[0], TEXT("nossen-sm-r"), TEXT("NOSSEN SM-R"), 5800, 15.f, 158.f);
	Edition(Bikes[1], TEXT("nossen-sprint-r"), TEXT("NOSSEN Sprint-R"), 3200, 10.f, 146.f);
	Edition(Cross, TEXT("nossen-trail-r"), TEXT("NOSSEN Trail-R"), 4600, 22.f, 170.f);

	// What the brand dealers of Grenoble sell (AMFCityGarage stands at their real addresses). Real model names
	// only: each borrows the nearest visual family, wears its make's colour and gets provisional arcade numbers,
	// not measured specifications. Paints: 1 red, 2 blue, 3 green, 6 white, 7 yellow, 8 orange.
	auto Model = [&](const UMFBikeDefinition* Source, const TCHAR* Id, const TCHAR* Make, const TCHAR* Name, int32 Price,
		float Torque, float Mass, int32 Paint)
	{
		UMFBikeDefinition* Bike = DuplicateObject<UMFBikeDefinition>(Source, Outer);
		Bike->BikeId = FName(Id);
		Bike->Brand = FName(Make);
		Bike->BrandPaint = Paint;
		Bike->DisplayName = FText::FromString(Name);
		Bike->EditionName = FText::FromString(FString::Printf(TEXT("Neuve chez le concessionnaire %s · équilibre arcade"), Make));
		Bike->bProvisionalTuning = true;
		Bike->Price = Price;
		Bike->BaseStats.PeakTorqueNm = Torque;
		Bike->BaseStats.MassKg = Mass;
		Bikes.Add(Bike);
	};
	// Yamaha: Team Yamaha Menduni, Grenoble.
	Model(ScooterModern, TEXT("yamaha-bws-50"), TEXT("Yamaha"), TEXT("Yamaha BW'S 50"), 2600, 8.f, 150.f, 2);
	Model(Supermotard, TEXT("yamaha-wr125x"), TEXT("Yamaha"), TEXT("Yamaha WR125X"), 4300, 12.f, 158.f, 2);
	Model(Cross, TEXT("yamaha-yz125"), TEXT("Yamaha"), TEXT("Yamaha YZ125"), 7400, 20.f, 160.f, 2);
	// Suzuki: Moto Labo, Échirolles.
	Model(ScooterModern, TEXT("suzuki-address-125"), TEXT("Suzuki"), TEXT("Suzuki Address 125"), 2900, 9.5f, 150.f, 7);
	Model(Supermotard, TEXT("suzuki-drz4sm"), TEXT("Suzuki"), TEXT("Suzuki DR-Z4SM"), 9800, 24.f, 185.f, 7);
	Model(Cross, TEXT("suzuki-rmz250"), TEXT("Suzuki"), TEXT("Suzuki RM-Z250"), 8300, 24.f, 168.f, 7);
	// Honda: Altitude Moto, Seyssins.
	Model(ScooterModern, TEXT("honda-sh125i"), TEXT("Honda"), TEXT("Honda SH125i"), 3400, 10.f, 150.f, 1);
	Model(ScooterModern, TEXT("honda-forza-125"), TEXT("Honda"), TEXT("Honda Forza 125"), 4700, 11.f, 162.f, 1);
	Model(Cross, TEXT("honda-crf250r"), TEXT("Honda"), TEXT("Honda CRF250R"), 8700, 25.f, 167.f, 1);
	// Kawasaki: Altitude-K, Seyssins.
	Model(Supermotard, TEXT("kawasaki-klx300sm"), TEXT("Kawasaki"), TEXT("Kawasaki KLX300SM"), 6400, 18.f, 180.f, 3);
	Model(Cross, TEXT("kawasaki-kx250"), TEXT("Kawasaki"), TEXT("Kawasaki KX250"), 8500, 25.f, 167.f, 3);
	Model(Cross, TEXT("kawasaki-kx450"), TEXT("Kawasaki"), TEXT("Kawasaki KX450"), 10600, 28.f, 172.f, 3);
	// KTM: Universal Ride, Fontaine.
	Model(Supermotard, TEXT("ktm-390-smc-r"), TEXT("KTM"), TEXT("KTM 390 SMC R"), 6900, 20.f, 175.f, 8);
	Model(Supermotard, TEXT("ktm-690-smc-r"), TEXT("KTM"), TEXT("KTM 690 SMC R"), 12400, 28.f, 188.f, 8);
	Model(Cross, TEXT("ktm-250-sx-f"), TEXT("KTM"), TEXT("KTM 250 SX-F"), 9300, 25.f, 165.f, 8);
	// Ducati: Ducati Grenoble, Saint-Martin-d'Hères.
	Model(Supermotard, TEXT("ducati-hypermotard-698"), TEXT("Ducati"), TEXT("Ducati Hypermotard 698 Mono"), 12900, 28.f, 186.f, 1);
	Model(Cross, TEXT("ducati-desmo450-mx"), TEXT("Ducati"), TEXT("Ducati Desmo450 MX"), 11900, 28.f, 172.f, 1);
	// Triumph: Triumph Grenoble, Échirolles.
	Model(Cross, TEXT("triumph-tf-250-x"), TEXT("Triumph"), TEXT("Triumph TF 250-X"), 9200, 25.f, 166.f, 6);
	Model(Cross, TEXT("triumph-tf-450-rc"), TEXT("Triumph"), TEXT("Triumph TF 450-RC"), 11300, 28.f, 171.f, 6);
	// BMW Motorrad: Moto Speeder, Saint-Martin-d'Hères.
	Model(ScooterModern, TEXT("bmw-c400x"), TEXT("BMW Motorrad"), TEXT("BMW C 400 X"), 7400, 14.f, 198.f, 6);
	Model(ScooterModern, TEXT("bmw-c400gt"), TEXT("BMW Motorrad"), TEXT("BMW C 400 GT"), 7900, 14.f, 206.f, 6);
	return Bikes;
}

void UMFGarageSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Catalog = MakeCollection(this);

	SaveData = Cast<UMFGarageSave>(UGameplayStatics::LoadGameFromSlot(SaveSlot, 0));
	if (!SaveData)
	{
		ResetProgress();
	}
	else
	{
		EnsureCollection();
	}
}

void UMFGarageSubsystem::EnsureCollection()
{
	if (!SaveData)
	{
		return;
	}
	TArray<FName> Ids;
	for (const UMFBikeDefinition* Bike : Catalog)
	{
		if (Bike && Bike->Price == 0)
		{
			Ids.Add(Bike->BikeId);
		}
	}
	bool bChanged = SaveData->EnsureCollection(Ids, MFGarage::StarterBikeId);
	if (!GetBikeDefinition(SaveData->CurrentBikeId))
	{
		// Retain every historical ownership entry, but do not equip an unavailable definition.
		bChanged |= SaveData->SelectOwnedBike(MFGarage::StarterBikeId);
	}
	if (bChanged)
	{
		Save();
	}
}

void UMFGarageSubsystem::ResetProgress()
{
	SaveData = Cast<UMFGarageSave>(UGameplayStatics::CreateSaveGameObject(UMFGarageSave::StaticClass()));
	SaveData->CurrentBikeId = MFGarage::StarterBikeId;
	EnsureCollection();
	Save();
}

bool UMFGarageSubsystem::Save()
{
	// Control runs only change garage state in memory.
	static const bool bControlRun = FParse::Param(FCommandLine::Get(), TEXT("GrenobleCapture"));
	return SaveData && (bControlRun || UGameplayStatics::SaveGameToSlot(SaveData, SaveSlot, 0));
}

FMFOwnedBike* UMFGarageSubsystem::FindCurrentBike() const
{
	if (!SaveData)
	{
		return nullptr;
	}
	const FName Id = SaveData->CurrentBikeId;
	return SaveData->Bikes.FindByPredicate([Id](const FMFOwnedBike& Owned) { return Owned.BikeId == Id; });
}

int32 UMFGarageSubsystem::GetMoney() const
{
	return SaveData ? SaveData->Money : 0;
}

UMFBikeDefinition* UMFGarageSubsystem::GetCurrentBike() const
{
	const FName Id = SaveData ? SaveData->CurrentBikeId : MFGarage::StarterBikeId;
	for (UMFBikeDefinition* Bike : Catalog)
	{
		if (Bike && Bike->BikeId == Id)
		{
			return Bike;
		}
	}
	return Catalog.IsEmpty() ? nullptr : Catalog[0].Get();
}

UMFBikeDefinition* UMFGarageSubsystem::GetBikeDefinition(FName BikeId) const
{
	for (UMFBikeDefinition* Bike : Catalog)
	{
		if (Bike && Bike->BikeId == BikeId) { return Bike; }
	}
	return nullptr;
}

bool UMFGarageSubsystem::OwnsBike(FName BikeId) const
{
	return SaveData && SaveData->Bikes.ContainsByPredicate([BikeId](const FMFOwnedBike& Bike) { return Bike.BikeId == BikeId; });
}

bool UMFGarageSubsystem::BuyBike(FName BikeId)
{
	const UMFBikeDefinition* Bike = GetBikeDefinition(BikeId);
	if (!SaveData || !Bike || !SaveData->PurchaseBike(BikeId, Bike->Price)) { return false; }
	Save();
	return true;
}

FMFBikeLoadout UMFGarageSubsystem::GetBikeLoadout(FName BikeId) const
{
	const FMFOwnedBike* Owned = SaveData ? SaveData->Bikes.FindByPredicate([BikeId](const FMFOwnedBike& Bike) { return Bike.BikeId == BikeId; }) : nullptr;
	return Owned ? Owned->Loadout : FMFBikeLoadout();
}

int32 UMFGarageSubsystem::GetPaintIndex(FName BikeId) const
{
	const FMFOwnedBike* Owned = SaveData ? SaveData->Bikes.FindByPredicate([BikeId](const FMFOwnedBike& Bike) { return Bike.BikeId == BikeId; }) : nullptr;
	return Owned ? FMath::Clamp(Owned->PaintIndex, 0, PaintCount - 1) : 0;
}

int32 UMFGarageSubsystem::GetCurrentPaintIndex() const
{
	const UMFBikeDefinition* Bike = GetCurrentBike();
	return Bike ? GetPaintIndex(Bike->BikeId) : 0;
}

FLinearColor UMFGarageSubsystem::GetCurrentPaintColor() const { return PaintColor(GetCurrentPaintIndex()); }

bool UMFGarageSubsystem::SetCurrentPaint(int32 PaintIndex)
{
	if (!SaveData || !SaveData->SetPaint(PaintIndex, PaintCount)) { return false; }
	Save();
	return true;
}

int32 UMFGarageSubsystem::GetCurrentRiderPaintIndex() const
{
	const FMFOwnedBike* Owned = FindCurrentBike();
	return Owned ? FMath::Clamp(Owned->RiderWardrobe.JacketStyle, 0, RiderWardrobeStyleCount - 1) : 0;
}

bool UMFGarageSubsystem::SetCurrentRiderPaint(int32 PaintIndex)
{
	if (!SaveData || !SaveData->SetRiderPaint(PaintIndex, RiderWardrobeStyleCount)) { return false; }
	Save();
	return true;
}

TConstArrayView<FName> UMFGarageSubsystem::GetGaragePilotIds()
{
	static const FName Ids[] = {
		TEXT("djeff-rei"), TEXT("vivy"), TEXT("kenzo"), TEXT("mila"),
		TEXT("sacha"), TEXT("nours"), TEXT("lina"), TEXT("tibo")
	};
	return MakeArrayView(Ids);
}

FString UMFGarageSubsystem::GetGaragePilotName(FName PilotId)
{
	static const TCHAR* Labels[] = {
		TEXT("Djeff Rei"), TEXT("Vivy"), TEXT("Kenzo"), TEXT("Mila"),
		TEXT("Sacha"), TEXT("Nours"), TEXT("Lina"), TEXT("Tibo")
	};
	const int32 Index = GetGaragePilotIds().Find(PilotId);
	return Labels[Index == INDEX_NONE ? 0 : Index];
}

FName UMFGarageSubsystem::GetBikePilotId(FName BikeId) const
{
	const FMFOwnedBike* Owned = SaveData ? SaveData->Bikes.FindByPredicate([BikeId](const FMFOwnedBike& Bike)
		{ return Bike.BikeId == BikeId; }) : nullptr;
	const auto Ids = GetGaragePilotIds();
	return Owned && Ids.Contains(Owned->PilotId) ? Owned->PilotId : Ids[0];
}

FName UMFGarageSubsystem::GetCurrentPilotId() const
{
	return GetBikePilotId(SaveData ? SaveData->CurrentBikeId : NAME_None);
}

bool UMFGarageSubsystem::SetBikePilot(FName BikeId, FName PilotId)
{
	if (!SaveData || !GetGaragePilotIds().Contains(PilotId) || !GetBikeDefinition(BikeId)) return false;
	FMFOwnedBike* Owned = SaveData->Bikes.FindByPredicate([BikeId](const FMFOwnedBike& Bike) { return Bike.BikeId == BikeId; });
	if (!Owned) return false;
	if (Owned->PilotId != PilotId)
	{
		const FName Previous = Owned->PilotId;
		Owned->PilotId = PilotId;
		if (!Save())
		{
			Owned->PilotId = Previous;
			return false;
		}
	}
	return true;
}

FMFRiderWardrobe UMFGarageSubsystem::GetCurrentRiderWardrobe() const
{
	const FMFOwnedBike* Owned = FindCurrentBike();
	return Owned ? Owned->RiderWardrobe : FMFRiderWardrobe();
}

bool UMFGarageSubsystem::SetCurrentRiderWardrobeStyle(EMFRiderWardrobeItem Item, int32 Style)
{
	if (!SaveData || !SaveData->SetRiderWardrobeStyle(Item, Style, RiderWardrobeStyleCount)) { return false; }
	Save();
	return true;
}

FLinearColor UMFGarageSubsystem::GetCurrentRiderPaintColor() const { return RiderStyleColor(EMFRiderWardrobeItem::Jacket, GetCurrentRiderPaintIndex()); }

FLinearColor UMFGarageSubsystem::RiderPaintColor(int32 PaintIndex)
{
	return RiderStyleColor(EMFRiderWardrobeItem::Jacket, PaintIndex);
}

FString UMFGarageSubsystem::RiderPaintName(int32 PaintIndex)
{
	return RiderStyleName(EMFRiderWardrobeItem::Jacket, PaintIndex);
}

FString UMFGarageSubsystem::WardrobeItemName(EMFRiderWardrobeItem Item)
{
	switch (Item)
	{
	case EMFRiderWardrobeItem::Helmet: return TEXT("Casque");
	case EMFRiderWardrobeItem::Jacket: return TEXT("Veste");
	case EMFRiderWardrobeItem::Pants: return TEXT("Pantalon");
	case EMFRiderWardrobeItem::Boots: return TEXT("Bottes");
	default: return TEXT("Pilote");
	}
}

FString UMFGarageSubsystem::RiderStyleName(EMFRiderWardrobeItem Item, int32 Style)
{
	static const TCHAR* Names[4][RiderWardrobeStyleCount] = {
		{ TEXT("Noir mat"), TEXT("Rouge course"), TEXT("Bleu électrique"), TEXT("Vert acide"), TEXT("Jaune cross") },
		{ TEXT("Gris d'origine"), TEXT("Rouge course"), TEXT("Bleu électrique"), TEXT("Vert acide"), TEXT("Violet nuit") },
		{ TEXT("Jean d'origine"), TEXT("Noir renforcé"), TEXT("Bleu indigo"), TEXT("Gris acier"), TEXT("Rouge course") },
		{ TEXT("Cuir d'origine"), TEXT("Noir mat"), TEXT("Blanc racing"), TEXT("Rouge course"), TEXT("Or") },
	};
	const int32 ItemIndex = FMath::Clamp(static_cast<int32>(Item), 0, 3);
	return Names[ItemIndex][FMath::Clamp(Style, 0, RiderWardrobeStyleCount - 1)];
}

FLinearColor UMFGarageSubsystem::RiderStyleColor(EMFRiderWardrobeItem Item, int32 Style)
{
	static const FLinearColor Colors[4][RiderWardrobeStyleCount] = {
		{ FLinearColor(0.025f,0.03f,0.04f), FLinearColor(0.8f,0.03f,0.04f), FLinearColor(0.04f,0.3f,0.9f), FLinearColor(0.08f,0.8f,0.22f), FLinearColor(0.95f,0.65f,0.04f) },
		{ FLinearColor(0.55f,0.57f,0.6f), FLinearColor(0.8f,0.03f,0.04f), FLinearColor(0.04f,0.3f,0.9f), FLinearColor(0.08f,0.8f,0.22f), FLinearColor(0.42f,0.06f,0.62f) },
		{ FLinearColor(0.035f,0.04f,0.055f), FLinearColor(0.018f,0.02f,0.025f), FLinearColor(0.035f,0.08f,0.22f), FLinearColor(0.34f,0.38f,0.42f), FLinearColor(0.42f,0.025f,0.035f) },
		{ FLinearColor(0.12f,0.055f,0.025f), FLinearColor(0.018f,0.02f,0.025f), FLinearColor(0.88f,0.9f,0.92f), FLinearColor(0.72f,0.025f,0.025f), FLinearColor(0.78f,0.48f,0.08f) },
	};
	const int32 ItemIndex = FMath::Clamp(static_cast<int32>(Item), 0, 3);
	return Colors[ItemIndex][FMath::Clamp(Style, 0, RiderWardrobeStyleCount - 1)];
}

UMFBikeDefinition* UMFGarageSubsystem::GetNextUnownedBike(EMFVehicleCategory Category) const
{
	for (UMFBikeDefinition* Bike : Catalog)
	{
		// Brand models are sold only by their dealer in Grenoble; the drag offer stays on the NOSSEN editions.
		const bool bBrandModel = !Bike || (Bike->Brand != FName(TEXT("NOSSEN")) && !Bike->Brand.IsNone());
		if (Bike && !bBrandModel && Bike->VehicleCategory == Category && Bike->Price > 0 && !OwnsBike(Bike->BikeId)) { return Bike; }
	}
	return nullptr;
}

FLinearColor UMFGarageSubsystem::PaintColor(int32 PaintIndex)
{
	static const FLinearColor Colors[] = { FLinearColor::White, FLinearColor(0.8f,0.03f,0.04f), FLinearColor(0.04f,0.3f,0.9f),
		FLinearColor(0.08f,0.8f,0.22f), FLinearColor(0.6f,0.07f,0.9f), FLinearColor(0.95f,0.6f,0.05f), FLinearColor(0.9f,0.92f,0.96f),
		FLinearColor(1.f,0.78f,0.02f), FLinearColor(1.f,0.34f,0.02f) };
	static_assert(static_cast<int32>(UE_ARRAY_COUNT(Colors)) == PaintCount, "one colour per paint");
	return Colors[FMath::Clamp(PaintIndex, 0, PaintCount - 1)];
}

FString UMFGarageSubsystem::PaintName(int32 PaintIndex)
{
	static const TCHAR* Names[] = { TEXT("Livrée d'origine"), TEXT("Rouge"), TEXT("Bleu"), TEXT("Vert"), TEXT("Violet"), TEXT("Or"), TEXT("Blanc"),
		TEXT("Jaune"), TEXT("Orange") };
	static_assert(static_cast<int32>(UE_ARRAY_COUNT(Names)) == PaintCount, "one name per paint");
	return Names[FMath::Clamp(PaintIndex, 0, PaintCount - 1)];
}

TArray<UMFBikeDefinition*> UMFGarageSubsystem::GetBrandBikes(FName Brand) const
{
	TArray<UMFBikeDefinition*> Bikes;
	if (Brand.IsNone())
	{
		return Bikes;
	}
	for (const EMFVehicleCategory Category : { EMFVehicleCategory::Scooter, EMFVehicleCategory::Supermotard, EMFVehicleCategory::Cross })
	{
		for (UMFBikeDefinition* Bike : Catalog)
		{
			if (Bike && Bike->Brand == Brand && Bike->Price > 0 && Bike->VehicleCategory == Category)
			{
				Bikes.Add(Bike);
			}
		}
	}
	return Bikes;
}

int32 UMFGarageSubsystem::ReportTaxiFare(int32 Fare, int32 Tip, const FString& From, const FString& To, int32 NightBonus)
{
	if (!SaveData)
	{
		return 0;
	}
	const int32 Earned = SaveData->AddMoney(FMath::Max(0, Fare) + FMath::Max(0, Tip));
	SaveData->TaxiRides = FMath::Min(SaveData->TaxiRides, MAX_int32 - 1) + 1;
	FString Detail = FString::Printf(TEXT("%s  ·  %s"), *From, *To);
	if (Tip > 0) Detail += FString::Printf(TEXT("  ·  dont %d € de pourboire"), Tip);
	if (NightBonus > 0) Detail += FString::Printf(TEXT("  ·  prime de nuit %d €"), NightBonus);
	PushNotice(FString::Printf(TEXT("COURSE DE TAXI  +%d €"), Earned), Detail, FLinearColor(1.f, 0.78f, 0.05f));
	Save();
	return Earned;
}

int32 UMFGarageSubsystem::ReportStreetDuel(FName RacerId, const FString& RacerName, bool bWon, int32 WinReward, int32 FinishReward)
{
	if (!SaveData)
	{
		return 0;
	}
	const int32 Earned = SaveData->RecordStreetDuel(RacerId, bWon, WinReward, FinishReward);
	const int32 Wins = GetStreetDuelWins(RacerId);
	const FString Upper = FText::FromString(RacerName).ToUpper().ToString();
	PushNotice(bWon ? FString::Printf(TEXT("DUEL GAGNÉ CONTRE %s  +%d €"), *Upper, Earned)
			: FString::Printf(TEXT("%s A GAGNÉ LE DUEL  +%d €"), *Upper, Earned),
		bWon ? FString::Printf(TEXT("Victoire n° %d contre %s  ·  prochain duel un peu plus rapide"), Wins, *RacerName)
			: FString::Printf(TEXT("Retrouve %s dans les rues pour la revanche"), *RacerName),
		bWon ? FLinearColor(0.15f, 0.95f, 0.3f) : FLinearColor(1.f, 0.36f, 0.2f));
	Save();
	return Earned;
}

int32 UMFGarageSubsystem::GetStreetDuelWins(FName RacerId) const
{
	const int32* Wins = SaveData ? SaveData->StreetDuelWins.Find(RacerId) : nullptr;
	return Wins ? *Wins : 0;
}

int32 UMFGarageSubsystem::GetStreetDuelWinsTotal() const
{
	int32 Total = 0;
	if (SaveData)
	{
		for (const TPair<FName, int32>& Pair : SaveData->StreetDuelWins)
		{
			Total += Pair.Value;
		}
	}
	return Total;
}

bool UMFGarageSubsystem::AreStreetDuelsOn() const
{
	return !SaveData || !SaveData->bStreetDuelsOff;
}

void UMFGarageSubsystem::SetStreetDuelsOn(bool bOn)
{
	if (!SaveData || SaveData->bStreetDuelsOff == !bOn)
	{
		return;
	}
	SaveData->bStreetDuelsOff = !bOn;
	PushNotice(bOn ? FString(TEXT("DUELS DE RUE ACTIVÉS")) : FString(TEXT("DUELS DE RUE DÉSACTIVÉS")),
		bOn ? FString(TEXT("Approche-toi d'un pilote de la ville et appuie sur Entrée / Croix")) : FString(TEXT("Les pilotes roulent sans te défier  ·  H / Share pour les réactiver")),
		FLinearColor(0.3f, 0.75f, 1.f));
	Save();
}

FString UMFGarageSubsystem::CourierTitle(int32 Deliveries)
{
	return Deliveries >= 20 ? FString(TEXT("Légende du sucre"))
		: Deliveries >= 12 ? FString(TEXT("Livreur de nuit"))
		: Deliveries >= 6 ? FString(TEXT("Coursier de confiance"))
		: Deliveries >= 3 ? FString(TEXT("Coursier du coin"))
		: FString(TEXT("Inconnu au bataillon"));
}

int32 UMFGarageSubsystem::ReportDelivery(int32 Fare, int32 Tip, int32 SugarKg, int32 TeaPacks, bool bPolice, const FString& Title, const FString& Detail)
{
	if (!SaveData)
	{
		return 0;
	}
	const int32 Earned = SaveData->RecordDelivery(FMath::Max(0, Fare) + FMath::Max(0, Tip), SugarKg, TeaPacks, bPolice);
	PushNotice(FString::Printf(TEXT("%s  +%d €"), *Title, Earned), Detail,
		bPolice ? FLinearColor(0.25f, 0.55f, 1.f) : FLinearColor(0.95f, 0.62f, 0.25f));
	Save();
	return Earned;
}

int32 UMFGarageSubsystem::PayFine(int32 Euros, const FString& Title, const FString& Detail)
{
	if (!SaveData)
	{
		return 0;
	}
	const int32 Paid = SaveData->TakeMoney(Euros);
	const FString Line = Paid < Euros ? FString::Printf(TEXT("%s  ·  %d € de plus, tu ne les avais pas"), *Detail, Euros - Paid) : Detail;
	PushNotice(FString::Printf(TEXT("%s  -%d €"), *Title, Paid), Line, FLinearColor(0.25f, 0.5f, 1.f));
	Save();
	return Paid;
}

int32 UMFGarageSubsystem::GetDeliveriesDone() const { return SaveData ? SaveData->DeliveriesDone : 0; }
int32 UMFGarageSubsystem::GetSugarKgDelivered() const { return SaveData ? SaveData->SugarKgDelivered : 0; }
int32 UMFGarageSubsystem::GetTeaPacksDelivered() const { return SaveData ? SaveData->TeaPacksDelivered : 0; }
bool UMFGarageSubsystem::IsOperationDonutDone() const { return SaveData && SaveData->bOperationDonutDone; }
int32 UMFGarageSubsystem::GetTaxiRides() const { return SaveData ? SaveData->TaxiRides : 0; }

TArray<UMFBikeDefinition*> UMFGarageSubsystem::GetBikesInCategory(EMFVehicleCategory Category) const
{
	TArray<UMFBikeDefinition*> Bikes;
	for (UMFBikeDefinition* Bike : Catalog)
	{
		if (Bike && Bike->VehicleCategory == Category)
		{
			Bikes.Add(Bike);
		}
	}
	return Bikes;
}

bool UMFGarageSubsystem::SelectBike(FName BikeId)
{
	if (!SaveData || !Catalog.ContainsByPredicate([BikeId](const UMFBikeDefinition* Bike) { return Bike && Bike->BikeId == BikeId; })
		|| !SaveData->SelectOwnedBike(BikeId))
	{
		return false;
	}
	Save();
	return true;
}

bool UMFGarageSubsystem::SelectCategory(EMFVehicleCategory Category)
{
	const UMFBikeDefinition* Current = GetCurrentBike();
	if (Current && Current->VehicleCategory == Category)
	{
		return true;
	}
	const TArray<UMFBikeDefinition*> Bikes = GetBikesInCategory(Category);
	return !Bikes.IsEmpty() && SelectBike(Bikes[0]->BikeId);
}

bool UMFGarageSubsystem::CycleBike(int32 Direction)
{
	const UMFBikeDefinition* Current = GetCurrentBike();
	if (!Current || Direction == 0)
	{
		return false;
	}
	const TArray<UMFBikeDefinition*> Bikes = GetBikesInCategory(Current->VehicleCategory);
	const int32 Index = Bikes.IndexOfByKey(Current);
	if (Index == INDEX_NONE || Bikes.Num() < 2)
	{
		return false;
	}
	for (int32 Step = 1; Step < Bikes.Num(); ++Step)
	{
		const int32 Next = (Index + (Direction > 0 ? Step : Bikes.Num() - Step)) % Bikes.Num();
		if (OwnsBike(Bikes[Next]->BikeId)) { return SelectBike(Bikes[Next]->BikeId); }
	}
	return false;
}

bool UMFGarageSubsystem::CycleCategory(int32 Direction)
{
	const UMFBikeDefinition* Current = GetCurrentBike();
	if (!Current || Direction == 0)
	{
		return false;
	}
	const int32 Count = static_cast<int32>(EMFVehicleCategory::Count);
	const int32 Next = (static_cast<int32>(Current->VehicleCategory) + (Direction > 0 ? 1 : Count - 1)) % Count;
	return SelectCategory(static_cast<EMFVehicleCategory>(Next));
}

FMFBikeLoadout UMFGarageSubsystem::GetCurrentLoadout() const
{
	const FMFOwnedBike* Owned = FindCurrentBike();
	return Owned ? Owned->Loadout : FMFBikeLoadout();
}

FMFBikeStats UMFGarageSubsystem::GetCurrentStats() const
{
	const UMFBikeDefinition* Bike = GetCurrentBike();
	return Bike ? Bike->ComputeStats(GetCurrentLoadout()) : FMFBikeStats();
}

int32 UMFGarageSubsystem::GetPartLevel(EMFPartCategory Category) const
{
	return GetCurrentLoadout().GetLevel(Category);
}

int32 UMFGarageSubsystem::GetNextUpgradeCost(EMFPartCategory Category) const
{
	const UMFBikeDefinition* Bike = GetCurrentBike();
	return Bike ? UpgradeCost(*Bike, GetCurrentLoadout(), Category) : -1;
}

bool UMFGarageSubsystem::BuyUpgrade(EMFPartCategory Category)
{
	const UMFBikeDefinition* Bike = GetCurrentBike();
	const int32 Cost = GetNextUpgradeCost(Category);
	if (!SaveData || !Bike || !SaveData->PurchaseUpgrade(Category, Cost, Bike->GetMaxLevel(Category)))
	{
		return false;
	}
	const int32 NewLevel = GetPartLevel(Category);
	UE_LOG(LogTemp, Log, TEXT("MFGarage: bought %s stage %d for %d, money now %d"),
		*StaticEnum<EMFPartCategory>()->GetNameStringByValue(static_cast<int64>(Category)), NewLevel, Cost, SaveData->Money);
	++LoadoutSerial;
	Save();
	return true;
}

FMFLadderRung UMFGarageSubsystem::MakeLadderRung(int32 Index, const UMFBikeDefinition& Bike)
{
	FMFLadderRung Rung;
	Rung.Index = FMath::Clamp(Index, 0, LadderLength - 1);
	Rung.OpponentName = MFGarage::OpponentName(Rung.Index);

	// Three stages per rung, dealt round-robin across the part families.
	int32 StagesLeft = Rung.Index * 3;
	for (int32 Pass = 0; StagesLeft > 0 && Pass < 10; ++Pass)
	{
		for (EMFPartCategory Category : MFGarage::UpgradeOrder)
		{
			int32& Level = Rung.Loadout.Levels.FindOrAdd(Category);
			if (StagesLeft > 0 && Level < Bike.GetMaxLevel(Category))
			{
				++Level;
				--StagesLeft;
			}
		}
	}

	// Riders get sharper up the ladder: tighter launches, shifts closer to the perfect window.
	Rung.Profile.LaunchRpmError = FMath::Max(0.03f, 0.12f - 0.01f * Rung.Index);
	Rung.Profile.ShiftRpmFraction = FMath::Min(0.965f, 0.88f + 0.009f * Rung.Index);
	Rung.Profile.ShiftJitter = 0.02f;
	Rung.Profile.bUsesNitro = Rung.Loadout.GetLevel(EMFPartCategory::Nitrous) > 0;
	Rung.Profile.NitroAtDistanceFraction = 0.35f;

	Rung.WinReward = 500 + 250 * Rung.Index;
	Rung.LossReward = 100 + 25 * Rung.Index;
	return Rung;
}

FMFLadderRung UMFGarageSubsystem::GetCurrentRung() const
{
	const UMFBikeDefinition* Bike = GetCurrentBike();
	return Bike ? MakeLadderRung(SaveData ? SaveData->LadderIndex : 0, *Bike) : FMFLadderRung();
}

bool UMFGarageSubsystem::IsLadderComplete() const
{
	return SaveData && SaveData->bLadderComplete;
}

int32 UMFGarageSubsystem::GetRacesWon() const
{
	return SaveData ? SaveData->RacesWon : 0;
}

int32 UMFGarageSubsystem::GetRacesRun() const
{
	return SaveData ? SaveData->RacesRun : 0;
}

int32 UMFGarageSubsystem::ReportRace(const FMFRaceResult& Result)
{
	if (!SaveData)
	{
		return 0;
	}
	const FMFLadderRung Rung = GetCurrentRung();
	const int32 Earned = Result.bPlayerWon ? Rung.WinReward : Rung.LossReward;
	const int32 UnlockedBefore = CountUnlockedConcessions();

	SaveData->Money += Earned;
	++SaveData->RacesRun;
	if (Result.bPlayerWon)
	{
		++SaveData->RacesWon;
		if (SaveData->LadderIndex >= LadderLength - 1)
		{
			SaveData->bLadderComplete = true;
		}
		else
		{
			++SaveData->LadderIndex;
		}
	}
	UE_LOG(LogTemp, Log, TEXT("MFGarage: race %d at rung %d %s (%.3f s vs %.3f s), +%d, money now %d"),
		SaveData->RacesRun, Rung.Index + 1, Result.bPlayerWon ? TEXT("won") : TEXT("lost"),
		Result.PlayerTimeS, Result.OpponentTimeS, Earned, SaveData->Money);
	AnnounceUnlocks(UnlockedBefore);
	Save();
	return Earned;
}

float UMFGarageSubsystem::PredictTime(const FMFBikeStats& Stats, bool bUseNitro, float ShiftRpmFraction,
	float LaunchOffset, float DistanceM)
{
	FMFDragSimulator Probe;
	Probe.Reset(Stats, DistanceM);
	const float Launch = Probe.GetOptimalLaunchRpmFraction() + LaunchOffset;
	return FMFDragSimulator::SimulateRun(Stats, DistanceM, Launch, ShiftRpmFraction, bUseNitro && Stats.HasNitro());
}

int32 UMFGarageSubsystem::ReportCityRace(FName EventId, bool bWon, float TimeS, int32 WinReward, int32 FinishReward)
{
	if (!SaveData) { return 0; }
	const int32 Before = SaveData->CityRacesRun;
	const int32 UnlockedBefore = CountUnlockedConcessions();
	const int32 Earned = SaveData->RecordCityRace(EventId, bWon, TimeS, WinReward, FinishReward);
	if (SaveData->CityRacesRun != Before)
	{
		// Every win also brings a colour part, better ones as the wins pile up.
		if (bWon)
		{
			GrantRewardPart(RaceRewardTier(GetTotalWins()), TEXT("Victoire en course"));
		}
		AnnounceUnlocks(UnlockedBefore);
		Save();
	}
	return Earned;
}

float UMFGarageSubsystem::GetCityBestTime(FName EventId) const
{
	const float* Best = SaveData ? SaveData->CityBestTimes.Find(EventId) : nullptr;
	return Best ? *Best : 0.f;
}

// --------------------------------------------------------------------------- colour parts and concessions

namespace MFConcession
{
	// Docks at the port, then the stunt park, then the hills: each one sells the next grades up.
	const FMFConcessionInfo Infos[] = {
		{ 1, TEXT("DOCKS MOTORS"), TEXT("sur le quai du port"),
			EMFPartRarity::Uncommon, EMFPartRarity::Rare, 1, 3, 2, 5000 },
		{ 2, TEXT("STUNT PARK PERFORMANCE"), TEXT("au stunt park, après la porte est"),
			EMFPartRarity::Rare, EMFPartRarity::Epic, 2, 4, 5, 25000 },
		{ 3, TEXT("COLLINE RACING"), TEXT("dans les collines, sur la route du nord"),
			EMFPartRarity::Epic, EMFPartRarity::Legendary, 3, 5, 10, 80000 },
	};

	/** The lower grade of the tier two times in three, the higher one otherwise. */
	EMFPartRarity RollRarity(FRandomStream& Rng, const FMFConcessionInfo& Info)
	{
		return Rng.FRand() < 0.65f ? Info.MinRarity : Info.MaxRarity;
	}

	int32 SlotIndex(int32 Tier, int32 Slot)
	{
		return (Tier - 1) * UMFGarageSubsystem::ConcessionStockSize + Slot;
	}
}

const FMFConcessionInfo& UMFGarageSubsystem::GetConcessionInfo(int32 Tier)
{
	return MFConcession::Infos[FMath::Clamp(Tier, 1, ConcessionCount) - 1];
}

FString UMFGarageSubsystem::FormatThousands(int64 Value)
{
	const FString Digits = FString::Printf(TEXT("%lld"), FMath::Abs(Value));
	FString Out;
	for (int32 Index = 0; Index < Digits.Len(); ++Index)
	{
		if (Index > 0 && (Digits.Len() - Index) % 3 == 0)
		{
			Out.AppendChar(TEXT(' '));
		}
		Out.AppendChar(Digits[Index]);
	}
	return Value < 0 ? TEXT("-") + Out : Out;
}

FString UMFGarageSubsystem::ConcessionRequirement(int32 Tier)
{
	const FMFConcessionInfo& Info = GetConcessionInfo(Tier);
	return FString::Printf(TEXT("%d victoires en course ou %s pts de figures"), Info.WinsNeeded, *FormatThousands(Info.PointsNeeded));
}

FMFPartOffer UMFGarageSubsystem::MakeConcessionOffer(int32 Tier, int32 Slot, int32 Restock)
{
	const FMFConcessionInfo& Info = GetConcessionInfo(Tier);
	FRandomStream Rng(Info.Tier * 9157 + Slot * 4271 + Restock * 7919 + 13);
	FMFPartOffer Offer;
	// Slots walk through the families two at a time, so a fresh shelf shows four different ones.
	const int32 Families = static_cast<int32>(EMFPartCategory::Count);
	const int32 First = FRandomStream(Info.Tier * 613 + 29).RandRange(0, Families - 1);
	Offer.Category = static_cast<EMFPartCategory>((First + Slot * 2 + Restock * 3) % Families);
	// The last slot always holds the best grade the dealer sells.
	Offer.Rarity = Slot == ConcessionStockSize - 1 ? Info.MaxRarity : MFConcession::RollRarity(Rng, Info);
	Offer.Level = Rng.RandRange(Info.MinLevel, Info.MaxLevel);
	Offer.Price = UMFBikeDefinition::PartPrice(Offer.Level, Offer.Rarity);
	return Offer;
}

FMFPartOffer UMFGarageSubsystem::RollPart(int32 Tier, int32 Seed)
{
	const FMFConcessionInfo& Info = GetConcessionInfo(Tier);
	FRandomStream Rng(Seed * 31 + Info.Tier * 1013 + 5);
	FMFPartOffer Part;
	Part.Category = static_cast<EMFPartCategory>(Rng.RandRange(0, static_cast<int32>(EMFPartCategory::Count) - 1));
	Part.Rarity = MFConcession::RollRarity(Rng, Info);
	Part.Level = Rng.RandRange(Info.MinLevel, Info.MaxLevel);
	Part.Price = UMFBikeDefinition::PartPrice(Part.Level, Part.Rarity);
	return Part;
}

int32 UMFGarageSubsystem::UpgradeCost(const UMFBikeDefinition& Bike, const FMFBikeLoadout& Loadout, EMFPartCategory Category)
{
	const int32 Base = Bike.GetNextUpgradeCost(Category, Loadout.GetLevel(Category));
	if (Base < 0)
	{
		return -1;
	}
	// Taking an epic part one level further costs epic money.
	return FMath::RoundToInt(Base * UMFBikeDefinition::RarityPriceFactor(Loadout.GetRarity(Category)) / 10.f) * 10;
}

int32 UMFGarageSubsystem::RaceRewardTier(int32 TotalWins)
{
	return FMath::Clamp(1 + (FMath::Max(TotalWins, 1) - 1) / 4, 1, ConcessionCount);
}

int64 UMFGarageSubsystem::ComboRewardThreshold(int32 Tier)
{
	static const int64 Points[] = { 3000, 6000, 12000 };
	return Points[FMath::Clamp(Tier, 1, ConcessionCount) - 1];
}

int32 UMFGarageSubsystem::ComboRewardTier(int64 Points, float& OutChance)
{
	// Small combos only sometimes pay, so repeating one easy line is not a part farm.
	static const float Chances[] = { 0.4f, 0.7f, 1.f };
	for (int32 Tier = ConcessionCount; Tier >= 1; --Tier)
	{
		if (Points >= ComboRewardThreshold(Tier))
		{
			OutChance = Chances[Tier - 1];
			return Tier;
		}
	}
	OutChance = 0.f;
	return 0;
}

int32 UMFGarageSubsystem::GetTotalWins() const
{
	return SaveData ? SaveData->CityRacesWon + SaveData->RacesWon : 0;
}

int64 UMFGarageSubsystem::GetTrickPoints() const
{
	return SaveData ? SaveData->TrickPoints : 0;
}

int64 UMFGarageSubsystem::GetBestCombo() const
{
	return SaveData ? SaveData->BestCombo : 0;
}

int32 UMFGarageSubsystem::GetPartsWon() const
{
	return SaveData ? SaveData->PartsWon : 0;
}

bool UMFGarageSubsystem::IsConcessionUnlocked(int32 Tier) const
{
	if (Tier < 1 || Tier > ConcessionCount)
	{
		return false;
	}
	const FMFConcessionInfo& Info = GetConcessionInfo(Tier);
	return GetTotalWins() >= Info.WinsNeeded || GetTrickPoints() >= Info.PointsNeeded;
}

FString UMFGarageSubsystem::GetConcessionProgress(int32 Tier) const
{
	const FMFConcessionInfo& Info = GetConcessionInfo(Tier);
	return FString::Printf(TEXT("Victoires %d/%d   ·   Figures %s/%s pts"), FMath::Min(GetTotalWins(), Info.WinsNeeded),
		Info.WinsNeeded, *FormatThousands(FMath::Min(GetTrickPoints(), Info.PointsNeeded)), *FormatThousands(Info.PointsNeeded));
}

TArray<FMFPartOffer> UMFGarageSubsystem::GetConcessionStock(int32 Tier) const
{
	TArray<FMFPartOffer> Stock;
	for (int32 Slot = 0; Slot < ConcessionStockSize; ++Slot)
	{
		// A sold slot refills on its own, and every city race brings a new delivery to all shelves.
		const int32 Restock = SaveData
			? SaveData->GetRestocks(MFConcession::SlotIndex(Tier, Slot)) + 5 * SaveData->CityRacesRun : 0;
		Stock.Add(MakeConcessionOffer(Tier, Slot, Restock));
	}
	return Stock;
}

EMFPartRarity UMFGarageSubsystem::GetPartRarity(EMFPartCategory Category) const
{
	return GetCurrentLoadout().GetRarity(Category);
}

bool UMFGarageSubsystem::IsBetterThanInstalled(const FMFPartOffer& Part) const
{
	const FMFBikeLoadout Loadout = GetCurrentLoadout();
	return UMFBikeDefinition::PartPower(Part.Level, Part.Rarity)
		> UMFBikeDefinition::PartPower(Loadout.GetLevel(Part.Category), Loadout.GetRarity(Part.Category)) + 1e-3f;
}

EMFPartPurchase UMFGarageSubsystem::BuyConcessionPart(int32 Tier, int32 Slot)
{
	const UMFBikeDefinition* Bike = GetCurrentBike();
	if (!SaveData || !Bike)
	{
		return EMFPartPurchase::NoBike;
	}
	if (!IsConcessionUnlocked(Tier))
	{
		return EMFPartPurchase::Locked;
	}
	const TArray<FMFPartOffer> Stock = GetConcessionStock(Tier);
	if (!Stock.IsValidIndex(Slot))
	{
		return EMFPartPurchase::NoSuchPart;
	}
	const FMFPartOffer& Part = Stock[Slot];
	if (!IsBetterThanInstalled(Part))
	{
		return EMFPartPurchase::NotBetter;
	}
	if (SaveData->Money < Part.Price)
	{
		return EMFPartPurchase::TooExpensive;
	}
	if (!SaveData->InstallPart(Part, Part.Price, Bike->GetMaxLevel(Part.Category)))
	{
		return EMFPartPurchase::NoSuchPart;
	}
	SaveData->Restock(MFConcession::SlotIndex(Tier, Slot));
	++LoadoutSerial;
	UE_LOG(LogTemp, Log, TEXT("MFGarage: concession %d sold %s %s for %d, money now %d"), Tier,
		*UMFBikeDefinition::PartName(Part.Category), *UMFBikeDefinition::PartGradeText(Part.Level, Part.Rarity), Part.Price, SaveData->Money);
	Save();
	return EMFPartPurchase::Bought;
}

void UMFGarageSubsystem::ReportTrickCombo(int64 Points)
{
	if (!SaveData || Points <= 0)
	{
		return;
	}
	const int32 UnlockedBefore = CountUnlockedConcessions();
	SaveData->RecordTrickCombo(Points);
	float Chance = 0.f;
	if (const int32 Tier = ComboRewardTier(Points, Chance); Tier > 0)
	{
		FRandomStream Luck(SaveData->CombosBanked * 7 + 11);
		if (Luck.FRand() < Chance)
		{
			GrantRewardPart(Tier, FString::Printf(TEXT("Combo de %s pts"), *FormatThousands(Points)));
		}
	}
	AnnounceUnlocks(UnlockedBefore);
	Save();
}

FMFPartOffer UMFGarageSubsystem::GrantRewardPart(int32 Tier, const FString& Reason)
{
	const UMFBikeDefinition* Bike = GetCurrentBike();
	if (!SaveData || !Bike)
	{
		return FMFPartOffer();
	}
	const FMFPartOffer Part = RollPart(Tier, SaveData->RewardRolls);
	SaveData->RewardRolls = FMath::Min(SaveData->RewardRolls, MAX_int32 - 1) + 1;
	SaveData->PartsWon = FMath::Min(SaveData->PartsWon, MAX_int32 - 1) + 1;
	const FString What = UMFBikeDefinition::PartName(Part.Category) + TEXT(" ") + UMFBikeDefinition::PartGradeText(Part.Level, Part.Rarity);
	const FString Title = UMFBikeDefinition::RarityTitle(Part.Rarity) + TEXT(" GAGNÉE !");
	if (IsBetterThanInstalled(Part) && SaveData->InstallPart(Part, 0, Bike->GetMaxLevel(Part.Category)))
	{
		++LoadoutSerial;
		PushNotice(Title, FString::Printf(TEXT("%s  ·  %s  ·  montée sur ta moto"), *Reason, *What),
			UMFBikeDefinition::RarityColor(Part.Rarity));
	}
	else
	{
		const int32 Sold = SaveData->AddMoney(FMath::RoundToInt(Part.Price * ResaleShare / 10.f) * 10);
		PushNotice(Title, FString::Printf(TEXT("%s  ·  %s  ·  revendue +%d € (la tienne est meilleure)"), *Reason, *What, Sold),
			UMFBikeDefinition::RarityColor(Part.Rarity));
	}
	UE_LOG(LogTemp, Log, TEXT("MFGarage: reward tier %d (%s): %s"), Tier, *Reason, *What);
	return Part;
}

void UMFGarageSubsystem::PushNotice(const FString& Title, const FString& Detail, const FLinearColor& Color)
{
	FMFGarageNotice& Notice = Notices.AddDefaulted_GetRef();
	Notice.Title = Title;
	Notice.Detail = Detail;
	Notice.Color = Color;
	Notice.TimeS = FPlatformTime::Seconds();
	if (Notices.Num() > 4)
	{
		Notices.RemoveAt(0);
	}
}

int32 UMFGarageSubsystem::CountUnlockedConcessions() const
{
	int32 Count = 0;
	for (int32 Tier = 1; Tier <= ConcessionCount; ++Tier)
	{
		Count += IsConcessionUnlocked(Tier) ? 1 : 0;
	}
	return Count;
}

void UMFGarageSubsystem::AnnounceUnlocks(int32 UnlockedBefore)
{
	// Requirements grow with the tier, so the unlocked dealers are always the first ones.
	for (int32 Tier = UnlockedBefore + 1; Tier <= CountUnlockedConcessions(); ++Tier)
	{
		const FMFConcessionInfo& Info = GetConcessionInfo(Tier);
		PushNotice(FString::Printf(TEXT("NOUVELLE CONCESSION : %s"), Info.Name),
			FString::Printf(TEXT("%s  ·  pièces %s et %s, Lv%d à Lv%d"), Info.Place, *UMFBikeDefinition::RarityName(Info.MinRarity),
				*UMFBikeDefinition::RarityName(Info.MaxRarity), Info.MinLevel, Info.MaxLevel),
			UMFBikeDefinition::RarityColor(Info.MaxRarity));
	}
}

#undef LOCTEXT_NAMESPACE
