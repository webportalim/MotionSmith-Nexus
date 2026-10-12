#include "Tools/NexusToolSetPlaybackRange.h"
#include "Editor.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolSetPlaybackRange::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SeqProp = MakeShared<FJsonObject>();
    SeqProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqProp->SetStringField(TEXT("description"), TEXT("Optional LevelSequence path. If omitted, uses active or open sequence."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqProp);

    TSharedPtr<FJsonObject> StartProp = MakeShared<FJsonObject>();
    StartProp->SetStringField(TEXT("type"), TEXT("number"));
    StartProp->SetStringField(TEXT("description"), TEXT("Start frame number."));
    Properties->SetObjectField(TEXT("start_frame"), StartProp);

    TSharedPtr<FJsonObject> EndProp = MakeShared<FJsonObject>();
    EndProp->SetStringField(TEXT("type"), TEXT("number"));
    EndProp->SetStringField(TEXT("description"), TEXT("End frame number."));
    Properties->SetObjectField(TEXT("end_frame"), EndProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("start_frame")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("end_frame")));
    Schema->SetArrayField(TEXT("required"), Required);

    return Schema;
}

static bool ResolveSequenceAndRange(
    const TSharedPtr<FJsonObject>& Arguments,
    ULevelSequence*& OutSequence,
    int32& OutStartFrame,
    int32& OutEndFrame,
    int32& OutOldStartFrame,
    int32& OutOldEndFrame,
    FString& OutError)
{
    OutSequence = nullptr;

    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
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
        if (UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
        {
            for (UObject* Asset : Subsystem->GetAllEditedAssets())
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

    const TRange<FFrameNumber> Range = MovieScene->GetPlaybackRange();
    const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
    const FFrameRate TickResolution = MovieScene->GetTickResolution();

    const FFrameNumber OldStartTick = Range.GetLowerBound().IsClosed() ? Range.GetLowerBound().GetValue() : FFrameNumber(0);
    const FFrameNumber OldEndTick = Range.GetUpperBound().IsClosed() ? Range.GetUpperBound().GetValue() : FFrameNumber(0);

    if (DisplayRate.IsValid() && TickResolution.IsValid())
    {
        OutOldStartFrame = FFrameRate::TransformTime(FFrameTime(OldStartTick), TickResolution, DisplayRate).FloorToFrame().Value;
        OutOldEndFrame = FFrameRate::TransformTime(FFrameTime(OldEndTick), TickResolution, DisplayRate).FloorToFrame().Value;
    }
    else
    {
        OutOldStartFrame = OldStartTick.Value;
        OutOldEndFrame = OldEndTick.Value;
    }

    return true;
}

FNexusToolResult FNexusToolSetPlaybackRange::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    int32 StartFrame = 0, EndFrame = 0, OldStart = 0, OldEnd = 0;
    FString Error;

    if (!ResolveSequenceAndRange(Arguments, Sequence, StartFrame, EndFrame, OldStart, OldEnd, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    UMovieScene* MovieScene = Sequence->GetMovieScene();
    Sequence->Modify();
    MovieScene->Modify();

    const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
    const FFrameRate TickResolution = MovieScene->GetTickResolution();

    const FFrameNumber StartTick = (DisplayRate.IsValid() && TickResolution.IsValid()) ?
        FFrameRate::TransformTime(FFrameTime(StartFrame), DisplayRate, TickResolution).FloorToFrame() :
        FFrameNumber(StartFrame);

    const FFrameNumber EndTick = (DisplayRate.IsValid() && TickResolution.IsValid()) ?
        FFrameRate::TransformTime(FFrameTime(EndFrame), DisplayRate, TickResolution).FloorToFrame() :
        FFrameNumber(EndFrame);

    MovieScene->SetPlaybackRange(StartTick, (EndTick - StartTick).Value);
    MovieScene->MarkAsChanged();
    Sequence->MarkPackageDirty();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("sequence"), Sequence->GetPathName());
    Data->SetNumberField(TEXT("start_frame"), StartFrame);
    Data->SetNumberField(TEXT("end_frame"), EndFrame);
    Data->SetNumberField(TEXT("duration_frames"), EndFrame - StartFrame);

    const FString Summary = FString::Printf(TEXT("Set playback range for '%s' to [%d, %d] (was [%d, %d])."),
        *Sequence->GetName(), StartFrame, EndFrame, OldStart, OldEnd);
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolSetPlaybackRange::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    int32 StartFrame = 0, EndFrame = 0, OldStart = 0, OldEnd = 0;
    FString Error;

    if (!ResolveSequenceAndRange(Arguments, Sequence, StartFrame, EndFrame, OldStart, OldEnd, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), Sequence->GetName());
    Change->SetStringField(TEXT("field"), TEXT("playback_range"));

    TSharedRef<FJsonObject> BeforeObj = MakeShared<FJsonObject>();
    BeforeObj->SetNumberField(TEXT("start"), OldStart);
    BeforeObj->SetNumberField(TEXT("end"), OldEnd);
    Change->SetObjectField(TEXT("before"), BeforeObj);

    TSharedRef<FJsonObject> AfterObj = MakeShared<FJsonObject>();
    AfterObj->SetNumberField(TEXT("start"), StartFrame);
    AfterObj->SetNumberField(TEXT("end"), EndFrame);
    Change->SetObjectField(TEXT("after"), AfterObj);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would set playback range for '%s' to [%d, %d] (was [%d, %d])."),
        *Sequence->GetName(), StartFrame, EndFrame, OldStart, OldEnd);
    return FNexusToolResult::Ok(RootData, Summary);
}
