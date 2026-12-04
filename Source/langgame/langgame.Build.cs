// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class langgame : ModuleRules
{
	public langgame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" });

		// Engine modules this game module uses, and why:
		//   UMG, Slate, SlateCore       - widgets: dialogue panel, language picker, word buttons
		//   HTTP, Json, JsonUtilities   - talking to the game API (LangApiSubsystem)
		//   DeveloperSettings           - Project Settings > Language Game (LangGameSettings)
		//   AIModule, NavigationSystem  - AI controller + navmesh pathfinding for wandering NPCs
		PrivateDependencyModuleNames.AddRange(new string[] {
			"UMG", "Slate", "SlateCore",
			"HTTP", "Json", "JsonUtilities", "DeveloperSettings",
			"AIModule", "NavigationSystem"
		});

		// UI font (Nunito, SIL Open Font License): loaded from these .ttf files at runtime by LangUI::Font
		// (LangUIStyle.cpp), so they must be copied into packaged builds as loose files.
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/Fonts/*.ttf");
		RuntimeDependencies.Add("$(ProjectDir)/Content/UI/Fonts/OFL.txt");

		
	}
}
