#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that queries asset dependencies and referencers via AssetRegistry.
 */
class FNexusToolGetAssetReferences : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_asset_references");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Queries dependencies (assets this asset references) and referencers (assets that reference this asset) via AssetRegistry. Example arguments: {\"asset_path\":\"/Engine/BasicShapes/Cube\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
