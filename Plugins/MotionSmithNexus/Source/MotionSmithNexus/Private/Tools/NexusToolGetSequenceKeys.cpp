#include "Tools/NexusToolGetSequenceKeys.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolGetSequenceKeys::GetInputSchema() const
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
    BindingProp->SetStringField(TEXT("description"), TEXT("Actor label or binding GUID to inspect."));
    Properties->SetObjectField(TEXT("binding"), BindingProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("binding")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("binding"), TEXT("actor"));
    return Schema;
}

FNexusToolResult FNexusToolGetSequenceKeys::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!Arguments.IsValid()) return FNexusToolResult::Fail(TEXT("Missing arguments."));

    FString BindingStr;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("binding"), TEXT("actor"), BindingStr);
    BindingStr = BindingStr.TrimStartAndEnd();
    if (BindingStr.IsEmpty()) return FNexusToolResult::Fail(TEXT("'binding' is required."));

    FString SeqPath;
    Arguments->TryGetStringField(TEXT("sequence_path"), SeqPath);
    SeqPath = SeqPath.TrimStartAndEnd();

    UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
    ULevelSequence* Sequence = nullptr;

    if (!SeqPath.IsEmpty())
    {
        Sequence = Cast<ULevelSequence>(FSoftObjectPath(SeqPath).TryLoad());
        if (!Sequence) Sequence = LoadObject<ULevelSequence>(nullptr, *SeqPath);
        if (!Sequence) return FNexusToolResult::Fail(FString::Printf(TEXT("Could not find LevelSequence at '%s'."), *SeqPath));
    }
    else
    {
        if (UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
        {
            for (UObject* Asset : Subsystem->GetAllEditedAssets())
            {
                if (ULevelSequence* Seq = Cast<ULevelSequence>(Asset))
                {
                    Sequence = Seq;
                    break;
                }
            }
        }
        if (!Sequence && World)
        {
            for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
            {
                if (It->GetSequence())
                {
                    Sequence = Cast<ULevelSequence>(It->GetSequence());
                    if (Sequence) break;
                }
            }
        }
        if (!Sequence) return FNexusToolResult::Fail(TEXT("No active or open LevelSequence found."));
    }

    UMovieScene* MovieScene = Sequence->GetMovieScene();
    if (!MovieScene) return FNexusToolResult::Fail(TEXT("LevelSequence has no MovieScene."));

    FGuid BindingGuid;
    FString BindingDisplayName;

    FGuid ParsedGuid;
    if (FGuid::Parse(BindingStr, ParsedGuid) && ParsedGuid.IsValid())
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            if (Binding.GetObjectGuid() == ParsedGuid)
            {
                BindingGuid = ParsedGuid;
                BindingDisplayName = MovieScene->GetObjectDisplayName(ParsedGuid).ToString();
                break;
            }
        }
    }
    if (!BindingGuid.IsValid())
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            const FString Name = MovieScene->GetObjectDisplayName(Binding.GetObjectGuid()).ToString();
            if (Name.Equals(BindingStr, ESearchCase::IgnoreCase))
            {
                BindingGuid = Binding.GetObjectGuid();
                BindingDisplayName = Name;
                break;
            }
        }
    }

    if (!BindingGuid.IsValid())
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Binding '%s' not found in LevelSequence '%s'."), *BindingStr, *Sequence->GetName()));
    }

    UMovieScene3DTransformTrack* TransformTrack = MovieScene->FindTrack<UMovieScene3DTransformTrack>(BindingGuid);
    if (!TransformTrack)
    {
        // Return clean empty channels object
        TSharedRef<FJsonObject> EmptyData = MakeShared<FJsonObject>();
        EmptyData->SetStringField(TEXT("sequence"), Sequence->GetPathName());
        EmptyData->SetStringField(TEXT("binding"), BindingDisplayName);
        EmptyData->SetObjectField(TEXT("channels"), MakeShared<FJsonObject>());
        EmptyData->SetNumberField(TEXT("total_keys"), 0);
        return FNexusToolResult::Ok(EmptyData, FString::Printf(TEXT("Binding '%s' has no 3D Transform track."), *BindingDisplayName));
    }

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
        TSharedRef<FJsonObject> EmptyData = MakeShared<FJsonObject>();
        EmptyData->SetStringField(TEXT("sequence"), Sequence->GetPathName());
        EmptyData->SetStringField(TEXT("binding"), BindingDisplayName);
        EmptyData->SetObjectField(TEXT("channels"), MakeShared<FJsonObject>());
        EmptyData->SetNumberField(TEXT("total_keys"), 0);
        return FNexusToolResult::Ok(EmptyData, FString::Printf(TEXT("Transform track for '%s' has no sections."), *BindingDisplayName));
    }

    TArrayView<FMovieSceneDoubleChannel*> DoubleChannels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
    if (DoubleChannels.Num() < 9)
    {
        return FNexusToolResult::Fail(TEXT("Transform section channel proxy does not provide 9 double channels."));
    }

    const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
    const FFrameRate TickResolution = MovieScene->GetTickResolution();

    const TCHAR* ChannelNames[9] = {
        TEXT("location.x"), TEXT("location.y"), TEXT("location.z"),
        TEXT("rotation.roll"), TEXT("rotation.pitch"), TEXT("rotation.yaw"),
        TEXT("scale.x"), TEXT("scale.y"), TEXT("scale.z")
    };

    TSharedRef<FJsonObject> ChannelsObj = MakeShared<FJsonObject>();
    int32 TotalKeyCount = 0;

    for (int32 i = 0; i < 9; ++i)
    {
        FMovieSceneDoubleChannel* Channel = DoubleChannels[i];
        TArrayView<const FFrameNumber> Times = Channel->GetTimes();
        TArrayView<const FMovieSceneDoubleValue> Values = Channel->GetValues();

        TArray<TSharedPtr<FJsonValue>> KeysArray;
        for (int32 k = 0; k < Times.Num(); ++k)
        {
            const FFrameNumber TickTime = Times[k];
            const FMovieSceneDoubleValue& Val = Values[k];

            int32 DisplayFrame = TickTime.Value;
            if (DisplayRate.IsValid() && TickResolution.IsValid())
            {
                DisplayFrame = FFrameRate::TransformTime(FFrameTime(TickTime), TickResolution, DisplayRate).FloorToFrame().Value;
            }

            TSharedRef<FJsonObject> KeyObj = MakeShared<FJsonObject>();
            KeyObj->SetNumberField(TEXT("frame"), DisplayFrame);
            KeyObj->SetNumberField(TEXT("tick_time"), TickTime.Value);
            KeyObj->SetNumberField(TEXT("value"), Val.Value);

            FString InterpStr = TEXT("cubic");
            if (Val.InterpMode == RCIM_Linear) InterpStr = TEXT("linear");
            else if (Val.InterpMode == RCIM_Constant) InterpStr = TEXT("constant");
            KeyObj->SetStringField(TEXT("interpolation"), InterpStr);

            KeysArray.Add(MakeShared<FJsonValueObject>(KeyObj));
            ++TotalKeyCount;
        }

        ChannelsObj->SetArrayField(ChannelNames[i], KeysArray);
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("sequence"), Sequence->GetPathName());
    Data->SetStringField(TEXT("binding"), BindingDisplayName);
    Data->SetStringField(TEXT("binding_guid"), BindingGuid.ToString());
    Data->SetObjectField(TEXT("channels"), ChannelsObj);
    Data->SetNumberField(TEXT("total_keys"), TotalKeyCount);

    const FString Summary = FString::Printf(TEXT("Retrieved %d key(s) across transform channels for '%s' in sequence '%s'."),
        TotalKeyCount, *BindingDisplayName, *Sequence->GetName());
    return FNexusToolResult::Ok(Data, Summary);
}
