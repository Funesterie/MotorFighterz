// Runtime-only fitted riding gear for the two calibrated Garage 38 pilots.
// All transforms follow the body sockets; neither the body mesh nor its pose is edited.
#pragma once

#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RotationMatrix.h"

namespace Garage38RidingGear
{
	inline FName SideName(const TCHAR* Base, const TCHAR* Side)
	{
		return FName(*(FString(Base) + Side));
	}

	struct FFitter
	{
		AActor* Pilot;
		USkinnedMeshComponent* Body;
		UStaticMesh* Sphere;
		UStaticMesh* Cube;
		UStaticMesh* Cylinder;
		UMaterialInterface* Leather;
		UMaterialInterface* Rubber;
		UMaterialInterface* Armor;
		UMaterialInterface* Accent;

		FVector At(FName Bone) const
		{
			return Body->GetSocketLocation(Bone);
		}

		void Part(FName Bone, UStaticMesh* Mesh, UMaterialInterface* Surface, const FVector& Position,
			const FQuat& Rotation, const FVector& Dimensions) const
		{
			UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Pilot);
			Pilot->AddInstanceComponent(Component);
			Component->ComponentTags.Add(FName(TEXT("Garage38RidingGear")));
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetStaticMesh(Mesh);
			Component->SetMaterial(0, Surface);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->SetGenerateOverlapEvents(false);
			Component->SetCanEverAffectNavigation(false);
			Component->SetCastShadow(false);
			Component->SetReceivesDecals(false);
			Component->SetLightingChannels(true, true, false);
			Component->SetupAttachment(Body, Bone);
			// Store a transform relative to the live calibrated socket, so the
			// component follows the bone even if its parent actor banks or moves.
			const FTransform World(Rotation, Position, Dimensions * 0.01);
			Component->SetRelativeTransform(World.GetRelativeTransform(Body->GetSocketTransform(Bone)));
			Component->RegisterComponent();
		}

		void Boot(const TCHAR* Side, double Size) const
		{
			const FName Foot = SideName(TEXT("foot"), Side);
			const FVector Ankle = At(Foot);
			const FVector Ball = At(SideName(TEXT("ball"), Side));
			const FVector Shin = (At(SideName(TEXT("calf"), Side)) - Ankle).GetSafeNormal();
			const FVector Arch = (Ball - Ankle).GetSafeNormal();
			const FQuat Shoe = FRotationMatrix::MakeFromXZ(Arch, Shin).ToQuat();
			const FVector Up = Shoe.GetUpVector();
			const FVector Along = Shoe.GetForwardVector();
			const FVector Out = Shoe.GetRightVector() * (FCString::Strcmp(Side, TEXT("_l")) == 0 ? -1. : 1.);
			const double Length = FVector::Dist(Ball, Ankle);
			const FVector Mid = Ankle + Along * ((Length - 1.0) * 0.53) + Up * (0.25 * Size);
			// Broad low rubber sole, padded leather vamp and a formed toe cup.
			Part(Foot, Sphere, Leather, Mid, Shoe, FVector(Length + 14.0 * Size, 13.9 * Size, 15.7 * Size));
			Part(Foot, Cube, Rubber, Mid - Up * (7.4 * Size), Shoe,
				FVector(Length + 12.0 * Size, 9.0 * Size, 2.45 * Size));
			// The ball bone is behind the skin toes, not the end of the shoe.
			// Extend the toe-box below and past it, with a matching outsole.
			const FVector Toe = Ball + Along * (4.5 * Size) + Up * (1.4 * Size);
			Part(Foot, Sphere, Leather, Toe, Shoe, FVector(18.5, 16.8, 15.8) * Size);
			Part(Foot, Sphere, Rubber, Toe - Up * (9.5 * Size), Shoe, FVector(17.5, 15.2, 4.3) * Size);
			Part(Foot, Sphere, Armor, Toe + Along * (3.f * Size) + Up * (1.7 * Size), Shoe,
				FVector(9.1, 11.6, 8.0) * Size);
			Part(Foot, Sphere, Leather, Ankle - Along * (2.5 * Size) - Up * (1.0 * Size), Shoe,
				FVector(9.3, 10.8, 12.4) * Size);

			// Separate boot shaft and cuff, with a reinforced ankle and restrained
			// color tab. Fasten the shaft at the calf so it follows the rider's shin.
			const FName Calf = SideName(TEXT("calf"), Side);
			const FQuat Upper = FRotationMatrix::MakeFromZX(Shin, Along).ToQuat();
			Part(Calf, Cylinder, Leather, Ankle + Shin * (6.2 * Size), Upper, FVector(12.4, 12.4, 17.5) * Size);
			Part(Calf, Cylinder, Rubber, Ankle + Shin * (13.7 * Size), Upper, FVector(12.9, 12.9, 2.4) * Size);
			Part(Foot, Sphere, Armor, Ankle + Out * (4.55 * Size) + Up * (1.9 * Size), Upper,
				FVector(6.7, 3.2, 9.8) * Size);
			Part(Calf, Cube, Accent, Ankle + Shin * (10.5 * Size) + Along * (6.14 * Size), Upper,
				FVector(0.52, 4.5, 1.55) * Size);
		}

		void Glove(const TCHAR* Side, double Size) const
		{
			const FName Hand = SideName(TEXT("hand"), Side);
			const FVector Wrist = At(Hand);
			const FVector Index = At(SideName(TEXT("index_01"), Side));
			const FVector Pinky = At(SideName(TEXT("pinky_01"), Side));
			const FVector Middle = At(SideName(TEXT("middle_01"), Side));
			const FVector Across = (Pinky - Index).GetSafeNormal();
			const FVector Forward = (Middle - Wrist).GetSafeNormal();
			FVector Top = FVector::CrossProduct(Forward, Across).GetSafeNormal();
			// In the calibrated riding pose the exposed back points up rather
			// than toward the grips. This also mirrors the right-hand shell.
			if (FVector::DotProduct(Top, FVector::UpVector) < 0.) Top *= -1.;
			const FQuat Palm = FRotationMatrix::MakeFromXZ(Forward, Top).ToQuat();
			const FVector Mid = FMath::Lerp(Wrist, (Index + Pinky + Middle) / 3., 0.53);
			const double Width = FVector::Dist(Pinky, Index);
			const double Length = FVector::Dist(Wrist, Middle);

			Part(Hand, Sphere, Leather, Mid, Palm, FVector(Length + 5.3 * Size, Width + 4.25 * Size, 5.1 * Size));
			Part(Hand, Sphere, Rubber, Wrist - Forward * (1.25 * Size), Palm, FVector(6.0, 7.8, 6.1) * Size);
			Part(Hand, Sphere, Armor, Mid + Forward * (1.2 * Size) + Top * (2.15 * Size), Palm,
				FVector(6.3 * Size, Width + 0.9 * Size, 2.15 * Size));
			Part(Hand, Cube, Accent, Wrist - Forward * (1.15 * Size) + Top * (2.88 * Size), Palm,
				FVector(1.0, 4.0, 0.56) * Size);

			const TCHAR* Digits[] = { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
			for (int32 Digit = 0; Digit < UE_ARRAY_COUNT(Digits); ++Digit)
			{
				FName Joints[3];
				FVector Centers[3];
				for (int32 Segment = 0; Segment < 3; ++Segment)
				{
					Joints[Segment] = FName(*FString::Printf(TEXT("%s_0%d%s"), Digits[Digit], Segment + 1, Side));
					Centers[Segment] = At(Joints[Segment]);
				}
				for (int32 Segment = 0; Segment < 3; ++Segment)
				{
					const FVector Start = Centers[Segment];
					const FVector End = Segment < 2 ? Centers[Segment + 1]
						: Start + (Start - Centers[Segment - 1]).GetSafeNormal() * (2.2 * Size);
					const FVector Delta = End - Start;
					const double WidthCm = (Digit == 0 ? 3.55 : Digit == 4 ? 2.92 : 3.25) * Size;
					const FQuat Cover = FRotationMatrix::MakeFromX(Delta).ToQuat();
					Part(Joints[Segment], Sphere, Leather, (Start + End) * 0.5, Cover,
						FVector(Delta.Size() + 2.3 * Size, WidthCm, WidthCm));
				}
			}
		}
	};

	inline bool Install(AActor* Pilot, USkinnedMeshComponent* Body, bool bVivy, bool bInstallBoots)
	{
		const TCHAR* Sides[] = { TEXT("_l"), TEXT("_r") };
		const TCHAR* Main[] = { TEXT("foot"), TEXT("ball"), TEXT("calf"), TEXT("hand") };
		const TCHAR* Digits[] = { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
		// Fail together and before creating anything; do not show a barefoot
		// or partly dressed replacement after a skeleton layout changes.
		for (const TCHAR* Side : Sides)
		{
			for (const TCHAR* Name : Main)
			{
				if (Body->GetBoneIndex(SideName(Name, Side)) == INDEX_NONE) return false;
			}
			for (const TCHAR* Name : Digits)
			{
				for (int32 Joint = 1; Joint <= 3; ++Joint)
				{
					if (Body->GetBoneIndex(FName(*FString::Printf(TEXT("%s_0%d%s"), Name, Joint, Side))) == INDEX_NONE)
						return false;
				}
			}
		}

		UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!Sphere || !Cube || !Cylinder || !Base) return false;

		const auto Finish = [&](const FLinearColor& Color, float Roughness)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Pilot);
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
			return Material;
		};
		const FFitter Fitter{
			Pilot, Body, Sphere, Cube, Cylinder,
			Finish(FLinearColor(0.037f, 0.033f, 0.042f), 0.62f),
			Finish(FLinearColor(0.018f, 0.018f, 0.022f), 0.85f),
			Finish(FLinearColor(0.075f, 0.077f, 0.089f), 0.43f),
			Finish(bVivy ? FLinearColor(0.21f, 0.026f, 0.115f) : FLinearColor(0.235f, 0.125f, 0.050f), 0.46f)
		};
		for (const TCHAR* Side : Sides)
		{
			if (bInstallBoots) Fitter.Boot(Side, bVivy ? 0.91 : 1.0);
			Fitter.Glove(Side, bVivy ? 0.92 : 1.0);
		}
		return true;
	}
}
