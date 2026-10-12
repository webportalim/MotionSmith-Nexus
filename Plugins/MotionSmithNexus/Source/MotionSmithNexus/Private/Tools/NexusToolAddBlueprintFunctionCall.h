#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that adds a function call node to a Blueprint graph.
 */
class FNexusToolAddBlueprintFunctionCall : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("add_blueprint_function_call");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Adds a function call node to a Blueprint's Event Graph or specified graph. Example arguments: {\"asset_path\":\"/Game/NexusTests/BP_LiveTest\",\"function_name\":\"PrintString\",\"target_class\":\"KismetSystemLibrary\"}");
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
