#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that saves only explicitly selected packages inside AllowedContentPaths.
 */
class FNexusToolSaveAssets : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("save_assets");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Saves only explicit, authorized, loaded packages (no bulk save). Requires user approval. Example arguments: {\"packages\":[\"/Game/Cinematics/LS_NexusTest\"]}");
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
