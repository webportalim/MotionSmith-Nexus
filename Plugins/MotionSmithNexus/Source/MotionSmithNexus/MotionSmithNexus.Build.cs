using UnrealBuildTool;

public class MotionSmithNexus : ModuleRules
{
    public MotionSmithNexus(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        if (Target.Platform == UnrealTargetPlatform.Win64) PublicSystemLibraries.Add("bcrypt.lib");
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "UnrealEd", "Slate", "SlateCore", "ImageCore",
            "ToolMenus", "HTTP", "Json", "Projects", "ApplicationCore", "InputCore",
            "AssetRegistry", "LevelSequence", "MovieScene", "MovieSceneTracks", "ContentBrowser", "ContentBrowserData", "LevelSequenceEditor", "Sequencer",
            "AssetTools", "CinematicCamera", "BlueprintGraph", "Kismet", "KismetCompiler", "MovieSceneTools", "EditorSubsystem", "DeveloperSettings", "Niagara"
        });
    }
}
