#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that adds a member variable to a Blueprint.
 */
class FNexusToolAddBlueprintVariable : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("add_blueprint_variable");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Adds a member variable with specified type, category and default value to a Blueprint. Example arguments: {\"asset_path\":\"/Game/NexusTests/BP_LiveTest\",\"variable_name\":\"Speed\",\"type\":\"float\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Write;
    }

    virtual bool SupportsPreview() const override
    {
        return true;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;
    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments) override;
};
