// MotorFighterz — taxi rides and deliveries through the real Grenoble.

#include "MFTaxiService.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MFGarageSubsystem.h"
#include "MFBikeDefinition.h"
#include "MFGrenobleMap.h"
#include "MFGrenoblePilotMount.h"
#include "MFOpenWorldBike.h"
#include "MFPoliceChase.h"

namespace MFTaxi
{
	const FLinearColor Waiting(1.f, 0.78f, 0.05f);
	const FLinearColor Riding(0.15f, 0.95f, 0.3f);
	/** An order waiting at its warehouse. */
	const FLinearColor Warehouse(0.95f, 0.5f, 0.12f);
	const FLinearColor Cancelled(0.9f, 0.12f, 0.1f);
	const FLinearColor Gone(0.6f, 0.6f, 0.6f);

	const TCHAR* const Names[] = {
		TEXT("Camille"), TEXT("Léa"), TEXT("Hugo"), TEXT("Inès"), TEXT("Mathis"), TEXT("Chloé"), TEXT("Yanis"), TEXT("Manon"),
		TEXT("Louis"), TEXT("Sarah"), TEXT("Nathan"), TEXT("Jade"), TEXT("Lucas"), TEXT("Emma"), TEXT("Rayan"), TEXT("Zoé"),
		TEXT("Malik"), TEXT("Lina"), TEXT("Théo"), TEXT("Nour")
	};

	FString Distance(float Metres)
	{
		return Metres >= 1000.f ? FString::Printf(TEXT("%.1f km"), Metres / 1000.f).Replace(TEXT("."), TEXT(","))
			: FString::Printf(TEXT("%.0f m"), Metres);
	}

	FString Clock(float Seconds)
	{
		return FString::Printf(TEXT("%d:%02d"), FMath::FloorToInt(Seconds / 60.f), FMath::FloorToInt(Seconds) % 60);
	}

	/** "cours Jean-Jaurès, Grenoble" -> "cours Jean-Jaurès". */
	FString Street(const FString& Address)
	{
		FString Out = Address;
		Out.RemoveFromEnd(TEXT(", Grenoble"));
		return Out;
	}

	/** "minuit", "2 h du matin", "23 h". */
	FString NightTime(int32 Hour)
	{
		return Hour == 0 ? FString(TEXT("minuit")) : Hour < 12 ? FString::Printf(TEXT("%d h du matin"), Hour) : FString::Printf(TEXT("%d h"), Hour);
	}
}

AMFTaxiService::AMFTaxiService()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

FString AMFTaxiService::CargoText(int32 Sugar, int32 Tea)
{
	const FString SugarText = Sugar > 0 ? FString::Printf(TEXT("%d kg de sucre"), Sugar) : FString();
	const FString TeaText = Tea > 0 ? FString::Printf(TEXT("%d %s de tisane"), Tea, Tea > 1 ? TEXT("boîtes") : TEXT("boîte")) : FString();
	if (!SugarText.IsEmpty() && !TeaText.IsEmpty())
	{
		return SugarText + TEXT(" et ") + TeaText;
	}
	return !SugarText.IsEmpty() ? SugarText : !TeaText.IsEmpty() ? TeaText : FString(TEXT("un carton"));
}

FString AMFTaxiService::DeliveryLine(int32 DeliveriesBefore, bool bDonutDone, int32 Pick)
{
	// Before Opération Donut: the rider starts wondering who needs all that sugar and tea.
	static const TCHAR* const Mystery[] = {
		TEXT("« Pose ça là, merci. » Du sucre. Rien que du sucre."),
		TEXT("Encore du sucre et de la tisane... Qui consomme tout ça ?"),
		TEXT("Le gérant regarde dans la rue avant d'ouvrir le carton."),
		TEXT("Une voiture de police attend au coin de la rue. Coïncidence ?"),
		TEXT("« Le grand chef sera content. » Quel grand chef ?"),
	};
	// After it, everybody knows where the sugar goes.
	static const TCHAR* const Known[] = {
		TEXT("La moitié du carton part déjà vers le commissariat."),
		TEXT("« C'est pour les donuts de la brigade de nuit. » Évidemment."),
		TEXT("La tisane, c'est pour dormir après la garde."),
		TEXT("Ton nom circule dans toutes les pâtisseries de la ville."),
		TEXT("À Grenoble, le sucre ne dort jamais."),
	};
	const int32 MysteryCount = UE_ARRAY_COUNT(Mystery);
	const int32 KnownCount = UE_ARRAY_COUNT(Known);
	if (bDonutDone)
	{
		return Known[FMath::Abs(Pick) % KnownCount];
	}
	if (DeliveriesBefore >= 0 && DeliveriesBefore < MysteryCount)
	{
		return Mystery[DeliveriesBefore];
	}
	return TEXT("Tout le sucre de Grenoble finit au même endroit. Mais où ?");
}

FString AMFTaxiService::PassengerStory(const FString& ToId, int32 Pick)
{
	struct FPlaceStory
	{
		const TCHAR* Id;
		const TCHAR* Line;
	};
	static const FPlaceStory ByPlace[] = {
		{ TEXT("gare"), TEXT("a raté le bus, et son train part dans vingt minutes") },
		{ TEXT("stade-des-alpes"), TEXT("a raté la navette, et le match va commencer") },
		{ TEXT("palais-des-sports"), TEXT("a raté le tram, et le spectacle commence bientôt") },
		{ TEXT("belle-electrique"), TEXT("a raté le dernier bus, et le concert commence") },
		{ TEXT("la-bobine"), TEXT("a raté le tram, et le concert va commencer") },
		{ TEXT("chu"), TEXT("commence sa garde au CHU, et le bus n'est jamais passé") },
		{ TEXT("campus"), TEXT("a raté le dernier tram pour le campus") },
		{ TEXT("telepherique"), TEXT("veut prendre les bulles de la Bastille avant la fermeture") },
		{ TEXT("pathe-echirolles"), TEXT("a raté le bus, et la séance commence dans vingt minutes") },
		{ TEXT("grand-place"), TEXT("a raté le bus, et les boutiques ferment bientôt") },
		{ TEXT("hotel-de-ville"), TEXT("est témoin à un mariage, et le tram est en panne") },
		{ TEXT("palais-de-justice"), TEXT("a une audience dans un quart d'heure, et le bus est bondé") },
		{ TEXT("musee"), TEXT("veut voir le musée avant la fermeture, et plus aucun bus ne passe") },
		{ TEXT("minatec"), TEXT("a une réunion à Minatec, et le tram est bondé") },
	};
	static const TCHAR* const Missed[] = {
		TEXT("a raté le dernier bus"),
		TEXT("a vu le tram partir sous son nez"),
		TEXT("attend un bus qui n'est jamais passé"),
		TEXT("a raté sa correspondance"),
		TEXT("n'a plus de batterie pour l'appli des bus"),
		TEXT("a raté le dernier tram de la soirée"),
	};
	const int32 N = FMath::Abs(Pick);
	// Two times out of three, a client going to one of these places says why.
	if (N % 3 != 0)
	{
		for (const FPlaceStory& Entry : ByPlace)
		{
			if (ToId == Entry.Id)
			{
				return Entry.Line;
			}
		}
	}
	return Missed[N % UE_ARRAY_COUNT(Missed)];
}

void AMFTaxiService::BeginPlay()
{
	Super::BeginPlay();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
	const auto Piece = [this](USceneComponent* Parent, UStaticMesh* Mesh, UMaterialInterface* Base, const FLinearColor& Colour,
		const FVector& CentreCm, const FVector& SizeCm, const FRotator& Turn, bool bMarker) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetupAttachment(Parent);
		Part->SetStaticMesh(Mesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(!bMarker);
		Part->bAffectDistanceFieldLighting = false;
		Part->SetRelativeLocationAndRotation(CentreCm, Turn);
		Part->SetRelativeScale3D(SizeCm / 100.0);
		if (Base)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, this);
			Mid->SetVectorParameterValue(TEXT("Color"), Colour);
			Part->SetMaterial(0, Mid);
			if (bMarker) MarkerMaterials.Add(Mid);
		}
		Part->RegisterComponent();
		return Part;
	};
	const auto Group = [this](const TCHAR* Name)
	{
		USceneComponent* Node = NewObject<USceneComponent>(this, Name);
		Node->SetMobility(EComponentMobility::Movable);
		Node->SetupAttachment(Root);
		Node->RegisterComponent();
		Node->SetVisibility(false, true);
		return Node;
	};

	// The column of light, seen from across town, and an octagon on the road to stop in.
	Marker = Group(TEXT("TaxiMarker"));
	if (Cylinder && Cube)
	{
		Piece(Marker, Cylinder, Glow ? Glow : Plain, MFTaxi::Waiting, FVector(0.0, 0.0, 2000.0), FVector(60.0, 60.0, 4000.0), FRotator::ZeroRotator, true);
		const double Radius = StopRadiusM * 0.5 * 100.0;
		const double Side = 2.0 * Radius * FMath::Tan(FMath::DegreesToRadians(22.5));
		for (int32 Edge = 0; Edge < 8; ++Edge)
		{
			const double Angle = Edge * 45.0;
			const FVector Middle = FRotator(0.0, Angle, 0.0).RotateVector(FVector(Radius, 0.0, 4.0));
			Piece(Marker, Cube, Glow ? Glow : Plain, MFTaxi::Waiting, Middle, FVector(26.0, Side, 4.0), FRotator(0.0, Angle, 0.0), true);
		}
	}

	// The client, or the warehouse's worker: a figure on the pavement waving.
	Client = Group(TEXT("TaxiClient"));
	if (Cube && Cylinder && Sphere && Plain)
	{
		const FLinearColor Jacket(0.75f, 0.16f, 0.12f), Trousers(0.05f, 0.07f, 0.12f), Skin(0.62f, 0.43f, 0.32f);
		for (const double Side : { -1.0, 1.0 })
		{
			Piece(Client, Cube, Plain, Trousers, FVector(0.0, Side * 11.0, 42.0), FVector(16.0, 15.0, 84.0), FRotator::ZeroRotator, false);
		}
		Piece(Client, Cylinder, Plain, Jacket, FVector(0.0, 0.0, 115.0), FVector(42.0, 46.0, 66.0), FRotator::ZeroRotator, false);
		Piece(Client, Cube, Plain, Jacket, FVector(0.0, -30.0, 120.0), FVector(13.0, 13.0, 58.0), FRotator::ZeroRotator, false);
		// The right arm up, hailing.
		Piece(Client, Cube, Plain, Jacket, FVector(0.0, 32.0, 172.0), FVector(13.0, 13.0, 62.0), FRotator(0.0, 0.0, -18.0), false);
		Piece(Client, Sphere, Plain, Skin, FVector(0.0, 0.0, 165.0), FVector(26.0, 24.0, 28.0), FRotator::ZeroRotator, false);
	}
	Hail = NewObject<UTextRenderComponent>(this);
	Hail->SetMobility(EComponentMobility::Movable);
	Hail->SetupAttachment(Client);
	Hail->SetRelativeLocation(FVector(0.0, 0.0, 245.0));
	Hail->SetText(FText::FromString(TEXT("TAXI !")));
	Hail->SetHorizontalAlignment(EHTA_Center);
	Hail->SetVerticalAlignment(EVRTA_TextCenter);
	Hail->SetWorldSize(46.f);
	// Black letters on a glowing board that turns with them: lit text goes dark at dusk.
	Hail->SetTextRenderColor(FColor(8, 8, 10));
	Hail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Hail->SetCastShadow(false);
	Hail->RegisterComponent();
	if (Cube)
	{
		HailBoard = Piece(Hail, Cube, Glow ? Glow : Plain, MFTaxi::Waiting * 1.2f, FVector(-4.0, 0.0, 0.0), FVector(4.0, 200.0, 66.0), FRotator::ZeroRotator, false);
		HailBoardMaterial = HailBoard ? Cast<UMaterialInstanceDynamic>(HailBoard->GetMaterial(0)) : nullptr;
	}

	// The order on its pallet, by the worker: a few boxes of sugar and tea.
	Crates = Group(TEXT("TaxiCrates"));
	if (Cube && Plain)
	{
		const FLinearColor Wood(0.32f, 0.21f, 0.1f), Board(0.48f, 0.31f, 0.14f), Pale(0.62f, 0.5f, 0.32f);
		Piece(Crates, Cube, Plain, Wood, FVector(0.0, -115.0, 6.0), FVector(110.0, 90.0, 12.0), FRotator::ZeroRotator, false);
		Piece(Crates, Cube, Plain, Board, FVector(-25.0, -135.0, 33.0), FVector(46.0, 42.0, 42.0), FRotator(0.0, 4.0, 0.0), false);
		Piece(Crates, Cube, Plain, Pale, FVector(25.0, -133.0, 33.0), FVector(44.0, 40.0, 42.0), FRotator(0.0, -3.0, 0.0), false);
		Piece(Crates, Cube, Plain, Board, FVector(2.0, -93.0, 31.0), FVector(50.0, 36.0, 38.0), FRotator(0.0, 2.0, 0.0), false);
		Piece(Crates, Cube, Plain, Pale, FVector(-4.0, -128.0, 74.0), FVector(42.0, 38.0, 40.0), FRotator(0.0, 9.0, 0.0), false);
	}
	NextClientS = 4.f;
	bNextNearBike = true;
	ShowMarker(); // hides everything until the first job
}

AMFGrenobleMap* AMFTaxiService::GetMap() const
{
	TActorIterator<AMFGrenobleMap> It(GetWorld());
	return It ? *It : nullptr;
}

AMFOpenWorldBike* AMFTaxiService::GetBike() const
{
	return Cast<AMFOpenWorldBike>(UGameplayStatics::GetPlayerPawn(this, 0));
}

UMFGarageSubsystem* AMFTaxiService::GetGarage() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UMFGarageSubsystem>() : nullptr;
}

AMFPoliceChase* AMFTaxiService::GetChase() const
{
	if (!ChaseCache.IsValid())
	{
		if (TActorIterator<AMFPoliceChase> It(GetWorld()); It)
		{
			ChaseCache = *It;
		}
	}
	return ChaseCache.Get();
}

FVector AMFTaxiService::PlaceRoad(int32 Index) const
{
	const AMFGrenobleMap* Map = GetMap();
	return Map && Map->GetPlaces().IsValidIndex(Index) ? Map->GetRoadTransform(Map->GetPlaces()[Index]).GetLocation() : FVector::ZeroVector;
}

FVector AMFTaxiService::GetGoalLocation() const
{
	return PlaceRoad(Phase == EMFTaxiPhase::Riding ? ToPlace : FromPlace);
}

FString AMFTaxiService::GetFromName() const
{
	const AMFGrenobleMap* Map = GetMap();
	return Map && Map->GetPlaces().IsValidIndex(FromPlace) ? Map->GetPlaces()[FromPlace].Name : FString();
}

FString AMFTaxiService::GetToName() const
{
	const AMFGrenobleMap* Map = GetMap();
	return Map && Map->GetPlaces().IsValidIndex(ToPlace) ? Map->GetPlaces()[ToPlace].Name : FString();
}

FString AMFTaxiService::GetToStreet() const
{
	const AMFGrenobleMap* Map = GetMap();
	return Map && Map->GetPlaces().IsValidIndex(ToPlace) ? MFTaxi::Street(Map->GetPlaces()[ToPlace].Address) : FString();
}

FString AMFTaxiService::GetTargetName() const
{
	return Phase == EMFTaxiPhase::Riding ? GetToName() : GetFromName();
}

float AMFTaxiService::GetDistanceToTargetM() const
{
	const AMFOpenWorldBike* Bike = GetBike();
	return Bike && Phase != EMFTaxiPhase::Off ? FVector::Dist2D(Bike->GetActorLocation(), GetGoalLocation()) / 100.f : 0.f;
}

FLinearColor AMFTaxiService::GetAccentColor() const
{
	if (Job == EMFTaxiJob::Passenger)
	{
		return Phase == EMFTaxiPhase::Riding ? MFTaxi::Riding : MFTaxi::Waiting;
	}
	if (Phase != EMFTaxiPhase::Riding)
	{
		return MFTaxi::Warehouse;
	}
	const AMFGrenobleMap* Map = GetMap();
	return Map && Map->GetPlaces().IsValidIndex(ToPlace) ? AMFGrenobleMap::PlaceColor(Map->GetPlaces()[ToPlace]) : MFTaxi::Riding;
}

int32 AMFTaxiService::GetServiceHour() const
{
	const AMFGrenobleMap* Map = GetMap();
	const int32 Hour = Map ? FMath::FloorToInt(Map->GetGameHour()) : 12;
	return bForceNight && !IsNightHour(Hour) ? 2 : Hour;
}

bool AMFTaxiService::IsNightNow() const
{
	return IsNightHour(GetServiceHour());
}

void AMFTaxiService::SetFare(int32 Base)
{
	JobHour = GetServiceHour();
	NightBonus = IsNightHour(JobHour) ? NightBonusFor(Base) : 0;
	Fare = Base + NightBonus;
	EscapeBonus = 0;
}

bool AMFTaxiService::NewJob(const FVector& Near, float MinM, float MaxM)
{
	const UMFGarageSubsystem* Garage = GetGarage();
	const int32 Done = Garage ? Garage->GetDeliveriesDone() : 0;
	const bool bDonutDone = Garage && Garage->IsOperationDonutDone();
	++JobsOffered;
	// Opération Donut as soon as the shops have had their sugar; after it, now and then, the night shift's orders.
	if (!bDonutDone && Done >= DonutAfterDeliveries && NewOrder(EMFTaxiJob::Police, Near))
	{
		return true;
	}
	if (bDonutDone && FMath::FRand() < 0.1f && NewOrder(EMFTaxiJob::Police, Near))
	{
		return true;
	}
	// The second job of a first game is an order, so the deliveries show up early; more of them at night.
	const bool bOrder = (Done == 0 && JobsOffered == 2) || FMath::FRand() < (IsNightNow() ? 0.55f : 0.35f);
	if (bOrder && NewOrder(EMFTaxiJob::Delivery, Near))
	{
		return true;
	}
	return NewClient(Near, MinM, MaxM);
}

bool AMFTaxiService::NewClient(const FVector& Near, float MinM, float MaxM)
{
	const AMFGrenobleMap* Map = GetMap();
	if (!Map)
	{
		return false;
	}
	const TArray<FMFGrenoblePlace>& Places = Map->GetPlaces();
	TArray<int32> Stops;
	for (int32 Index = 0; Index < Places.Num(); ++Index)
	{
		if (Places[Index].Kind == EMFGrenoblePlaceKind::Taxi) Stops.Add(Index);
	}
	if (Stops.Num() < 2)
	{
		return false;
	}
	const auto DistanceM = [this](int32 A, const FVector& B) { return FVector::Dist2D(PlaceRoad(A), B) / 100.f; };
	// The pick-up: a stop in the ring around the bike, else the nearest one outside the inner circle.
	TArray<int32> Candidates = Stops.FilterByPredicate([&](int32 Stop) { const float D = DistanceM(Stop, Near); return D >= MinM && D <= MaxM; });
	if (Candidates.IsEmpty())
	{
		int32 Best = INDEX_NONE;
		float BestM = TNumericLimits<float>::Max();
		for (const int32 Stop : Stops)
		{
			const float D = DistanceM(Stop, Near);
			if (D >= FMath::Min(MinM, 150.f) && D < BestM) { BestM = D; Best = Stop; }
		}
		if (Best == INDEX_NONE) Best = Stops[0];
		Candidates.Add(Best);
	}
	FromPlace = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	// The destination: across town, but not out of it.
	const FVector From = PlaceRoad(FromPlace);
	TArray<int32> Destinations = Stops.FilterByPredicate([&](int32 Stop) { const float D = DistanceM(Stop, From); return Stop != FromPlace && D >= 800.f && D <= 4000.f; });
	if (Destinations.IsEmpty())
	{
		Destinations = Stops.FilterByPredicate([&](int32 Stop) { return Stop != FromPlace; });
	}
	ToPlace = Destinations[FMath::RandRange(0, Destinations.Num() - 1)];
	Job = EMFTaxiJob::Passenger;
	bDonutJob = false;
	SugarKg = 0;
	TeaPacks = 0;
	RideDistanceM = FVector::Dist2D(From, PlaceRoad(ToPlace)) / 100.f;
	SetFare(FareFor(RideDistanceM));
	TipTimeS = TipTimeFor(RideDistanceM);
	const int32 NameIndex=FMath::RandRange(0, static_cast<int32>(UE_ARRAY_COUNT(MFTaxi::Names))-1);
	ClientName=MFTaxi::Names[NameIndex];
	static const TCHAR* Female[]={TEXT("mila"),TEXT("lina"),TEXT("vivy")};
	static const TCHAR* Male[]={TEXT("kenzo"),TEXT("tibo"),TEXT("sacha"),TEXT("nours")};
	ClientPilotId=FName((NameIndex==0 || NameIndex%2==1) ? Female[(NameIndex/2)%UE_ARRAY_COUNT(Female)] : Male[(NameIndex/2)%UE_ARRAY_COUNT(Male)]);
	if (const AMFOpenWorldBike* Bike=GetBike(); Bike && Bike->GetCurrentMountedPilotId()==ClientPilotId)
		ClientPilotId=FName(NameIndex==0 || NameIndex%2==1 ? (ClientPilotId==TEXT("mila")?TEXT("lina"):TEXT("mila"))
			: (ClientPilotId==TEXT("kenzo")?TEXT("tibo"):TEXT("kenzo")));
	Story = PassengerStory(Places[ToPlace].Id, FMath::RandRange(0, 999));
	RideS = 0.f;
	WaitS = 0.f;
	bTipLost = false;
	Phase = EMFTaxiPhase::Waiting;
	ShowMarker();
	UE_LOG(LogTemp, Display, TEXT("Grenoble taxi: %s waits at %s for %s (%.0f m, %d €, night %d €): %s"), *ClientName, *GetFromName(), *GetToName(),
		RideDistanceM, Fare, NightBonus, *Story);
	return true;
}

bool AMFTaxiService::NewOrder(EMFTaxiJob Kind, const FVector& Near)
{
	const AMFGrenobleMap* Map = GetMap();
	if (!Map || Kind == EMFTaxiJob::Passenger)
	{
		return false;
	}
	const TArray<FMFGrenoblePlace>& Places = Map->GetPlaces();
	TArray<int32> Shops;
	int32 Warehouse = INDEX_NONE;
	int32 Police = INDEX_NONE;
	double WarehouseSq = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < Places.Num(); ++Index)
	{
		switch (Places[Index].Kind)
		{
		case EMFGrenoblePlaceKind::Delivery:
			Shops.Add(Index);
			break;
		case EMFGrenoblePlaceKind::Supplier:
			// The neighbourhood's warehouse: the nearest one.
			if (const double Sq = FVector::DistSquared2D(PlaceRoad(Index), Near); Sq < WarehouseSq)
			{
				WarehouseSq = Sq;
				Warehouse = Index;
			}
			break;
		case EMFGrenoblePlaceKind::Police:
			Police = Index;
			break;
		default:
			break;
		}
	}
	if (Warehouse == INDEX_NONE || (Kind == EMFTaxiJob::Police ? Police == INDEX_NONE : Shops.IsEmpty()))
	{
		return false;
	}
	const UMFGarageSubsystem* Garage = GetGarage();
	const bool bDonut = Kind == EMFTaxiJob::Police && !(Garage && Garage->IsOperationDonutDone());
	const FVector From = PlaceRoad(Warehouse);
	int32 Sugar = 0;
	int32 Tea = 0;
	int32 Shop = Police;
	if (Kind == EMFTaxiJob::Police)
	{
		Sugar = bDonut ? DonutSugarKg : FMath::RandRange(3, 6);
		Tea = !bDonut && FMath::RandBool() ? FMath::RandRange(6, 12) : 0;
	}
	else
	{
		// Sugar or tea, for a shop that sells it, across town but not out of it.
		const FString Wanted = FMath::RandBool() ? FString(TEXT("sugar")) : FString(TEXT("tea"));
		TArray<int32> Takers = Shops.FilterByPredicate([&](int32 Index) { return Places[Index].Goods == Wanted || Places[Index].Goods == TEXT("both"); });
		if (Takers.IsEmpty())
		{
			Takers = Shops;
		}
		const TArray<int32> InReach = Takers.FilterByPredicate([&](int32 Index)
		{
			const float D = FVector::Dist2D(PlaceRoad(Index), From) / 100.f;
			return D >= 700.f && D <= 4500.f;
		});
		const TArray<int32>& Pool = InReach.IsEmpty() ? Takers : InReach;
		Shop = Pool[FMath::RandRange(0, Pool.Num() - 1)];
		const FString& Goods = Places[Shop].Goods;
		const bool bBothGoods = Goods == TEXT("both");
		const bool bBoth = bBothGoods && FMath::RandBool();
		if (Goods == TEXT("sugar") || (bBothGoods && (bBoth || Wanted == TEXT("sugar")))) Sugar = FMath::RandRange(2, 9);
		if (Goods == TEXT("tea") || (bBothGoods && (bBoth || Wanted == TEXT("tea")))) Tea = FMath::RandRange(6, 24);
		if (Sugar == 0 && Tea == 0) Sugar = 3;
	}

	Job = Kind;
	bDonutJob = bDonut;
	FromPlace = Warehouse;
	ToPlace = Shop;
	SugarKg = Sugar;
	TeaPacks = Tea;
	RideDistanceM = FVector::Dist2D(From, PlaceRoad(Shop)) / 100.f;
	SetFare(bDonut ? DonutPay : Kind == EMFTaxiJob::Police ? FMath::RoundToInt(DeliveryFareFor(RideDistanceM) * 1.5f) : DeliveryFareFor(RideDistanceM));
	TipTimeS = TipTimeFor(RideDistanceM);
	ClientName = Places[Shop].Name;
	// What the order says: the donut mystery, or the joys of the night shift.
	const int32 Hour = JobHour;
	const FString Street = MFTaxi::Street(Places[Shop].Address);
	if (bDonut)
	{
		Story = FString::Printf(TEXT("Un client discret : %d kg de sucre pour l'Hôtel de police. Sans poser de questions."), Sugar);
	}
	else if (Kind == EMFTaxiJob::Police)
	{
		Story = TEXT("Le commissariat recommande : la brigade de nuit n'a plus de sucre.");
	}
	else if (IsNightNow() && Sugar > 0)
	{
		Story = FString::Printf(TEXT("%d kg de sucre, %s, à %s. Tout est normal."), Sugar, Street.IsEmpty() ? *Places[Shop].Name : *Street, *MFTaxi::NightTime(Hour));
	}
	else if (IsNightNow())
	{
		Story = FString::Printf(TEXT("De la tisane en urgence à %s. Personne ne dort à Grenoble."), *MFTaxi::NightTime(Hour));
	}
	else
	{
		Story.Reset();
	}
	RideS = 0.f;
	WaitS = 0.f;
	bTipLost = false;
	Phase = EMFTaxiPhase::Waiting;
	ShowMarker();
	if (UMFGarageSubsystem* Notices = GetGarage())
	{
		if (bDonut)
		{
			Notices->PostNotice(TEXT("OPÉRATION DONUT"),
				FString::Printf(TEXT("Un client discret veut %d kg de sucre à l'Hôtel de police  ·  %d €"), Sugar, Fare), MFTaxi::Warehouse);
		}
		else
		{
			Notices->PostNotice(Kind == EMFTaxiJob::Police ? FString(TEXT("COMMANDE DU COMMISSARIAT"))
					: FString::Printf(TEXT("COMMANDE : %s"), *AMFGrenobleMap::Upper(CargoText(Sugar, Tea))),
				FString::Printf(TEXT("À charger : %s  ·  pour %s"), *Places[Warehouse].Name, *Places[Shop].Name), MFTaxi::Warehouse);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("Grenoble delivery: %s at %s for %s (%.0f m, %d €, night %d €)%s"), *CargoText(Sugar, Tea), *Places[Warehouse].Name,
		*Places[Shop].Name, RideDistanceM, Fare, NightBonus, bDonut ? TEXT(", Opération Donut") : TEXT(""));
	return true;
}

void AMFTaxiService::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(WaitingMetaClient)) WaitingMetaClient->Destroy();
	WaitingMetaClient=nullptr;
	Super::EndPlay(EndPlayReason);
}

void AMFTaxiService::ShowMarker()
{
	const AMFGrenobleMap* Map = GetMap();
	const bool bOn = Phase != EMFTaxiPhase::Off && Map;
	const bool bWaiting = bOn && Phase == EMFTaxiPhase::Waiting;
	if (Marker) Marker->SetVisibility(bOn, true);
	if (Client) Client->SetVisibility(bWaiting, true);
	if ((!bWaiting || Job!=EMFTaxiJob::Passenger) && IsValid(WaitingMetaClient))
	{
		WaitingMetaClient->Destroy();
		WaitingMetaClient=nullptr;
	}
	if (Crates) Crates->SetVisibility(bWaiting && Job != EMFTaxiJob::Passenger, true);
	if (!bOn)
	{
		return;
	}
	const int32 Target = Phase == EMFTaxiPhase::Riding ? ToPlace : FromPlace;
	if (!Map->GetPlaces().IsValidIndex(Target))
	{
		return;
	}
	const FMFGrenoblePlace& Place = Map->GetPlaces()[Target];
	Marker->SetWorldTransform(Map->GetRoadTransform(Place));
	const FLinearColor Colour = GetAccentColor();
	for (UMaterialInstanceDynamic* Mid : MarkerMaterials)
	{
		if (Mid) Mid->SetVectorParameterValue(TEXT("Color"), Colour * 1.6f);
	}
	if (!bWaiting)
	{
		return;
	}
	const FTransform Stand = Map->GetStandTransform(Place);
	if (Client)
	{
		Client->SetWorldTransform(Stand);
		if (Job==EMFTaxiJob::Passenger && !IsValid(WaitingMetaClient))
			WaitingMetaClient=MFGrenoblePilotMount::Spawn(*this,*Client,NAME_None,ClientPilotId,FVector::ZeroVector,false,MFGrenoblePilotMount::ERole::TaxiWaiting);
		if (IsValid(WaitingMetaClient))
		{
			for (USceneComponent* Child : Client->GetAttachChildren())
				if (UStaticMeshComponent* Piece=Cast<UStaticMeshComponent>(Child); Piece && Piece!=HailBoard)
					Piece->SetVisibility(false,true);
		}
	}
	if (Crates) Crates->SetWorldTransform(Stand);
	// The sign over the head: "TAXI !" for a client, what to load at a warehouse.
	const FString Sign = Job == EMFTaxiJob::Passenger ? FString(TEXT("TAXI !"))
		: Job == EMFTaxiJob::Police ? FString(TEXT("COMMANDE SPÉCIALE"))
		: SugarKg > 0 && TeaPacks > 0 ? FString(TEXT("SUCRE + TISANE"))
		: SugarKg > 0 ? FString(TEXT("SUCRE")) : FString(TEXT("TISANE"));
	const float SizeCm = Job == EMFTaxiJob::Passenger ? 46.f : Job == EMFTaxiJob::Police ? 30.f : 36.f;
	if (Hail)
	{
		Hail->SetText(FText::FromString(Sign));
		Hail->SetWorldSize(SizeCm);
	}
	if (HailBoard)
	{
		const double WidthCm = FMath::Max(200.0, Sign.Len() * SizeCm * 0.6 + 50.0);
		HailBoard->SetRelativeScale3D(FVector(0.04, WidthCm / 100.0, (SizeCm + 20.0) / 100.0));
	}
	if (HailBoardMaterial)
	{
		HailBoardMaterial->SetVectorParameterValue(TEXT("Color"), (Job == EMFTaxiJob::Passenger ? MFTaxi::Waiting : MFTaxi::Warehouse) * 1.2f);
	}
}

void AMFTaxiService::PickUp()
{
	Phase = EMFTaxiPhase::Riding;
	RideS = 0.f;
	ShowMarker();
	AMFOpenWorldBike* Bike = GetBike();
	UMFGarageSubsystem* Garage = GetGarage();
	const FString Terms = FString::Printf(TEXT("Direction %s  ·  %s  ·  %d €, +30 %% en moins de %s"), *GetToName(),
		*MFTaxi::Distance(RideDistanceM), Fare, *MFTaxi::Clock(TipTimeS));
	if (Job == EMFTaxiJob::Passenger)
	{
		if (Bike) Bike->SetPassenger(true,ClientPilotId);
		if (Garage) Garage->PostNotice(FString::Printf(TEXT("%s MONTE À BORD"), *AMFGrenobleMap::Upper(ClientName)), Terms, MFTaxi::Riding);
	}
	else
	{
		if (Bike) Bike->SetCargo(true);
		if (Garage) Garage->PostNotice(FString::Printf(TEXT("CHARGÉ : %s"), *AMFGrenobleMap::Upper(GetCargoText())), Terms, GetAccentColor());
		// Sugar in the middle of the night: a patrol may take an interest.
		if (AMFPoliceChase* Police = GetChase())
		{
			Police->OnLoaded(*this, AMFPoliceChase::ChanceFor(Job == EMFTaxiJob::Police, SugarKg, TeaPacks, IsNightNow(),
				Garage ? Garage->GetDeliveriesDone() : 0));
		}
	}
}

void AMFTaxiService::Deliver()
{
	// The shop opened with the patrol car far behind: shaken off, and the escape bonus is on the fare before the pay.
	if (AMFPoliceChase* Police = Job != EMFTaxiJob::Passenger ? GetChase() : nullptr; Police && Police->IsChasing())
	{
		Police->ShakeOff();
	}
	const int32 Tip = (!bTipLost && RideS <= TipTimeS) ? FMath::RoundToInt(Fare * TipShare) : 0;
	UMFGarageSubsystem* Garage = GetGarage();
	if (Job == EMFTaxiJob::Passenger)
	{
		if (Garage) Garage->ReportTaxiFare(Fare, Tip, GetFromName(), GetToName(), NightBonus);
		UE_LOG(LogTemp, Display, TEXT("Grenoble taxi: %s dropped at %s after %.0f s, %d € + %d € tip"), *ClientName, *GetToName(), RideS, Fare, Tip);
	}
	else
	{
		const bool bPolice = Job == EMFTaxiJob::Police;
		const int32 Before = Garage ? Garage->GetDeliveriesDone() : 0;
		const bool bDonutBefore = Garage && Garage->IsOperationDonutDone();
		FString Title;
		FString Detail;
		if (bPolice && !bDonutBefore)
		{
			// The answer to the sugar mystery.
			Title = TEXT("OPÉRATION DONUT RÉUSSIE");
			Detail = TEXT("Le commissaire ouvre le carton : « C'est pour les donuts. » Mystère résolu.");
		}
		else if (bPolice)
		{
			Title = TEXT("LIVRÉ AU COMMISSARIAT");
			Detail = DeliveryLine(Before, true, FMath::RandRange(0, 999));
		}
		else
		{
			Title = SugarKg > 0 && TeaPacks > 0 ? FString(TEXT("SUCRE ET TISANE LIVRÉS"))
				: SugarKg > 0 ? FString(TEXT("SUCRE LIVRÉ")) : FString(TEXT("TISANE LIVRÉE"));
			Detail = DeliveryLine(Before, bDonutBefore, FMath::RandRange(0, 999));
		}
		if (Garage)
		{
			Garage->ReportDelivery(Fare, Tip, SugarKg, TeaPacks, bPolice, Title, Detail);
			const int32 After = Garage->GetDeliveriesDone();
			const FString Reputation = UMFGarageSubsystem::CourierTitle(After);
			if (Reputation != UMFGarageSubsystem::CourierTitle(Before))
			{
				Garage->PostNotice(FString::Printf(TEXT("RÉPUTATION : %s"), *AMFGrenobleMap::Upper(Reputation)),
					FString::Printf(TEXT("%d livraisons  ·  %d kg de sucre et %d boîtes de tisane au compteur"), After,
						Garage->GetSugarKgDelivered(), Garage->GetTeaPacksDelivered()),
					FLinearColor(0.95f, 0.62f, 0.25f));
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Grenoble delivery: %s left at %s after %.0f s, %d € + %d € tip: %s"), *GetCargoText(), *GetToName(), RideS, Fare, Tip, *Title);
	}
	EndRide(FString(), FString(), FLinearColor::White);
	NextClientNear = PlaceRoad(ToPlace);
	bNextNearBike = false;
}

void AMFTaxiService::EndRide(const FString& Title, const FString& Detail, const FLinearColor& Color)
{
	if (AMFPoliceChase* Police = GetChase())
	{
		Police->Drop();
	}
	if (!Title.IsEmpty())
	{
		if (UMFGarageSubsystem* Garage = GetGarage())
		{
			Garage->PostNotice(Title, Detail, Color);
		}
	}
	if (Phase == EMFTaxiPhase::Riding)
	{
		if (AMFOpenWorldBike* Bike = GetBike())
		{
			if (Job == EMFTaxiJob::Passenger)
			{
				Bike->SetPassenger(false);
			}
			else
			{
				Bike->SetCargo(false);
			}
		}
	}
	Phase = EMFTaxiPhase::Off;
	NextClientS = 4.f;
	bNextNearBike = true;
	ShowMarker();
}

void AMFTaxiService::NotifyTeleport(bool bByChoice)
{
	// The track the patrol car follows is broken: it goes. Fished out of the river, the rider hears it lost them.
	if (AMFPoliceChase* Police = GetChase())
	{
		Police->Drop(!bByChoice);
	}
	if (Phase != EMFTaxiPhase::Riding)
	{
		return;
	}
	if (!bByChoice)
	{
		bTipLost = true;
	}
	else if (Job == EMFTaxiJob::Passenger)
	{
		EndRide(TEXT("COURSE ANNULÉE"), FString::Printf(TEXT("%s descend : pas de téléportation avec un client à bord"), *ClientName), MFTaxi::Cancelled);
	}
	else
	{
		EndRide(TEXT("LIVRAISON ANNULÉE"), TEXT("La marchandise ne se téléporte pas : elle repart à l'entrepôt"), MFTaxi::Cancelled);
	}
}

void AMFTaxiService::PoliceCaught(TOptional<bool> AfterDonut)
{
	if (Phase != EMFTaxiPhase::Riding || Job == EMFTaxiJob::Passenger)
	{
		return;
	}
	UMFGarageSubsystem* Garage = GetGarage();
	const FLinearColor PoliceBlue(0.25f, 0.5f, 1.f);
	if (!AfterDonut.Get(Garage && Garage->IsOperationDonutDone()))
	{
		// Before the sugar mystery is solved, that much of it at that hour looks like trouble: seized. The hour is the
		// order's: keep the original quote even when the game clock advances during the delivery.
		const int32 Hour = JobHour;
		UE_LOG(LogTemp, Display, TEXT("Grenoble police: %s seized, the order for %s is lost"), *GetCargoText(), *GetToName());
		EndRide(TEXT("CONTRÔLE DE POLICE"), FString::Printf(TEXT("« %s à %s ? C'est saisi. » La livraison pour %s est perdue"),
			*GetCargoText(), *MFTaxi::NightTime(Hour), *GetToName()), PoliceBlue);
		return;
	}
	// After Opération Donut the officers know the courier: they help themselves, and the order goes on.
	FString Taken;
	if (SugarKg >= 2)
	{
		--SugarKg;
		Taken = TEXT("Les agents gardent 1 kg de sucre « pour les donuts »");
		// The night order's line counts the kilos: one fewer now, and the night goes on as normal.
		const FString Before = FString::Printf(TEXT("%d kg de sucre"), SugarKg + 1);
		if (Story.StartsWith(Before))
		{
			Story = FString::Printf(TEXT("%d kg de sucre"), SugarKg)
				+ Story.Mid(Before.Len()).Replace(TEXT("Tout est normal."), TEXT("Contrôlé, mais tout est normal."));
		}
	}
	else if (TeaPacks >= 2)
	{
		--TeaPacks;
		Taken = TEXT("Les agents gardent une boîte de tisane « pour la nuit au poste »");
	}
	else
	{
		Taken = TEXT("Les agents goûtent la marchandise « pour vérifier »");
	}
	const int32 Cut = FMath::RoundToInt(Fare * StopShare);
	Fare -= Cut;
	UE_LOG(LogTemp, Display, TEXT("Grenoble police: stopped after Opération Donut, %s left, %d € fare (-%d €)"), *GetCargoText(), Fare, Cut);
	if (Garage)
	{
		Garage->PostNotice(TEXT("CONTRÔLE DE POLICE"), FString::Printf(TEXT("%s · %d € de moins, la livraison continue"), *Taken, Cut), PoliceBlue);
	}
}

void AMFTaxiService::PoliceShakenOff(bool bGaveUp)
{
	if (Phase != EMFTaxiPhase::Riding || Job == EMFTaxiJob::Passenger)
	{
		return;
	}
	const int32 Bonus = FMath::RoundToInt(Fare * EscapeShare);
	Fare += Bonus;
	EscapeBonus += Bonus;
	UE_LOG(LogTemp, Display, TEXT("Grenoble police: %s, +%d € escape bonus, %d € fare"), bGaveUp ? TEXT("called back") : TEXT("shaken off"), Bonus, Fare);
	if (UMFGarageSubsystem* Garage = GetGarage())
	{
		Garage->PostNotice(bGaveUp ? TEXT("ILS ABANDONNENT") : TEXT("SEMÉS !"),
			FString::Printf(TEXT("%s · prime de fuite +%d € : la livraison paie %d €"),
				bGaveUp ? TEXT("La patrouille est rappelée au poste") : TEXT("La police a perdu ta trace"), Bonus, Fare),
			MFTaxi::Riding);
	}
}

#if !UE_BUILD_SHIPPING
void AMFTaxiService::RunMetaPassengerQA()
{
	AMFOpenWorldBike* Bike=GetBike();
	UMFGarageSubsystem* Garage=GetGarage();
	const AMFGrenobleMap* Map=GetMap();
	if (!Bike || !Garage || !Map) return;
	EndRide(FString(),FString(),FLinearColor::White);
	const FName Chassis[]={TEXT("beta-rr-80"),TEXT("mbk-stunt-38"),TEXT("booster-pre04-mint"),TEXT("booster-pre04-pearl"),TEXT("booster-post04-orange"),TEXT("suzuki-rm-1991")};
	static const TCHAR* Roster[]={TEXT("mila"),TEXT("lina"),TEXT("kenzo"),TEXT("tibo"),TEXT("sacha"),TEXT("nours"),TEXT("vivy")};
	int32 Cases=0,Passed=0;
	for (FName Id : Chassis)
	{
		const UMFBikeDefinition* Def=Garage->GetBikeDefinition(Id);
		if (!Def) continue;
		Bike->PreviewBike(*Def);
		for (const TCHAR* Skin : Roster)
		{
			++Cases;
			if (!NewClient(Bike->GetActorLocation(),0.f,1500.f)) continue;
			ClientPilotId=FName(Skin);
			if (IsValid(WaitingMetaClient)) WaitingMetaClient->Destroy();
			WaitingMetaClient=nullptr;
			ShowMarker();
			const bool bWaiting=IsValid(WaitingMetaClient) && !WaitingMetaClient->GetActorEnableCollision() && !WaitingMetaClient->IsHidden();
			UClass* WaitingClass=bWaiting?WaitingMetaClient->GetClass():nullptr;
			PickUp();
			AActor* Rider=Bike->GetTaxiMetaPassengerForQA();
			const bool bMount=IsValid(Rider) && Rider->GetClass()==WaitingClass && !IsValid(WaitingMetaClient)
				&& !Rider->GetActorEnableCollision() && Rider->GetAttachParentActor()!=nullptr;
			NotifyTeleport(true);
			const bool bClean=!IsValid(Bike->GetTaxiMetaPassengerForQA()) && Phase==EMFTaxiPhase::Off && !IsValid(WaitingMetaClient);
			const bool bOk=bWaiting && bMount && bClean;
			Passed+=bOk;
			UE_LOG(LogTemp,Display,TEXT("Taxi Meta QA: %s %s %s stand=%d aboard=%d cleanup=%d"),
				*Id.ToString(),Skin,bOk?TEXT("PASS"):TEXT("FAIL"),bWaiting,bMount,bClean);
		}
	}
	UE_LOG(LogTemp,Display,TEXT("Taxi Meta QA verdict: %d/%d"),Passed,Cases);
}
#endif

void AMFTaxiService::StartQAClient(bool bAboard, const FString& AtStop)
{
	const AMFOpenWorldBike* Bike = GetBike();
	const AMFGrenobleMap* Map = GetMap();
	FVector Near = Bike ? Bike->GetActorLocation() : FVector::ZeroVector;
	float MaxM = 400.f;
	// A named stop: the client waits exactly there.
	const int32 Stop = Map && !AtStop.IsEmpty() ? Map->GetPlaces().IndexOfByPredicate([&AtStop](const FMFGrenoblePlace& Place)
		{ return Place.Kind == EMFGrenoblePlaceKind::Taxi && Place.Id == AtStop; }) : INDEX_NONE;
	if (Stop != INDEX_NONE)
	{
		Near = PlaceRoad(Stop);
		MaxM = 1.f;
	}
	if (!Bike || !NewClient(Near, 0.f, MaxM))
	{
		return;
	}
	if (bAboard)
	{
		PickUp();
	}
}

void AMFTaxiService::StartQAOrder(EMFTaxiJob Kind, bool bAboard)
{
	const AMFOpenWorldBike* Bike = GetBike();
	if (!Bike || !NewOrder(Kind == EMFTaxiJob::Passenger ? EMFTaxiJob::Delivery : Kind, Bike->GetActorLocation()))
	{
		UE_LOG(LogTemp, Warning, TEXT("Grenoble QA: no order (no warehouse, shop or police in the places file)"));
		return;
	}
	if (bAboard)
	{
		PickUp();
	}
}

void AMFTaxiService::DeliverForQA()
{
	AMFOpenWorldBike* Bike = GetBike();
	const AMFGrenobleMap* Map = GetMap();
	if (!Bike || !Map || Phase == EMFTaxiPhase::Off)
	{
		return;
	}
	if (Phase == EMFTaxiPhase::Waiting)
	{
		PickUp();
	}
	if (Map->GetPlaces().IsValidIndex(ToPlace))
	{
		// Not a jump the rider chose: the order stays aboard (without its tip) and is taken at the next tick.
		Bike->WarpTo(Map->GetRoadTransform(Map->GetPlaces()[ToPlace]), false);
	}
}

void AMFTaxiService::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AMFOpenWorldBike* Bike = GetBike();
	if (!Bike)
	{
		return;
	}
	switch (Phase)
	{
	case EMFTaxiPhase::Off:
		NextClientS -= DeltaSeconds;
		if (NextClientS <= 0.f)
		{
			NextClientS = 5.f; // no stop found: try again in a moment
			NewJob(bNextNearBike ? Bike->GetActorLocation() : NextClientNear, 250.f, 1800.f);
		}
		break;
	case EMFTaxiPhase::Waiting:
	{
		WaitS += DeltaSeconds;
		const float DistanceM = GetDistanceToTargetM();
		// An order waits longer: the warehouse can be across town.
		const float PatienceS = Job == EMFTaxiJob::Passenger ? 240.f : 420.f;
		if (!Bike->IsTeleportMenuOpen() && DistanceM <= StopRadiusM && FMath::Abs(Bike->GetSpeedKmh()) < StopSpeedKmh)
		{
			PickUp();
		}
		else if (WaitS > PatienceS && DistanceM > 300.f)
		{
			if (Job == EMFTaxiJob::Passenger)
			{
				EndRide(TEXT("CLIENT PARTI"), FString::Printf(TEXT("%s a trouvé un autre taxi · un nouveau client arrive"), *ClientName), MFTaxi::Gone);
			}
			else
			{
				EndRide(TEXT("COMMANDE ANNULÉE"), FString::Printf(TEXT("%s a trouvé un autre coursier · une nouvelle mission arrive"), *GetToName()), MFTaxi::Gone);
			}
		}
		break;
	}
	case EMFTaxiPhase::Riding:
		RideS += DeltaSeconds;
		if (!Bike->IsTeleportMenuOpen() && GetDistanceToTargetM() <= StopRadiusM && FMath::Abs(Bike->GetSpeedKmh()) < StopSpeedKmh)
		{
			// No shop opens its door with a patrol car right behind the courier.
			const AMFPoliceChase* Police = Job != EMFTaxiJob::Passenger ? GetChase() : nullptr;
			if (Police && Police->IsChasing() && Police->GetGapM() < AMFPoliceChase::ShopShutM)
			{
				const float Now = static_cast<float>(GetWorld()->GetTimeSeconds());
				if (Now - ShopShutNoticeS > 6.f)
				{
					ShopShutNoticeS = Now;
					if (UMFGarageSubsystem* Garage = GetGarage())
					{
						Garage->PostNotice(TEXT("LE MAGASIN RESTE FERMÉ"), FString::Printf(TEXT("La police est à %.0f m : sème-la d'abord (plus de %.0f m)"),
							Police->GetGapM(), AMFPoliceChase::ShopShutM), MFTaxi::Cancelled);
					}
				}
			}
			else
			{
				Deliver();
			}
		}
		break;
	}
	// The sign over the client's head turns to the camera.
	if (Hail && Phase == EMFTaxiPhase::Waiting)
	{
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
		{
			const FVector ToCamera = PC->PlayerCameraManager->GetCameraLocation() - Hail->GetComponentLocation();
			Hail->SetWorldRotation(FRotator(0.f, ToCamera.Rotation().Yaw, 0.f));
		}
	}
}
