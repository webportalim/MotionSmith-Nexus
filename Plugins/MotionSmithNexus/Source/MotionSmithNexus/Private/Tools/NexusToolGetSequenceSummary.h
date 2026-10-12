#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that inspects a LevelSequence (either currently active/open in editor or specified by path)
 * and returns structural summary: bindings, tracks, sections, and keyframe counts.
 */
class FNexusToolGetSequenceSummary : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_sequence_summary");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Retrieves a detailed structural summary of a LevelSequence (active in editor or specified by path), including display rate, frame ranges, object bindings, tracks, sections, and total key counts. Example arguments: {\"sequence_path\":\"/Game/Cinematics/LS_NexusTest\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
