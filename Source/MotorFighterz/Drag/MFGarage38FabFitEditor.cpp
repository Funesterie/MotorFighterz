// A local editor utility for the Fab-dressed pilots. Never touches the original riding clips.
#if WITH_EDITOR
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace MFRebindFabFits
{
	const TCHAR* Previous = TEXT("/Game/MotorFighterz/Art/PilotesAssembles");
	const TCHAR* Dressed = TEXT("/Game/MotorFighterz/Art/PilotesEquipeFab");

	bool SameArmature(const FReferenceSkeleton& Old, const FReferenceSkeleton& New)
	{
		if (Old.GetRawBoneNum() != New.GetRawBoneNum()) return false;
		for (int32 I = 0; I < Old.GetRawBoneNum(); ++I)
		{
			if (Old.GetRawRefBoneInfo()[I].Name != New.GetRawRefBoneInfo()[I].Name
				|| Old.GetRawParentIndex(I) != New.GetRawParentIndex(I)
				|| !Old.GetRawRefBonePose()[I].Equals(New.GetRawRefBonePose()[I], 0.01))
			{
				UE_LOG(LogTemp, Warning, TEXT("Garage38 wardrobe: reference changed at bone %s (index %d)"),
					*Old.GetRawRefBoneInfo()[I].Name.ToString(), I);
				return false;
			}
		}
		return true;
	}

	bool Rebind(const TCHAR* Folder, const TCHAR* Model, const TCHAR* Clip)
	{
		const FString RelativeClip = FString::Printf(TEXT("MotoPoses/%s/%s"), Folder, Clip);
		const FString SourceName = FString::Printf(TEXT("%s/%s.%s"), Previous, *RelativeClip, Clip);
		// Optimized MetaHuman assemblies use this body stem for both wardrobe variants.
		const FString Body = FString::Printf(TEXT("SKM_%s_BodyMesh"), Model);
		const auto BodyPath = [Model, &Body](const TCHAR* Root)
		{
			return FString::Printf(TEXT("%s/%s/Body/%s.%s"), Root, Model, *Body, *Body);
		};
		UAnimSequence* Source = LoadObject<UAnimSequence>(nullptr, *SourceName);
		USkeletalMesh* OldBody = LoadObject<USkeletalMesh>(nullptr, *BodyPath(Previous));
		USkeletalMesh* NewBody = LoadObject<USkeletalMesh>(nullptr, *BodyPath(Dressed));
		if (!Source || !OldBody || !NewBody || !OldBody->GetSkeleton() || !NewBody->GetSkeleton()
			|| Source->GetSkeleton() != OldBody->GetSkeleton() || Source->IsValidAdditive()
			|| !SameArmature(OldBody->GetRefSkeleton(), NewBody->GetRefSkeleton())
			|| !SameArmature(OldBody->GetSkeleton()->GetReferenceSkeleton(), NewBody->GetSkeleton()->GetReferenceSkeleton()))
		{
			UE_LOG(LogTemp, Error, TEXT("Garage38 wardrobe: safe fit copy refused for %s"), Model);
			return false;
		}

		const FString LongPackage = FString::Printf(TEXT("%s/%s"), Dressed, *RelativeClip);
		const FString File = FPackageName::LongPackageNameToFilename(LongPackage, FPackageName::GetAssetPackageExtension());
		if (FPaths::FileExists(File))
		{
			UAnimSequence* Existing = LoadObject<UAnimSequence>(nullptr, *(LongPackage + TEXT(".") + Clip));
			return Existing && Existing->GetSkeleton() == NewBody->GetSkeleton()
				&& FMath::IsNearlyEqual(Existing->GetPlayLength(), Source->GetPlayLength());
		}
		UPackage* Package = CreatePackage(*LongPackage);
		UAnimSequence* Copy = DuplicateObject<UAnimSequence>(Source, Package, FName(Clip));
		if (!Copy) return false;
		Copy->SetFlags(RF_Public | RF_Standalone);
		if (Copy->GetSkeleton() != NewBody->GetSkeleton() && !Copy->ReplaceSkeleton(NewBody->GetSkeleton(), false))
		{
			UE_LOG(LogTemp, Error, TEXT("Garage38 wardrobe: animation remapping failed for %s"), Model);
			return false;
		}
		Copy->SetPreviewMesh(NewBody);
		if (Copy->GetSkeleton() != NewBody->GetSkeleton() || !FMath::IsNearlyEqual(Copy->GetPlayLength(), Source->GetPlayLength()))
			return false;
		if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true)) return false;
		FSavePackageArgs Save;
		Save.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Copy, *File, Save);
		UE_LOG(LogTemp, Display, TEXT("Garage38 wardrobe: %s %s"), Model, bSaved ? TEXT("fit saved") : TEXT("fit not saved"));
		return bSaved;
	}

	void Run()
	{
		const bool bVivy = Rebind(TEXT("Vivy"), TEXT("MH_Vivy_Garage38"), TEXT("AS_Vivy_Stunt38_Fit"));
		const bool bDjeff = Rebind(TEXT("DjeffRei"), TEXT("MH_DjeffRei_Garage38"), TEXT("AS_DjeffRei_Beta38_Fit"));
		UE_LOG(LogTemp, Display, TEXT("Garage38 wardrobe fit copy: %s | Vivy=%d Djeff=%d"),
			bVivy && bDjeff ? TEXT("PASS") : TEXT("FAIL"), bVivy, bDjeff);
	}

	FAutoConsoleCommand RebindCommand(TEXT("Nossen.RebindFabRidingFits"),
		TEXT("Create verified, local riding-animation copies for the two Fab wardrobes."),
		FConsoleCommandDelegate::CreateStatic(&Run));
}
#endif
