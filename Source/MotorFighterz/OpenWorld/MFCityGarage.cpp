#include "MFCityGarage.h"
#include "MFCityGenerator.h"
#include "MFGrenobleMap.h"
#include "MFOpenWorldBike.h"
#include "MFRaceDirector.h"
#include "MFGarageSubsystem.h"
#include "MFBikeDefinition.h"
#include "MFDragRider.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"

namespace MFShop
{
	/** Brand dealers' models: a make's paid bikes. The NOSSEN editions stay at the Garage 38. */
	bool IsDealerModel(const UMFBikeDefinition* Bike)
	{
		return Bike && Bike->Price > 0 && Bike->Brand != TEXT("NOSSEN");
	}

	/** World size (cm) that keeps a line of text inside a panel this wide. */
	float FitTextCm(const FString& Text, float PanelCm, float MaxCm, float GlyphRatio)
	{
		int32 Longest = 1;
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		for (const FString& Line : Lines) Longest = FMath::Max(Longest, Line.Len());
		return FMath::Min(MaxCm, PanelCm / (GlyphRatio * Longest));
	}
}

AMFCityGarage::AMFCityGarage()
{
	Root=CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AMFCityGarage::BeginPlay()
{
	Super::BeginPlay();
	if (bPlacedInWorld)
	{
		BuildStand();
		return;
	}
	if (TActorIterator<AMFCityGenerator> City(GetWorld()); City)
	{
		const float SpacingCm=(City->RoadWidthM+City->BlockSizeM)*100.f;
		const FTransform Local=bUseSite
			?FTransform(FRotator(0.f,SiteM.Z,0.f),FVector(SiteM.X*100.f,SiteM.Y*100.f,3.f))
			:FTransform(FRotator::ZeroRotator,FVector((CityLot.X+0.5f)*SpacingCm,(CityLot.Y+0.5f)*SpacingCm,3.f));
		SetActorTransform(Local*City->GetActorTransform());
	}
	BuildWorkshop();
}

void AMFCityGarage::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(SettleTimer);
	if (EndPlayReason == EEndPlayReason::Destroyed)
	{
		for (AActor* Shown : DisplayBikes)
		{
			if (IsValid(Shown)) Shown->Destroy();
		}
	}
	DisplayBikes.Reset();
	Super::EndPlay(EndPlayReason);
}

void AMFCityGarage::Box(const FVector& CenterM,const FVector& SizeM,const FLinearColor& Color,bool bCollision,bool bGlow,USceneComponent* Parent)
{
	UStaticMeshComponent* Mesh=NewObject<UStaticMeshComponent>(this);
	Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetupAttachment(Parent?Parent:Root.Get());
	Mesh->SetRelativeLocation(CenterM*100.f);
	Mesh->SetRelativeScale3D(SizeM);
	Mesh->SetCollisionProfileName(bCollision?TEXT("BlockAll"):TEXT("NoCollision"));
	if(bGlow) Mesh->SetCastShadow(false);
	UMaterialInterface* Base=LoadObject<UMaterialInterface>(nullptr,bGlow
		?TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial")
		:TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if(Base)
	{
		UMaterialInstanceDynamic* Mat=UMaterialInstanceDynamic::Create(Base,this);
		Mat->SetVectorParameterValue(TEXT("Color"),Color);
		Mesh->SetMaterial(0,Mat);
	}
	Mesh->RegisterComponent();
	Parts.Add(Mesh);
}

void AMFCityGarage::BuildWorkshop()
{
	const FLinearColor Dark(0.065f,0.085f,0.10f), Cyan=GetMarkerColor();
	// Open front on +X, an unobstructed apron connecting to the road at x = 86 m.
	Box(FVector(3,0,0.025f),FVector(61,54,0.05f),FLinearColor(0.12f,0.13f,0.14f),false);
	Box(FVector(-23,0,3),FVector(0.5f,27,6),Dark,true);
	Box(FVector(-8,-13.5f,3),FVector(30,0.5f,6),Dark,true);
	Box(FVector(-8,13.5f,3),FVector(30,0.5f,6),Dark,true);
	Box(FVector(-8,0,6.2f),FVector(31,28,0.5f),Dark,true);
	Box(FVector(7.5f,0,5.4f),FVector(0.6f,28,1.5f),Dark,true);
	Box(FVector(8,0,4.55f),FVector(0.12f,28,0.14f),Cyan,false,true);
	for(float Side:{-1.f,1.f})
	{
		Box(FVector(8,Side*13.f,2.2f),FVector(0.18f,0.18f,4.4f),Cyan,false,true);
		Box(FVector(21,Side*6.f,0.08f),FVector(12,0.12f,0.05f),Cyan,false,true);
		Box(FVector(-19,Side*9.f,0.7f),FVector(3,5,1.4f),FLinearColor(0.12f,0.27f,0.3f),true);
	}
	Box(FVector(26,0,0.08f),FVector(0.12f,12,0.05f),Cyan,false,true);
	Box(FVector(25,-8,8),FVector(0.45f,0.45f,16),Cyan*1.5f,false,true);
	UTextRenderComponent* Sign=NewObject<UTextRenderComponent>(this);
	Sign->SetupAttachment(Root);
	Sign->SetRelativeLocation(FVector(795,0,490));
	Sign->SetText(FText::FromString(GetShopName()));
	Sign->SetHorizontalAlignment(EHTA_Center);
	Sign->SetWorldSize(90.f);
	Sign->SetTextRenderColor(Cyan.ToFColor(true));
	Sign->RegisterComponent();
	// Colored shelves make the part grades visible from the shop floor: all five at the parts shop,
	// the ones a concession sells at a concession.
	TArray<EMFPartRarity> Shelves;
	if (ShopKind == EMFCityShopKind::PartsShop)
	{
		for (EMFPartRarity Rarity : TEnumRange<EMFPartRarity>()) Shelves.Add(Rarity);
	}
	else if (ShopKind == EMFCityShopKind::Concession)
	{
		const FMFConcessionInfo& Info=UMFGarageSubsystem::GetConcessionInfo(ConcessionTier);
		for (int32 Index=static_cast<int32>(Info.MinRarity);Index<=static_cast<int32>(Info.MaxRarity);++Index)
		{
			// Two shelves per grade: a concession is the bigger shop.
			Shelves.Add(static_cast<EMFPartRarity>(Index));
			Shelves.Add(static_cast<EMFPartRarity>(Index));
		}
	}
	for (int32 Index=0;Index<Shelves.Num();++Index)
	{
		const float Y=-2.f*(Shelves.Num()-1)+Index*4.f;
		const FLinearColor Color=UMFBikeDefinition::RarityColor(Shelves[Index]);
		Box(FVector(-18,Y,1.5f),FVector(2.5f,2.5f,3.f),Color,true);
		if (ShopKind == EMFCityShopKind::Concession) Box(FVector(-18,Y,3.15f),FVector(1.2f,1.2f,0.3f),Color,false,true);
		UTextRenderComponent* Label=NewObject<UTextRenderComponent>(this);
		Label->SetupAttachment(Root);
		Label->SetRelativeLocation(FVector(-1660,Y*100.f,ShopKind == EMFCityShopKind::Concession?380.f:330.f));
		Label->SetText(FText::FromString(UMFBikeDefinition::RarityTitle(Shelves[Index]).RightChop(6))); // drop "PIÈCE "
		Label->SetHorizontalAlignment(EHTA_Center);
		Label->SetWorldSize(28.f);
		Label->SetTextRenderColor(Color.ToFColor(true));
		Label->RegisterComponent();
	}
	// The procedural shell blocks the sun: give the actual bike three soft workshop lights.
	for (const FVector& Position : { FVector(-200,-400,350),FVector(300,400,350),FVector(-600,200,250) })
	{
		UPointLightComponent* Light=NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetRelativeLocation(Position);
		Light->SetIntensityUnits(ELightUnits::Lumens);
		Light->SetIntensity(14000.f);
		Light->SetAttenuationRadius(2000.f);
		Light->SetLightColor(FLinearColor(0.88f,0.95f,1.f));
		Light->SetCastShadows(false);
		Light->RegisterComponent();
	}
}

void AMFCityGarage::Sign(const FString& Text,const FLinearColor& Color,float SizeCm,const FVector& AtM,float YawDeg,USceneComponent* Parent)
{
	UTextRenderComponent* Label=NewObject<UTextRenderComponent>(this);
	Label->SetMobility(EComponentMobility::Movable);
	Label->SetupAttachment(Parent?Parent:Root.Get());
	Label->SetRelativeLocationAndRotation(AtM*100.f,FRotator(0.f,YawDeg,0.f));
	Label->SetText(FText::FromString(Text));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetWorldSize(SizeCm);
	Label->SetTextRenderColor(Color.ToFColor(true));
	Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Label->SetCastShadow(false);
	Label->RegisterComponent();
}

void AMFCityGarage::BuildStand()
{
	const FLinearColor Accent=GetMarkerColor();
	const FLinearColor Dark(0.03f,0.032f,0.036f);
	// Black lettering on the glowing panel: it reads at dusk and at night, where lit white text goes dark.
	const FLinearColor Ink(0.012f,0.012f,0.016f);
	StandRoot=NewObject<USceneComponent>(this,TEXT("Stand"));
	StandRoot->SetMobility(EComponentMobility::Movable);
	StandRoot->SetupAttachment(Root);
	StandRoot->RegisterComponent();
	// X runs from the pavement to the road: the blade stands across the pavement, so the make reads coming either
	// way along the street. Nothing here blocks: the bike rides through the stand.
	Box(FVector(0,0,0.04f),FVector(2.f,7.8f,0.08f),FLinearColor(0.055f,0.06f,0.068f),false,false,StandRoot);
	Box(FVector(0,0,2.6f),FVector(1.6f,0.36f,5.2f),Dark,false,false,StandRoot);
	Box(FVector(0,0,3.95f),FVector(1.5f,0.42f,2.3f),Accent,false,true,StandRoot);
	Box(FVector(0.82f,0,2.6f),FVector(0.06f,0.4f,5.2f),Accent,false,true,StandRoot);
	Box(FVector(0,0,5.25f),FVector(1.64f,0.4f,0.1f),Accent,false,true,StandRoot);
	FString Title=GetShopName();
	FString Name=DealerName;
	FString Tag=TEXT("TP");
	if(IsBrandDealer()) { Title=AMFGrenobleMap::BrandLabel(Brand.ToString()); Tag=TEXT("CONCESSION · TP"); }
	else if(ShopKind==EMFCityShopKind::PartsShop) { Title=AMFGrenobleMap::Upper(DealerName); Name=TEXT("équipement et pièces"); Tag=TEXT("PIÈCES · TP"); }
	else if(ShopKind==EMFCityShopKind::Garage) { Title=TEXT("GARAGE 38"); Name=TEXT("atelier NOSSEN"); Tag=TEXT("GARAGE · TP"); }
	Name.ReplaceInline(TEXT(" · "),TEXT("\n"));
	for(const float Side:{1.f,-1.f})
	{
		Sign(Title,Ink,MFShop::FitTextCm(Title,135.f,36.f,0.62f),FVector(0,Side*0.22f,4.55f),Side*90.f,StandRoot);
		Sign(Name,Ink,MFShop::FitTextCm(Name,135.f,14.f,0.55f),FVector(0,Side*0.22f,3.72f),Side*90.f,StandRoot);
		Sign(Tag,Ink,11.f,FVector(0,Side*0.22f,3.05f),Side*90.f,StandRoot);
	}

	// Two bikes on show either side of the blade, in the make's colour: a dealer's first models, the Garage 38's
	// NOSSEN editions. Rear tyres on the plate, fronts turned in towards the blade and out to the road.
	TArray<UMFBikeDefinition*> Shown;
	if(const UMFGarageSubsystem* Garage=GetGarage())
	{
		if(IsBrandDealer()) Shown=Garage->GetBrandBikes(Brand);
		else if(ShopKind==EMFCityShopKind::Garage)
		{
			for(int32 Index=0;Index<static_cast<int32>(EMFVehicleCategory::Count);++Index)
			{
				for(UMFBikeDefinition* Bike:Garage->GetBikesInCategory(static_cast<EMFVehicleCategory>(Index)))
				{
					if(Bike && Bike->Brand==TEXT("NOSSEN") && Bike->Price>0) Shown.Add(Bike);
				}
			}
		}
	}
	for(int32 Slot=0;Slot<FMath::Min(2,Shown.Num());++Slot)
	{
		const float Side=Slot==0?-1.f:1.f;
		const FTransform Spot=FTransform(FRotator(0.f,-Side*60.f,0.f),FVector(-10.f,Side*330.f,8.f))*StandRoot->GetComponentTransform();
		FActorSpawnParameters Params;
		Params.Owner=this;
		Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AMFDragRider* Display=GetWorld()->SpawnActor<AMFDragRider>(AMFDragRider::StaticClass(),Spot,Params);
		if(!Display) continue;
		Display->ApplyLook(Shown[Slot]->Look);
		Display->SetBodyPaintColor(Shown[Slot]->BrandPaint>0,UMFGarageSubsystem::PaintColor(Shown[Slot]->BrandPaint));
		Display->SetBikeVisualIdentity(Shown[Slot]->BikeId);
		Display->SetRiderVisible(false);
		Display->SetActorEnableCollision(false);
		Display->AttachToComponent(StandRoot,FAttachmentTransformRules::KeepWorldTransform);
		DisplayBikes.Add(Display);
	}

	UPointLightComponent* Light=NewObject<UPointLightComponent>(this);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(StandRoot);
	Light->SetRelativeLocation(FVector(160.f,0.f,320.f));
	Light->SetIntensityUnits(ELightUnits::Lumens);
	Light->SetIntensity(7000.f);
	Light->SetAttenuationRadius(1400.f);
	Light->SetLightColor(FLinearColor(1.f,0.95f,0.88f));
	Light->SetCastShadows(false);
	Light->RegisterComponent();

	// The frame to stop in, on the road in front of the shop: 4.4 m along the lane, 2.2 m across.
	EntranceRoot=NewObject<USceneComponent>(this,TEXT("Entrance"));
	EntranceRoot->SetMobility(EComponentMobility::Movable);
	EntranceRoot->SetupAttachment(Root);
	EntranceRoot->RegisterComponent();
	EntranceRoot->SetWorldTransform(FTransform(EntranceWorld.Rotator(),EntranceWorld.GetLocation()+FVector(0,0,3.f)));
	for(const float Side:{-1.f,1.f})
	{
		Box(FVector(0,Side*1.1f,0.01f),FVector(4.4f,0.12f,0.02f),Accent,false,true,EntranceRoot);
		Box(FVector(Side*2.2f,0,0.01f),FVector(0.12f,2.32f,0.02f),Accent,false,true,EntranceRoot);
	}

	SettleTries=0;
	bStandSettled=bEntranceSettled=false;
	GetWorldTimerManager().SetTimer(SettleTimer,this,&AMFCityGarage::SettleStand,0.5f,true,0.5f);
}

void AMFCityGarage::SettleStand()
{
	// The map's collision is cooked in the background after loading: try again until the ground answers, then put the
	// stand and the frame right on it.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MFShopSettle),false,this);
	if(const APawn* Rider=UGameplayStatics::GetPlayerPawn(this,0)) Query.AddIgnoredActor(Rider);
	for(AActor* Shown:DisplayBikes) Query.AddIgnoredActor(Shown);
	const auto Settle=[this,&Query](USceneComponent* Part,float LiftCm,bool& bDone)
	{
		if(bDone) return;
		if(!Part) { bDone=true; return; }
		const FVector At=Part->GetComponentLocation();
		FHitResult Hit;
		if(GetWorld()->LineTraceSingleByChannel(Hit,At+FVector(0,0,250.f),At-FVector(0,0,400.f),ECC_Visibility,Query))
		{
			Part->SetWorldLocation(FVector(At.X,At.Y,Hit.ImpactPoint.Z+LiftCm));
			bDone=true;
		}
	};
	Settle(StandRoot,0.f,bStandSettled);
	Settle(EntranceRoot,3.f,bEntranceSettled);
	if((bStandSettled && bEntranceSettled) || ++SettleTries>=60) GetWorldTimerManager().ClearTimer(SettleTimer);
}

TArray<UMFBikeDefinition*> AMFCityGarage::GetListedBikes() const
{
	TArray<UMFBikeDefinition*> Listed;
	const UMFGarageSubsystem* Garage=GetGarage();
	if(!Garage) return Listed;
	if(IsBrandDealer()) return Garage->GetBrandBikes(Brand);
	// Everywhere else: the rider's bikes and the NOSSEN editions. A make's new bikes are sold at its dealer.
	for(int32 Index=0;Index<static_cast<int32>(EMFVehicleCategory::Count);++Index)
	{
		for(UMFBikeDefinition* Bike:Garage->GetBikesInCategory(static_cast<EMFVehicleCategory>(Index)))
		{
			if(Bike && (!MFShop::IsDealerModel(Bike) || Garage->OwnsBike(Bike->BikeId))) Listed.Add(Bike);
		}
	}
	return Listed;
}

AMFOpenWorldBike* AMFCityGarage::GetBike() const { return Cast<AMFOpenWorldBike>(UGameplayStatics::GetPlayerPawn(this,0)); }
UMFGarageSubsystem* AMFCityGarage::GetGarage() const { return GetGameInstance()?GetGameInstance()->GetSubsystem<UMFGarageSubsystem>():nullptr; }
FTransform AMFCityGarage::GetEntranceTransform() const
{
	return bPlacedInWorld?EntranceWorld:FTransform(FRotator::ZeroRotator,FVector(2000,0,10))*GetActorTransform();
}
bool AMFCityGarage::CanEnter(float DistanceM,float SpeedKmh,bool bRaceBusy) { return DistanceM<=10.f && FMath::Abs(SpeedKmh)<=8.f && !bRaceBusy; }
bool AMFCityGarage::IsInReach() const
{
	const AMFOpenWorldBike* Bike=GetBike();
	if(!Bike || bOpen) return false;
	const TActorIterator<AMFRaceDirector> Race(GetWorld());
	return CanEnter(FVector::Dist2D(Bike->GetActorLocation(),GetEntranceTransform().GetLocation())/100.f,
		Bike->GetSpeedKmh(),Race && Race->GetPhase()!=EMFRacePhase::Idle);
}
bool AMFCityGarage::TryOpen()
{
	if(!IsInReach() || !GetGarage()) return false;
	bOpen=true;
	UMFBikeDefinition* Current=GetGarage()->GetCurrentBike();
	BrowsedBikeId=Current?Current->BikeId:NAME_None;
	if(IsBrandDealer())
	{
		// Straight to the make's range: the rider's own bike when it is one of them, otherwise the first model.
		const TArray<UMFBikeDefinition*> Range=GetListedBikes();
		if(!Range.IsEmpty() && !Range.Contains(Current)) BrowsedBikeId=Range[0]->BikeId;
	}
	Message=TEXT("1-4 : choisir casque, veste, pantalon ou bottes · P : changer l'équipement · C : peinture moto.");
	if(ShopKind==EMFCityShopKind::Concession)
	{
		SelectedPart=0;
		Message=IsLocked()
			?FString::Printf(TEXT("Fermée pour l'instant · ouvre avec %s."),*UMFGarageSubsystem::ConcessionRequirement(ConcessionTier))
			:FString(TEXT("Haut/bas : pièce · ENTRÉE / Croix : acheter et monter sur ta moto · nouvel arrivage après chaque course."));
	}
	AMFOpenWorldBike* Bike=GetBike();
	// In Grenoble the bike waits on the road in front of the stand, in the frame.
	Bike->PlaceAt(bPlacedInWorld?EntranceWorld:FTransform(FRotator::ZeroRotator,FVector(0,0,10))*GetActorTransform());
	Bike->SetGarageView(true);
	if(IsBrandDealer()) RefreshSelection();
	else if(ShopKind==EMFCityShopKind::Garage && Bike->IsVivyRide()) Bike->RefreshFromGarage();
	return true;
}
void AMFCityGarage::CloseGarage()
{
	if(!bOpen) return;
	bOpen=false;
	bPilotPicker=false;
	PilotPickerBike=NAME_None;
	if(AMFOpenWorldBike* Bike=GetBike())
	{
		Bike->RefreshFromGarage();
		Bike->SetGarageView(false);
		Bike->PlaceAt(GetEntranceTransform());
	}
}
void AMFCityGarage::ConfirmUpgrade()
{
	if (bPilotPicker) { ConfirmPilot(); return; }
	UMFGarageSubsystem* Garage=GetGarage();
	if(!bOpen || !Garage) return;
	if(ShopKind==EMFCityShopKind::Concession)
	{
		const TArray<FMFPartOffer> Stock=Garage->GetConcessionStock(ConcessionTier);
		const FMFPartOffer Part=Stock.IsValidIndex(SelectedPart)?Stock[SelectedPart]:FMFPartOffer();
		const FString What=UMFBikeDefinition::PartName(Part.Category)+TEXT(" ")+UMFBikeDefinition::PartGradeText(Part.Level,Part.Rarity);
		switch(Garage->BuyConcessionPart(ConcessionTier,SelectedPart))
		{
		case EMFPartPurchase::Bought:
			Message=FString::Printf(TEXT("%s montée · -%s € · sauvegardé"),*What,*UMFGarageSubsystem::FormatThousands(Part.Price));
			if(AMFOpenWorldBike* Bike=GetBike()) Bike->RefreshFromGarage();
			break;
		case EMFPartPurchase::Locked:
			Message=FString::Printf(TEXT("Concession fermée · ouvre avec %s."),*UMFGarageSubsystem::ConcessionRequirement(ConcessionTier));
			break;
		case EMFPartPurchase::NotBetter:
			Message=TEXT("Ta pièce actuelle est déjà aussi bonne : choisis-en une autre.");
			break;
		case EMFPartPurchase::TooExpensive:
			Message=TEXT("Solde insuffisant pour cette pièce.");
			break;
		default:
			Message=TEXT("Pièce indisponible.");
			break;
		}
		return;
	}
	const UMFBikeDefinition* Browsed=GetBrowsedBike();
	if(!Browsed) return;
	if(!Garage->OwnsBike(Browsed->BikeId))
	{
		if(Garage->GetMoney()<Browsed->Price) { Message=TEXT("Solde insuffisant pour acheter ce véhicule."); return; }
		if(Garage->BuyBike(Browsed->BikeId))
		{
			// A dealer's new bike leaves the shop in its make's colour (repaint it for free at the Garage 38).
			if(Browsed->BrandPaint>0) Garage->SetCurrentPaint(Browsed->BrandPaint);
			Message=FString::Printf(TEXT("%s acheté · -%s € · véhicule équipé et sauvegardé"),*Browsed->DisplayName.ToString(),
				*UMFGarageSubsystem::FormatThousands(Browsed->Price));
			if(AMFOpenWorldBike* Bike=GetBike()) Bike->RefreshFromGarage();
		}
		return;
	}
	// Always bind the upgrade to the vehicle currently displayed in the catalog.
	if(!Garage->SelectBike(Browsed->BikeId)) return;
	const int32 Price=Garage->GetNextUpgradeCost(GetSelectedPart());
	if(Price<0) { Message=TEXT("Cette pièce est déjà au niveau maximum."); return; }
	if(Garage->GetMoney()<Price) { Message=TEXT("Solde insuffisant pour cette amélioration."); return; }
	if(Garage->BuyUpgrade(GetSelectedPart()))
	{
		Message=FString::Printf(TEXT("%s installé · -%d € · sauvegardé"),*PartName(GetSelectedPart()),Price);
		if(AMFOpenWorldBike* Bike=GetBike()) Bike->RefreshFromGarage();
	}
}
void AMFCityGarage::NavigatePart(int32 Direction)
{
	if (bPilotPicker) { NavigatePilot(Direction); return; }
	const int32 Rows=ShopKind==EMFCityShopKind::Concession?UMFGarageSubsystem::ConcessionStockSize:static_cast<int32>(EMFPartCategory::Count);
	if(bOpen && Direction!=0) SelectedPart=(SelectedPart+Rows+(Direction>0?1:-1))%Rows;
}
bool AMFCityGarage::IsLocked() const
{
	const UMFGarageSubsystem* Garage=GetGarage();
	return ShopKind==EMFCityShopKind::Concession && (!Garage || !Garage->IsConcessionUnlocked(ConcessionTier));
}
void AMFCityGarage::RefreshSelection()
{
	UMFGarageSubsystem* Garage=GetGarage();
	const UMFBikeDefinition* Browsed=GetBrowsedBike();
	if(!Garage || !Browsed) return;
	AMFOpenWorldBike* Bike=GetBike();
	if(Garage->OwnsBike(Browsed->BikeId))
	{
		Garage->SelectBike(Browsed->BikeId);
		Message=TEXT("Véhicule équipé · améliorations et peinture propres à ce véhicule.");
		if(Bike) Bike->RefreshFromGarage();
	}
	else
	{
		// Shown as it would leave the shop; the rider's own bike stays the equipped one.
		if(Bike) Bike->PreviewBike(*Browsed);
		Message=FString::Printf(TEXT("Catalogue : %s · %s € · ENTRÉE / Croix pour acheter. Ta moto reste équipée."),*Browsed->DisplayName.ToString(),
			*UMFGarageSubsystem::FormatThousands(Browsed->Price));
	}
}
void AMFCityGarage::NavigateBike(int32 Direction)
{
	if (bPilotPicker) { NavigatePilot(Direction); return; }
	const UMFBikeDefinition* Current=GetBrowsedBike();
	if(!bOpen || !GetGarage() || !Current || Direction==0) return;
	if(ShopKind==EMFCityShopKind::Concession)
	{
		Message=TEXT("Les pièces se montent sur ta moto équipée : change de moto au GARAGE 38.");
		return;
	}
	// A dealer's whole range in one row; elsewhere the models of the shelf on show.
	TArray<UMFBikeDefinition*> Bikes=GetListedBikes();
	if(!IsBrandDealer()) Bikes.RemoveAll([Current](const UMFBikeDefinition* Bike) { return Bike->VehicleCategory!=Current->VehicleCategory; });
	if(Bikes.IsEmpty()) return;
	const int32 Index=Bikes.IndexOfByKey(Current);
	BrowsedBikeId=Index==INDEX_NONE?Bikes[0]->BikeId:Bikes[(Index+Bikes.Num()+(Direction>0?1:-1))%Bikes.Num()]->BikeId;
	RefreshSelection();
}
void AMFCityGarage::NavigateCategory(int32 Direction)
{
	if (bPilotPicker) return;
	const UMFBikeDefinition* Current=GetBrowsedBike();
	if(!bOpen || !GetGarage() || !Current || Direction==0) return;
	if(ShopKind==EMFCityShopKind::Concession) return;
	// The next shelf this shop has something on.
	const TArray<UMFBikeDefinition*> Listed=GetListedBikes();
	const int32 Count=static_cast<int32>(EMFVehicleCategory::Count);
	for(int32 Step=1;Step<Count;++Step)
	{
		const int32 Shelf=((static_cast<int32>(Current->VehicleCategory)+(Direction>0?Step:-Step))%Count+Count)%Count;
		const EMFVehicleCategory Category=static_cast<EMFVehicleCategory>(Shelf);
		if(auto* First=Listed.FindByPredicate([Category](const UMFBikeDefinition* Bike) { return Bike->VehicleCategory==Category; }))
		{
			BrowsedBikeId=(*First)->BikeId;
			RefreshSelection();
			return;
		}
	}
}
void AMFCityGarage::NavigatePaint(int32 Direction)
{
	if (bPilotPicker) return;
	UMFGarageSubsystem* Garage=GetGarage();
	if(!bOpen || !Garage || Direction==0) return;
	if(ShopKind==EMFCityShopKind::Concession) { Message=TEXT("La peinture se fait au GARAGE 38."); return; }
	if(!IsBrowsedOwned()) { Message=TEXT("Achète ce véhicule pour personnaliser sa peinture."); return; }
	Garage->SelectBike(GetBrowsedBike()->BikeId);
	const int32 Paint=(Garage->GetCurrentPaintIndex()+UMFGarageSubsystem::PaintCount+(Direction>0?1:-1))%UMFGarageSubsystem::PaintCount;
	if(Garage->SetCurrentPaint(Paint))
	{
		Message=FString::Printf(TEXT("Peinture %s · gratuite · sauvegardée"),*UMFGarageSubsystem::PaintName(Paint));
		if(AMFOpenWorldBike* Bike=GetBike()) Bike->RefreshFromGarage();
	}
}

void AMFCityGarage::NavigateRiderPaint(int32 Direction)
{
	NavigateRiderWardrobe(Direction);
}

void AMFCityGarage::SelectWardrobeItem(int32 ItemIndex)
{
	if (bPilotPicker) return;
	if(!bOpen || ShopKind!=EMFCityShopKind::Garage || !IsBrowsedOwned()
		|| ItemIndex<0 || ItemIndex>=static_cast<int32>(EMFRiderWardrobeItem::Count)) return;
	SelectedWardrobeItem=ItemIndex;
	const EMFRiderWardrobeItem Item=static_cast<EMFRiderWardrobeItem>(SelectedWardrobeItem);
	const FMFRiderWardrobe Wardrobe=GetGarage()->GetCurrentRiderWardrobe();
	Message=FString::Printf(TEXT("Dressing pilote · %s : %s · P pour changer"),
		*UMFGarageSubsystem::WardrobeItemName(Item),*UMFGarageSubsystem::RiderStyleName(Item,Wardrobe.GetStyle(Item)));
}

void AMFCityGarage::CycleWardrobeItem(int32 Direction)
{
	if (bPilotPicker) return;
	if(!bOpen || ShopKind!=EMFCityShopKind::Garage || !IsBrowsedOwned() || Direction==0) return;
	const int32 Count=static_cast<int32>(EMFRiderWardrobeItem::Count);
	SelectWardrobeItem((SelectedWardrobeItem+Count+(Direction>0?1:-1))%Count);
}

void AMFCityGarage::NavigateRiderWardrobe(int32 Direction)
{
	if (bPilotPicker) return;
	UMFGarageSubsystem* Garage=GetGarage();
	if(!bOpen || !Garage || Direction==0) return;
	if(ShopKind!=EMFCityShopKind::Garage) { Message=TEXT("Le dressing pilote se trouve au GARAGE 38."); return; }
	if(!IsBrowsedOwned()) { Message=TEXT("Achète ce véhicule pour équiper le pilote."); return; }
	Garage->SelectBike(GetBrowsedBike()->BikeId);
	const EMFRiderWardrobeItem Item=static_cast<EMFRiderWardrobeItem>(SelectedWardrobeItem);
	const FMFRiderWardrobe Wardrobe=Garage->GetCurrentRiderWardrobe();
	const int32 Style=(Wardrobe.GetStyle(Item)+UMFGarageSubsystem::RiderWardrobeStyleCount+(Direction>0?1:-1))%UMFGarageSubsystem::RiderWardrobeStyleCount;
	if(Garage->SetCurrentRiderWardrobeStyle(Item,Style))
	{
		Message=FString::Printf(TEXT("%s équipé : %s · sauvegardé"),*UMFGarageSubsystem::WardrobeItemName(Item),
			*UMFGarageSubsystem::RiderStyleName(Item,Style));
		if(AMFOpenWorldBike* Bike=GetBike()) Bike->RefreshFromGarage();
	}
}
UMFBikeDefinition* AMFCityGarage::GetBrowsedBike() const
{
	const UMFGarageSubsystem* Garage=GetGarage();
	if(!Garage) return nullptr;
	UMFBikeDefinition* Browsed=Garage->GetBikeDefinition(BrowsedBikeId);
	return Browsed?Browsed:Garage->GetCurrentBike();
}
bool AMFCityGarage::IsBrowsedOwned() const
{
	return GetGarage() && GetBrowsedBike() && GetGarage()->OwnsBike(GetBrowsedBike()->BikeId);
}
FString AMFCityGarage::GetShopName() const
{
	if(IsBrandDealer()) return AMFGrenobleMap::BrandLabel(Brand.ToString())+(DealerName.IsEmpty()?FString():TEXT(" · ")+DealerName);
	if(ShopKind==EMFCityShopKind::PartsShop) return DealerName.IsEmpty()?FString(TEXT("PIÈCES 38")):TEXT("PIÈCES · ")+DealerName;
	if(ShopKind==EMFCityShopKind::Dealer) return TEXT("MOTOS 38");
	if(ShopKind==EMFCityShopKind::Concession) return UMFGarageSubsystem::GetConcessionInfo(ConcessionTier).Name;
	return TEXT("GARAGE 38");
}
FLinearColor AMFCityGarage::GetMarkerColor() const
{
	if(IsBrandDealer()) return AMFGrenobleMap::BrandColor(Brand.ToString());
	if(ShopKind==EMFCityShopKind::PartsShop) return UMFBikeDefinition::RarityColor(EMFPartRarity::Epic);
	if(ShopKind==EMFCityShopKind::Dealer) return FLinearColor(1.f,0.8f,0.1f);
	if(ShopKind==EMFCityShopKind::Concession) return UMFBikeDefinition::RarityColor(UMFGarageSubsystem::GetConcessionInfo(ConcessionTier).MaxRarity);
	return FLinearColor(0.05f,0.85f,0.9f);
}
FString AMFCityGarage::PartName(EMFPartCategory Part)
{
	return UMFBikeDefinition::PartName(Part);
}
FString AMFCityGarage::CategoryName(EMFVehicleCategory Category)
{
	switch(Category) { case EMFVehicleCategory::Scooter:return TEXT("SCOOTERS"); case EMFVehicleCategory::Cross:return TEXT("CROSS"); default:return TEXT("SUPERMOTARDS"); }
}
