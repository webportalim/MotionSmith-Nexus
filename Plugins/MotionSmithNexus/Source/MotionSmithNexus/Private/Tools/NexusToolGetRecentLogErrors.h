#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read tool that returns recent warning and error entries from the editor output log.
 */
class FNexusToolGetRecentLogErrors : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_recent_log_errors");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Returns recent error and warning messages recorded in the Editor Output Log. Example arguments: {\"limit\":5}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;
    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
