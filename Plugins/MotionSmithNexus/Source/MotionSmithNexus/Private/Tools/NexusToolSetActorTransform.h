#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that modifies the transform (location, rotation, scale) of an actor
 * in the active Unreal Editor world. Runs within an undo transaction and calls Modify().
 */
class FNexusToolSetActorTransform : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("set_actor_transform");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Sets the transform (location, rotation, scale) of an actor in the active level. Requires user approval. Example arguments: {\"actor\":\"Nexus_TestCube\",\"location\":{\"z\":200}}");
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
