#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/** A read-only snapshot taken on the Editor thread, only when the user sends. */
class FNexusEditorContext
{
public:
    static TSharedRef<FJsonObject> Capture();
    static void StartLogCapture();
    static void StopLogCapture();
    static TArray<TSharedPtr<FJsonValue>> CaptureOutputErrors();
};
