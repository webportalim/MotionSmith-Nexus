#include "Tools/NexusToolCaptureViewport.h"
#include "Editor.h"
#include "Misc/ScopeExit.h"
#include "EditorViewportClient.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolCaptureViewport::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> FilenameProp = MakeShared<FJsonObject>();
    FilenameProp->SetStringField(TEXT("type"), TEXT("string"));
    FilenameProp->SetStringField(TEXT("description"), TEXT("Optional output filename. If omitted, an auto-generated timestamp filename is used."));
    Properties->SetObjectField(TEXT("filename"), FilenameProp);

    TSharedPtr<FJsonObject> CameraProp = MakeShared<FJsonObject>();
    CameraProp->SetStringField(TEXT("type"), TEXT("string"));
    CameraProp->SetStringField(TEXT("description"), TEXT("Optional camera actor label or name to pilot before capturing."));
    Properties->SetObjectField(TEXT("camera"), CameraProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

FNexusToolResult FNexusToolCaptureViewport::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    FString CameraStr;
    if (Arguments.IsValid())
    {
        Arguments->TryGetStringField(TEXT("camera"), CameraStr);
        CameraStr = CameraStr.TrimStartAndEnd();
    }

    FEditorViewportClient* ActiveClient = nullptr;
    FVector PreexistingLocation = FVector::ZeroVector;
    FRotator PreexistingRotation = FRotator::ZeroRotator;
    for (FEditorViewportClient* VC : GEditor->GetAllViewportClients())
    {
        if (VC && VC->Viewport && VC->IsVisible())
        {
            ActiveClient = VC;
            PreexistingLocation = VC->GetViewLocation();
            PreexistingRotation = VC->GetViewRotation();
            break;
        }
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!CameraStr.IsEmpty())
    {
        AActor* FoundCameraActor = nullptr;
        if (World)
        {
            for (TActorIterator<AActor> It(World); It; ++It)
            {
                if (It->GetActorLabel().Equals(CameraStr, ESearchCase::IgnoreCase) ||
                    It->GetName().Equals(CameraStr, ESearchCase::IgnoreCase))
                {
                    FoundCameraActor = *It;
                    break;
                }
            }
        }

        if (!FoundCameraActor)
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Camera actor '%s' could not be found."), *CameraStr));
        }

        if (ActiveClient)
        {
            ActiveClient->SetViewLocation(FoundCameraActor->GetActorLocation());
            ActiveClient->SetViewRotation(FoundCameraActor->GetActorRotation());
        }
    }

    ON_SCOPE_EXIT
    {
        if (!CameraStr.IsEmpty() && ActiveClient)
        {
            ActiveClient->SetViewLocation(PreexistingLocation);
            ActiveClient->SetViewRotation(PreexistingRotation);
        }
    };

    FViewport* Viewport = ActiveClient ? ActiveClient->Viewport : GEditor->GetActiveViewport();
    if (!Viewport && ActiveClient)
    {
        Viewport = ActiveClient->Viewport;
    }

    if (!Viewport)
    {
        return FNexusToolResult::Fail(TEXT("No active or visible editor viewport found."));
    }

    Viewport->Draw();

    TArray<FColor> Bitmap;
    if (!Viewport->ReadPixels(Bitmap))
    {
        return FNexusToolResult::Fail(TEXT("Failed to read pixels from editor viewport."));
    }

    const FIntPoint Size = Viewport->GetSizeXY();
    if (Size.X <= 0 || Size.Y <= 0 || Bitmap.Num() != Size.X * Size.Y)
    {
        return FNexusToolResult::Fail(TEXT("Viewport returned invalid dimensions or empty pixel data."));
    }

    for (FColor& Color : Bitmap)
    {
        Color.A = 255;
    }

    TArray64<uint8> CompressedPNG;
    FImageUtils::PNGCompressImageArray(Size.X, Size.Y, TArrayView64<const FColor>(Bitmap.GetData(), (int64)Bitmap.Num()), CompressedPNG);

    if (CompressedPNG.Num() == 0)
    {
        return FNexusToolResult::Fail(TEXT("Failed to compress viewport pixels to PNG."));
    }

    const FString CapturesDir = FPaths::ProjectSavedDir() / TEXT("MotionSmithNexus/captures");
    IFileManager::Get().MakeDirectory(*CapturesDir, true);

    FString Filename;
    if (Arguments.IsValid() && Arguments->TryGetStringField(TEXT("filename"), Filename))
    {
        Filename = Filename.TrimStartAndEnd();
        Filename.ReplaceInline(TEXT("/"), TEXT("_"));
        Filename.ReplaceInline(TEXT("\\"), TEXT("_"));
        if (!Filename.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase))
        {
            Filename += TEXT(".png");
        }
    }

    if (Filename.IsEmpty())
    {
        const FString Timestamp = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S_%s"));
        Filename = FString::Printf(TEXT("viewport_%s.png"), *Timestamp);
    }

    const FString FilePath = CapturesDir / Filename;
    if (!FFileHelper::SaveArrayToFile(CompressedPNG, *FilePath))
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Failed to save capture to '%s'."), *FilePath));
    }


    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("file_path"), FilePath);
    Data->SetStringField(TEXT("filename"), Filename);
    Data->SetNumberField(TEXT("width"), Size.X);
    Data->SetNumberField(TEXT("height"), Size.Y);
    Data->SetNumberField(TEXT("file_size"), (double)CompressedPNG.Num());

    return FNexusToolResult::Ok(Data, FString::Printf(TEXT("Captured viewport to '%s' (%dx%d)."), *FilePath, Size.X, Size.Y));
}
