#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read tool that inspects all 3D transform keyframes for a binding in a LevelSequence.
 */
class FNexusToolGetSequenceKeys : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_sequence_keys");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Lists all 3D transform keyframes (frames, values, interpolation) for a binding in a LevelSequence. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\",\"binding\":\"Nexus_TestCube\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
