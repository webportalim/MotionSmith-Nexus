#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that spawns a CineCameraActor and optionally binds it to a LevelSequence.
 */
class FNexusToolAddCamera : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("add_camera");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Spawns a CineCameraActor with specified transform/focal length and optionally binds it to a LevelSequence. Requires user approval. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\",\"camera_name\":\"ShotCamera\"}");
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
