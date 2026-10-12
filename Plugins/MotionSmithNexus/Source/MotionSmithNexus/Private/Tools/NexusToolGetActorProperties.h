#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that queries editable UProperty values of a specified actor.
 */
class FNexusToolGetActorProperties : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_actor_properties");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Retrieves editable properties (values and types) of an actor specified by path or label. Example arguments: {\"actor\":\"Nexus_TestCube\",\"limit\":5}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
