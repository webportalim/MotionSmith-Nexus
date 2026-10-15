#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read tool that queries recorded transactions and undoability status for a task (T16).
 */
class FNexusToolDescribeTask : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("describe_task");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Queries recorded transactions and undoability status for a task. Example arguments: {\"task_id\": \"task-123\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
