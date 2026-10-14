#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that removes an actor from the current editor level.
 */
class FNexusToolDeleteActor : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("delete_actor");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Removes an actor from the current editor level. Requires user approval. Example arguments: {\"actor\":\"MyActor\"}");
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
