#include "Tools/NexusToolGetBlueprintSummary.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "AssetRegistry/AssetData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"
#include "Modules/ModuleManager.h"

TSharedPtr<FJsonObject> FNexusToolGetBlueprintSummary::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> PathProp = MakeShared<FJsonObject>();
    PathProp->SetStringField(TEXT("type"), TEXT("string"));
    PathProp->SetStringField(TEXT("description"), TEXT("Optional asset path of the Blueprint (e.g. '/Game/Blueprints/BP_Player'). If omitted, checks currently open Blueprint in asset editors or Content Browser selection."));
    Properties->SetObjectField(TEXT("blueprint_path"), PathProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    INexusEditorTool::AddArgumentAlias(Schema, TEXT("asset_path"), TEXT("blueprint_path"));
    return Schema;
}

FNexusToolResult FNexusToolGetBlueprintSummary::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString BlueprintPath;
    if (Arguments.IsValid())
    {
        INexusEditorTool::TryGetArgument(Arguments, TEXT("asset_path"), TEXT("blueprint_path"), BlueprintPath);
        BlueprintPath = BlueprintPath.TrimStartAndEnd();
    }

    UBlueprint* Blueprint = nullptr;

    if (!BlueprintPath.IsEmpty())
    {
        Blueprint = Cast<UBlueprint>(FSoftObjectPath(BlueprintPath).TryLoad());
        if (!Blueprint)
        {
            Blueprint = LoadObject<UBlueprint>(nullptr, *BlueprintPath);
        }

        if (!Blueprint)
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Could not find or load Blueprint at '%s'."), *BlueprintPath));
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
                    if (UBlueprint* OpenBP = Cast<UBlueprint>(Asset))
                    {
                        Blueprint = OpenBP;
                        break;
                    }
                }
            }
        }

        // 2. Fallback: check Content Browser selection
        if (!Blueprint && FModuleManager::Get().IsModuleLoaded("ContentBrowser"))
        {
            FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
            TArray<FAssetData> SelectedAssets;
            ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);
            for (const FAssetData& AssetData : SelectedAssets)
            {
                if (UBlueprint* SelectedBP = Cast<UBlueprint>(AssetData.GetAsset()))
                {
                    Blueprint = SelectedBP;
                    break;
                }
            }
        }

        if (!Blueprint)
        {
            return FNexusToolResult::Fail(TEXT("No Blueprint specified and none open or selected in the editor. Please provide 'asset_path'."));
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("blueprint_name"), Blueprint->GetName());
    Data->SetStringField(TEXT("blueprint_path"), Blueprint->GetPathName());

    const FString ParentClassName = Blueprint->ParentClass ? Blueprint->ParentClass->GetName() : TEXT("None");
    Data->SetStringField(TEXT("parent_class"), ParentClassName);

    FString BlueprintTypeStr;
    switch (Blueprint->BlueprintType)
    {
        case BPTYPE_Normal: BlueprintTypeStr = TEXT("Normal"); break;
        case BPTYPE_Const: BlueprintTypeStr = TEXT("Const"); break;
        case BPTYPE_MacroLibrary: BlueprintTypeStr = TEXT("MacroLibrary"); break;
        case BPTYPE_Interface: BlueprintTypeStr = TEXT("Interface"); break;
        case BPTYPE_LevelScript: BlueprintTypeStr = TEXT("LevelScript"); break;
        case BPTYPE_FunctionLibrary: BlueprintTypeStr = TEXT("FunctionLibrary"); break;
        default: BlueprintTypeStr = TEXT("Other"); break;
    }
    Data->SetStringField(TEXT("blueprint_type"), BlueprintTypeStr);

    FString StatusStr;
    switch (Blueprint->Status)
    {
        case BS_UpToDate: StatusStr = TEXT("UpToDate"); break;
        case BS_Dirty: StatusStr = TEXT("Dirty"); break;
        case BS_Error: StatusStr = TEXT("Error"); break;
        case BS_BeingCreated: StatusStr = TEXT("BeingCreated"); break;
        default: StatusStr = TEXT("Unknown"); break;
    }
    Data->SetStringField(TEXT("status"), StatusStr);

    // 1. Process Variables
    TArray<TSharedPtr<FJsonValue>> VariablesArray;
    for (const FBPVariableDescription& Var : Blueprint->NewVariables)
    {
        TSharedRef<FJsonObject> VarObj = MakeShared<FJsonObject>();
        VarObj->SetStringField(TEXT("name"), Var.VarName.ToString());

        FString TypeStr = Var.VarType.PinCategory.ToString();
        if (Var.VarType.PinSubCategoryObject.IsValid())
        {
            TypeStr += FString::Printf(TEXT("<%s>"), *Var.VarType.PinSubCategoryObject->GetName());
        }
        else if (!Var.VarType.PinSubCategory.IsNone())
        {
            TypeStr += FString::Printf(TEXT("<%s>"), *Var.VarType.PinSubCategory.ToString());
        }
        if (Var.VarType.IsArray())
        {
            TypeStr = FString::Printf(TEXT("Array<%s>"), *TypeStr);
        }
        else if (Var.VarType.IsSet())
        {
            TypeStr = FString::Printf(TEXT("Set<%s>"), *TypeStr);
        }
        else if (Var.VarType.IsMap())
        {
            TypeStr = FString::Printf(TEXT("Map<%s>"), *TypeStr);
        }

        VarObj->SetStringField(TEXT("type"), TypeStr);
        VarObj->SetStringField(TEXT("category"), Var.Category.ToString());
        VarObj->SetStringField(TEXT("default_value"), Var.DefaultValue);

        const bool bIsPublic = (Var.PropertyFlags & (CPF_Edit | CPF_BlueprintVisible)) != 0;
        VarObj->SetBoolField(TEXT("is_public"), bIsPublic);

        VariablesArray.Add(MakeShared<FJsonValueObject>(VarObj));
    }
    Data->SetArrayField(TEXT("variables"), VariablesArray);

    // 2. Process Functions
    TArray<TSharedPtr<FJsonValue>> FunctionsArray;
    for (const UEdGraph* FuncGraph : Blueprint->FunctionGraphs)
    {
        if (!FuncGraph) continue;

        TSharedRef<FJsonObject> FuncObj = MakeShared<FJsonObject>();
        FuncObj->SetStringField(TEXT("name"), FuncGraph->GetName());
        FuncObj->SetNumberField(TEXT("node_count"), FuncGraph->Nodes.Num());

        FunctionsArray.Add(MakeShared<FJsonValueObject>(FuncObj));
    }
    Data->SetArrayField(TEXT("functions"), FunctionsArray);

    // 3. Process Event Graphs & Connections
    TArray<TSharedPtr<FJsonValue>> EventGraphsArray;
    for (const UEdGraph* EventGraph : Blueprint->UbergraphPages)
    {
        if (!EventGraph) continue;

        TSharedRef<FJsonObject> GraphObj = MakeShared<FJsonObject>();
        GraphObj->SetStringField(TEXT("name"), EventGraph->GetName());
        GraphObj->SetNumberField(TEXT("node_count"), EventGraph->Nodes.Num());

        TArray<TSharedPtr<FJsonValue>> NodesArray;
        TArray<TSharedPtr<FJsonValue>> ConnectionsArray;

        for (const UEdGraphNode* Node : EventGraph->Nodes)
        {
            if (!Node) continue;

            TSharedRef<FJsonObject> NodeObj = MakeShared<FJsonObject>();
            const FString NodeTitle = Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString();
            NodeObj->SetStringField(TEXT("title"), NodeTitle);
            NodeObj->SetStringField(TEXT("class"), Node->GetClass()->GetName());
            NodeObj->SetStringField(TEXT("node_guid"), Node->NodeGuid.ToString());
            NodeObj->SetNumberField(TEXT("pos_x"), Node->NodePosX);
            NodeObj->SetNumberField(TEXT("pos_y"), Node->NodePosY);

            TArray<TSharedPtr<FJsonValue>> PinsArray;
            for (const UEdGraphPin* Pin : Node->GetAllPins())
            {
                if (!Pin) continue;

                TSharedRef<FJsonObject> PinObj = MakeShared<FJsonObject>();
                PinObj->SetStringField(TEXT("name"), Pin->PinName.ToString());
                PinObj->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
                PinObj->SetStringField(TEXT("type"), Pin->PinType.PinCategory.ToString());
                if (!Pin->DefaultValue.IsEmpty())
                {
                    PinObj->SetStringField(TEXT("default_value"), Pin->DefaultValue);
                }

                // If output pin has outgoing connections, record them
                if (Pin->Direction == EGPD_Output)
                {
                    for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
                    {
                        if (LinkedPin && LinkedPin->GetOwningNodeUnchecked())
                        {
                            TSharedRef<FJsonObject> ConnObj = MakeShared<FJsonObject>();
                            ConnObj->SetStringField(TEXT("from_node"), NodeTitle);
                            ConnObj->SetStringField(TEXT("from_pin"), Pin->PinName.ToString());
                            ConnObj->SetStringField(TEXT("to_node"), LinkedPin->GetOwningNodeUnchecked()->GetNodeTitle(ENodeTitleType::FullTitle).ToString());
                            ConnObj->SetStringField(TEXT("to_pin"), LinkedPin->PinName.ToString());
                            ConnectionsArray.Add(MakeShared<FJsonValueObject>(ConnObj));
                        }
                    }
                }

                PinsArray.Add(MakeShared<FJsonValueObject>(PinObj));
            }
            NodeObj->SetArrayField(TEXT("pins"), PinsArray);

            NodesArray.Add(MakeShared<FJsonValueObject>(NodeObj));
        }

        GraphObj->SetArrayField(TEXT("nodes"), NodesArray);
        GraphObj->SetArrayField(TEXT("connections"), ConnectionsArray);

        EventGraphsArray.Add(MakeShared<FJsonValueObject>(GraphObj));
    }
    Data->SetArrayField(TEXT("event_graphs"), EventGraphsArray);

    // 4. Build human-readable text summary
    FString TextSummary;
    TextSummary += FString::Printf(TEXT("=== Blueprint: %s (%s) ===\n"), *Blueprint->GetName(), *Blueprint->GetPathName());
    TextSummary += FString::Printf(TEXT("Parent Class: %s | Type: %s | Status: %s\n\n"), *ParentClassName, *BlueprintTypeStr, *StatusStr);

    TextSummary += FString::Printf(TEXT("--- Variables (%d) ---\n"), VariablesArray.Num());
    if (VariablesArray.Num() == 0)
    {
        TextSummary += TEXT("  (No variables defined)\n");
    }
    else
    {
        for (const auto& VarVal : VariablesArray)
        {
            const TSharedPtr<FJsonObject> VarObj = VarVal->AsObject();
            TextSummary += FString::Printf(TEXT("  - %s: %s (Category: '%s', Public: %s%s)\n"),
                *VarObj->GetStringField(TEXT("name")),
                *VarObj->GetStringField(TEXT("type")),
                *VarObj->GetStringField(TEXT("category")),
                VarObj->GetBoolField(TEXT("is_public")) ? TEXT("true") : TEXT("false"),
                VarObj->GetStringField(TEXT("default_value")).IsEmpty() ? TEXT("") : *FString::Printf(TEXT(", Default: '%s'"), *VarObj->GetStringField(TEXT("default_value"))));
        }
    }
    TextSummary += TEXT("\n");

    TextSummary += FString::Printf(TEXT("--- Functions (%d) ---\n"), FunctionsArray.Num());
    if (FunctionsArray.Num() == 0)
    {
        TextSummary += TEXT("  (No custom functions defined)\n");
    }
    else
    {
        for (const auto& FuncVal : FunctionsArray)
        {
            const TSharedPtr<FJsonObject> FuncObj = FuncVal->AsObject();
            TextSummary += FString::Printf(TEXT("  - %s (Nodes: %d)\n"),
                *FuncObj->GetStringField(TEXT("name")),
                FuncObj->GetIntegerField(TEXT("node_count")));
        }
    }
    TextSummary += TEXT("\n");

    TextSummary += FString::Printf(TEXT("--- Event Graphs (%d) ---\n"), EventGraphsArray.Num());
    for (const auto& GraphVal : EventGraphsArray)
    {
        const TSharedPtr<FJsonObject> GraphObj = GraphVal->AsObject();
        const auto& NodesInGraph = GraphObj->GetArrayField(TEXT("nodes"));
        const auto& ConnsInGraph = GraphObj->GetArrayField(TEXT("connections"));

        TextSummary += FString::Printf(TEXT("[%s] (Nodes: %d, Connections: %d)\n"),
            *GraphObj->GetStringField(TEXT("name")),
            NodesInGraph.Num(),
            ConnsInGraph.Num());

        TextSummary += TEXT("  Nodes:\n");
        for (const auto& NodeVal : NodesInGraph)
        {
            const TSharedPtr<FJsonObject> NodeObj = NodeVal->AsObject();
            TextSummary += FString::Printf(TEXT("    - [%s] (Class: %s, Pos: [%d, %d])\n"),
                *NodeObj->GetStringField(TEXT("title")),
                *NodeObj->GetStringField(TEXT("class")),
                NodeObj->GetIntegerField(TEXT("pos_x")),
                NodeObj->GetIntegerField(TEXT("pos_y")));
        }

        if (ConnsInGraph.Num() > 0)
        {
            TextSummary += TEXT("  Connections:\n");
            for (const auto& ConnVal : ConnsInGraph)
            {
                const TSharedPtr<FJsonObject> ConnObj = ConnVal->AsObject();
                TextSummary += FString::Printf(TEXT("    - [%s].%s -> [%s].%s\n"),
                    *ConnObj->GetStringField(TEXT("from_node")),
                    *ConnObj->GetStringField(TEXT("from_pin")),
                    *ConnObj->GetStringField(TEXT("to_node")),
                    *ConnObj->GetStringField(TEXT("to_pin")));
            }
        }
        TextSummary += TEXT("\n");
    }

    Data->SetStringField(TEXT("text_summary"), TextSummary);

    return FNexusToolResult::Ok(Data, TextSummary);
}
