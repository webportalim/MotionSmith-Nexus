#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that deletes an asset inside AllowedContentPaths.
 */
class FNexusToolDeleteAsset : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("delete_asset");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Permanently deletes an asset inside allowed content paths. Destructive tool; disabled by policy. Example arguments: {\"asset_path\":\"/Game/NexusTests/MyAsset\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Destructive;
    }

    virtual TArray<FString> GetWritePathArguments() const override
    {
        return {TEXT("asset_path")};
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;

    virtual bool SupportsPreview() const override { return true; }
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments) override;
};
