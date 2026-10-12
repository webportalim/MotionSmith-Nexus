#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that renames or moves an asset to a destination path, fixing references via AssetTools.
 */
class FNexusToolRenameAsset : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("rename_asset");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Renames or moves an asset to a new path, updating references via AssetTools. Requires user approval. Example arguments: {\"source_path\":\"/Game/NexusTests/Copy\",\"destination_path\":\"/Game/NexusTests/Renamed\"}");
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
