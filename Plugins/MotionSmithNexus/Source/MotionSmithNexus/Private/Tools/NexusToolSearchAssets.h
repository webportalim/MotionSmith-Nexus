#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that searches assets using AssetRegistry by path, class and name.
 */
class FNexusToolSearchAssets : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("search_assets");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Searches project assets via AssetRegistry with filters for path prefix, asset class, or name pattern. Example arguments: {\"path\":\"/Game/NexusTests\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
