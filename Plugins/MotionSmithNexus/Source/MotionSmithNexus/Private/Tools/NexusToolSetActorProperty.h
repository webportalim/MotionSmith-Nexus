#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that sets a property on an actor or its root component via reflection.
 * Supports basic types (bool, int, float, string, enum, vector, rotator, object reference).
 */
class FNexusToolSetActorProperty : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("set_actor_property");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Sets a property value on an actor or its root component via reflection. Requires user approval. Example arguments: {\"actor\":\"Nexus_TestCube\",\"property_name\":\"bHidden\",\"value\":false}");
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
