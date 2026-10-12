#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "NexusSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="MotionSmith Nexus"))
class UNexusSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

    UPROPERTY(Config, EditAnywhere, Category="Permissions")
    TArray<FString> AllowedContentPaths = {TEXT("/Game")};

    // Empty uses the Python bundled with this Unreal Engine installation.
    UPROPERTY(Config, EditAnywhere, Category="Bridge")
    FFilePath PythonPath;

    UPROPERTY(Config, EditAnywhere, Category="Bridge")
    bool bAutoStartBridge = true;
};
