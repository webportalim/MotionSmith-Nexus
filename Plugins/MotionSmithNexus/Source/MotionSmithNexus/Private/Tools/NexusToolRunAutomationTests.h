#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that starts an asynchronous Unreal Engine automation and unit test run matching an optional filter.
 * Returns a run_id for tracking progress and retrieving results with get_automation_results.
 */
class FNexusToolRunAutomationTests : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("run_automation_tests");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Starts an asynchronous Unreal Engine automation test run matching an optional filter. Requires user approval. Example arguments: {\"filter\":\"System\",\"max_tests\":10}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Write;
    }

    virtual TArray<FString> GetWritePathArguments() const override
    {
        return {};
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;

    virtual bool SupportsPreview() const override { return true; }
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments) override;
};
