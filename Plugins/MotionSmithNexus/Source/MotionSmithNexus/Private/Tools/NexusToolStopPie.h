#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that stops an active Play-In-Editor (PIE) or simulation session in Unreal Editor.
 */
class FNexusToolStopPie : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("stop_pie");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Stops the currently running Play-In-Editor (PIE) or simulation session. Requires user approval. Example arguments: {}");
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
