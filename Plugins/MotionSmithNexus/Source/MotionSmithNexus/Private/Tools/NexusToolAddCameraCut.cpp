#include "Tools/NexusToolAddCameraCut.h"
#include "Editor.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolAddCameraCut::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SeqProp = MakeShared<FJsonObject>();
    SeqProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqProp->SetStringField(TEXT("description"), TEXT("Optional LevelSequence asset path. If omitted, uses active or open sequence."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqProp);

    TSharedPtr<FJsonObject> BindingProp = MakeShared<FJsonObject>();
    BindingProp->SetStringField(TEXT("type"), TEXT("string"));
    BindingProp->SetStringField(TEXT("description"), TEXT("Camera binding GUID or camera actor label in sequence."));
    Properties->SetObjectField(TEXT("binding"), BindingProp);

    TSharedPtr<FJsonObject> StartProp = MakeShared<FJsonObject>();
    StartProp->SetStringField(TEXT("type"), TEXT("number"));
    StartProp->SetStringField(TEXT("description"), TEXT("Start frame of the camera cut."));
    Properties->SetObjectField(TEXT("start_frame"), StartProp);

    TSharedPtr<FJsonObject> EndProp = MakeShared<FJsonObject>();
    EndProp->SetStringField(TEXT("type"), TEXT("number"));
    EndProp->SetStringField(TEXT("description"), TEXT("End frame of the camera cut."));
    Properties->SetObjectField(TEXT("end_frame"), EndProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("binding")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("start_frame")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("end_frame")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("binding"), TEXT("camera_binding"));
    return Schema;
}

static bool ResolveSequenceAndCameraBinding(
    const TSharedPtr<FJsonObject>& Arguments,
    ULevelSequence*& OutSequence,
    FGuid& OutCameraBindingGuid,
    FString& OutCameraName,
    int32& OutStartFrame,
    int32& OutEndFrame,
    FString& OutError)
{
    OutSequence = nullptr;
    OutCameraBindingGuid = FGuid();

    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return false;
    }

    FString CameraBindingStr;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("binding"), TEXT("camera_binding"), CameraBindingStr);
    CameraBindingStr = CameraBindingStr.TrimStartAndEnd();

    if (CameraBindingStr.IsEmpty())
    {
        OutError = TEXT("'binding' is required.");
        return false;
    }

    double StartNum = 0.0, EndNum = 0.0;
    if (!Arguments->TryGetNumberField(TEXT("start_frame"), StartNum) ||
        !Arguments->TryGetNumberField(TEXT("end_frame"), EndNum))
    {
        OutError = TEXT("'start_frame' and 'end_frame' must be numbers.");
        return false;
    }

    OutStartFrame = FMath::RoundToInt(StartNum);
    OutEndFrame = FMath::RoundToInt(EndNum);

    if (OutEndFrame <= OutStartFrame)
    {
        OutError = TEXT("'end_frame' must be greater than 'start_frame'.");
        return false;
    }

    FString SeqPath;
    Arguments->TryGetStringField(TEXT("sequence_path"), SeqPath);
    SeqPath = SeqPath.TrimStartAndEnd();

    UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;

    if (!SeqPath.IsEmpty())
    {
        OutSequence = Cast<ULevelSequence>(FSoftObjectPath(SeqPath).TryLoad());
        if (!OutSequence) OutSequence = LoadObject<ULevelSequence>(nullptr, *SeqPath);
        if (!OutSequence)
        {
            OutError = FString::Printf(TEXT("Could not find LevelSequence at '%s'."), *SeqPath);
            return false;
        }
    }
    else
    {
        if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
        {
            for (UObject* Asset : AssetEditorSubsystem->GetAllEditedAssets())
            {
                if (ULevelSequence* Seq = Cast<ULevelSequence>(Asset))
                {
                    OutSequence = Seq;
                    break;
                }
            }
        }
        if (!OutSequence && World)
        {
            for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
            {
                if (It->GetSequence())
                {
                    OutSequence = Cast<ULevelSequence>(It->GetSequence());
                    if (OutSequence) break;
                }
            }
        }
        if (!OutSequence)
        {
            OutError = TEXT("No active or open LevelSequence found.");
            return false;
        }
    }

    UMovieScene* MovieScene = OutSequence->GetMovieScene();
    if (!MovieScene)
    {
        OutError = TEXT("LevelSequence has no MovieScene.");
        return false;
    }

    FGuid ParsedGuid;
    if (FGuid::Parse(CameraBindingStr, ParsedGuid) && ParsedGuid.IsValid())
    {
        OutCameraBindingGuid = ParsedGuid;
        OutCameraName = MovieScene->GetObjectDisplayName(ParsedGuid).ToString();
    }
    else
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            const FString DisplayName = MovieScene->GetObjectDisplayName(Binding.GetObjectGuid()).ToString();
            if (DisplayName.Equals(CameraBindingStr, ESearchCase::IgnoreCase))
            {
                OutCameraBindingGuid = Binding.GetObjectGuid();
                OutCameraName = DisplayName;
                break;
            }
        }
    }

    if (!OutCameraBindingGuid.IsValid())
    {
        OutError = FString::Printf(TEXT("Could not find camera binding '%s' in LevelSequence."), *CameraBindingStr);
        return false;
    }

    return true;
}

FNexusToolResult FNexusToolAddCameraCut::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    FGuid CameraBindingGuid;
    FString CameraName, Error;
    int32 StartFrame = 0, EndFrame = 0;

    if (!ResolveSequenceAndCameraBinding(Arguments, Sequence, CameraBindingGuid, CameraName, StartFrame, EndFrame, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    UMovieScene* MovieScene = Sequence->GetMovieScene();
    if (!MovieScene) return FNexusToolResult::Fail(TEXT("MovieScene is null."));

    Sequence->Modify();
    MovieScene->Modify();

    UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(MovieScene->GetCameraCutTrack());
    if (!CutTrack)
    {
        CutTrack = Cast<UMovieSceneCameraCutTrack>(MovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
    }

    if (!CutTrack)
    {
        return FNexusToolResult::Fail(TEXT("Failed to create CameraCutTrack."));
    }

    CutTrack->Modify();

    const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
    const FFrameRate TickResolution = MovieScene->GetTickResolution();
    const FFrameNumber StartTick = FFrameRate::TransformTime(FFrameTime(StartFrame), DisplayRate, TickResolution).FloorToFrame();
    const FFrameNumber EndTick = FFrameRate::TransformTime(FFrameTime(EndFrame), DisplayRate, TickResolution).FloorToFrame();

    UMovieSceneCameraCutSection* NewCutSection = CutTrack->AddNewCameraCut(
        UE::MovieScene::FRelativeObjectBindingID(CameraBindingGuid), StartTick);

    if (!NewCutSection)
    {
        NewCutSection = Cast<UMovieSceneCameraCutSection>(CutTrack->CreateNewSection());
        if (NewCutSection)
        {
            NewCutSection->SetCameraGuid(CameraBindingGuid);
            CutTrack->AddSection(*NewCutSection);
        }
    }

    if (!NewCutSection)
    {
        return FNexusToolResult::Fail(TEXT("Failed to create CameraCutSection."));
    }

    NewCutSection->Modify();
    NewCutSection->SetRange(TRange<FFrameNumber>(StartTick, EndTick));

    MovieScene->MarkAsChanged();
    Sequence->MarkPackageDirty();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("sequence"), Sequence->GetPathName());
    Data->SetStringField(TEXT("camera_name"), CameraName);
    Data->SetStringField(TEXT("camera_binding_guid"), CameraBindingGuid.ToString());
    Data->SetNumberField(TEXT("start_frame"), StartFrame);
    Data->SetNumberField(TEXT("end_frame"), EndFrame);

    const FString Summary = FString::Printf(TEXT("Added camera cut section for '%s' from frame %d to %d in '%s'."),
        *CameraName, StartFrame, EndFrame, *Sequence->GetName());
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolAddCameraCut::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    FGuid CameraBindingGuid;
    FString CameraName, Error;
    int32 StartFrame = 0, EndFrame = 0;

    if (!ResolveSequenceAndCameraBinding(Arguments, Sequence, CameraBindingGuid, CameraName, StartFrame, EndFrame, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), Sequence->GetName());
    Change->SetStringField(TEXT("field"), TEXT("camera_cut"));

    TSharedRef<FJsonObject> AfterObj = MakeShared<FJsonObject>();
    AfterObj->SetStringField(TEXT("camera"), CameraName);
    AfterObj->SetNumberField(TEXT("start_frame"), StartFrame);
    AfterObj->SetNumberField(TEXT("end_frame"), EndFrame);
    Change->SetObjectField(TEXT("after"), AfterObj);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would add camera cut for '%s' from frame %d to %d."),
        *CameraName, StartFrame, EndFrame);
    return FNexusToolResult::Ok(RootData, Summary);
}
