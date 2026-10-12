#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that queries all actors in the active level,
 * with optional class and name filtering, and a configurable limit.
 */
class FNexusToolListLevelActors : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("list_level_actors");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Lists actors in the current level with optional filters for class name or label/name substring, up to a limit. Example arguments: {\"limit\":10}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
