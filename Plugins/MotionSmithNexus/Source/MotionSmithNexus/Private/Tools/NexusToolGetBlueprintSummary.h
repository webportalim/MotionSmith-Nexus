#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that inspects a Blueprint asset and returns an in-depth summary of its
 * variables, functions, and event graph nodes with their pin connections, formatted both
 * as structured JSON data and as a human-readable text summary.
 */
class FNexusToolGetBlueprintSummary : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_blueprint_summary");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Analyzes a Blueprint asset and produces a comprehensive summary of its variables, functions, event graph nodes, and pin connections, providing both structured data and a human-readable text summary. Example arguments: {\"asset_path\":\"/Game/NexusTests/BP_LiveTest\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
