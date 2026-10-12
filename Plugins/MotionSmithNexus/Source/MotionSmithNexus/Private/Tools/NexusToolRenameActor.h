#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that renames (changes label of) an actor in the active level.
 */
class FNexusToolRenameActor : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("rename_actor");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Renames (changes the Outliner label of) an actor in the active level. Requires user approval. Example arguments: {\"actor\":\"Nexus_TestCube\",\"new_label\":\"CubeRenamed\"}");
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
