#include "Tools/NexusToolGetNiagaraSummary.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitter.h"
#include "NiagaraCommon.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSourceBase.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraTypes.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "AssetRegistry/AssetData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"
#include "Modules/ModuleManager.h"

TSharedPtr<FJsonObject> FNexusToolGetNiagaraSummary::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> AssetPathProp = MakeShared<FJsonObject>();
    AssetPathProp->SetStringField(TEXT("type"), TEXT("string"));
    AssetPathProp->SetStringField(TEXT("description"), TEXT("Optional package path or object path of the Niagara System or Emitter asset (e.g. '/Game/Effects/NS_Fire'). If omitted, checks currently open Niagara asset in asset editors or Content Browser selection."));
    Properties->SetObjectField(TEXT("asset_path"), AssetPathProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    INexusEditorTool::AddArgumentAlias(Schema, TEXT("asset_path"), TEXT("niagara_path"));
    return Schema;
}

FNexusToolResult FNexusToolGetNiagaraSummary::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString AssetPath;
    if (Arguments.IsValid())
    {
        INexusEditorTool::TryGetArgument(Arguments, TEXT("asset_path"), TEXT("niagara_path"), AssetPath);
        AssetPath = AssetPath.TrimStartAndEnd();
    }

    UNiagaraSystem* System = nullptr;
    UNiagaraEmitter* Emitter = nullptr;

    if (!AssetPath.IsEmpty())
    {
        UObject* LoadedObj = FSoftObjectPath(AssetPath).TryLoad();
        if (!LoadedObj)
        {
            LoadedObj = LoadObject<UObject>(nullptr, *AssetPath);
        }

        if (LoadedObj)
        {
            System = Cast<UNiagaraSystem>(LoadedObj);
            Emitter = Cast<UNiagaraEmitter>(LoadedObj);
        }

        if (!System && !Emitter)
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Could not find or load Niagara System or Emitter at '%s'."), *AssetPath));
        }
    }
    else
    {
        // 1. Check open asset editors
        if (GEditor)
        {
            if (UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
            {
                for (UObject* Asset : Subsystem->GetAllEditedAssets())
                {
                    if (UNiagaraSystem* OpenSys = Cast<UNiagaraSystem>(Asset))
                    {
                        System = OpenSys;
                        break;
                    }
                    if (UNiagaraEmitter* OpenEmit = Cast<UNiagaraEmitter>(Asset))
                    {
                        Emitter = OpenEmit;
                        break;
                    }
                }
            }
        }

        // 2. Fallback: check Content Browser selection
        if (!System && !Emitter && FModuleManager::Get().IsModuleLoaded("ContentBrowser"))
        {
            FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
            TArray<FAssetData> SelectedAssets;
            ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);
            for (const FAssetData& AssetData : SelectedAssets)
            {
                UObject* Asset = AssetData.GetAsset();
                if (UNiagaraSystem* SelectedSys = Cast<UNiagaraSystem>(Asset))
                {
                    System = SelectedSys;
                    break;
                }
                if (UNiagaraEmitter* SelectedEmit = Cast<UNiagaraEmitter>(Asset))
                {
                    Emitter = SelectedEmit;
                    break;
                }
            }
        }

        if (!System && !Emitter)
        {
            return FNexusToolResult::Fail(TEXT("No Niagara System or Emitter specified and none open or selected in the editor. Please provide 'asset_path'."));
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    UObject* TargetObj = System ? static_cast<UObject*>(System) : static_cast<UObject*>(Emitter);
    Data->SetStringField(TEXT("asset_name"), TargetObj->GetName());
    Data->SetStringField(TEXT("asset_path"), TargetObj->GetPathName());
    Data->SetStringField(TEXT("class"), TargetObj->GetClass()->GetName());
    Data->SetBoolField(TEXT("is_system"), System != nullptr);

    // Helper lambda to populate emitter details
    auto PopulateEmitterData = [](const FString& EmitterName, const FString& EmitterId, bool bIsEnabled, const FVersionedNiagaraEmitterData* EmitterData) -> TSharedRef<FJsonObject>
    {
        TSharedRef<FJsonObject> EmitterObj = MakeShared<FJsonObject>();
        EmitterObj->SetStringField(TEXT("name"), EmitterName);
        if (!EmitterId.IsEmpty())
        {
            EmitterObj->SetStringField(TEXT("id"), EmitterId);
        }
        EmitterObj->SetBoolField(TEXT("is_enabled"), bIsEnabled);

        if (EmitterData)
        {
            FString SimTargetStr = (EmitterData->SimTarget == ENiagaraSimTarget::CPUSim) ? TEXT("CPUSim") : TEXT("GPUComputeSim");
            EmitterObj->SetStringField(TEXT("sim_target"), SimTargetStr);
            EmitterObj->SetBoolField(TEXT("local_space"), EmitterData->bLocalSpace);
            EmitterObj->SetBoolField(TEXT("determinism"), EmitterData->bDeterminism);

            // Renderers
            TArray<TSharedPtr<FJsonValue>> RenderersArray;
            for (const UNiagaraRendererProperties* Renderer : EmitterData->GetRenderers())
            {
                if (Renderer)
                {
                    TSharedRef<FJsonObject> RendObj = MakeShared<FJsonObject>();
                    RendObj->SetStringField(TEXT("class"), Renderer->GetClass()->GetName());
                    RendObj->SetBoolField(TEXT("is_enabled"), Renderer->GetIsEnabled());
                    RenderersArray.Add(MakeShared<FJsonValueObject>(RendObj));
                }
            }
            EmitterObj->SetArrayField(TEXT("renderers"), RenderersArray);

            // Stages
            TArray<TSharedPtr<FJsonValue>> StagesArray;
            if (EmitterData->SpawnScriptProps.Script)
            {
                TSharedRef<FJsonObject> StageObj = MakeShared<FJsonObject>();
                StageObj->SetStringField(TEXT("stage"), TEXT("SpawnScript"));
                StageObj->SetStringField(TEXT("usage"), TEXT("ParticleSpawn"));
                StagesArray.Add(MakeShared<FJsonValueObject>(StageObj));
            }
            if (EmitterData->UpdateScriptProps.Script)
            {
                TSharedRef<FJsonObject> StageObj = MakeShared<FJsonObject>();
                StageObj->SetStringField(TEXT("stage"), TEXT("UpdateScript"));
                StageObj->SetStringField(TEXT("usage"), TEXT("ParticleUpdate"));
                StagesArray.Add(MakeShared<FJsonValueObject>(StageObj));
            }
            if (EmitterData->EmitterUpdateScriptProps.Script)
            {
                TSharedRef<FJsonObject> StageObj = MakeShared<FJsonObject>();
                StageObj->SetStringField(TEXT("stage"), TEXT("EmitterUpdateScript"));
                StageObj->SetStringField(TEXT("usage"), TEXT("EmitterUpdate"));
                StagesArray.Add(MakeShared<FJsonValueObject>(StageObj));
            }
            for (const UNiagaraSimulationStageBase* SimStage : EmitterData->GetSimulationStages())
            {
                if (SimStage)
                {
                    TSharedRef<FJsonObject> StageObj = MakeShared<FJsonObject>();
                    StageObj->SetStringField(TEXT("stage"), SimStage->SimulationStageName.ToString());
                    StageObj->SetBoolField(TEXT("is_enabled"), bool(SimStage->bEnabled));
                    StagesArray.Add(MakeShared<FJsonValueObject>(StageObj));
                }
            }
            EmitterObj->SetArrayField(TEXT("stages"), StagesArray);

            // Accessible modules via analytics report
            TArray<TSharedPtr<FJsonValue>> ModulesArray;
            auto CollectModules = [&](UNiagaraScript* Script)
            {
                if (Script)
                {
#if WITH_EDITORONLY_DATA
                    if (UNiagaraScriptSourceBase* Source = Script->GetLatestSource())
                    {
                        FNiagaraScriptSourceAnalytics Analytics;
                        Source->ReportAnalyticsData(Analytics);
                        for (const FString& Mod : Analytics.UsedNiagaraModules)
                        {
                            ModulesArray.Add(MakeShared<FJsonValueString>(Mod));
                        }
                    }
#endif
                }
            };
            CollectModules(EmitterData->SpawnScriptProps.Script);
            CollectModules(EmitterData->UpdateScriptProps.Script);
            CollectModules(EmitterData->EmitterUpdateScriptProps.Script);
            EmitterObj->SetArrayField(TEXT("accessible_modules"), ModulesArray);
        }

        return EmitterObj;
    };

    TArray<TSharedPtr<FJsonValue>> EmittersArray;
    int32 EmitterCount = 0;
    int32 UserParamCount = 0;

    if (System)
    {
        // 1. Exposed user parameters
        TArray<TSharedPtr<FJsonValue>> UserParams;
        TArray<FNiagaraVariable> ExposedVars;
        System->GetExposedParameters().GetParameters(ExposedVars);
        for (const FNiagaraVariable& Var : ExposedVars)
        {
            TSharedRef<FJsonObject> VarObj = MakeShared<FJsonObject>();
            VarObj->SetStringField(TEXT("name"), Var.GetName().ToString());
            VarObj->SetStringField(TEXT("type"), Var.GetType().GetName());
            UserParams.Add(MakeShared<FJsonValueObject>(VarObj));
        }
        UserParamCount = UserParams.Num();
        Data->SetArrayField(TEXT("user_parameters"), UserParams);

        // 2. Emitters
        EmitterCount = System->GetNumEmitters();
        for (int32 Idx = 0; Idx < EmitterCount; ++Idx)
        {
            const FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(Idx);
            if (!Handle.IsValid())
            {
                continue;
            }

            const FVersionedNiagaraEmitterData* EmitterData = Handle.GetEmitterData();
            TSharedRef<FJsonObject> EmitterObj = PopulateEmitterData(
                Handle.GetName().ToString(),
                Handle.GetId().ToString(),
                Handle.GetIsEnabled(),
                EmitterData
            );
            EmittersArray.Add(MakeShared<FJsonValueObject>(EmitterObj));
        }
    }
    else if (Emitter)
    {
        EmitterCount = 1;
        const FVersionedNiagaraEmitterData* EmitterData = Emitter->GetLatestEmitterData();
        TSharedRef<FJsonObject> EmitterObj = PopulateEmitterData(
            Emitter->GetName(),
            FString(),
            true,
            EmitterData
        );
        EmittersArray.Add(MakeShared<FJsonValueObject>(EmitterObj));
        Data->SetArrayField(TEXT("user_parameters"), TArray<TSharedPtr<FJsonValue>>());
    }

    Data->SetArrayField(TEXT("emitters"), EmittersArray);

    // Explicit statement about inaccessible module stack data
    Data->SetStringField(TEXT("inaccessible_info"),
        TEXT("Detailed stack module graph nodes (UNiagaraNodeFunctionCall) reside in the editor graph source; runtime asset exposes emitter handles, simulation targets, renderers, script stages, exposed user parameters, and analytics-reported module references."));

    FString Summary = FString::Printf(TEXT("Niagara %s '%s': %d emitter(s), %d user parameter(s)."),
        System ? TEXT("System") : TEXT("Emitter"),
        *TargetObj->GetName(),
        EmitterCount,
        UserParamCount);

    return FNexusToolResult::Ok(Data, Summary);
}
