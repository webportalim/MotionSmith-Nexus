#include "Tools/NexusToolGetSequenceSummary.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "MovieSceneSection.h"
#include "MovieSceneBinding.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneChannel.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolGetSequenceSummary::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SeqPathProp = MakeShared<FJsonObject>();
    SeqPathProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqPathProp->SetStringField(TEXT("description"), TEXT("Optional asset path of the LevelSequence to inspect (e.g. '/Game/Cinematics/LS_Main'). If omitted, the currently active or opened LevelSequence in the editor is used."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqPathProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

FNexusToolResult FNexusToolGetSequenceSummary::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString SequencePath;
    if (Arguments.IsValid())
    {
        Arguments->TryGetStringField(TEXT("sequence_path"), SequencePath);
        SequencePath = SequencePath.TrimStartAndEnd();
    }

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
        // 1. Try to find an open LevelSequence in the asset editor subsystem
        if (GEditor)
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
        }

        // 2. Fallback: look for an active LevelSequenceActor in the current editor world
        if (!TargetSequence && GEditor)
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

    TSharedRef<FJsonObject> ResultData = MakeShared<FJsonObject>();
    ResultData->SetStringField(TEXT("sequence_name"), TargetSequence->GetName());
    ResultData->SetStringField(TEXT("sequence_path"), TargetSequence->GetPathName());

    const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
    const FFrameRate TickResolution = MovieScene->GetTickResolution();
    ResultData->SetStringField(TEXT("display_rate"), FString::Printf(TEXT("%.2f fps (%d/%d)"), DisplayRate.AsDecimal(), DisplayRate.Numerator, DisplayRate.Denominator));
    ResultData->SetNumberField(TEXT("display_rate_numerator"), DisplayRate.Numerator);
    ResultData->SetNumberField(TEXT("display_rate_denominator"), DisplayRate.Denominator);
    ResultData->SetStringField(TEXT("tick_resolution"), FString::Printf(TEXT("%.2f fps (%d/%d)"), TickResolution.AsDecimal(), TickResolution.Numerator, TickResolution.Denominator));

    const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
    int32 StartFrame = 0;
    int32 EndFrame = 0;
    if (PlaybackRange.GetLowerBound().IsClosed())
    {
        StartFrame = PlaybackRange.GetLowerBound().GetValue().Value;
    }
    if (PlaybackRange.GetUpperBound().IsClosed())
    {
        EndFrame = PlaybackRange.GetUpperBound().GetValue().Value;
    }
    const int32 DurationFrames = FMath::Max(0, EndFrame - StartFrame);
    const double DurationSeconds = DisplayRate.AsDecimal() > 0.0 ? static_cast<double>(DurationFrames) / DisplayRate.AsDecimal() : 0.0;

    TSharedRef<FJsonObject> RangeObj = MakeShared<FJsonObject>();
    RangeObj->SetNumberField(TEXT("start_frame"), StartFrame);
    RangeObj->SetNumberField(TEXT("end_frame"), EndFrame);
    RangeObj->SetNumberField(TEXT("duration_frames"), DurationFrames);
    RangeObj->SetNumberField(TEXT("duration_seconds"), DurationSeconds);
    ResultData->SetObjectField(TEXT("playback_range"), RangeObj);

    int32 TotalTracksCount = 0;
    int32 TotalSectionsCount = 0;
    int32 TotalKeyCount = 0;

    // Helper lambda to process a single track
    auto ProcessTrack = [&TotalSectionsCount, &TotalKeyCount](UMovieSceneTrack* Track) -> TSharedPtr<FJsonObject>
    {
        if (!Track)
        {
            return nullptr;
        }

        TSharedRef<FJsonObject> TrackObj = MakeShared<FJsonObject>();
        TrackObj->SetStringField(TEXT("track_name"), Track->GetDisplayName().ToString());
        TrackObj->SetStringField(TEXT("track_class"), Track->GetClass()->GetName());

        const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
        TrackObj->SetNumberField(TEXT("section_count"), Sections.Num());
        TotalSectionsCount += Sections.Num();

        TArray<TSharedPtr<FJsonValue>> SectionsArray;
        for (const UMovieSceneSection* Section : Sections)
        {
            if (!Section)
            {
                continue;
            }

            TSharedRef<FJsonObject> SecObj = MakeShared<FJsonObject>();
            SecObj->SetStringField(TEXT("section_class"), Section->GetClass()->GetName());
            SecObj->SetNumberField(TEXT("row_index"), Section->GetRowIndex());
            SecObj->SetBoolField(TEXT("is_active"), Section->IsActive());

            const TRange<FFrameNumber> SecRange = Section->GetRange();
            int32 SecStart = SecRange.GetLowerBound().IsClosed() ? SecRange.GetLowerBound().GetValue().Value : 0;
            int32 SecEnd = SecRange.GetUpperBound().IsClosed() ? SecRange.GetUpperBound().GetValue().Value : 0;
            SecObj->SetNumberField(TEXT("start_frame"), SecStart);
            SecObj->SetNumberField(TEXT("end_frame"), SecEnd);

            int32 SecKeyCount = 0;
            for (const FMovieSceneChannelEntry& Entry : Section->GetChannelProxy().GetAllEntries())
            {
                for (const FMovieSceneChannel* Channel : Entry.GetChannels())
                {
                    if (Channel)
                    {
                        SecKeyCount += Channel->GetNumKeys();
                    }
                }
            }
            SecObj->SetNumberField(TEXT("key_count"), SecKeyCount);
            TotalKeyCount += SecKeyCount;

            SectionsArray.Add(MakeShared<FJsonValueObject>(SecObj));
        }
        TrackObj->SetArrayField(TEXT("sections"), SectionsArray);
        return TrackObj;
    };

    // 1. Process object bindings
    const TArray<FMovieSceneBinding>& Bindings = static_cast<const UMovieScene*>(MovieScene)->GetBindings();
    ResultData->SetNumberField(TEXT("total_bindings"), Bindings.Num());

    TArray<TSharedPtr<FJsonValue>> BindingsArray;
    for (const FMovieSceneBinding& Binding : Bindings)
    {
        TSharedRef<FJsonObject> BindingObj = MakeShared<FJsonObject>();
        const FGuid BindingId = Binding.GetObjectGuid();
        BindingObj->SetStringField(TEXT("binding_id"), BindingId.ToString());
        BindingObj->SetStringField(TEXT("object_name"), MovieScene->GetObjectDisplayName(BindingId).ToString());

        const TArray<UMovieSceneTrack*>& Tracks = Binding.GetTracks();
        TotalTracksCount += Tracks.Num();
        BindingObj->SetNumberField(TEXT("track_count"), Tracks.Num());

        TArray<TSharedPtr<FJsonValue>> TracksArray;
        for (UMovieSceneTrack* Track : Tracks)
        {
            TSharedPtr<FJsonObject> TrackObj = ProcessTrack(Track);
            if (TrackObj.IsValid())
            {
                TracksArray.Add(MakeShared<FJsonValueObject>(TrackObj));
            }
        }
        BindingObj->SetArrayField(TEXT("tracks"), TracksArray);

        BindingsArray.Add(MakeShared<FJsonValueObject>(BindingObj));
    }
    ResultData->SetArrayField(TEXT("bindings"), BindingsArray);

    // 2. Process root (unbound) tracks (e.g. Camera Cuts, Cinematic Shots, Audio)
    const TArray<UMovieSceneTrack*>& RootTracks = MovieScene->GetTracks();
    TotalTracksCount += RootTracks.Num();
    TArray<TSharedPtr<FJsonValue>> RootTracksArray;
    for (UMovieSceneTrack* Track : RootTracks)
    {
        TSharedPtr<FJsonObject> TrackObj = ProcessTrack(Track);
        if (TrackObj.IsValid())
        {
            RootTracksArray.Add(MakeShared<FJsonValueObject>(TrackObj));
        }
    }
    // The camera cut track is stored separately from GetTracks().
    if (UMovieSceneTrack* CameraCutTrack = MovieScene->GetCameraCutTrack())
    {
        ++TotalTracksCount;
        if (TSharedPtr<FJsonObject> TrackObj = ProcessTrack(CameraCutTrack))
        {
            RootTracksArray.Add(MakeShared<FJsonValueObject>(TrackObj));
        }
    }
    ResultData->SetArrayField(TEXT("root_tracks"), RootTracksArray);

    ResultData->SetNumberField(TEXT("total_tracks"), TotalTracksCount);
    ResultData->SetNumberField(TEXT("total_sections"), TotalSectionsCount);
    ResultData->SetNumberField(TEXT("total_keys"), TotalKeyCount);

    return FNexusToolResult::Ok(ResultData);
}
