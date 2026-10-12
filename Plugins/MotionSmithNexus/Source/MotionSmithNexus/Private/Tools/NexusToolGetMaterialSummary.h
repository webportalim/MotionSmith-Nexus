#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that inspects a Material or Material Instance asset and returns
 * a detailed summary of its parameters, node expressions, connections, and parent/override info.
 */
class FNexusToolGetMaterialSummary : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_material_summary");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Analyzes a Material or Material Instance asset and produces a comprehensive summary of its parameters, node count, expressions, and connections. For Material Instances, returns parent hierarchy and parameter overrides. Example arguments: {\"asset_path\":\"/Engine/BasicShapes/BasicShapeMaterial\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
