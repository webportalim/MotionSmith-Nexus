#include "Tools/NexusToolGetMaterialSummary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialExpression.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "AssetRegistry/AssetData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"
#include "Modules/ModuleManager.h"

TSharedPtr<FJsonObject> FNexusToolGetMaterialSummary::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> AssetPathProp = MakeShared<FJsonObject>();
    AssetPathProp->SetStringField(TEXT("type"), TEXT("string"));
    AssetPathProp->SetStringField(TEXT("description"), TEXT("Optional package path or object path of the Material or Material Instance asset (e.g. '/Game/Materials/M_Wood' or '/Engine/BasicShapes/BasicShapeMaterial'). If omitted, checks currently open Material in asset editors or Content Browser selection."));
    Properties->SetObjectField(TEXT("asset_path"), AssetPathProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    INexusEditorTool::AddArgumentAlias(Schema, TEXT("asset_path"), TEXT("material_path"));
    return Schema;
}

FNexusToolResult FNexusToolGetMaterialSummary::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString AssetPath;
    if (Arguments.IsValid())
    {
        INexusEditorTool::TryGetArgument(Arguments, TEXT("asset_path"), TEXT("material_path"), AssetPath);
        AssetPath = AssetPath.TrimStartAndEnd();
    }

    UMaterialInterface* MaterialInterface = nullptr;

    if (!AssetPath.IsEmpty())
    {
        MaterialInterface = Cast<UMaterialInterface>(FSoftObjectPath(AssetPath).TryLoad());
        if (!MaterialInterface)
        {
            MaterialInterface = LoadObject<UMaterialInterface>(nullptr, *AssetPath);
        }

        if (!MaterialInterface)
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Could not find or load Material at '%s'."), *AssetPath));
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
                    if (UMaterialInterface* OpenMat = Cast<UMaterialInterface>(Asset))
                    {
                        MaterialInterface = OpenMat;
                        break;
                    }
                }
            }
        }

        // 2. Fallback: check Content Browser selection
        if (!MaterialInterface && FModuleManager::Get().IsModuleLoaded("ContentBrowser"))
        {
            FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
            TArray<FAssetData> SelectedAssets;
            ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);
            for (const FAssetData& AssetData : SelectedAssets)
            {
                if (UMaterialInterface* SelectedMat = Cast<UMaterialInterface>(AssetData.GetAsset()))
                {
                    MaterialInterface = SelectedMat;
                    break;
                }
            }
        }

        if (!MaterialInterface)
        {
            return FNexusToolResult::Fail(TEXT("No Material specified and none open or selected in the editor. Please provide 'asset_path'."));
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("material_name"), MaterialInterface->GetName());
    Data->SetStringField(TEXT("asset_path"), MaterialInterface->GetPathName());
    Data->SetStringField(TEXT("class"), MaterialInterface->GetClass()->GetName());

    UMaterialInstance* MaterialInstance = Cast<UMaterialInstance>(MaterialInterface);
    UMaterial* BaseMaterial = MaterialInterface->GetMaterial();

    Data->SetBoolField(TEXT("is_instance"), MaterialInstance != nullptr);

    // 1. Material Instance Parent & Parameter Overrides
    FString ParentPath = TEXT("None");
    int32 ScalarOverrideCount = 0;
    int32 VectorOverrideCount = 0;
    int32 TextureOverrideCount = 0;

    if (MaterialInstance)
    {
        if (MaterialInstance->Parent)
        {
            ParentPath = MaterialInstance->Parent->GetPathName();
        }
        Data->SetStringField(TEXT("parent"), ParentPath);

        // Scalar Overrides
        TArray<TSharedPtr<FJsonValue>> ScalarOverrides;
        for (const FScalarParameterValue& Param : MaterialInstance->ScalarParameterValues)
        {
            TSharedRef<FJsonObject> ParamObj = MakeShared<FJsonObject>();
            ParamObj->SetStringField(TEXT("name"), Param.ParameterInfo.Name.ToString());
            ParamObj->SetNumberField(TEXT("value"), Param.ParameterValue);
            ScalarOverrides.Add(MakeShared<FJsonValueObject>(ParamObj));
        }
        ScalarOverrideCount = ScalarOverrides.Num();
        Data->SetArrayField(TEXT("scalar_overrides"), ScalarOverrides);

        // Vector Overrides
        TArray<TSharedPtr<FJsonValue>> VectorOverrides;
        for (const FVectorParameterValue& Param : MaterialInstance->VectorParameterValues)
        {
            TSharedRef<FJsonObject> ParamObj = MakeShared<FJsonObject>();
            ParamObj->SetStringField(TEXT("name"), Param.ParameterInfo.Name.ToString());
            TSharedRef<FJsonObject> ColorObj = MakeShared<FJsonObject>();
            ColorObj->SetNumberField(TEXT("r"), Param.ParameterValue.R);
            ColorObj->SetNumberField(TEXT("g"), Param.ParameterValue.G);
            ColorObj->SetNumberField(TEXT("b"), Param.ParameterValue.B);
            ColorObj->SetNumberField(TEXT("a"), Param.ParameterValue.A);
            ParamObj->SetObjectField(TEXT("value"), ColorObj);
            VectorOverrides.Add(MakeShared<FJsonValueObject>(ParamObj));
        }
        VectorOverrideCount = VectorOverrides.Num();
        Data->SetArrayField(TEXT("vector_overrides"), VectorOverrides);

        // Texture Overrides
        TArray<TSharedPtr<FJsonValue>> TextureOverrides;
        for (const FTextureParameterValue& Param : MaterialInstance->TextureParameterValues)
        {
            TSharedRef<FJsonObject> ParamObj = MakeShared<FJsonObject>();
            ParamObj->SetStringField(TEXT("name"), Param.ParameterInfo.Name.ToString());
            ParamObj->SetStringField(TEXT("value"), Param.ParameterValue ? Param.ParameterValue->GetPathName() : TEXT("None"));
            TextureOverrides.Add(MakeShared<FJsonValueObject>(ParamObj));
        }
        TextureOverrideCount = TextureOverrides.Num();
        Data->SetArrayField(TEXT("texture_overrides"), TextureOverrides);
    }

    // 2. All Resolved Parameters from Material Interface
    TSharedRef<FJsonObject> ParametersObj = MakeShared<FJsonObject>();

    // Scalars
    TArray<FMaterialParameterInfo> ScalarInfos;
    TArray<FGuid> ScalarGuids;
    MaterialInterface->GetAllScalarParameterInfo(ScalarInfos, ScalarGuids);
    TArray<TSharedPtr<FJsonValue>> ScalarParams;
    for (const FMaterialParameterInfo& Info : ScalarInfos)
    {
        TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
        P->SetStringField(TEXT("name"), Info.Name.ToString());
        float Value = 0.0f;
        if (MaterialInterface->GetScalarParameterValue(Info, Value))
        {
            P->SetNumberField(TEXT("value"), Value);
        }
        ScalarParams.Add(MakeShared<FJsonValueObject>(P));
    }
    ParametersObj->SetArrayField(TEXT("scalars"), ScalarParams);

    // Vectors
    TArray<FMaterialParameterInfo> VectorInfos;
    TArray<FGuid> VectorGuids;
    MaterialInterface->GetAllVectorParameterInfo(VectorInfos, VectorGuids);
    TArray<TSharedPtr<FJsonValue>> VectorParams;
    for (const FMaterialParameterInfo& Info : VectorInfos)
    {
        TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
        P->SetStringField(TEXT("name"), Info.Name.ToString());
        FLinearColor ColorVal;
        if (MaterialInterface->GetVectorParameterValue(Info, ColorVal))
        {
            TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
            C->SetNumberField(TEXT("r"), ColorVal.R);
            C->SetNumberField(TEXT("g"), ColorVal.G);
            C->SetNumberField(TEXT("b"), ColorVal.B);
            C->SetNumberField(TEXT("a"), ColorVal.A);
            P->SetObjectField(TEXT("value"), C);
        }
        VectorParams.Add(MakeShared<FJsonValueObject>(P));
    }
    ParametersObj->SetArrayField(TEXT("vectors"), VectorParams);

    // Textures
    TArray<FMaterialParameterInfo> TextureInfos;
    TArray<FGuid> TextureGuids;
    MaterialInterface->GetAllTextureParameterInfo(TextureInfos, TextureGuids);
    TArray<TSharedPtr<FJsonValue>> TextureParams;
    for (const FMaterialParameterInfo& Info : TextureInfos)
    {
        TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
        P->SetStringField(TEXT("name"), Info.Name.ToString());
        UTexture* TexVal = nullptr;
        if (MaterialInterface->GetTextureParameterValue(Info, TexVal))
        {
            P->SetStringField(TEXT("value"), TexVal ? TexVal->GetPathName() : TEXT("None"));
        }
        TextureParams.Add(MakeShared<FJsonValueObject>(P));
    }
    ParametersObj->SetArrayField(TEXT("textures"), TextureParams);

    // Static Switches
    TArray<FMaterialParameterInfo> SwitchInfos;
    TArray<FGuid> SwitchGuids;
    MaterialInterface->GetAllStaticSwitchParameterInfo(SwitchInfos, SwitchGuids);
    TArray<TSharedPtr<FJsonValue>> SwitchParams;
    for (const FMaterialParameterInfo& Info : SwitchInfos)
    {
        TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
        P->SetStringField(TEXT("name"), Info.Name.ToString());
        bool BoolVal = false;
        FGuid ExprGuid;
        if (MaterialInterface->GetStaticSwitchParameterValue(Info, BoolVal, ExprGuid))
        {
            P->SetBoolField(TEXT("value"), BoolVal);
        }
        SwitchParams.Add(MakeShared<FJsonValueObject>(P));
    }
    ParametersObj->SetArrayField(TEXT("static_switches"), SwitchParams);

    Data->SetObjectField(TEXT("parameters"), ParametersObj);

    // 3. Node count, expressions and connections from underlying Material
    int32 NodeCount = 0;
    TArray<TSharedPtr<FJsonValue>> NodesArray;
    TArray<TSharedPtr<FJsonValue>> ConnectionsArray;

    if (BaseMaterial)
    {
#if WITH_EDITORONLY_DATA
        auto Expressions = BaseMaterial->GetExpressions();
        NodeCount = Expressions.Num();

        for (const TObjectPtr<UMaterialExpression>& ExprPtr : Expressions)
        {
            UMaterialExpression* Expr = ExprPtr.Get();
            if (!Expr)
            {
                continue;
            }

            TSharedRef<FJsonObject> NodeObj = MakeShared<FJsonObject>();
            NodeObj->SetStringField(TEXT("name"), Expr->GetName());
            NodeObj->SetStringField(TEXT("class"), Expr->GetClass()->GetName());
            NodeObj->SetStringField(TEXT("description"), Expr->GetDescription());
            NodesArray.Add(MakeShared<FJsonValueObject>(NodeObj));

            // Inter-expression connections
            int32 InputCount = Expr->CountInputs();
            for (int32 InputIdx = 0; InputIdx < InputCount; ++InputIdx)
            {
                const FExpressionInput* Input = Expr->GetInput(InputIdx);
                if (Input && Input->Expression)
                {
                    TSharedRef<FJsonObject> ConnObj = MakeShared<FJsonObject>();
                    ConnObj->SetStringField(TEXT("source_node"), Input->Expression->GetName());
                    ConnObj->SetNumberField(TEXT("source_output"), Input->OutputIndex);
                    ConnObj->SetStringField(TEXT("target_node"), Expr->GetName());
                    ConnObj->SetStringField(TEXT("target_input"), Expr->GetInputName(InputIdx).ToString());
                    ConnectionsArray.Add(MakeShared<FJsonValueObject>(ConnObj));
                }
            }
        }

        // Material Root pin connections from EditorOnlyData
        if (const UMaterialEditorOnlyData* EditorData = BaseMaterial->GetEditorOnlyData())
        {
            auto CheckRootInput = [&](const FExpressionInput& Input, const TCHAR* PinName)
            {
                if (Input.Expression)
                {
                    TSharedRef<FJsonObject> ConnObj = MakeShared<FJsonObject>();
                    ConnObj->SetStringField(TEXT("source_node"), Input.Expression->GetName());
                    ConnObj->SetNumberField(TEXT("source_output"), Input.OutputIndex);
                    ConnObj->SetStringField(TEXT("target_node"), TEXT("MaterialRoot"));
                    ConnObj->SetStringField(TEXT("target_input"), PinName);
                    ConnectionsArray.Add(MakeShared<FJsonValueObject>(ConnObj));
                }
            };

            CheckRootInput(EditorData->BaseColor, TEXT("BaseColor"));
            CheckRootInput(EditorData->Metallic, TEXT("Metallic"));
            CheckRootInput(EditorData->Specular, TEXT("Specular"));
            CheckRootInput(EditorData->Roughness, TEXT("Roughness"));
            CheckRootInput(EditorData->Anisotropy, TEXT("Anisotropy"));
            CheckRootInput(EditorData->Normal, TEXT("Normal"));
            CheckRootInput(EditorData->Tangent, TEXT("Tangent"));
            CheckRootInput(EditorData->EmissiveColor, TEXT("EmissiveColor"));
            CheckRootInput(EditorData->Opacity, TEXT("Opacity"));
            CheckRootInput(EditorData->OpacityMask, TEXT("OpacityMask"));
            CheckRootInput(EditorData->WorldPositionOffset, TEXT("WorldPositionOffset"));
            CheckRootInput(EditorData->SubsurfaceColor, TEXT("SubsurfaceColor"));
            CheckRootInput(EditorData->AmbientOcclusion, TEXT("AmbientOcclusion"));
            CheckRootInput(EditorData->Refraction, TEXT("Refraction"));
            CheckRootInput(EditorData->PixelDepthOffset, TEXT("PixelDepthOffset"));
            CheckRootInput(EditorData->Displacement, TEXT("Displacement"));
        }
#endif
    }

    Data->SetNumberField(TEXT("node_count"), NodeCount);
    Data->SetArrayField(TEXT("nodes"), NodesArray);
    Data->SetArrayField(TEXT("connections"), ConnectionsArray);

    FString Summary = FString::Printf(TEXT("Material '%s' (%s): %d nodes, %d scalar, %d vector, %d texture, %d switch params, %d connections."),
        *MaterialInterface->GetName(),
        MaterialInstance ? TEXT("Instance") : TEXT("Material"),
        NodeCount,
        ScalarParams.Num(),
        VectorParams.Num(),
        TextureParams.Num(),
        SwitchParams.Num(),
        ConnectionsArray.Num());

    if (MaterialInstance)
    {
        Summary += FString::Printf(TEXT(" Parent: '%s' (%d scalar, %d vector, %d texture overrides)."),
            *ParentPath,
            ScalarOverrideCount,
            VectorOverrideCount,
            TextureOverrideCount);
    }

    return FNexusToolResult::Ok(Data, Summary);
}
