// MotorFighterz — visual puppet of a bike + rider, driven by the drag simulation.

#include "MFDragRider.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture.h"
#include "GameFramework/SpringArmComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MFTrickSystem.h"
#include "MFGrenoblePilotMount.h"
#include "MFGarageSubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace MFRider
{
	// Measurements per bike live in FMFBikeLook; the constructor starts from its defaults (the enduro).
	constexpr float BikeMiddleX = 69.f;

	constexpr float LaunchWheelieHoldS = 0.9f;

	/** HDR emissive colours per flame slot (values above 1 bloom). */
	void PaintFlame(UStaticMeshComponent* Flame, const FLinearColor& Core, const FLinearColor& Outer)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
		UTexture* White = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
		if (!Flame || !Base)
		{
			return;
		}
		const TArray<FName> Slots = Flame->GetMaterialSlotNames();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Flame);
			Mid->SetVectorParameterValue(TEXT("Color"), Slots[Index] == TEXT("MF_FlameCore") ? Core : Outer);
			if (White)
			{
				Mid->SetTextureParameterValue(TEXT("LinearColor"), White); // default is a grid
			}
			Flame->SetMaterial(Index, Mid);
		}
	}

	/** Random flicker: flames stretch and wobble every frame they are visible. */
	void Flicker(UStaticMeshComponent* Flame, bool bVisible, float Length, float Girth, const FRotator& Direction)
	{
		Flame->SetVisibility(bVisible);
		if (bVisible)
		{
			const float Width = Girth * FMath::FRandRange(0.85f, 1.15f);
			Flame->SetRelativeScale3D(FVector(Length * FMath::FRandRange(0.7f, 1.3f), Width, Width));
			Flame->SetRelativeRotation(Direction + FRotator(FMath::FRandRange(-4.f, 4.f), FMath::FRandRange(-4.f, 4.f), FMath::FRandRange(0.f, 360.f)));
		}
	}

	struct FSlotLook
	{
		FLinearColor Color;
		float Roughness;
	};

	/** Colour per material slot; MF_Paint and MF_Jersey follow the rider's paint. */
	FSlotLook LookFor(FName Slot, const FLinearColor& Paint)
	{
		const FString Name = Slot.ToString();
		if (Name == TEXT("MF_Paint")) return { Paint, 0.35f };
		if (Name == TEXT("MF_Jersey")) return { Paint * 0.8f, 0.8f };
		if (Name == TEXT("MF_Plastic")) return { FLinearColor(0.82f, 0.82f, 0.82f), 0.45f };
		if (Name == TEXT("MF_Chrome")) return { FLinearColor(0.75f, 0.75f, 0.78f), 0.12f };
		if (Name == TEXT("MF_Alu")) return { FLinearColor(0.42f, 0.42f, 0.45f), 0.35f };
		if (Name == TEXT("MF_Seat")) return { FLinearColor(0.015f, 0.015f, 0.015f), 0.7f };
		if (Name == TEXT("MF_Tire")) return { FLinearColor(0.012f, 0.012f, 0.012f), 0.9f };
		if (Name == TEXT("MF_Glass")) return { FLinearColor(0.9f, 0.88f, 0.7f), 0.05f };
		if (Name == TEXT("MF_Pants")) return { FLinearColor(0.03f, 0.03f, 0.04f), 0.8f };
		if (Name == TEXT("MF_Boots")) return { FLinearColor(0.85f, 0.85f, 0.85f), 0.5f };
		// Supermoto (make_supermoto.py): fixed livery, not the rider's paint.
		if (Name == TEXT("MF_Gloss")) return { FLinearColor(0.012f, 0.012f, 0.014f), 0.18f };
		if (Name == TEXT("MF_Decal")) return { FLinearColor(0.85f, 0.85f, 0.85f), 0.4f };
		if (Name == TEXT("MF_Number")) return { FLinearColor(0.75f, 0.02f, 0.03f), 0.35f };
		if (Name == TEXT("MF_Gold")) return { FLinearColor(0.6f, 0.43f, 0.13f), 0.3f };
		if (Name == TEXT("MF_Bronze")) return { FLinearColor(0.38f, 0.2f, 0.07f), 0.45f };
		if (Name == TEXT("MF_RedAccent")) return { FLinearColor(0.8f, 0.04f, 0.03f), 0.35f };
		if (Name == TEXT("MF_Rim")) return { FLinearColor(0.02f, 0.02f, 0.022f), 0.3f };
		// Djeff's outfit (make_supermoto.py build_rider_djeff).
		// Linear values: the midday sun lifts them a lot, 0.30 still reads as light grey on screen.
		if (Name == TEXT("MF_Tee")) return { FLinearColor(0.30f, 0.305f, 0.30f), 0.85f };
		if (Name == TEXT("MF_Leaf")) return { FLinearColor(0.12f, 0.2f, 0.13f), 0.85f };
		if (Name == TEXT("MF_Skin")) return { FLinearColor(0.5f, 0.33f, 0.24f), 0.6f };
		if (Name == TEXT("MF_Jeans")) return { FLinearColor(0.012f, 0.017f, 0.045f), 0.9f }; // dark indigo
		if (Name == TEXT("MF_BootsLeather")) return { FLinearColor(0.045f, 0.03f, 0.022f), 0.55f };
		if (Name == TEXT("MF_Visor")) return { FLinearColor(0.02f, 0.02f, 0.03f), 0.05f };
		if (Name == TEXT("MF_Hair")) return { FLinearColor(0.12f, 0.07f, 0.04f), 0.7f };
		return { FLinearColor(0.03f, 0.03f, 0.03f), 0.6f }; // MF_Black and anything unknown
	}

	void PaintSlots(UStaticMeshComponent* Part, const FLinearColor& Paint)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!Part || !Base)
		{
			return;
		}
		const TArray<FName> Slots = Part->GetMaterialSlotNames();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			const FSlotLook Look = LookFor(Slots[Index], Paint);
			// The collection carries authored PBR materials; keep their metal/roughness response.
			const FString SlotName = Slots[Index].ToString();
			if (SlotName.StartsWith(TEXT("B38_")) || SlotName.StartsWith(TEXT("GAR_")))
			{
				// SetStaticMesh keeps overrides from the previous bike: restore the new slot explicitly.
				Part->SetMaterial(Index, Part->GetStaticMesh()->GetMaterial(Index));
				continue;
			}
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Part);
			Mid->SetVectorParameterValue(TEXT("Color"), Look.Color);
			Mid->SetScalarParameterValue(TEXT("Roughness"), Look.Roughness);
			Part->SetMaterial(Index, Mid);
		}
	}

	/**
	 * Rival livery: the opponent rides the player's vehicle, so it also gets the player's rider mesh
	 * (Djeff's own outfit on the Beta). Keep the pose, change the clothes: red top, black trousers,
	 * white helmet. Visors, skin, boots and hair keep their normal material.
	 */
	enum class ERivalRole : uint8 { Keep, Top, Print, Trousers, Helmet };

	ERivalRole RivalRoleFor(FName Slot)
	{
		static const TMap<FName, ERivalRole> Roles = {
			// Tops: Djeff's tee, the motocross jersey, the scooter jacket, the RM rider's grey jersey.
			{ TEXT("MF_Tee"), ERivalRole::Top }, { TEXT("MF_Jersey"), ERivalRole::Top },
			{ TEXT("GAR_Jacket"), ERivalRole::Top }, { TEXT("GAR_CrossSeat"), ERivalRole::Top },
			// Djeff's gold chain and cross are his; on the rival they melt into the red top.
			{ TEXT("MF_Gold"), ERivalRole::Top },
			{ TEXT("MF_Leaf"), ERivalRole::Print },
			{ TEXT("MF_Jeans"), ERivalRole::Trousers }, { TEXT("MF_Pants"), ERivalRole::Trousers },
			{ TEXT("GAR_Denim"), ERivalRole::Trousers }, { TEXT("GAR_CrossBlack"), ERivalRole::Trousers },
			{ TEXT("MF_Gloss"), ERivalRole::Helmet }, { TEXT("MF_Paint"), ERivalRole::Helmet },
			{ TEXT("GAR_BlackPaint"), ERivalRole::Helmet }, { TEXT("GAR_Graphite"), ERivalRole::Helmet },
			{ TEXT("GAR_CrossYellow"), ERivalRole::Helmet },
		};
		const ERivalRole* Role = Roles.Find(Slot);
		return Role ? *Role : ERivalRole::Keep;
	}

	void PaintRivalRider(UStaticMeshComponent* Rider)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!Rider || !Base)
		{
			return;
		}
		const TArray<FName> Slots = Rider->GetMaterialSlotNames();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			FSlotLook Look;
			switch (RivalRoleFor(Slots[Index]))
			{
			case ERivalRole::Top: Look = { FLinearColor(0.42f, 0.015f, 0.012f), 0.75f }; break;
			case ERivalRole::Print: Look = { FLinearColor(0.012f, 0.012f, 0.012f), 0.8f }; break;
			case ERivalRole::Trousers: Look = { FLinearColor(0.012f, 0.012f, 0.014f), 0.85f }; break;
			case ERivalRole::Helmet: Look = { FLinearColor(0.75f, 0.75f, 0.76f), 0.2f }; break;
			default: continue; // already painted normally by PaintSlots
			}
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Rider);
			Mid->SetVectorParameterValue(TEXT("Color"), Look.Color);
			Mid->SetScalarParameterValue(TEXT("Roughness"), Look.Roughness);
			Rider->SetMaterial(Index, Mid);
		}
	}

	UStaticMeshComponent* MakePart(AActor* Owner, const TCHAR* Name, USceneComponent* Parent, UStaticMesh* Mesh,
		const FVector& Location, float Scale = 1.f)
	{
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Parent);
		Part->SetStaticMesh(Mesh);
		Part->SetRelativeLocation(Location);
		Part->SetRelativeScale3D(FVector(Scale));
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Part;
	}
}

AMFDragRider::AMFDragRider()
{
	PrimaryActorTick.bCanEverTick = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> BodyMesh(TEXT("/Game/MotorFighterz/Bike/SM_MF_BikeBody.SM_MF_BikeBody"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> WheelMesh(TEXT("/Game/MotorFighterz/Bike/SM_MF_Wheel.SM_MF_Wheel"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> RiderAsset(TEXT("/Game/MotorFighterz/Bike/SM_MF_Rider.SM_MF_Rider"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> FlameMesh(TEXT("/Game/MotorFighterz/Bike/SM_MF_Flame.SM_MF_Flame"));

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Chassis = CreateDefaultSubobject<USceneComponent>(TEXT("Chassis"));
	Chassis->SetupAttachment(Root);

	using namespace MFRider;
	const FMFBikeLook Enduro;
	Body = MakePart(this, TEXT("Body"), Chassis, BodyMesh.Object, FVector::ZeroVector);
	RiderMesh = MakePart(this, TEXT("RiderMesh"), Chassis, RiderAsset.Object, Enduro.RiderOffset);
	RideMesh = RiderAsset.Object;
	PosePrefix = TEXT("SM_MF_Rider");
	RearWheel = MakePart(this, TEXT("RearWheel"), Chassis, WheelMesh.Object, FVector(0.f, 0.f, Enduro.RearWheelRadiusCm));
	FrontWheel = MakePart(this, TEXT("FrontWheel"), Chassis, WheelMesh.Object,
		FVector(Enduro.WheelbaseCm, 0.f, Enduro.FrontWheelRadiusCm), Enduro.FrontWheelScale);

	NitroFlame = MakePart(this, TEXT("NitroFlame"), Chassis, FlameMesh.Object, Enduro.ExhaustTip);
	BackfireFlame = MakePart(this, TEXT("BackfireFlame"), Chassis, FlameMesh.Object, Enduro.ExhaustTip, 0.6f);
	for (UStaticMeshComponent* Flame : { NitroFlame.Get(), BackfireFlame.Get() })
	{
		Flame->SetRelativeRotation(Enduro.ExhaustDirection);
		Flame->SetVisibility(false);
		Flame->SetCastShadow(false);
	}

	// Three-quarter view from behind and to the left: the player rides the left lane,
	// so the opponent stays in frame.
	ChaseArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseArm"));
	ChaseArm->SetupAttachment(Root);
	ChaseArm->SetRelativeLocation(FVector(BikeMiddleX, 0.f, 100.f));
	ChaseArm->SetRelativeRotation(FRotator(-12.f, 25.f, 0.f));
	ChaseArm->TargetArmLength = 560.f;
	ChaseArm->bDoCollisionTest = false;
	ChaseArm->bEnableCameraLag = true;
	ChaseArm->CameraLagSpeed = 12.f;

	ChaseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));
	ChaseCamera->SetupAttachment(ChaseArm, USpringArmComponent::SocketName);
	ChaseCamera->SetFieldOfView(80.f);
}

void AMFDragRider::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SetPaintColor(PaintColor);
}

void AMFDragRider::SetPaintColor(const FLinearColor& Color)
{
	PaintColor = Color;
	for (UStaticMeshComponent* Part : { Body.Get(), RiderMesh.Get(), FrontWheel.Get(), RearWheel.Get() })
	{
		MFRider::PaintSlots(Part, Color);
	}
	if (bRivalLivery)
	{
		MFRider::PaintRivalRider(RiderMesh);
	}
	// Moderate HDR: brighter values saturate to white and the blue/orange is lost.
	MFRider::PaintFlame(NitroFlame, FLinearColor(2.5f, 3.f, 5.f), FLinearColor(0.15f, 0.45f, 4.f));
	MFRider::PaintFlame(BackfireFlame, FLinearColor(4.f, 3.f, 0.8f), FLinearColor(3.5f, 0.9f, 0.08f));
	ApplyBodyPaint();
}

void AMFDragRider::SetRiderPaintColor(const FLinearColor& Color)
{
	if (!RiderMesh) { return; }
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Base) { return; }
	const TSet<FName> OutfitSlots = { TEXT("MF_Tee"), TEXT("MF_Jersey"), TEXT("GAR_Jacket"), TEXT("GAR_CrossSeat") };
	const TArray<FName> Slots = RiderMesh->GetMaterialSlotNames();
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (!OutfitSlots.Contains(Slots[Index])) { continue; }
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, RiderMesh);
		Mid->SetVectorParameterValue(TEXT("Color"), Color);
		Mid->SetScalarParameterValue(TEXT("Roughness"), 0.72f);
		RiderMesh->SetMaterial(Index, Mid);
	}
}

void AMFDragRider::SetRiderWardrobe(const FMFRiderWardrobe& Wardrobe)
{
	RiderWardrobe = Wardrobe;
	ApplyRiderWardrobe();
}

void AMFDragRider::ApplyRiderWardrobe()
{
	if (!RiderMesh || bRivalLivery) { return; }
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Base) { return; }
	const TArray<FName> Slots = RiderMesh->GetMaterialSlotNames();
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const FName Slot = Slots[Index];
		EMFRiderWardrobeItem Item = EMFRiderWardrobeItem::Count;
		if (Slot == TEXT("MF_Gloss") || Slot == TEXT("MF_Paint") || Slot == TEXT("GAR_BlackPaint")
			|| Slot == TEXT("GAR_CrossYellow")) { Item = EMFRiderWardrobeItem::Helmet; }
		else if (Slot == TEXT("MF_Tee") || Slot == TEXT("MF_Jersey") || Slot == TEXT("GAR_Jacket")
			|| Slot == TEXT("GAR_CrossSeat")) { Item = EMFRiderWardrobeItem::Jacket; }
		else if (Slot == TEXT("MF_Jeans") || Slot == TEXT("MF_Pants") || Slot == TEXT("GAR_Denim")
			|| Slot == TEXT("GAR_CrossBlack")) { Item = EMFRiderWardrobeItem::Pants; }
		else if (Slot == TEXT("MF_Boots") || Slot == TEXT("MF_BootsLeather") || Slot == TEXT("GAR_Rubber")
			|| Slot == TEXT("GAR_CrossWhite")) { Item = EMFRiderWardrobeItem::Boots; }
		if (Item == EMFRiderWardrobeItem::Count) { continue; }

		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, RiderMesh);
		Mid->SetVectorParameterValue(TEXT("Color"), UMFGarageSubsystem::RiderStyleColor(Item, RiderWardrobe.GetStyle(Item)));
		Mid->SetScalarParameterValue(TEXT("Roughness"), Item == EMFRiderWardrobeItem::Helmet ? 0.2f : 0.78f);
		RiderMesh->SetMaterial(Index, Mid);
	}
}

void AMFDragRider::SetBodyPaintColor(bool bEnabled, const FLinearColor& Color)
{
	bCustomBodyPaint = bEnabled;
	BodyPaintColor = Color;
	MFRider::PaintSlots(Body, PaintColor);
	ApplyBodyPaint();
}

void AMFDragRider::ApplyBodyPaint()
{
	if (!bCustomBodyPaint || !Body) return;
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Base) return;
	// Restrict paint to the actual fairing slots. Tyres, metal, lights, decals and rider stay intact.
	const TSet<FName> Paintable = { TEXT("MF_Paint"), TEXT("MF_Gloss"), TEXT("B38_Plastic"),
		TEXT("GAR_BlackPaint"), TEXT("GAR_Graphite"), TEXT("GAR_Blue"), TEXT("GAR_Orange"),
		TEXT("GAR_CrossYellow") };
	const TArray<FName> Slots = Body->GetMaterialSlotNames();
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (!Paintable.Contains(Slots[Index])) continue;
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Body);
		Mid->SetVectorParameterValue(TEXT("Color"), BodyPaintColor);
		Mid->SetScalarParameterValue(TEXT("Roughness"), 0.3f);
		Body->SetMaterial(Index, Mid);
	}
}

void AMFDragRider::SetRivalLivery(bool bRival)
{
	bRivalLivery = bRival;
	SetPaintColor(PaintColor);
}

void AMFDragRider::SetRiderVisible(bool bVisible)
{
	bRiderShown = bVisible;
	RefreshGarage38PilotVisibility();
}

void AMFDragRider::SetTrickPose(EMFRiderPose Pose)
{
	const uint8 PoseIndex = static_cast<uint8>(Pose);
	if (PoseIndex == CurrentPose)
	{
		return;
	}
	if (IsValid(Garage38MetaPilot) && Chassis && Body && Body->GetStaticMesh()
		&& MFGrenoblePilotMount::ApplyTrickPose(*Garage38MetaPilot, *Chassis, Body->GetStaticMesh()->GetFName(), Pose))
	{
		CurrentPose = PoseIndex;
		return; // Preserve the live pilot, equipment, face and LODs through the trick.
	}
	static const TCHAR* Names[] = { TEXT("Ride"), TEXT("SeatStand"), TEXT("KneeBar"), TEXT("Highchair"), TEXT("NoHands"),
		TEXT("NoFooter"), TEXT("Superman"), TEXT("HeelClicker"), TEXT("CanCan"), TEXT("NacNac"), TEXT("RockSolid") };
	UStaticMesh* Mesh = RideMesh;
	if (Pose != EMFRiderPose::Ride && PoseIndex < UE_ARRAY_COUNT(Names))
	{
		if (const TObjectPtr<UStaticMesh>* Cached = PoseMeshes.Find(PoseIndex))
		{
			Mesh = *Cached;
		}
		else
		{
			const FString Asset = FString::Printf(TEXT("%s_%s"), *PosePrefix, Names[PoseIndex]);
			Mesh = LoadObject<UStaticMesh>(nullptr,
				*FString::Printf(TEXT("/Game/MotorFighterz/Bike/Poses/%s.%s"), *Asset, *Asset), nullptr, LOAD_Quiet | LOAD_NoWarn);
			PoseMeshes.Add(PoseIndex, Mesh);
		}
	}
	if (!Mesh)
	{
		Mesh = RideMesh; // pose missing: keep riding normally rather than vanish
	}
	CurrentPose = PoseIndex;
	RefreshGarage38PilotVisibility();
	if (Mesh && RiderMesh->GetStaticMesh() != Mesh)
	{
		RiderMesh->SetStaticMesh(Mesh);
		MFRider::PaintSlots(RiderMesh, PaintColor);
		if (bRivalLivery)
		{
			MFRider::PaintRivalRider(RiderMesh);
		}
		else
		{
			ApplyRiderWardrobe();
		}
	}
}

void AMFDragRider::ApplyLook(const FMFBikeLook& Look)
{
	// Pooled actors may be given another dealer definition that shares these meshes.
	ClearBikeVisualIdentity();
	// Performance parts and paint reapply the same chassis. Keep its calibrated
	// pilot (and equipment) alive; a different or unavailable chassis still clears it.
	UStaticMesh* UpdatedBody = Look.BodyMesh.LoadSynchronous();
	if (!UpdatedBody || UpdatedBody != Body->GetStaticMesh())
	{
		ClearGarage38MetaPilot();
	}
	if (UpdatedBody) Body->SetStaticMesh(UpdatedBody);
	if (UStaticMesh* Mesh = Look.RearWheelMesh.LoadSynchronous())
	{
		RearWheel->SetStaticMesh(Mesh);
	}
	if (UStaticMesh* Mesh = Look.FrontWheelMesh.LoadSynchronous())
	{
		FrontWheel->SetStaticMesh(Mesh);
	}
	if (UStaticMesh* Mesh = Look.RiderMesh.LoadSynchronous())
	{
		RiderMesh->SetStaticMesh(Mesh);
	}
	// Trick poses follow the rider: the motocross rider has his own, everyone else borrows Djeff's.
	RideMesh = RiderMesh->GetStaticMesh();
	PosePrefix = RideMesh && RideMesh->GetName() == TEXT("SM_MF_Rider") ? TEXT("SM_MF_Rider") : TEXT("SM_MF_RiderDjeff");
	PoseMeshes.Reset();
	SetTrickPose(EMFRiderPose::Ride);
	RearRadiusCm = Look.RearWheelRadiusCm;
	FrontRadiusCm = Look.FrontWheelRadiusCm;
	RearWheel->SetRelativeLocation(FVector(0.f, 0.f, RearRadiusCm));
	FrontWheel->SetRelativeLocation(FVector(Look.WheelbaseCm, 0.f, FrontRadiusCm));
	FrontWheel->SetRelativeScale3D(FVector(Look.FrontWheelScale));
	BaseRiderOffset = Look.RiderOffset;
	RiderMesh->SetRelativeLocationAndRotation(BaseRiderOffset, FRotator::ZeroRotator);

	ExhaustDirection = Look.ExhaustDirection;
	for (UStaticMeshComponent* Flame : { NitroFlame.Get(), BackfireFlame.Get() })
	{
		Flame->SetRelativeLocationAndRotation(Look.ExhaustTip, ExhaustDirection);
	}
	SetPaintColor(PaintColor); // new meshes, new material slots
	ApplyRiderWardrobe();
	RefreshGarage38PilotVisibility();
}

void AMFDragRider::ApplyFreeRideState(float SpeedMps, float LeanDeg, bool bNitro, bool bShifting, float DeltaS,
	float StoppieDeg, bool bRearLocked, float ManualWheelieDeg, float RiderPitch, float RiderLean)
{
	WheelSpinRad = FMath::Fmod(WheelSpinRad + SpeedMps * DeltaS * 100.f / RearRadiusCm, UE_TWO_PI);
	if (!bRearLocked) { RearWheel->SetRelativeRotation(FQuat(FVector::YAxisVector, WheelSpinRad)); }
	FrontWheel->SetRelativeRotation(FQuat(FVector::YAxisVector, WheelSpinRad * RearRadiusCm / FrontRadiusCm));

	WheelieDeg = FMath::Clamp(ManualWheelieDeg, 0.f, 46.f);
	// The chassis pivots on the rear contact patch, which sits on the line through both tyre
	// contacts: rolling around X there leans the bike without lifting the wheels off the road.
	const FRotator Pose(StoppieDeg > 0.1f ? -StoppieDeg : WheelieDeg, 0.f, LeanDeg);
	Chassis->SetRelativeRotation(Pose);
	// For a stoppie pivot on the FRONT contact patch; the rear wheel rises, the front stays grounded.
	const FVector FrontContact(FrontWheel->GetRelativeLocation().X, 0.f, 0.f);
	Chassis->SetRelativeLocation(StoppieDeg > 0.1f ? FrontContact - Pose.RotateVector(FrontContact) : FVector::ZeroVector);
	RiderPitch = FMath::Clamp(RiderPitch, -1.f, 1.f);
	RiderLean = FMath::Clamp(RiderLean, -1.f, 1.f);
	// The puppet is a static mesh: translate and tilt the rider as a whole around the seat.
	RiderMesh->SetRelativeLocationAndRotation(BaseRiderOffset + FVector(RiderPitch * 12.f, RiderLean * 17.f, 0.f),
		FRotator(-RiderPitch * 10.f, RiderLean * 5.f, RiderLean * 15.f));

	MFRider::Flicker(NitroFlame, bNitro, 2.f, 1.6f, ExhaustDirection);
	MFRider::Flicker(BackfireFlame, bShifting && !bNitro, 1.f, 1.2f, ExhaustDirection);
}

void AMFDragRider::ApplyRaceState(const FVector& LaneStart, const FVector& Forward, const FMFRiderPose& Pose, float DeltaS)
{
	const float DistanceM = Pose.DistanceM;
	SetActorLocationAndRotation(LaneStart + Forward * DistanceM * 100.f, Forward.Rotation());

	// Roll the wheels by the distance covered (a new race resets the distance: no spin then).
	const float DeltaM = DistanceM - LastDistanceM;
	LastDistanceM = DistanceM;
	if (DeltaM > 0.f)
	{
		WheelSpinRad = FMath::Fmod(WheelSpinRad + DeltaM * 100.f / RearRadiusCm, UE_TWO_PI);
	}
	// Rolling towards +X moves the top of the wheel forward: FQuat about +Y by a positive angle
	// takes +Z towards +X (unlike FRotator pitch, whose sign is the other way round).
	RearWheel->SetRelativeRotation(FQuat(FVector::YAxisVector, WheelSpinRad));
	FrontWheel->SetRelativeRotation(FQuat(FVector::YAxisVector, WheelSpinRad * RearRadiusCm / FrontRadiusCm));

	// The launch wheelie is held for a moment, then the front comes down while the next reason
	// to lift (nitro, too much thrust) takes over if any.
	LaunchWheelieS = Pose.bLaunchWheelie ? LaunchWheelieS + DeltaS : 0.f;
	float TargetDeg = 0.f;
	if (Pose.bLaunchWheelie && LaunchWheelieS < MFRider::LaunchWheelieHoldS)
	{
		TargetDeg = LaunchWheelieDeg;
	}
	if (Pose.bNitro)
	{
		TargetDeg = FMath::Max(TargetDeg, NitroWheelieDeg + 2.f * FMath::Sin(LastDistanceM * 0.8f));
	}
	if (Pose.bPowerWheelie)
	{
		TargetDeg = FMath::Max(TargetDeg, MaxWheelieDeg);
	}
	// Lift quickly, come down a bit slower so the front wheel "lands".
	WheelieDeg = FMath::FInterpTo(WheelieDeg, TargetDeg, DeltaS, TargetDeg > WheelieDeg ? 6.f : 3.5f);
	Chassis->SetRelativeRotation(FRotator(WheelieDeg, 0.f, 0.f));
	Chassis->SetRelativeLocation(FVector::ZeroVector);
	RiderMesh->SetRelativeLocationAndRotation(BaseRiderOffset, FRotator::ZeroRotator);

	MFRider::Flicker(NitroFlame, Pose.bNitro, 2.f, 1.6f, ExhaustDirection);
	MFRider::Flicker(BackfireFlame, Pose.bShifting && !Pose.bNitro, 1.f, 1.2f, ExhaustDirection);
}
