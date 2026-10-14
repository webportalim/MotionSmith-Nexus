#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that starts a Play-In-Editor (PIE) or simulation session in Unreal Editor.
 */
class FNexusToolStartPie : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("start_pie");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Starts a Play-In-Editor (PIE) or simulation session. Requires user approval. Example arguments: {\"mode\":\"pie\",\"map\":\"/Game/Maps/NexusTest\"}");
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
