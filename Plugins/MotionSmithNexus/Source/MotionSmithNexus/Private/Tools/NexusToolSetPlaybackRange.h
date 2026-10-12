#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that sets the playback range (start and end frames) of a LevelSequence.
 */
class FNexusToolSetPlaybackRange : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("set_playback_range");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Sets the playback range (start and end frames) of a LevelSequence. Requires user approval. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\",\"start_frame\":0,\"end_frame\":120}");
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
