#include "Tools/NexusToolAddBlueprintVariable.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "EdGraphSchema_K2.h"
#include "UObject/SoftObjectPath.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

static FString BlueprintVariableStatusToString(EBlueprintStatus Status)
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

static bool ResolvePinType(const FString& TypeStr, FEdGraphPinType& OutPinType, FString& OutError)
{
    const FString LowerType = TypeStr.ToLower().TrimStartAndEnd();

    if (LowerType == TEXT("bool") || LowerType == TEXT("boolean"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
        return true;
    }
    if (LowerType == TEXT("int") || LowerType == TEXT("int32") || LowerType == TEXT("integer"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Int;
        return true;
    }
    if (LowerType == TEXT("int64"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Int64;
        return true;
    }
    if (LowerType == TEXT("float") || LowerType == TEXT("single"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Real;
        OutPinType.PinSubCategory = UEdGraphSchema_K2::PC_Float;
        return true;
    }
    if (LowerType == TEXT("double") || LowerType == TEXT("real"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Real;
        OutPinType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
        return true;
    }
    if (LowerType == TEXT("string"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_String;
        return true;
    }
    if (LowerType == TEXT("name"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Name;
        return true;
    }
    if (LowerType == TEXT("text"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Text;
        return true;
    }
    if (LowerType == TEXT("vector"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
        OutPinType.PinSubCategoryObject = TBaseStructure<FVector>::Get();
        return true;
    }
    if (LowerType == TEXT("rotator"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
        OutPinType.PinSubCategoryObject = TBaseStructure<FRotator>::Get();
        return true;
    }
    if (LowerType == TEXT("transform"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
        OutPinType.PinSubCategoryObject = TBaseStructure<FTransform>::Get();
        return true;
    }
    if (LowerType == TEXT("linearcolor") || LowerType == TEXT("color"))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
        OutPinType.PinSubCategoryObject = TBaseStructure<FLinearColor>::Get();
        return true;
    }

    if (UScriptStruct* Struct = UClass::TryFindTypeSlow<UScriptStruct>(TypeStr))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Struct;
        OutPinType.PinSubCategoryObject = Struct;
        return true;
    }

    if (UClass* ObjClass = UClass::TryFindTypeSlow<UClass>(TypeStr))
    {
        OutPinType.PinCategory = UEdGraphSchema_K2::PC_Object;
        OutPinType.PinSubCategoryObject = ObjClass;
        return true;
    }

    OutError = FString::Printf(TEXT("Unsupported variable type '%s'."), *TypeStr);
    return false;
}

static UBlueprint* LoadBlueprintTarget(const TSharedPtr<FJsonObject>& Arguments, FString& OutPath, FString& OutError)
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

TSharedPtr<FJsonObject> FNexusToolAddBlueprintVariable::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> BpProp = MakeShared<FJsonObject>();
    BpProp->SetStringField(TEXT("type"), TEXT("string"));
    BpProp->SetStringField(TEXT("description"), TEXT("Asset path of target Blueprint, e.g. '/Game/Blueprints/BP_MyActor'."));
    Properties->SetObjectField(TEXT("blueprint_path"), BpProp);

    TSharedPtr<FJsonObject> NameProp = MakeShared<FJsonObject>();
    NameProp->SetStringField(TEXT("type"), TEXT("string"));
    NameProp->SetStringField(TEXT("description"), TEXT("Name of the variable to add."));
    Properties->SetObjectField(TEXT("variable_name"), NameProp);

    TSharedPtr<FJsonObject> TypeProp = MakeShared<FJsonObject>();
    TypeProp->SetStringField(TEXT("type"), TEXT("string"));
    TypeProp->SetStringField(TEXT("description"), TEXT("Variable type (e.g. 'bool', 'int', 'float', 'string', 'name', 'text', 'vector', 'rotator', 'transform')."));
    Properties->SetObjectField(TEXT("type"), TypeProp);

    TSharedPtr<FJsonObject> DefValProp = MakeShared<FJsonObject>();
    DefValProp->SetStringField(TEXT("type"), TEXT("string"));
    DefValProp->SetStringField(TEXT("description"), TEXT("Optional default value string representation."));
    Properties->SetObjectField(TEXT("default_value"), DefValProp);

    TSharedPtr<FJsonObject> CatProp = MakeShared<FJsonObject>();
    CatProp->SetStringField(TEXT("type"), TEXT("string"));
    CatProp->SetStringField(TEXT("description"), TEXT("Optional variable category name."));
    Properties->SetObjectField(TEXT("category"), CatProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("blueprint_path")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("variable_name")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("type")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("asset_path"), TEXT("blueprint_path"));
    return Schema;
}

FNexusToolResult FNexusToolAddBlueprintVariable::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString BpPath, Error;
    UBlueprint* BP = LoadBlueprintTarget(Arguments, BpPath, Error);
    if (!BP) return FNexusToolResult::Fail(Error);

    FString VarName;
    if (!Arguments->TryGetStringField(TEXT("variable_name"), VarName) || VarName.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'variable_name' is required."));
    }
    VarName = VarName.TrimStartAndEnd();
    FName VarFName(*VarName);

    FString TypeStr;
    if (!Arguments->TryGetStringField(TEXT("type"), TypeStr) || TypeStr.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'type' is required."));
    }

    FEdGraphPinType PinType;
    if (!ResolvePinType(TypeStr, PinType, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    if (FBlueprintEditorUtils::FindNewVariableIndex(BP, VarFName) != INDEX_NONE)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Variable '%s' already exists in Blueprint '%s'."), *VarName, *BP->GetName()));
    }

    FString DefaultValue;
    Arguments->TryGetStringField(TEXT("default_value"), DefaultValue);

    FString Category;
    Arguments->TryGetStringField(TEXT("category"), Category);

    BP->Modify();

    const bool bAdded = FBlueprintEditorUtils::AddMemberVariable(BP, VarFName, PinType, DefaultValue);
    if (!bAdded)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Failed to add member variable '%s' to Blueprint '%s'."), *VarName, *BP->GetName()));
    }

    if (!Category.IsEmpty())
    {
        FBlueprintEditorUtils::SetBlueprintVariableCategory(BP, VarFName, nullptr, FText::FromString(Category));
    }

    FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
    FKismetEditorUtilities::CompileBlueprint(BP);
    BP->MarkPackageDirty();

    const FString StatusStr = BlueprintVariableStatusToString(BP->Status);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("blueprint"), BP->GetName());
    Data->SetStringField(TEXT("variable_name"), VarName);
    Data->SetStringField(TEXT("type"), TypeStr);
    Data->SetStringField(TEXT("compile_status"), StatusStr);
    Data->SetBoolField(TEXT("is_up_to_date"), BP->Status == BS_UpToDate || BP->Status == BS_UpToDateWithWarnings);

    const FString Summary = FString::Printf(
        TEXT("Added variable '%s' (%s) to Blueprint '%s' (Compile status: %s)."),
        *VarName, *TypeStr, *BP->GetName(), *StatusStr
    );
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolAddBlueprintVariable::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString BpPath, Error;
    UBlueprint* BP = LoadBlueprintTarget(Arguments, BpPath, Error);
    if (!BP) return FNexusToolResult::Fail(Error);

    FString VarName;
    if (!Arguments->TryGetStringField(TEXT("variable_name"), VarName) || VarName.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'variable_name' is required."));
    }
    VarName = VarName.TrimStartAndEnd();
    FName VarFName(*VarName);

    FString TypeStr;
    if (!Arguments->TryGetStringField(TEXT("type"), TypeStr) || TypeStr.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'type' is required."));
    }

    FEdGraphPinType PinType;
    if (!ResolvePinType(TypeStr, PinType, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    if (FBlueprintEditorUtils::FindNewVariableIndex(BP, VarFName) != INDEX_NONE)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Variable '%s' already exists in Blueprint '%s'."), *VarName, *BP->GetName()));
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), BP->GetName());
    Change->SetStringField(TEXT("field"), FString::Printf(TEXT("variable:%s"), *VarName));
    Change->SetField(TEXT("before"), MakeShared<FJsonValueNull>());
    Change->SetStringField(TEXT("after"), TypeStr);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(
        TEXT("Preview: would add variable '%s' (%s) to Blueprint '%s'."),
        *VarName, *TypeStr, *BP->GetName()
    );
    return FNexusToolResult::Ok(RootData, Summary);
}
