#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that sets multiple 3D transform keyframes on a LevelSequence binding in one call.
 * Supports interpolation modes: auto (cubic), linear, constant.
 */
class FNexusToolSetKeyframes : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("set_keyframes");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Sets multiple 3D transform keyframes on a LevelSequence binding in a single call with interpolation control. Requires user approval. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\",\"binding\":\"Nexus_TestCube\",\"keyframes\":[{\"frame\":0,\"location\":{\"z\":100}}]}");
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
