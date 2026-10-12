#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that attaches an actor to another actor in the active level.
 */
class FNexusToolAttachActor : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("attach_actor");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Attaches a child actor to a parent actor in the active level. Requires user approval. Example arguments: {\"actor\":\"Nexus_TestCube\",\"parent_actor\":\"Nexus_TestSphere\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Write;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;

    virtual bool SupportsPreview() const override { return true; }
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments) override;
};
