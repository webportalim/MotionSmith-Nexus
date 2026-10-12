#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that creates a new LevelSequence asset at a specified path.
 */
class FNexusToolCreateLevelSequence : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("create_level_sequence");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Creates a new LevelSequence asset with display frame rate and playback range. Requires user approval. Example arguments: {\"sequence_path\":\"/Game/NexusTests/NewSequence\",\"fps\":30}");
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
