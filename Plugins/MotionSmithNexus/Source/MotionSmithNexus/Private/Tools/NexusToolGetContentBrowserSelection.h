#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that retrieves currently selected assets and folders in the Unreal Editor Content Browser.
 */
class FNexusToolGetContentBrowserSelection : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_content_browser_selection");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Retrieves currently selected assets and folders in the primary Content Browser, as well as the active folder path. Example arguments: {}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
