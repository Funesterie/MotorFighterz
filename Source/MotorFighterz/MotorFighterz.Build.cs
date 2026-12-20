// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class MotorFighterz : ModuleRules
{
	public MotorFighterz(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"ChaosVehicles",
			"PhysicsCore",
			"UMG",
			"Slate",
			"ProceduralMeshComponent"
		});

		PublicIncludePaths.AddRange(new string[] {
			"MotorFighterz",
			"MotorFighterz/SportsCar",
			"MotorFighterz/OffroadCar",
			"MotorFighterz/Variant_OffRoad",
			"MotorFighterz/Variant_TimeTrial",
			"MotorFighterz/Variant_TimeTrial/UI",
			"MotorFighterz/Drag",
			"MotorFighterz/OpenWorld"
		});

		// Frame timings (game, render, RHI threads and GPU) for the Grenoble capture runs.
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore", "RHI" });

		// Grenoble's real places (dealers, petrol stations, taxi stops): Content/NossenData/Grenoble/grenoble_lieux.json.
		PrivateDependencyModuleNames.Add("Json");

		// The police siren is a procedural sound wave (UMFSirenWave): sound waves need the audio proxy factory.
		PrivateDependencyModuleNames.Add("AudioExtensions");

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
