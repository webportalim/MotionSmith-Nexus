#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read tool that captures the active editor viewport to a PNG in Saved/MotionSmithNexus/captures/ (T18).
 */
class FNexusToolCaptureViewport : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("capture_viewport");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Captures the active Unreal Editor viewport to a PNG image in Saved/MotionSmithNexus/captures/ and returns the file path. Example arguments: {} or {\"filename\": \"screenshot.png\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
