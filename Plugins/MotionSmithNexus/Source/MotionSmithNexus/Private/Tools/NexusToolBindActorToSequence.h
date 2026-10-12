#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that binds an actor to a LevelSequence as a possessable object.
 */
class FNexusToolBindActorToSequence : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("bind_actor_to_sequence");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Binds an actor from the active level to a LevelSequence as a possessable. Requires user approval. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\",\"actor\":\"Nexus_TestCube\"}");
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
