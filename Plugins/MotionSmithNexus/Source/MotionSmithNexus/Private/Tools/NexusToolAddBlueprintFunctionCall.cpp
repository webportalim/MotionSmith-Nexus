#include "Tools/NexusToolAddBlueprintFunctionCall.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/SoftObjectPath.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

static FString BlueprintFunctionCallStatusToString(EBlueprintStatus Status)
{
    switch (Status)
    {
        case BS_Unknown: return TEXT("Unknown");
        case BS_Dirty: return TEXT("Dirty");
        case BS_Error: return TEXT("Error");
        case BS_UpToDate: return TEXT("UpToDate");
        case BS_BeingCreated: return TEXT("BeingCreated");
        case BS_UpToDateWithWarnings: return TEXT("UpToDateWithWarnings");
        default: return TEXT("Unknown");
    }
}

static UBlueprint* LoadBpForFunctionCall(const TSharedPtr<FJsonObject>& Arguments, FString& OutPath, FString& OutError)
{
    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return nullptr;
    }

    INexusEditorTool::TryGetArgument(Arguments, TEXT("asset_path"), TEXT("blueprint_path"), OutPath);
    OutPath = OutPath.TrimStartAndEnd();
    if (OutPath.IsEmpty())
    {
        OutError = TEXT("'asset_path' is required.");
        return nullptr;
    }

    UBlueprint* BP = Cast<UBlueprint>(FSoftObjectPath(OutPath).TryLoad());
    if (!BP)
    {
        BP = LoadObject<UBlueprint>(nullptr, *OutPath);
    }
    if (!BP)
    {
        OutError = FString::Printf(TEXT("Could not find or load Blueprint at '%s'."), *OutPath);
        return nullptr;
    }
    return BP;
}

static UFunction* ResolveTargetFunction(UBlueprint* BP, const FString& FunctionName, const FString& TargetClassName, FString& OutError)
{
    const FName FuncFName(*FunctionName);
    UFunction* FoundFunc = nullptr;

    if (!TargetClassName.IsEmpty())
    {
        UClass* TargetClass = UClass::TryFindTypeSlow<UClass>(TargetClassName);
        if (!TargetClass)
        {
            TargetClass = LoadObject<UClass>(nullptr, *TargetClassName);
        }
        if (TargetClass)
        {
            FoundFunc = TargetClass->FindFunctionByName(FuncFName);
        }
    }

    if (!FoundFunc && BP)
    {
        if (BP->GeneratedClass)
        {
            FoundFunc = BP->GeneratedClass->FindFunctionByName(FuncFName);
        }
        if (!FoundFunc && BP->ParentClass)
        {
            FoundFunc = BP->ParentClass->FindFunctionByName(FuncFName);
        }
    }

    if (!FoundFunc)
    {
        static const TArray<UClass*> CommonClasses = {
            UKismetSystemLibrary::StaticClass(),
            UGameplayStatics::StaticClass(),
            UKismetMathLibrary::StaticClass(),
            UKismetStringLibrary::StaticClass(),
            UKismetArrayLibrary::StaticClass()
        };

        for (UClass* Class : CommonClasses)
        {
            if (Class)
            {
                FoundFunc = Class->FindFunctionByName(FuncFName);
                if (FoundFunc) break;
            }
        }
    }

    if (!FoundFunc)
    {
        FoundFunc = FindObject<UFunction>(nullptr, *FunctionName);
    }

    if (!FoundFunc)
    {
        OutError = FString::Printf(TEXT("Could not find function '%s'%s."),
            *FunctionName,
            TargetClassName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" in class '%s'"), *TargetClassName));
        return nullptr;
    }

    return FoundFunc;
}

static UEdGraph* FindTargetGraph(UBlueprint* BP, const FString& GraphName, FString& OutError)
{
    if (!BP)
    {
        OutError = TEXT("Invalid Blueprint.");
        return nullptr;
    }

    if (!GraphName.IsEmpty())
    {
        for (UEdGraph* Graph : BP->UbergraphPages)
        {
            if (Graph && Graph->GetName().Equals(GraphName, ESearchCase::IgnoreCase))
            {
                return Graph;
            }
        }
        for (UEdGraph* Graph : BP->FunctionGraphs)
        {
            if (Graph && Graph->GetName().Equals(GraphName, ESearchCase::IgnoreCase))
            {
                return Graph;
            }
        }
    }

    if (BP->UbergraphPages.Num() > 0 && BP->UbergraphPages[0])
    {
        return BP->UbergraphPages[0];
    }

    if (BP->FunctionGraphs.Num() > 0 && BP->FunctionGraphs[0])
    {
        return BP->FunctionGraphs[0];
    }

    OutError = FString::Printf(TEXT("Blueprint '%s' has no graph pages available."), *BP->GetName());
    return nullptr;
}

TSharedPtr<FJsonObject> FNexusToolAddBlueprintFunctionCall::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> BpProp = MakeShared<FJsonObject>();
    BpProp->SetStringField(TEXT("type"), TEXT("string"));
    BpProp->SetStringField(TEXT("description"), TEXT("Asset path of target Blueprint, e.g. '/Game/Blueprints/BP_MyActor'."));
    Properties->SetObjectField(TEXT("blueprint_path"), BpProp);

    TSharedPtr<FJsonObject> FuncProp = MakeShared<FJsonObject>();
    FuncProp->SetStringField(TEXT("type"), TEXT("string"));
    FuncProp->SetStringField(TEXT("description"), TEXT("Name of function to call, e.g. 'PrintString', 'GetActorLocation'."));
    Properties->SetObjectField(TEXT("function_name"), FuncProp);

    TSharedPtr<FJsonObject> ClassProp = MakeShared<FJsonObject>();
    ClassProp->SetStringField(TEXT("type"), TEXT("string"));
    ClassProp->SetStringField(TEXT("description"), TEXT("Optional target class owning the function (e.g. 'KismetSystemLibrary', 'GameplayStatics')."));
    Properties->SetObjectField(TEXT("target_class"), ClassProp);

    TSharedPtr<FJsonObject> PosXProp = MakeShared<FJsonObject>();
    PosXProp->SetStringField(TEXT("type"), TEXT("integer"));
    PosXProp->SetStringField(TEXT("description"), TEXT("Node X position on the graph canvas (default: 0)."));
    Properties->SetObjectField(TEXT("node_pos_x"), PosXProp);

    TSharedPtr<FJsonObject> PosYProp = MakeShared<FJsonObject>();
    PosYProp->SetStringField(TEXT("type"), TEXT("integer"));
    PosYProp->SetStringField(TEXT("description"), TEXT("Node Y position on the graph canvas (default: 0)."));
    Properties->SetObjectField(TEXT("node_pos_y"), PosYProp);

    TSharedPtr<FJsonObject> GraphProp = MakeShared<FJsonObject>();
    GraphProp->SetStringField(TEXT("type"), TEXT("string"));
    GraphProp->SetStringField(TEXT("description"), TEXT("Optional name of graph (defaults to main EventGraph)."));
    Properties->SetObjectField(TEXT("graph_name"), GraphProp);

    TSharedPtr<FJsonObject> FromGuidProp = MakeShared<FJsonObject>();
    FromGuidProp->SetStringField(TEXT("type"), TEXT("string"));
    FromGuidProp->SetStringField(TEXT("description"), TEXT("Optional GUID of existing node to connect execution flow from."));
    Properties->SetObjectField(TEXT("connect_from_node_guid"), FromGuidProp);

    TSharedPtr<FJsonObject> FromPinProp = MakeShared<FJsonObject>();
    FromPinProp->SetStringField(TEXT("type"), TEXT("string"));
    FromPinProp->SetStringField(TEXT("description"), TEXT("Optional pin name on source node (default: 'then')."));
    Properties->SetObjectField(TEXT("connect_from_pin_name"), FromPinProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("blueprint_path")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("function_name")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("asset_path"), TEXT("blueprint_path"));
    return Schema;
}

FNexusToolResult FNexusToolAddBlueprintFunctionCall::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString BpPath, Error;
    UBlueprint* BP = LoadBpForFunctionCall(Arguments, BpPath, Error);
    if (!BP) return FNexusToolResult::Fail(Error);

    FString FunctionName;
    if (!Arguments->TryGetStringField(TEXT("function_name"), FunctionName) || FunctionName.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'function_name' is required."));
    }
    FunctionName = FunctionName.TrimStartAndEnd();

    FString TargetClassName;
    Arguments->TryGetStringField(TEXT("target_class"), TargetClassName);

    UFunction* Function = ResolveTargetFunction(BP, FunctionName, TargetClassName, Error);
    if (!Function) return FNexusToolResult::Fail(Error);

    FString GraphName;
    Arguments->TryGetStringField(TEXT("graph_name"), GraphName);
    UEdGraph* Graph = FindTargetGraph(BP, GraphName, Error);
    if (!Graph) return FNexusToolResult::Fail(Error);

    int32 PosX = 0, PosY = 0;
    Arguments->TryGetNumberField(TEXT("node_pos_x"), PosX);
    Arguments->TryGetNumberField(TEXT("node_pos_y"), PosY);

    FString ConnectFromGuid;
    Arguments->TryGetStringField(TEXT("connect_from_node_guid"), ConnectFromGuid);

    FString ConnectFromPinName;
    Arguments->TryGetStringField(TEXT("connect_from_pin_name"), ConnectFromPinName);

    BP->Modify();
    Graph->Modify();

    UK2Node_CallFunction* CallNode = NewObject<UK2Node_CallFunction>(Graph);
    CallNode->CreateNewGuid();
    CallNode->NodePosX = PosX;
    CallNode->NodePosY = PosY;
    CallNode->SetFromFunction(Function);
    Graph->AddNode(CallNode, false, false);
    CallNode->AllocateDefaultPins();

    bool bConnected = false;
    if (!ConnectFromGuid.IsEmpty())
    {
        FGuid FromGuid;
        if (FGuid::Parse(ConnectFromGuid, FromGuid))
        {
            for (UEdGraphNode* ExistingNode : Graph->Nodes)
            {
                if (ExistingNode && ExistingNode->NodeGuid == FromGuid)
                {
                    UEdGraphPin* FromPin = nullptr;
                    if (!ConnectFromPinName.IsEmpty())
                    {
                        FromPin = ExistingNode->FindPin(FName(*ConnectFromPinName));
                    }
                    else
                    {
                        FromPin = ExistingNode->FindPin(UEdGraphSchema_K2::PN_Then);
                    }

                    if (FromPin)
                    {
                        UEdGraphPin* ExecPin = CallNode->GetExecPin();
                        if (ExecPin)
                        {
                            bConnected = Graph->GetSchema()->TryCreateConnection(FromPin, ExecPin);
                        }
                    }
                    break;
                }
            }
        }
    }

    Graph->NotifyGraphChanged();
    FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
    FKismetEditorUtilities::CompileBlueprint(BP);
    BP->MarkPackageDirty();

    const FString StatusStr = BlueprintFunctionCallStatusToString(BP->Status);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("blueprint"), BP->GetName());
    Data->SetStringField(TEXT("function_name"), Function->GetName());
    Data->SetStringField(TEXT("graph"), Graph->GetName());
    Data->SetStringField(TEXT("node_guid"), CallNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
    Data->SetNumberField(TEXT("node_pos_x"), PosX);
    Data->SetNumberField(TEXT("node_pos_y"), PosY);
    Data->SetBoolField(TEXT("exec_connected"), bConnected);
    Data->SetStringField(TEXT("compile_status"), StatusStr);

    const FString Summary = FString::Printf(
        TEXT("Added function call '%s' in graph '%s' of Blueprint '%s' (Compile status: %s)."),
        *Function->GetName(), *Graph->GetName(), *BP->GetName(), *StatusStr
    );
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolAddBlueprintFunctionCall::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString BpPath, Error;
    UBlueprint* BP = LoadBpForFunctionCall(Arguments, BpPath, Error);
    if (!BP) return FNexusToolResult::Fail(Error);

    FString FunctionName;
    if (!Arguments->TryGetStringField(TEXT("function_name"), FunctionName) || FunctionName.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'function_name' is required."));
    }
    FunctionName = FunctionName.TrimStartAndEnd();

    FString TargetClassName;
    Arguments->TryGetStringField(TEXT("target_class"), TargetClassName);

    UFunction* Function = ResolveTargetFunction(BP, FunctionName, TargetClassName, Error);
    if (!Function) return FNexusToolResult::Fail(Error);

    FString GraphName;
    Arguments->TryGetStringField(TEXT("graph_name"), GraphName);
    UEdGraph* Graph = FindTargetGraph(BP, GraphName, Error);
    if (!Graph) return FNexusToolResult::Fail(Error);

    int32 PosX = 0, PosY = 0;
    Arguments->TryGetNumberField(TEXT("node_pos_x"), PosX);
    Arguments->TryGetNumberField(TEXT("node_pos_y"), PosY);

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), BP->GetName());
    Change->SetStringField(TEXT("field"), FString::Printf(TEXT("node:%s"), *Function->GetName()));
    Change->SetField(TEXT("before"), MakeShared<FJsonValueNull>());
    Change->SetStringField(TEXT("after"), FString::Printf(TEXT("Graph '%s' at (%d, %d)"), *Graph->GetName(), PosX, PosY));
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(
        TEXT("Preview: would add function call '%s' to graph '%s' in Blueprint '%s'."),
        *Function->GetName(), *Graph->GetName(), *BP->GetName()
    );
    return FNexusToolResult::Ok(RootData, Summary);
}
