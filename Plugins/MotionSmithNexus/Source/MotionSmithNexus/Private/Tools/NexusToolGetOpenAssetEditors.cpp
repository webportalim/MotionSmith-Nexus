#include "Tools/NexusToolGetOpenAssetEditors.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "ILevelSequenceEditorToolkit.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "MovieSceneFwd.h"
#include "MovieSceneSequencePlayer.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolGetOpenAssetEditors::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));
    Schema->SetObjectField(TEXT("properties"), MakeShared<FJsonObject>());
    return Schema;
}

FNexusToolResult FNexusToolGetOpenAssetEditors::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor is not available."));
    }

    UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
    if (!AssetEditorSubsystem)
    {
        return FNexusToolResult::Fail(TEXT("AssetEditorSubsystem is not available."));
    }

    const TArray<UObject*> EditedAssets = AssetEditorSubsystem->GetAllEditedAssets();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    TArray<TSharedPtr<FJsonValue>> AssetList;

    ULevelSequence* ActiveLevelSequence = nullptr;
    TSharedPtr<ISequencer> ActiveSequencer;

    for (UObject* Asset : EditedAssets)
    {
        if (!Asset)
        {
            continue;
        }

        TSharedRef<FJsonObject> AssetObj = MakeShared<FJsonObject>();
        AssetObj->SetStringField(TEXT("asset_name"), Asset->GetName());
        AssetObj->SetStringField(TEXT("asset_class"), Asset->GetClass()->GetName());
        AssetObj->SetStringField(TEXT("package_name"), Asset->GetOutermost()->GetName());
        AssetObj->SetStringField(TEXT("object_path"), Asset->GetPathName());

        IAssetEditorInstance* Instance = AssetEditorSubsystem->FindEditorForAsset(Asset, false);
        if (Instance)
        {
            const FName EditorName = Instance->GetEditorName();
            AssetObj->SetStringField(TEXT("editor_name"), EditorName.ToString());

            if (ULevelSequence* LevelSeq = Cast<ULevelSequence>(Asset))
            {
                if (!ActiveLevelSequence)
                {
                    ActiveLevelSequence = LevelSeq;
                    if (EditorName == FName("LevelSequenceEditor"))
                    {
                        const ILevelSequenceEditorToolkit* Toolkit = static_cast<const ILevelSequenceEditorToolkit*>(Instance);
                        if (Toolkit)
                        {
                            ActiveSequencer = Toolkit->GetSequencer();
                        }
                    }
                }
            }
        }
        else
        {
            AssetObj->SetStringField(TEXT("editor_name"), TEXT("None"));
        }

        AssetList.Add(MakeShared<FJsonValueObject>(AssetObj));
    }

    Data->SetNumberField(TEXT("total_open_editors"), AssetList.Num());
    Data->SetArrayField(TEXT("open_assets"), AssetList);

    // Fallback: check LevelSequenceEditorBlueprintLibrary for focused sequence if not found in list
    if (!ActiveLevelSequence)
    {
        ActiveLevelSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
    }

    if (ActiveLevelSequence)
    {
        TSharedRef<FJsonObject> SeqObj = MakeShared<FJsonObject>();
        SeqObj->SetStringField(TEXT("sequence_name"), ActiveLevelSequence->GetName());
        SeqObj->SetStringField(TEXT("sequence_path"), ActiveLevelSequence->GetPathName());

        int32 PlayheadFrame = 0;
        double PlayheadSeconds = 0.0;
        FString DisplayRateStr = TEXT("Unknown");
        bool bIsPlaying = false;

        if (ActiveSequencer.IsValid())
        {
            const FQualifiedFrameTime GlobalTime = ActiveSequencer->GetGlobalTime();
            PlayheadFrame = GlobalTime.Time.FloorToFrame().Value;
            PlayheadSeconds = GlobalTime.AsSeconds();

            const FFrameRate DisplayRate = ActiveSequencer->GetFocusedDisplayRate();
            DisplayRateStr = FString::Printf(TEXT("%.2f fps (%d/%d)"), DisplayRate.AsDecimal(), DisplayRate.Numerator, DisplayRate.Denominator);
            bIsPlaying = (ActiveSequencer->GetPlaybackStatus() == EMovieScenePlayerStatus::Playing);
        }
        else
        {
            const FMovieSceneSequencePlaybackParams PlaybackParams = ULevelSequenceEditorBlueprintLibrary::GetGlobalPosition(EMovieSceneTimeUnit::DisplayRate);
            PlayheadFrame = PlaybackParams.Frame.FloorToFrame().Value;
            PlayheadSeconds = static_cast<double>(PlaybackParams.Time);

            if (const UMovieScene* MovieScene = ActiveLevelSequence->GetMovieScene())
            {
                const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
                DisplayRateStr = FString::Printf(TEXT("%.2f fps (%d/%d)"), DisplayRate.AsDecimal(), DisplayRate.Numerator, DisplayRate.Denominator);
            }
        }

        SeqObj->SetNumberField(TEXT("playhead_frame"), PlayheadFrame);
        SeqObj->SetNumberField(TEXT("playhead_seconds"), PlayheadSeconds);
        SeqObj->SetStringField(TEXT("display_rate"), DisplayRateStr);
        SeqObj->SetBoolField(TEXT("is_playing"), bIsPlaying);

        Data->SetObjectField(TEXT("active_sequence"), SeqObj);
    }
    else
    {
        Data->SetField(TEXT("active_sequence"), MakeShared<FJsonValueNull>());
    }

    FString Summary = FString::Printf(TEXT("Open asset editors: %d asset(s)."), AssetList.Num());
    if (ActiveLevelSequence && Data->HasTypedField<EJson::Object>(TEXT("active_sequence")))
    {
        const int32 Frame = Data->GetObjectField(TEXT("active_sequence"))->GetIntegerField(TEXT("playhead_frame"));
        Summary += FString::Printf(TEXT(" Active LevelSequence '%s' at playhead frame %d."), *ActiveLevelSequence->GetName(), Frame);
    }

    return FNexusToolResult::Ok(Data, Summary);
}
