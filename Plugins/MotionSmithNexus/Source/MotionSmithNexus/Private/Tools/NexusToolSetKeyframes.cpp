#include "Tools/NexusToolSetKeyframes.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Curves/RealCurve.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolSetKeyframes::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SeqProp = MakeShared<FJsonObject>();
    SeqProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqProp->SetStringField(TEXT("description"), TEXT("Optional LevelSequence path. If omitted, uses active or open sequence."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqProp);

    TSharedPtr<FJsonObject> BindingProp = MakeShared<FJsonObject>();
    BindingProp->SetStringField(TEXT("type"), TEXT("string"));
    BindingProp->SetStringField(TEXT("description"), TEXT("Actor label or binding GUID to key."));
    Properties->SetObjectField(TEXT("binding"), BindingProp);

    TSharedPtr<FJsonObject> InterpProp = MakeShared<FJsonObject>();
    InterpProp->SetStringField(TEXT("type"), TEXT("string"));
    InterpProp->SetStringField(TEXT("description"), TEXT("Default interpolation: 'auto', 'linear', or 'constant' (default: 'auto')."));
    Properties->SetObjectField(TEXT("interpolation"), InterpProp);

    TSharedPtr<FJsonObject> KeysProp = MakeShared<FJsonObject>();
    KeysProp->SetStringField(TEXT("type"), TEXT("array"));
    KeysProp->SetStringField(TEXT("description"), TEXT("Array of keyframe items: [{frame, location?, rotation?, scale?, interpolation?}]"));
    Properties->SetObjectField(TEXT("keyframes"), KeysProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("binding")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("keyframes")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("binding"), TEXT("actor"));
    return Schema;
}

static bool ResolveSequenceAndBinding(
    const TSharedPtr<FJsonObject>& Arguments,
    ULevelSequence*& OutSequence,
    FGuid& OutBindingGuid,
    FString& OutBindingName,
    AActor*& OutBoundActor,
    FString& OutError)
{
    OutSequence = nullptr;
    OutBindingGuid = FGuid();
    OutBoundActor = nullptr;

    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return false;
    }

    FString BindingStr;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("binding"), TEXT("actor"), BindingStr);
    BindingStr = BindingStr.TrimStartAndEnd();

    if (BindingStr.IsEmpty())
    {
        OutError = TEXT("'binding' parameter is required.");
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

    FGuid ParsedGuid;
    if (FGuid::Parse(BindingStr, ParsedGuid) && ParsedGuid.IsValid())
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            if (Binding.GetObjectGuid() == ParsedGuid)
            {
                OutBindingGuid = ParsedGuid;
                OutBindingName = MovieScene->GetObjectDisplayName(ParsedGuid).ToString();
                break;
            }
        }
    }

    if (!OutBindingGuid.IsValid())
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            const FString DisplayName = MovieScene->GetObjectDisplayName(Binding.GetObjectGuid()).ToString();
            if (DisplayName.Equals(BindingStr, ESearchCase::IgnoreCase))
            {
                OutBindingGuid = Binding.GetObjectGuid();
                OutBindingName = DisplayName;
                break;
            }
        }
    }

    if (World)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->GetActorLabel().Equals(BindingStr, ESearchCase::IgnoreCase) ||
                It->GetName().Equals(BindingStr, ESearchCase::IgnoreCase) ||
                It->GetPathName().Equals(BindingStr, ESearchCase::IgnoreCase))
            {
                OutBoundActor = *It;
                break;
            }
        }
    }

    if (!OutBindingGuid.IsValid())
    {
        if (OutBoundActor)
        {
            OutBindingName = OutBoundActor->GetActorLabel();
        }
        else
        {
            OutError = FString::Printf(TEXT("Could not find binding or actor matching '%s'."), *BindingStr);
            return false;
        }
    }

    return true;
}

static FMovieSceneDoubleValue CreateDoubleValue(double InValue, const FString& InInterp)
{
    FMovieSceneDoubleValue Val(InValue);
    if (InInterp.Equals(TEXT("linear"), ESearchCase::IgnoreCase))
    {
        Val.InterpMode = RCIM_Linear;
        Val.TangentMode = RCTM_User;
    }
    else if (InInterp.Equals(TEXT("constant"), ESearchCase::IgnoreCase))
    {
        Val.InterpMode = RCIM_Constant;
        Val.TangentMode = RCTM_User;
    }
    else
    {
        Val.InterpMode = RCIM_Cubic;
        Val.TangentMode = RCTM_Auto;
    }
    return Val;
}

FNexusToolResult FNexusToolSetKeyframes::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    FGuid BindingGuid;
    FString BindingName, Error;
    AActor* BoundActor = nullptr;

    if (!ResolveSequenceAndBinding(Arguments, Sequence, BindingGuid, BindingName, BoundActor, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    const TArray<TSharedPtr<FJsonValue>>* KeyframesArray = nullptr;
    if (!Arguments->TryGetArrayField(TEXT("keyframes"), KeyframesArray) || !KeyframesArray || KeyframesArray->Num() == 0)
    {
        return FNexusToolResult::Fail(TEXT("'keyframes' array is required and must not be empty."));
    }

    FString DefaultInterp = TEXT("auto");
    Arguments->TryGetStringField(TEXT("interpolation"), DefaultInterp);

    UMovieScene* MovieScene = Sequence->GetMovieScene();
    UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;

    Sequence->Modify();
    MovieScene->Modify();
    if (BoundActor) BoundActor->Modify();

    if (!BindingGuid.IsValid() && BoundActor)
    {
        BindingGuid = MovieScene->AddPossessable(BoundActor->GetActorLabel(), BoundActor->GetClass());
        Sequence->BindPossessableObject(BindingGuid, *BoundActor, World ? World : BoundActor->GetWorld());
        BindingName = BoundActor->GetActorLabel();
    }

    UMovieScene3DTransformTrack* TransformTrack = MovieScene->FindTrack<UMovieScene3DTransformTrack>(BindingGuid);
    if (!TransformTrack)
    {
        TransformTrack = Cast<UMovieScene3DTransformTrack>(
            MovieScene->AddTrack(UMovieScene3DTransformTrack::StaticClass(), BindingGuid));
    }
    if (!TransformTrack) return FNexusToolResult::Fail(TEXT("Failed to find or create 3D Transform track."));

    TransformTrack->Modify();

    UMovieScene3DTransformSection* TransformSection = nullptr;
    for (UMovieSceneSection* Sec : TransformTrack->GetAllSections())
    {
        if (UMovieScene3DTransformSection* TS = Cast<UMovieScene3DTransformSection>(Sec))
        {
            TransformSection = TS;
            break;
        }
    }
    if (!TransformSection)
    {
        TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
        if (TransformSection)
        {
            TransformSection->SetRange(TRange<FFrameNumber>::All());
            TransformTrack->AddSection(*TransformSection);
        }
    }
    if (!TransformSection) return FNexusToolResult::Fail(TEXT("Failed to create 3D Transform section."));

    TransformSection->Modify();

    TArrayView<FMovieSceneDoubleChannel*> DoubleChannels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
    if (DoubleChannels.Num() < 9)
    {
        return FNexusToolResult::Fail(TEXT("Transform section does not have 9 double channels."));
    }

    const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
    const FFrameRate TickResolution = MovieScene->GetTickResolution();

    int32 TotalKeysSet = 0;
    int32 ValidFramesCount = 0;

    for (const TSharedPtr<FJsonValue>& KeyVal : *KeyframesArray)
    {
        const TSharedPtr<FJsonObject> KeyObj = KeyVal->AsObject();
        if (!KeyObj.IsValid()) continue;

        double FrameNum = 0.0;
        if (!KeyObj->TryGetNumberField(TEXT("frame"), FrameNum)) continue;

        const int32 Frame = FMath::RoundToInt(FrameNum);
        const FFrameNumber KeyTime = (DisplayRate.IsValid() && TickResolution.IsValid()) ?
            FFrameRate::TransformTime(FFrameTime(Frame), DisplayRate, TickResolution).RoundToFrame() :
            FFrameNumber(Frame);

        FString ItemInterp = DefaultInterp;
        KeyObj->TryGetStringField(TEXT("interpolation"), ItemInterp);

        // Location
        const TSharedPtr<FJsonObject>* LocObj = nullptr;
        if (KeyObj->TryGetObjectField(TEXT("location"), LocObj) && LocObj && LocObj->IsValid())
        {
            double Val = 0.0;
            if ((*LocObj)->TryGetNumberField(TEXT("x"), Val)) { DoubleChannels[0]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
            if ((*LocObj)->TryGetNumberField(TEXT("y"), Val)) { DoubleChannels[1]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
            if ((*LocObj)->TryGetNumberField(TEXT("z"), Val)) { DoubleChannels[2]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
        }

        // Rotation
        const TSharedPtr<FJsonObject>* RotObj = nullptr;
        if (KeyObj->TryGetObjectField(TEXT("rotation"), RotObj) && RotObj && RotObj->IsValid())
        {
            double Val = 0.0;
            if ((*RotObj)->TryGetNumberField(TEXT("roll"), Val) || (*RotObj)->TryGetNumberField(TEXT("x"), Val))
            { DoubleChannels[3]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
            if ((*RotObj)->TryGetNumberField(TEXT("pitch"), Val) || (*RotObj)->TryGetNumberField(TEXT("y"), Val))
            { DoubleChannels[4]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
            if ((*RotObj)->TryGetNumberField(TEXT("yaw"), Val) || (*RotObj)->TryGetNumberField(TEXT("z"), Val))
            { DoubleChannels[5]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
        }

        // Scale
        const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
        if (KeyObj->TryGetObjectField(TEXT("scale"), ScaleObj) && ScaleObj && ScaleObj->IsValid())
        {
            double Val = 1.0;
            if ((*ScaleObj)->TryGetNumberField(TEXT("x"), Val)) { DoubleChannels[6]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
            if ((*ScaleObj)->TryGetNumberField(TEXT("y"), Val)) { DoubleChannels[7]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
            if ((*ScaleObj)->TryGetNumberField(TEXT("z"), Val)) { DoubleChannels[8]->GetData().UpdateOrAddKey(KeyTime, CreateDoubleValue(Val, ItemInterp)); ++TotalKeysSet; }
        }

        // Expand section range if needed
        const TRange<FFrameNumber> CurrentRange = TransformSection->GetRange();
        if (!CurrentRange.Contains(KeyTime)) // an unbounded range contains every frame
        {
            TransformSection->SetRange(TRange<FFrameNumber>::Hull(CurrentRange, TRange<FFrameNumber>(KeyTime, KeyTime + 1)));
        }

        ++ValidFramesCount;
    }

    MovieScene->MarkAsChanged();
    Sequence->MarkPackageDirty();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("sequence"), Sequence->GetPathName());
    Data->SetStringField(TEXT("binding"), BindingName);
    Data->SetNumberField(TEXT("frames_count"), ValidFramesCount);
    Data->SetNumberField(TEXT("keys_set"), TotalKeysSet);

    const FString Summary = FString::Printf(TEXT("Set %d key(s) across %d frame(s) on '%s' in sequence '%s'."),
        TotalKeysSet, ValidFramesCount, *BindingName, *Sequence->GetName());
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolSetKeyframes::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    FGuid BindingGuid;
    FString BindingName, Error;
    AActor* BoundActor = nullptr;

    if (!ResolveSequenceAndBinding(Arguments, Sequence, BindingGuid, BindingName, BoundActor, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    const TArray<TSharedPtr<FJsonValue>>* KeyframesArray = nullptr;
    if (!Arguments->TryGetArrayField(TEXT("keyframes"), KeyframesArray) || !KeyframesArray || KeyframesArray->Num() == 0)
    {
        return FNexusToolResult::Fail(TEXT("'keyframes' array is required and must not be empty."));
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), BindingName);
    Change->SetStringField(TEXT("field"), TEXT("keyframes"));
    Change->SetNumberField(TEXT("after_keyframe_count"), KeyframesArray->Num());
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would set %d keyframe items on '%s' in sequence '%s'."),
        KeyframesArray->Num(), *BindingName, *Sequence->GetName());
    return FNexusToolResult::Ok(RootData, Summary);
}
