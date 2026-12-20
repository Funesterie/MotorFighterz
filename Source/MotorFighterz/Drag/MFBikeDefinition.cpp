// MotorFighterz — a buyable bike: base stats plus its upgrade tracks.

#include "MFBikeDefinition.h"

#include "MFDragSimulator.h"

#define LOCTEXT_NAMESPACE "MFBikeDefinition"

FMFBikeStats UMFBikeDefinition::ComputeStats(const FMFBikeLoadout& Loadout) const
{
	FMFBikeStats Stats = BaseStats;
	for (const FMFPartTrack& Track : PartTracks)
	{
		const int32 Level = FMath::Clamp(Loadout.GetLevel(Track.Category), 0, Track.Stages.Num());
		const float Factor = RarityStatFactor(Loadout.GetRarity(Track.Category));
		for (int32 StageIndex = 0; StageIndex < Level; ++StageIndex)
		{
			Track.Stages[StageIndex].Modifier.Scaled(Factor).ApplyTo(Stats);
		}
	}
	FitBestChainKit(Stats);
	return Stats;
}

void UMFBikeDefinition::FitBestChainKit(FMFBikeStats& Stats)
{
	// Like a mechanic choosing the chain kit: among the sprockets the gearbox upgrades unlock, fit the
	// one with the best quarter mile for this engine. A longer kit only goes on once the engine can
	// pull it, so gearbox upgrades raise top speed without ever costing acceleration.
	const int32 BaseFront = Stats.FrontSprocket;
	TArray<int32, TInlineAllocator<2>> Rears = { Stats.RearSprocket };
	if (Stats.ShortestRearSprocket < Stats.RearSprocket)
	{
		Rears.Add(Stats.ShortestRearSprocket);
	}
	if (Stats.LongestFrontSprocket <= BaseFront && Rears.Num() == 1)
	{
		Stats.UpdateFinalDrive();
		return;
	}

	constexpr float QuarterMileM = 402.336f;
	float BestTime = TNumericLimits<float>::Max();
	int32 BestFront = BaseFront;
	int32 BestRear = Stats.RearSprocket;
	for (int32 Front = BaseFront; Front <= Stats.LongestFrontSprocket; ++Front)
	{
		for (int32 Rear : Rears)
		{
			FMFBikeStats Trial = Stats;
			Trial.FrontSprocket = Front;
			Trial.RearSprocket = Rear;
			Trial.UpdateFinalDrive();
			FMFDragSimulator Probe;
			Probe.Reset(Trial, QuarterMileM);
			const float Time = FMFDragSimulator::SimulateRun(Trial, QuarterMileM, Probe.GetOptimalLaunchRpmFraction(),
				0.96f, Trial.HasNitro());
			if (Time > 0.f && Time < BestTime)
			{
				BestTime = Time;
				BestFront = Front;
				BestRear = Rear;
			}
		}
	}
	Stats.FrontSprocket = BestFront;
	Stats.RearSprocket = BestRear;
	Stats.UpdateFinalDrive();
}

int32 UMFBikeDefinition::GetMaxLevel(EMFPartCategory Category) const
{
	const FMFPartTrack* Track = FindTrack(Category);
	return Track ? Track->Stages.Num() : 0;
}

int32 UMFBikeDefinition::GetNextUpgradeCost(EMFPartCategory Category, int32 CurrentLevel) const
{
	const FMFPartTrack* Track = FindTrack(Category);
	if (!Track || !Track->Stages.IsValidIndex(CurrentLevel))
	{
		return -1;
	}
	return Track->Stages[CurrentLevel].Cost;
}

const FMFPartTrack* UMFBikeDefinition::FindTrack(EMFPartCategory Category) const
{
	return PartTracks.FindByPredicate([Category](const FMFPartTrack& Track) { return Track.Category == Category; });
}

void UMFBikeDefinition::FillDefaultPartTracks()
{
	Modify();
	PartTracks = MakeDefaultPartTracks();
}

TArray<FMFPartTrack> UMFBikeDefinition::MakeDefaultPartTracks()
{
	constexpr int32 StageCount = 5;
	TArray<FMFPartTrack> Tracks;

	for (EMFPartCategory Category : TEnumRange<EMFPartCategory>())
	{
		FMFPartTrack& Track = Tracks.AddDefaulted_GetRef();
		Track.Category = Category;

		for (int32 Stage = 1; Stage <= StageCount; ++Stage)
		{
			FMFPartStage& Part = Track.Stages.AddDefaulted_GetRef();
			Part.DisplayName = FText::FromString(FString::Printf(TEXT("Lv%d"), Stage));
			Part.Cost = StageCost(Stage);

			// One clear job per family (Djeff's brief, 26/09):
			FMFStatModifier& Mod = Part.Modifier;
			switch (Category)
			{
			case EMFPartCategory::Engine:
				// All-round: torque everywhere.
				Mod.TorqueMultiplier = 1.08f;
				break;
			case EMFPartCategory::Exhaust:
				// Linear gain: the same extra torque across the whole rev range, and more revs
				// (12000 stock, 14000 rpm at stage 5 like Djeff's real bike).
				Mod.TorqueMultiplier = 1.05f;
				Mod.RedlineRpmDelta = 400.f;
				break;
			case EMFPartCategory::Intake:
				// Acceleration: extra torque low in the rev range (off the line and after each shift).
				Mod.LowEndTorqueDelta = 0.10f;
				break;
			case EMFPartCategory::Nitrous:
				// Acceleration and top speed: more torque, and the limiter moves up while it burns.
				// First stage installs the kit, later ones make it stronger and longer.
				Mod.NitroBoostDelta = Stage == 1 ? 0.15f : 0.05f;
				Mod.NitroDurationDeltaS = Stage == 1 ? 2.f : 0.4f;
				Mod.NitroOverRevDelta = Stage == 1 ? 0.06f : 0.02f;
				break;
			case EMFPartCategory::Chassis:
				// Lighter bike: accelerates harder, but less weight on the rear tyre means a little less grip.
				Mod.MassDeltaKg = -3.5f;
				Mod.GripDelta = -0.012f;
				Mod.DragCdAMultiplier = 0.985f;
				break;
			case EMFPartCategory::Tires:
				// Speed off the line: better bite while the clutch engages, and more grip.
				Mod.LaunchBoostDelta = 0.05f;
				Mod.GripDelta = 0.06f;
				break;
			case EMFPartCategory::Gearbox:
				// Top speed through the chain kit (the AM6 box stays 6-speed): stages 1-3 unlock front
				// sprockets 13, 14, 15; stage 4 a 50-tooth rear; FitBestChainKit picks what pays off.
				// Every stage also shifts quicker; the later ones cut drivetrain losses.
				Mod.FrontSprocketUnlock = Stage <= 3 ? 1 : 0;
				Mod.RearSprocketUnlock = Stage == 4 ? 3 : 0;
				Mod.ShiftTimeMultiplier = Stage == 5 ? 0.85f : 0.9f;
				Mod.DrivetrainEfficiencyDelta = Stage >= 2 ? 0.01f : 0.f;
				break;
			default:
				break;
			}
		}
	}
	return Tracks;
}

FPrimaryAssetId UMFBikeDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("MFBike"), BikeId.IsNone() ? GetFName() : BikeId);
}

namespace MFRarity
{
	int32 Index(EMFPartRarity Rarity)
	{
		return FMath::Clamp(static_cast<int32>(Rarity), 0, static_cast<int32>(EMFPartRarity::Count) - 1);
	}
}

FString UMFBikeDefinition::RarityName(EMFPartRarity Rarity)
{
	static const TCHAR* Names[] = { TEXT("Commun"), TEXT("Peu commun"), TEXT("Rare"), TEXT("Épique"), TEXT("Légendaire") };
	return Names[MFRarity::Index(Rarity)];
}

FString UMFBikeDefinition::RarityTitle(EMFPartRarity Rarity)
{
	static const TCHAR* Titles[] = { TEXT("PIÈCE COMMUNE"), TEXT("PIÈCE PEU COMMUNE"), TEXT("PIÈCE RARE"),
		TEXT("PIÈCE ÉPIQUE"), TEXT("PIÈCE LÉGENDAIRE") };
	return Titles[MFRarity::Index(Rarity)];
}

FString UMFBikeDefinition::PartName(EMFPartCategory Category)
{
	static const TCHAR* Names[] = { TEXT("Moteur"), TEXT("Échappement"), TEXT("Admission"), TEXT("Nitro"),
		TEXT("Châssis"), TEXT("Pneus"), TEXT("Transmission") };
	const int32 Index = static_cast<int32>(Category);
	return Index >= 0 && Index < UE_ARRAY_COUNT(Names) ? Names[Index] : TEXT("");
}

FLinearColor UMFBikeDefinition::RarityColor(EMFPartRarity Rarity)
{
	// White, green, blue, purple, gold: the usual loot colours.
	static const FLinearColor Colors[] = { FLinearColor(0.9f, 0.9f, 0.92f), FLinearColor(0.25f, 0.9f, 0.4f),
		FLinearColor(0.15f, 0.55f, 1.f), FLinearColor(0.78f, 0.3f, 1.f), FLinearColor(1.f, 0.65f, 0.1f) };
	return Colors[MFRarity::Index(Rarity)];
}

float UMFBikeDefinition::RarityStatFactor(EMFPartRarity Rarity)
{
	// Lv3 epic (3 x 1.4 = 4.2) edges out Lv4 common (4); Lv5 legendary gives 1.6x what Lv5 common does.
	static const float Factors[] = { 1.f, 1.12f, 1.25f, 1.4f, 1.6f };
	return Factors[MFRarity::Index(Rarity)];
}

float UMFBikeDefinition::RarityPriceFactor(EMFPartRarity Rarity)
{
	static const float Factors[] = { 1.f, 1.4f, 1.9f, 2.7f, 3.8f };
	return Factors[MFRarity::Index(Rarity)];
}

int32 UMFBikeDefinition::StageCost(int32 Stage)
{
	// Stage 1 is one early win, stage 5 a late-ladder purchase.
	return FMath::RoundToInt(250.f * FMath::Pow(1.8f, FMath::Max(Stage, 1) - 1) / 10.f) * 10;
}

int32 UMFBikeDefinition::PartPrice(int32 Level, EMFPartRarity Rarity)
{
	int32 Stages = 0;
	for (int32 Stage = 1; Stage <= FMath::Clamp(Level, 0, MaxPartLevel); ++Stage)
	{
		Stages += StageCost(Stage);
	}
	return FMath::RoundToInt(Stages * RarityPriceFactor(Rarity) / 10.f) * 10;
}

float UMFBikeDefinition::PartPower(int32 Level, EMFPartRarity Rarity)
{
	return FMath::Max(Level, 0) * RarityStatFactor(Rarity);
}

FString UMFBikeDefinition::PartGradeText(int32 Level, EMFPartRarity Rarity)
{
	return Level <= 0 ? FString(TEXT("Série")) : FString::Printf(TEXT("Lv%d · %s"), Level, *RarityName(Rarity));
}

FLinearColor UMFBikeDefinition::PartGradeColor(int32 Level, EMFPartRarity Rarity)
{
	return Level <= 0 ? FLinearColor(0.55f, 0.6f, 0.65f) : RarityColor(Rarity);
}

#undef LOCTEXT_NAMESPACE
