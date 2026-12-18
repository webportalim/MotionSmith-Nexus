#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read tool that evaluates a LevelSequence at a specific frame and captures the rendered viewport to PNG (T18).
 */
class FNexusToolCaptureSequenceFrame : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("capture_sequence_frame");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Evaluates a LevelSequence at a specific frame and captures the rendered viewport to a PNG image in Saved/MotionSmithNexus/captures/. Example arguments: {\"sequence_path\": \"/Game/Cinematics/LS_NexusTest\", \"frame\": 30}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
