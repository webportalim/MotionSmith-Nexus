#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that compiles a Blueprint asset and reports status/diagnostics.
 */
class FNexusToolCompileBlueprint : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("compile_blueprint");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Compiles a Blueprint asset and returns compile status, errors, and warnings. Requires user approval. Example arguments: {\"asset_path\":\"/Game/NexusTests/BP_LiveTest\"}");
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
