#include "Tools/NexusToolAddTransformKeyframe.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "MovieSceneSection.h"
#include "MovieSceneBinding.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "EngineUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolAddTransformKeyframe::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SeqPathProp = MakeShared<FJsonObject>();
    SeqPathProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqPathProp->SetStringField(TEXT("description"), TEXT("Optional asset path of the LevelSequence to modify (e.g. '/Game/Cinematics/LS_Main'). If omitted, the currently active or opened LevelSequence in the editor is used."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqPathProp);

    TSharedPtr<FJsonObject> BindingProp = MakeShared<FJsonObject>();
    BindingProp->SetStringField(TEXT("type"), TEXT("string"));
    BindingProp->SetStringField(TEXT("description"), TEXT("Actor label, actor name, or MovieScene binding GUID to add keyframes to."));
    Properties->SetObjectField(TEXT("binding"), BindingProp);

    TSharedPtr<FJsonObject> FrameProp = MakeShared<FJsonObject>();
    FrameProp->SetStringField(TEXT("type"), TEXT("number"));
    FrameProp->SetStringField(TEXT("description"), TEXT("Display frame number where keyframes should be added or updated."));
    Properties->SetObjectField(TEXT("frame"), FrameProp);

    TSharedPtr<FJsonObject> LocationProp = MakeShared<FJsonObject>();
    LocationProp->SetStringField(TEXT("type"), TEXT("object"));
    LocationProp->SetStringField(TEXT("description"), TEXT("Optional location {x, y, z} in Unreal world coordinates."));
    Properties->SetObjectField(TEXT("location"), LocationProp);

    TSharedPtr<FJsonObject> RotationProp = MakeShared<FJsonObject>();
    RotationProp->SetStringField(TEXT("type"), TEXT("object"));
    RotationProp->SetStringField(TEXT("description"), TEXT("Optional rotation {pitch, yaw, roll} or {x, y, z} in degrees."));
    Properties->SetObjectField(TEXT("rotation"), RotationProp);

    TSharedPtr<FJsonObject> ScaleProp = MakeShared<FJsonObject>();
    ScaleProp->SetStringField(TEXT("type"), TEXT("object"));
    ScaleProp->SetStringField(TEXT("description"), TEXT("Optional 3D scale {x, y, z} or uniform scale number."));
    Properties->SetObjectField(TEXT("scale"), ScaleProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("binding")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("frame")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("binding"), TEXT("actor"));
    return Schema;
}

FNexusToolResult FNexusToolAddTransformKeyframe::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    if (!Arguments.IsValid())
    {
        return FNexusToolResult::Fail(TEXT("Missing arguments. 'binding' and 'frame' are required."));
    }

    FString BindingStr;
    if (!INexusEditorTool::TryGetArgument(Arguments, TEXT("binding"), TEXT("actor"), BindingStr) || BindingStr.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("Parameter 'binding' is required and must specify an actor label or binding ID."));
    }
    BindingStr = BindingStr.TrimStartAndEnd();

    double FrameDouble = 0.0;
    if (!Arguments->TryGetNumberField(TEXT("frame"), FrameDouble))
    {
        return FNexusToolResult::Fail(TEXT("Parameter 'frame' is required and must be a number."));
    }
    const int32 FrameNumber = FMath::RoundToInt(FrameDouble);

    // Extract Location
    double LocX = 0.0, LocY = 0.0, LocZ = 0.0;
    bool bHasLocX = false, bHasLocY = false, bHasLocZ = false;
    const TSharedPtr<FJsonObject>* LocObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("location"), LocObj) && LocObj && LocObj->IsValid())
    {
        bHasLocX = (*LocObj)->TryGetNumberField(TEXT("x"), LocX);
        bHasLocY = (*LocObj)->TryGetNumberField(TEXT("y"), LocY);
        bHasLocZ = (*LocObj)->TryGetNumberField(TEXT("z"), LocZ);
    }

    // Extract Rotation: accept pitch/yaw/roll or x/y/z or rx/ry/rz
    // Note: in UE Euler rotation: X = Roll, Y = Pitch, Z = Yaw
    double Roll = 0.0, Pitch = 0.0, Yaw = 0.0;
    bool bHasRoll = false, bHasPitch = false, bHasYaw = false;
    const TSharedPtr<FJsonObject>* RotObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("rotation"), RotObj) && RotObj && RotObj->IsValid())
    {
        bHasRoll = (*RotObj)->TryGetNumberField(TEXT("roll"), Roll) || (*RotObj)->TryGetNumberField(TEXT("x"), Roll) || (*RotObj)->TryGetNumberField(TEXT("rx"), Roll);
        bHasPitch = (*RotObj)->TryGetNumberField(TEXT("pitch"), Pitch) || (*RotObj)->TryGetNumberField(TEXT("y"), Pitch) || (*RotObj)->TryGetNumberField(TEXT("ry"), Pitch);
        bHasYaw = (*RotObj)->TryGetNumberField(TEXT("yaw"), Yaw) || (*RotObj)->TryGetNumberField(TEXT("z"), Yaw) || (*RotObj)->TryGetNumberField(TEXT("rz"), Yaw);
    }

    // Extract Scale: accept object {x, y, z} or uniform number
    double ScaleX = 1.0, ScaleY = 1.0, ScaleZ = 1.0;
    bool bHasScaleX = false, bHasScaleY = false, bHasScaleZ = false;
    const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("scale"), ScaleObj) && ScaleObj && ScaleObj->IsValid())
    {
        bHasScaleX = (*ScaleObj)->TryGetNumberField(TEXT("x"), ScaleX);
        bHasScaleY = (*ScaleObj)->TryGetNumberField(TEXT("y"), ScaleY);
        bHasScaleZ = (*ScaleObj)->TryGetNumberField(TEXT("z"), ScaleZ);
    }
    else
    {
        double UniformScale = 1.0;
        if (Arguments->TryGetNumberField(TEXT("scale"), UniformScale))
        {
            ScaleX = ScaleY = ScaleZ = UniformScale;
            bHasScaleX = bHasScaleY = bHasScaleZ = true;
        }
    }

    const bool bHasAnyTransform = (bHasLocX || bHasLocY || bHasLocZ || bHasRoll || bHasPitch || bHasYaw || bHasScaleX || bHasScaleY || bHasScaleZ);
    if (!bHasAnyTransform)
    {
        return FNexusToolResult::Fail(TEXT("At least one transform component ('location', 'rotation', or 'scale') must be provided with numerical values."));
    }

    // Resolve LevelSequence
    FString SequencePath;
    Arguments->TryGetStringField(TEXT("sequence_path"), SequencePath);
    SequencePath = SequencePath.TrimStartAndEnd();

    ULevelSequence* TargetSequence = nullptr;
    if (!SequencePath.IsEmpty())
    {
        TargetSequence = Cast<ULevelSequence>(FSoftObjectPath(SequencePath).TryLoad());
        if (!TargetSequence)
        {
            TargetSequence = LoadObject<ULevelSequence>(nullptr, *SequencePath);
        }

        if (!TargetSequence)
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Could not find or load LevelSequence at '%s'."), *SequencePath));
        }
    }
    else
    {
        // 1. Try to find open LevelSequence in the asset editor subsystem
        if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
        {
            const TArray<UObject*> EditedAssets = AssetEditorSubsystem->GetAllEditedAssets();
            for (UObject* EditedAsset : EditedAssets)
            {
                if (ULevelSequence* OpenSeq = Cast<ULevelSequence>(EditedAsset))
                {
                    TargetSequence = OpenSeq;
                    break;
                }
            }
        }

        // 2. Fallback: look for an active LevelSequenceActor in current editor world
        if (!TargetSequence)
        {
            if (const UWorld* World = GEditor->GetEditorWorldContext().World())
            {
                for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
                {
                    const ALevelSequenceActor* LSActor = *It;
                    if (LSActor && LSActor->GetSequence())
                    {
                        TargetSequence = Cast<ULevelSequence>(LSActor->GetSequence());
                        if (TargetSequence)
                        {
                            break;
                        }
                    }
                }
            }
        }

        if (!TargetSequence)
        {
            return FNexusToolResult::Fail(TEXT("No active or open LevelSequence found. Please specify 'sequence_path' or open a LevelSequence in the editor."));
        }
    }

    UMovieScene* MovieScene = TargetSequence->GetMovieScene();
    if (!MovieScene)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("LevelSequence '%s' has no valid MovieScene."), *TargetSequence->GetName()));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();

    // Resolve Binding GUID and Bound Actor
    FGuid TargetBindingGuid;
    AActor* BoundActor = nullptr;

    // A. Check if input is a valid GUID matching an existing binding
    FGuid ParsedGuid;
    if (FGuid::Parse(BindingStr, ParsedGuid) && ParsedGuid.IsValid())
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            if (Binding.GetObjectGuid() == ParsedGuid)
            {
                TargetBindingGuid = ParsedGuid;
                break;
            }
        }
    }

    // B. Check if input matches display name of an existing binding
    if (!TargetBindingGuid.IsValid())
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            const FString DisplayName = MovieScene->GetObjectDisplayName(Binding.GetObjectGuid()).ToString();
            if (DisplayName.Equals(BindingStr, ESearchCase::IgnoreCase))
            {
                TargetBindingGuid = Binding.GetObjectGuid();
                break;
            }
        }
    }

    // Search for matching Actor in the current level
    if (World)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            AActor* Actor = *It;
            if (Actor && (Actor->GetActorLabel().Equals(BindingStr, ESearchCase::IgnoreCase) ||
                          Actor->GetName().Equals(BindingStr, ESearchCase::IgnoreCase) ||
                          Actor->GetPathName().Equals(BindingStr, ESearchCase::IgnoreCase)))
            {
                BoundActor = Actor;
                break;
            }
        }
    }

    // C. If binding wasn't found in MovieScene, add possessable binding from matching actor
    if (!TargetBindingGuid.IsValid())
    {
        if (BoundActor)
        {
            TargetSequence->Modify();
            MovieScene->Modify();
            TargetBindingGuid = MovieScene->AddPossessable(BoundActor->GetActorLabel(), BoundActor->GetClass());
            TargetSequence->BindPossessableObject(TargetBindingGuid, *BoundActor, World ? World : BoundActor->GetWorld());
        }
        else
        {
            return FNexusToolResult::Fail(FString::Printf(
                TEXT("Could not find binding or level actor matching '%s' in sequence or active level."), *BindingStr));
        }
    }

    // If binding was found in MovieScene but actor not resolved yet, attempt to find actor by display name
    if (!BoundActor && World && TargetBindingGuid.IsValid())
    {
        const FString DisplayName = MovieScene->GetObjectDisplayName(TargetBindingGuid).ToString();
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            AActor* Actor = *It;
            if (Actor && (Actor->GetActorLabel().Equals(DisplayName, ESearchCase::IgnoreCase) ||
                          Actor->GetName().Equals(DisplayName, ESearchCase::IgnoreCase)))
            {
                BoundActor = Actor;
                break;
            }
        }
    }

    // Resolve or create 3D Transform track
    UMovieScene3DTransformTrack* TransformTrack = Cast<UMovieScene3DTransformTrack>(
        MovieScene->FindTrack(UMovieScene3DTransformTrack::StaticClass(), TargetBindingGuid, TEXT("Transform")));
    if (!TransformTrack)
    {
        TransformTrack = MovieScene->FindTrack<UMovieScene3DTransformTrack>(TargetBindingGuid);
    }
    if (!TransformTrack)
    {
        MovieScene->Modify();
        TransformTrack = Cast<UMovieScene3DTransformTrack>(
            MovieScene->AddTrack(UMovieScene3DTransformTrack::StaticClass(), TargetBindingGuid));
    }
    if (!TransformTrack)
    {
        return FNexusToolResult::Fail(TEXT("Failed to find or create 3D Transform track on binding."));
    }

    // Resolve or create 3D Transform section
    UMovieScene3DTransformSection* TransformSection = nullptr;
    bool bCreatedSection = false;
    const TArray<UMovieSceneSection*>& ExistingSections = TransformTrack->GetAllSections();
    for (UMovieSceneSection* Sec : ExistingSections)
    {
        if (UMovieScene3DTransformSection* TransSec = Cast<UMovieScene3DTransformSection>(Sec))
        {
            TransformSection = TransSec;
            break;
        }
    }

    if (!TransformSection)
    {
        TransformTrack->Modify();
        TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
        if (TransformSection)
        {
            TransformSection->SetRange(TRange<FFrameNumber>::All());
            TransformTrack->AddSection(*TransformSection);
            bCreatedSection = true;
        }
    }

    if (!TransformSection)
    {
        return FNexusToolResult::Fail(TEXT("Failed to find or create 3D Transform section on track."));
    }

    // Modify all modified UObjects before applying changes
    TargetSequence->Modify();
    MovieScene->Modify();
    TransformTrack->Modify();
    TransformSection->Modify();
    if (BoundActor)
    {
        BoundActor->Modify();
    }

    // Calculate Key Time in tick resolution
    const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
    const FFrameRate TickResolution = MovieScene->GetTickResolution();
    FFrameNumber KeyTime;
    if (DisplayRate.IsValid() && TickResolution.IsValid())
    {
        KeyTime = FFrameRate::TransformTime(FFrameTime(FrameNumber), DisplayRate, TickResolution).RoundToFrame();
    }
    else
    {
        KeyTime = FFrameNumber(FrameNumber);
    }

    // Ensure section range covers the keyframe
    const TRange<FFrameNumber> CurrentSectionRange = TransformSection->GetRange();
    if (!CurrentSectionRange.Contains(KeyTime)) // an unbounded range contains every frame
    {
        TransformSection->SetRange(TRange<FFrameNumber>::Hull(CurrentSectionRange, TRange<FFrameNumber>(KeyTime, KeyTime + 1)));
    }

    // Access double channels from ChannelProxy:
    // 0..2: Location X, Y, Z
    // 3..5: Rotation Roll (X), Pitch (Y), Yaw (Z)
    // 6..8: Scale X, Y, Z
    FMovieSceneChannelProxy& Proxy = TransformSection->GetChannelProxy();
    TArrayView<FMovieSceneDoubleChannel*> DoubleChannels = Proxy.GetChannels<FMovieSceneDoubleChannel>();
    if (DoubleChannels.Num() < 9)
    {
        return FNexusToolResult::Fail(FString::Printf(
            TEXT("Transform section channel proxy did not provide 9 double channels (found %d)."), DoubleChannels.Num()));
    }

    // If section was freshly created and we have the bound actor, initialize defaults to actor's current transform
    if (bCreatedSection && BoundActor)
    {
        const FTransform ActorTransform = BoundActor->GetActorTransform();
        const FVector CurLoc = ActorTransform.GetLocation();
        const FVector CurRot = ActorTransform.GetRotation().Euler();
        const FVector CurScale = ActorTransform.GetScale3D();

        DoubleChannels[0]->SetDefault(CurLoc.X);
        DoubleChannels[1]->SetDefault(CurLoc.Y);
        DoubleChannels[2]->SetDefault(CurLoc.Z);

        DoubleChannels[3]->SetDefault(CurRot.X);
        DoubleChannels[4]->SetDefault(CurRot.Y);
        DoubleChannels[5]->SetDefault(CurRot.Z);

        DoubleChannels[6]->SetDefault(CurScale.X);
        DoubleChannels[7]->SetDefault(CurScale.Y);
        DoubleChannels[8]->SetDefault(CurScale.Z);
    }

    // Add or update keys on relevant channels
    int32 KeyedChannelsCount = 0;

    if (bHasLocX) { DoubleChannels[0]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(LocX)); ++KeyedChannelsCount; }
    if (bHasLocY) { DoubleChannels[1]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(LocY)); ++KeyedChannelsCount; }
    if (bHasLocZ) { DoubleChannels[2]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(LocZ)); ++KeyedChannelsCount; }

    if (bHasRoll)  { DoubleChannels[3]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(Roll)); ++KeyedChannelsCount; }
    if (bHasPitch) { DoubleChannels[4]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(Pitch)); ++KeyedChannelsCount; }
    if (bHasYaw)   { DoubleChannels[5]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(Yaw)); ++KeyedChannelsCount; }

    if (bHasScaleX) { DoubleChannels[6]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(ScaleX)); ++KeyedChannelsCount; }
    if (bHasScaleY) { DoubleChannels[7]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(ScaleY)); ++KeyedChannelsCount; }
    if (bHasScaleZ) { DoubleChannels[8]->GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(ScaleZ)); ++KeyedChannelsCount; }

    MovieScene->MarkAsChanged();
    TargetSequence->MarkPackageDirty();

    // Build return payload
    TSharedRef<FJsonObject> ResultData = MakeShared<FJsonObject>();
    ResultData->SetStringField(TEXT("sequence_path"), TargetSequence->GetPathName());
    ResultData->SetStringField(TEXT("binding_id"), TargetBindingGuid.ToString());
    ResultData->SetStringField(TEXT("object_name"), MovieScene->GetObjectDisplayName(TargetBindingGuid).ToString());
    ResultData->SetNumberField(TEXT("frame"), FrameNumber);
    ResultData->SetNumberField(TEXT("tick_time"), KeyTime.Value);
    ResultData->SetNumberField(TEXT("channels_keyed"), KeyedChannelsCount);

    TSharedRef<FJsonObject> KeyedValues = MakeShared<FJsonObject>();
    if (bHasLocX || bHasLocY || bHasLocZ)
    {
        TSharedRef<FJsonObject> LObj = MakeShared<FJsonObject>();
        if (bHasLocX) LObj->SetNumberField(TEXT("x"), LocX);
        if (bHasLocY) LObj->SetNumberField(TEXT("y"), LocY);
        if (bHasLocZ) LObj->SetNumberField(TEXT("z"), LocZ);
        KeyedValues->SetObjectField(TEXT("location"), LObj);
    }
    if (bHasRoll || bHasPitch || bHasYaw)
    {
        TSharedRef<FJsonObject> RObj = MakeShared<FJsonObject>();
        if (bHasRoll) RObj->SetNumberField(TEXT("roll"), Roll);
        if (bHasPitch) RObj->SetNumberField(TEXT("pitch"), Pitch);
        if (bHasYaw) RObj->SetNumberField(TEXT("yaw"), Yaw);
        KeyedValues->SetObjectField(TEXT("rotation"), RObj);
    }
    if (bHasScaleX || bHasScaleY || bHasScaleZ)
    {
        TSharedRef<FJsonObject> SObj = MakeShared<FJsonObject>();
        if (bHasScaleX) SObj->SetNumberField(TEXT("x"), ScaleX);
        if (bHasScaleY) SObj->SetNumberField(TEXT("y"), ScaleY);
        if (bHasScaleZ) SObj->SetNumberField(TEXT("z"), ScaleZ);
        KeyedValues->SetObjectField(TEXT("scale"), SObj);
    }
    ResultData->SetObjectField(TEXT("keyed_values"), KeyedValues);

    const FString Summary = FString::Printf(TEXT("Added %d transform key(s) to '%s' at frame %d."),
        KeyedChannelsCount, *MovieScene->GetObjectDisplayName(TargetBindingGuid).ToString(), FrameNumber);
    return FNexusToolResult::Ok(ResultData, Summary);
}

FNexusToolResult FNexusToolAddTransformKeyframe::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    if (!Arguments.IsValid())
    {
        return FNexusToolResult::Fail(TEXT("Missing arguments. 'binding' and 'frame' are required."));
    }

    FString BindingStr;
    if (!INexusEditorTool::TryGetArgument(Arguments, TEXT("binding"), TEXT("actor"), BindingStr) || BindingStr.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("Parameter 'binding' is required and must specify an actor label or binding ID."));
    }
    BindingStr = BindingStr.TrimStartAndEnd();

    double FrameDouble = 0.0;
    if (!Arguments->TryGetNumberField(TEXT("frame"), FrameDouble))
    {
        return FNexusToolResult::Fail(TEXT("Parameter 'frame' is required and must be a number."));
    }
    const int32 FrameNumber = FMath::RoundToInt(FrameDouble);

    // Extract Location
    double LocX = 0.0, LocY = 0.0, LocZ = 0.0;
    bool bHasLocX = false, bHasLocY = false, bHasLocZ = false;
    const TSharedPtr<FJsonObject>* LocObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("location"), LocObj) && LocObj && LocObj->IsValid())
    {
        bHasLocX = (*LocObj)->TryGetNumberField(TEXT("x"), LocX);
        bHasLocY = (*LocObj)->TryGetNumberField(TEXT("y"), LocY);
        bHasLocZ = (*LocObj)->TryGetNumberField(TEXT("z"), LocZ);
    }

    // Extract Rotation
    double Roll = 0.0, Pitch = 0.0, Yaw = 0.0;
    bool bHasRoll = false, bHasPitch = false, bHasYaw = false;
    const TSharedPtr<FJsonObject>* RotObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("rotation"), RotObj) && RotObj && RotObj->IsValid())
    {
        bHasRoll = (*RotObj)->TryGetNumberField(TEXT("roll"), Roll) || (*RotObj)->TryGetNumberField(TEXT("x"), Roll) || (*RotObj)->TryGetNumberField(TEXT("rx"), Roll);
        bHasPitch = (*RotObj)->TryGetNumberField(TEXT("pitch"), Pitch) || (*RotObj)->TryGetNumberField(TEXT("y"), Pitch) || (*RotObj)->TryGetNumberField(TEXT("ry"), Pitch);
        bHasYaw = (*RotObj)->TryGetNumberField(TEXT("yaw"), Yaw) || (*RotObj)->TryGetNumberField(TEXT("z"), Yaw) || (*RotObj)->TryGetNumberField(TEXT("rz"), Yaw);
    }

    // Extract Scale
    double ScaleX = 1.0, ScaleY = 1.0, ScaleZ = 1.0;
    bool bHasScaleX = false, bHasScaleY = false, bHasScaleZ = false;
    const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("scale"), ScaleObj) && ScaleObj && ScaleObj->IsValid())
    {
        bHasScaleX = (*ScaleObj)->TryGetNumberField(TEXT("x"), ScaleX);
        bHasScaleY = (*ScaleObj)->TryGetNumberField(TEXT("y"), ScaleY);
        bHasScaleZ = (*ScaleObj)->TryGetNumberField(TEXT("z"), ScaleZ);
    }
    else
    {
        double UniformScale = 1.0;
        if (Arguments->TryGetNumberField(TEXT("scale"), UniformScale))
        {
            ScaleX = ScaleY = ScaleZ = UniformScale;
            bHasScaleX = bHasScaleY = bHasScaleZ = true;
        }
    }

    const bool bHasAnyTransform = (bHasLocX || bHasLocY || bHasLocZ || bHasRoll || bHasPitch || bHasYaw || bHasScaleX || bHasScaleY || bHasScaleZ);
    if (!bHasAnyTransform)
    {
        return FNexusToolResult::Fail(TEXT("At least one transform component ('location', 'rotation', or 'scale') must be provided with numerical values."));
    }

    // Resolve LevelSequence
    FString SequencePath;
    Arguments->TryGetStringField(TEXT("sequence_path"), SequencePath);
    SequencePath = SequencePath.TrimStartAndEnd();

    ULevelSequence* TargetSequence = nullptr;
    if (!SequencePath.IsEmpty())
    {
        TargetSequence = Cast<ULevelSequence>(FSoftObjectPath(SequencePath).TryLoad());
        if (!TargetSequence)
        {
            TargetSequence = LoadObject<ULevelSequence>(nullptr, *SequencePath);
        }
        if (!TargetSequence)
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Could not find or load LevelSequence at '%s'."), *SequencePath));
        }
    }
    else
    {
        if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
        {
            const TArray<UObject*> EditedAssets = AssetEditorSubsystem->GetAllEditedAssets();
            for (UObject* EditedAsset : EditedAssets)
            {
                if (ULevelSequence* OpenSeq = Cast<ULevelSequence>(EditedAsset))
                {
                    TargetSequence = OpenSeq;
                    break;
                }
            }
        }
        if (!TargetSequence)
        {
            if (const UWorld* World = GEditor->GetEditorWorldContext().World())
            {
                for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
                {
                    const ALevelSequenceActor* LSActor = *It;
                    if (LSActor && LSActor->GetSequence())
                    {
                        TargetSequence = Cast<ULevelSequence>(LSActor->GetSequence());
                        if (TargetSequence)
                        {
                            break;
                        }
                    }
                }
            }
        }
        if (!TargetSequence)
        {
            return FNexusToolResult::Fail(TEXT("No active or open LevelSequence found. Please specify 'sequence_path' or open a LevelSequence in the editor."));
        }
    }

    UMovieScene* MovieScene = TargetSequence->GetMovieScene();
    if (!MovieScene)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("LevelSequence '%s' has no valid MovieScene."), *TargetSequence->GetName()));
    }

    FString TargetDisplayName = BindingStr;
    FGuid ParsedGuid;
    if (FGuid::Parse(BindingStr, ParsedGuid) && ParsedGuid.IsValid())
    {
        for (const FMovieSceneBinding& Binding : static_cast<const UMovieScene*>(MovieScene)->GetBindings())
        {
            if (Binding.GetObjectGuid() == ParsedGuid)
            {
                TargetDisplayName = MovieScene->GetObjectDisplayName(ParsedGuid).ToString();
                break;
            }
        }
    }

    TSharedRef<FJsonObject> KeyedValues = MakeShared<FJsonObject>();
    int32 KeyedCount = 0;
    if (bHasLocX || bHasLocY || bHasLocZ)
    {
        TSharedRef<FJsonObject> LObj = MakeShared<FJsonObject>();
        if (bHasLocX) { LObj->SetNumberField(TEXT("x"), LocX); ++KeyedCount; }
        if (bHasLocY) { LObj->SetNumberField(TEXT("y"), LocY); ++KeyedCount; }
        if (bHasLocZ) { LObj->SetNumberField(TEXT("z"), LocZ); ++KeyedCount; }
        KeyedValues->SetObjectField(TEXT("location"), LObj);
    }
    if (bHasRoll || bHasPitch || bHasYaw)
    {
        TSharedRef<FJsonObject> RObj = MakeShared<FJsonObject>();
        if (bHasRoll) { RObj->SetNumberField(TEXT("roll"), Roll); ++KeyedCount; }
        if (bHasPitch) { RObj->SetNumberField(TEXT("pitch"), Pitch); ++KeyedCount; }
        if (bHasYaw) { RObj->SetNumberField(TEXT("yaw"), Yaw); ++KeyedCount; }
        KeyedValues->SetObjectField(TEXT("rotation"), RObj);
    }
    if (bHasScaleX || bHasScaleY || bHasScaleZ)
    {
        TSharedRef<FJsonObject> SObj = MakeShared<FJsonObject>();
        if (bHasScaleX) { SObj->SetNumberField(TEXT("x"), ScaleX); ++KeyedCount; }
        if (bHasScaleY) { SObj->SetNumberField(TEXT("y"), ScaleY); ++KeyedCount; }
        if (bHasScaleZ) { SObj->SetNumberField(TEXT("z"), ScaleZ); ++KeyedCount; }
        KeyedValues->SetObjectField(TEXT("scale"), SObj);
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), FString::Printf(TEXT("%s (frame %d)"), *TargetDisplayName, FrameNumber));
    Change->SetStringField(TEXT("field"), TEXT("transform_keyframe"));
    Change->SetObjectField(TEXT("after"), KeyedValues);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString PreviewSummary = FString::Printf(TEXT("Preview: would add/update %d transform key(s) on '%s' at frame %d."),
        KeyedCount, *TargetDisplayName, FrameNumber);
    return FNexusToolResult::Ok(RootData, PreviewSummary);
}

