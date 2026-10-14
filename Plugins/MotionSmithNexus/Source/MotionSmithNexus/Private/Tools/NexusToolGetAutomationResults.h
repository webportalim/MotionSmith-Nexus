#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read tool that queries the status, progress, and results of an Unreal Engine automation test run.
 */
class FNexusToolGetAutomationResults : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_automation_results");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Retrieves the execution status, progress, and results of an automation test run. Example arguments: {\"run_id\":\"auto_12345678\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
