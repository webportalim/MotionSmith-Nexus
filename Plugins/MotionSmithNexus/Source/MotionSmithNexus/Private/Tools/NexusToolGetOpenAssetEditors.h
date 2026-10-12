#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that queries currently open asset editors in Unreal Editor,
 * and if an open LevelSequence is present, retrieves its active playhead frame.
 */
class FNexusToolGetOpenAssetEditors : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_open_asset_editors");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Retrieves all currently open asset editor tabs and their associated assets. If a LevelSequence editor is open, reports its active playhead frame position and playback state. Example arguments: {}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
