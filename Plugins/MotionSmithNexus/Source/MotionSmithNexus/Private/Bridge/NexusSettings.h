#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "NexusSettings.generated.h"

/**
 * Project Settings for MotionSmith Nexus.
 * Configures local Python loopback bridge, safety boundaries, prompt budgets, and workflow permissions.
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="MotionSmith Nexus"))
class UNexusSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
    virtual FName GetSectionName() const override { return TEXT("MotionSmith Nexus"); }

#if WITH_EDITOR
    virtual FText GetSectionText() const override 
    { 
        return NSLOCTEXT("NexusSettings", "NexusSettingsSection", "MotionSmith Nexus"); 
    }

    virtual FText GetSectionDescription() const override 
    { 
        return NSLOCTEXT("NexusSettings", "NexusSettingsDescription", 
            "Configure local loopback bridge, safety boundaries, prompt budgets, and workflow permissions for MotionSmith Nexus.\n\n"
            "Developed by Sertan Koc (MotionSmith)\n"
            "Website & Documentation: https://www.motionsmithai.com/p/motionsmith-nexus.html"); 
    }
#endif

    // --- Safety & Permissions ---

    /** Content paths where AI agents are permitted to create, modify, or save assets (e.g. /Game). Modifications outside these paths are rejected. */
    UPROPERTY(Config, EditAnywhere, Category="Safety & Permissions", meta=(DisplayName="Allowed Content Paths", ToolTip="Content paths where AI agents are permitted to create, modify, or save assets (e.g. /Game). Operations outside these paths will be rejected."))
    TArray<FString> AllowedContentPaths = {TEXT("/Game")};

    /** When enabled, destructive actions (like deleting actors or deleting assets) always require explicit human approval in the Slate panel. */
    UPROPERTY(Config, EditAnywhere, Category="Safety & Permissions", meta=(DisplayName="Require Approval for Destructive Tools", ToolTip="When enabled, destructive operations like delete_actor and delete_asset always require explicit approval in the panel before execution."))
    bool bRequireApprovalForDestructiveTools = true;

    // --- Bridge Server ---

    /** Optional path to a custom Python 3.10+ executable. Leave empty to automatically use Unreal Engine's bundled Python 3 environment. */
    UPROPERTY(Config, EditAnywhere, Category="Bridge Server", meta=(DisplayName="Python Executable Path", ToolTip="Optional path to a custom Python 3.10+ executable. Leave empty to use Unreal Engine's bundled Python 3 environment."))
    FFilePath PythonPath;

    /** Automatically launch the local Python loopback bridge daemon when Unreal Editor starts. */
    UPROPERTY(Config, EditAnywhere, Category="Bridge Server", meta=(DisplayName="Auto Start Bridge", ToolTip="Automatically launch the Python bridge daemon when Unreal Editor starts."))
    bool bAutoStartBridge = true;

    /** HTTP request timeout in seconds when communicating between Unreal Editor and the local bridge server. */
    UPROPERTY(Config, EditAnywhere, Category="Bridge Server", meta=(DisplayName="Request Timeout (Seconds)", ClampMin="3.0", ClampMax="120.0", ToolTip="Timeout in seconds for HTTP requests sent to the local bridge server."))
    float HttpRequestTimeout = 15.0f;

    // --- Context & Diagnostics ---

    /** Maximum size in kilobytes for drag-and-drop context attachments (Outliner actors, Content Browser assets) before safe truncation. */
    UPROPERTY(Config, EditAnywhere, Category="Context & Diagnostics", meta=(DisplayName="Context Budget (KB)", ClampMin="4", ClampMax="128", ToolTip="Maximum size in kilobytes for context attachments (Outliner actors, Content Browser assets) before safe truncation."))
    int32 ContextBudgetKB = 32;

    /** Automatically collect recent Blueprint and compiler errors from the Output Log as context when sending prompts. */
    UPROPERTY(Config, EditAnywhere, Category="Context & Diagnostics", meta=(DisplayName="Include Output Log Errors", ToolTip="Whether to automatically collect recent LogBlueprint and compiler errors from the Output Log as context."))
    bool bIncludeOutputLogErrors = true;

    /** Enable verbose debug logging in bridge.log. */
    UPROPERTY(Config, EditAnywhere, Category="Context & Diagnostics", meta=(DisplayName="Verbose Bridge Logging", ToolTip="When enabled, detailed lifecycle and tool dispatch events are written to Saved/MotionSmithNexus/bridge.log."))
    bool bVerboseBridgeLogging = false;
};
