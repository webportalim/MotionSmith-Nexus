#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that duplicates an asset to a destination path using AssetTools.
 */
class FNexusToolDuplicateAsset : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("duplicate_asset");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Duplicates an asset to a new destination path. Requires user approval. Example arguments: {\"source_path\":\"/Game/Cinematics/LS_NexusTest\",\"destination_path\":\"/Game/NexusTests/Copy\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Write;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;

    virtual bool SupportsPreview() const override { return true; }
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments) override;
};
