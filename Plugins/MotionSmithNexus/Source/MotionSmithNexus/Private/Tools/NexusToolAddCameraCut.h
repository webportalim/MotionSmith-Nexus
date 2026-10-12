#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that adds a Camera Cut section to a LevelSequence for a frame range.
 */
class FNexusToolAddCameraCut : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("add_camera_cut");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Adds a Camera Cut section to a LevelSequence assigning a camera binding for a frame range. Requires user approval. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\",\"binding\":\"ShotCamera\",\"start_frame\":0,\"end_frame\":120}");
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
