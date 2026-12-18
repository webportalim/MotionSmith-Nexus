#include "Tools/NexusToolCaptureSequenceFrame.h"
#include "Editor.h"
#include "Misc/ScopeExit.h"
#include "EditorViewportClient.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneSequencePlayer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolCaptureSequenceFrame::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SeqProp = MakeShared<FJsonObject>();
    SeqProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqProp->SetStringField(TEXT("description"), TEXT("Asset path of the LevelSequence to evaluate and capture."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqProp);

    TSharedPtr<FJsonObject> FrameProp = MakeShared<FJsonObject>();
    FrameProp->SetStringField(TEXT("type"), TEXT("number"));
    FrameProp->SetStringField(TEXT("description"), TEXT("Frame number at which to evaluate the sequence and capture the image."));
    Properties->SetObjectField(TEXT("frame"), FrameProp);

    TSharedPtr<FJsonObject> FilenameProp = MakeShared<FJsonObject>();
    FilenameProp->SetStringField(TEXT("type"), TEXT("string"));
    FilenameProp->SetStringField(TEXT("description"), TEXT("Optional output filename. If omitted, an auto-generated timestamp filename is used."));
    Properties->SetObjectField(TEXT("filename"), FilenameProp);

    TSharedPtr<FJsonObject> CameraProp = MakeShared<FJsonObject>();
    CameraProp->SetStringField(TEXT("type"), TEXT("string"));
    CameraProp->SetStringField(TEXT("description"), TEXT("Optional camera actor label or name to pilot before capturing."));
    Properties->SetObjectField(TEXT("camera"), CameraProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("sequence_path")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("frame")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("sequence_path"), TEXT("sequence"));
    return Schema;
}

FNexusToolResult FNexusToolCaptureSequenceFrame::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    if (!Arguments.IsValid())
    {
        return FNexusToolResult::Fail(TEXT("Missing arguments object."));
    }

    FString SequencePath;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("sequence_path"), TEXT("sequence"), SequencePath);
    SequencePath = SequencePath.TrimStartAndEnd();
    if (SequencePath.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("Field 'sequence_path' is required."));
    }

    double FrameNum = 0.0;
    if (!Arguments->TryGetNumberField(TEXT("frame"), FrameNum))
    {
        return FNexusToolResult::Fail(TEXT("Field 'frame' is required and must be a number."));
    }
    const int32 TargetFrame = FMath::RoundToInt(FrameNum);

    ULevelSequence* Sequence = Cast<ULevelSequence>(FSoftObjectPath(SequencePath).TryLoad());
    if (!Sequence)
    {
        Sequence = LoadObject<ULevelSequence>(nullptr, *SequencePath);
    }
    if (!Sequence)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("LevelSequence '%s' could not be found or loaded."), *SequencePath));
    }

    UMovieScene* MovieScene = Sequence->GetMovieScene();
    if (!MovieScene)
    {
        return FNexusToolResult::Fail(TEXT("LevelSequence has no MovieScene."));
    }

    // Preserve original state to leave sequence and editor unchanged
    UPackage* Package = Sequence->GetOutermost();
    const bool bWasPackageDirty = Package ? Package->IsDirty() : false;

    ULevelSequence* PreexistingSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
    FMovieSceneSequencePlaybackParams PreexistingPosition;
    const bool bHadPreexistingSequence = (PreexistingSequence != nullptr);
    const bool bWasPlaying = ULevelSequenceEditorBlueprintLibrary::IsPlaying();
    const float PreviousSpeed = ULevelSequenceEditorBlueprintLibrary::GetPlaybackSpeed();
    const bool bWasCameraLocked = ULevelSequenceEditorBlueprintLibrary::IsCameraCutLockedToViewport();
    if (bHadPreexistingSequence)
    {
        PreexistingPosition = ULevelSequenceEditorBlueprintLibrary::GetGlobalPosition(EMovieSceneTimeUnit::DisplayRate);
    }

    FEditorViewportClient* ActiveClient = nullptr;
    FVector PreexistingViewLocation = FVector::ZeroVector;
    FRotator PreexistingViewRotation = FRotator::ZeroRotator;
    for (FEditorViewportClient* VC : GEditor->GetAllViewportClients())
    {
        if (VC && VC->Viewport && VC->IsVisible())
        {
            ActiveClient = VC;
            PreexistingViewLocation = VC->GetViewLocation();
            PreexistingViewRotation = VC->GetViewRotation();
            break;
        }
    }

    ON_SCOPE_EXIT
    {
        if (!bHadPreexistingSequence)
        {
            ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
        }
        else if (PreexistingSequence != Sequence)
        {
            ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(PreexistingSequence);
            ULevelSequenceEditorBlueprintLibrary::SetGlobalPosition(PreexistingPosition, EMovieSceneTimeUnit::DisplayRate);
        }
        else
        {
            ULevelSequenceEditorBlueprintLibrary::SetGlobalPosition(PreexistingPosition, EMovieSceneTimeUnit::DisplayRate);
        }

        ULevelSequenceEditorBlueprintLibrary::SetLockCameraCutToViewport(bWasCameraLocked);
        if (bHadPreexistingSequence)
        {
            ULevelSequenceEditorBlueprintLibrary::SetPlaybackSpeed(PreviousSpeed);
            if (bWasPlaying) ULevelSequenceEditorBlueprintLibrary::Play();
            else ULevelSequenceEditorBlueprintLibrary::Pause();
        }
        if (ActiveClient)
        {
            ActiveClient->SetViewLocation(PreexistingViewLocation);
            ActiveClient->SetViewRotation(PreexistingViewRotation);
        }

        if (Package && !bWasPackageDirty && Package->IsDirty())
        {
            Package->SetDirtyFlag(false);
        }
    };

    // Open sequence in LevelSequenceEditor for evaluation
    ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence);
    ULevelSequenceEditorBlueprintLibrary::Pause();
    ULevelSequenceEditorBlueprintLibrary::SetLockCameraCutToViewport(false);

    // Scrub to requested frame and evaluate
    FMovieSceneSequencePlaybackParams PlaybackParams(FFrameTime(FFrameNumber(TargetFrame)), EUpdatePositionMethod::Jump);
    ULevelSequenceEditorBlueprintLibrary::SetGlobalPosition(PlaybackParams, EMovieSceneTimeUnit::DisplayRate);

    // Optional camera piloting
    FString CameraStr;
    Arguments->TryGetStringField(TEXT("camera"), CameraStr);
    CameraStr = CameraStr.TrimStartAndEnd();
    if (!CameraStr.IsEmpty())
    {
        UWorld* World = GEditor->GetEditorWorldContext().World();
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
        return FNexusToolResult::Fail(TEXT("Failed to compress frame pixels to PNG."));
    }

    const FString CapturesDir = FPaths::ProjectSavedDir() / TEXT("MotionSmithNexus/captures");
    IFileManager::Get().MakeDirectory(*CapturesDir, true);

    FString Filename;
    if (Arguments->TryGetStringField(TEXT("filename"), Filename))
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
        const FString SeqName = FPaths::GetBaseFilename(SequencePath);
        const FString Timestamp = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S_%s"));
        Filename = FString::Printf(TEXT("seq_%s_f%d_%s.png"), *SeqName, TargetFrame, *Timestamp);
    }

    const FString FilePath = CapturesDir / Filename;
    if (!FFileHelper::SaveArrayToFile(CompressedPNG, *FilePath))
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Failed to save capture to '%s'."), *FilePath));
    }

    // Restore original state now that viewport has been captured

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("file_path"), FilePath);
    Data->SetStringField(TEXT("filename"), Filename);
    Data->SetStringField(TEXT("sequence_path"), SequencePath);
    Data->SetNumberField(TEXT("frame"), TargetFrame);
    Data->SetNumberField(TEXT("width"), Size.X);
    Data->SetNumberField(TEXT("height"), Size.Y);
    Data->SetNumberField(TEXT("file_size"), (double)CompressedPNG.Num());

    return FNexusToolResult::Ok(Data, FString::Printf(TEXT("Captured frame %d of '%s' to '%s' (%dx%d)."),
        TargetFrame, *SequencePath, *FilePath, Size.X, Size.Y));
}
