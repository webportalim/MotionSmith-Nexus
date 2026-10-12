#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that adds or updates a 3D transform keyframe on a LevelSequence binding.
 * If the 3D Transform track does not exist on the binding, it creates one.
 * Calls Modify() on every modified object before applying changes.
 * Runs within an undo transaction handled by FNexusEditorToolExecutor.
 */
class FNexusToolAddTransformKeyframe : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("add_transform_keyframe");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Adds or updates a 3D transform keyframe (location, rotation, scale) for a binding in a LevelSequence. Creates the 3D Transform track if it does not exist. Requires user approval. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\",\"binding\":\"Nexus_TestCube\",\"frame\":0,\"location\":{\"z\":100}}");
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

