#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read tool that lists all dirty (unsaved) packages in the project.
 */
class FNexusToolGetDirtyPackages : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_dirty_packages");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Lists all currently dirty (unsaved) packages in the project. Example arguments: {\"filter_prefix\":\"/Game/NexusTests\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
