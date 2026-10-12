#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that retrieves currently selected actors and their key properties
 * in the active Unreal Editor world.
 */
class FNexusToolGetSelection : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_selection");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Retrieves information about currently selected actors in the active level editor (label, path, class, transform, tags). Example arguments: {}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
