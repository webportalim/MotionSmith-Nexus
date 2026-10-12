#include "Tools/NexusToolCreateBlueprint.h"
#include "Engine/Blueprint.h"
#include "GameFramework/Actor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

TSharedPtr<FJsonObject> FNexusToolCreateBlueprint::GetInputSchema() const
{
    auto Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));
    auto Properties = MakeShared<FJsonObject>();
    for (const TCHAR* Field : {TEXT("asset_path"), TEXT("parent_class")})
    {
        auto Property = MakeShared<FJsonObject>();
        Property->SetStringField(TEXT("type"), TEXT("string"));
        Property->SetStringField(TEXT("description"), FString(Field) == TEXT("asset_path")
            ? TEXT("New Blueprint package path, e.g. /Game/NexusTests/BP_LiveTest.")
            : TEXT("Parent class object path; default /Script/Engine.Actor."));
        Properties->SetObjectField(Field, Property);
    }
    Schema->SetObjectField(TEXT("properties"), Properties);
    Schema->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(TEXT("asset_path"))});
    INexusEditorTool::AddArgumentAlias(Schema, TEXT("asset_path"), TEXT("blueprint_path"));
    return Schema;
}

static bool ValidateCreation(const TSharedPtr<FJsonObject>& Arguments, FString& Path, UClass*& Parent, FString& Error)
{
    if (!Arguments || !INexusEditorTool::TryGetArgument(Arguments, TEXT("asset_path"), TEXT("blueprint_path"), Path))
    { Error = TEXT("asset_path is required."); return false; }
    Path = Path.TrimStartAndEnd();
    FText Reason;
    if (!FPackageName::IsValidLongPackageName(Path, false, &Reason))
    { Error = TEXT("Invalid asset_path: ") + Reason.ToString(); return false; }
    const FString ObjectPath = Path + TEXT(".") + FPackageName::GetShortName(Path);
    if (FindPackage(nullptr, *Path) || FPackageName::DoesPackageExist(Path) || FindObject<UObject>(nullptr, *ObjectPath))
    { Error = TEXT("Asset already exists at ") + Path; return false; }
    FString ParentPath = TEXT("/Script/Engine.Actor");
    if (Arguments->HasField(TEXT("parent_class")) && !Arguments->TryGetStringField(TEXT("parent_class"), ParentPath))
    { Error = TEXT("parent_class must be a class path."); return false; }
    ParentPath = ParentPath.TrimStartAndEnd();
    Parent = LoadObject<UClass>(nullptr, *ParentPath);
    if (!Parent)
    {
        Parent = UClass::TryFindTypeSlow<UClass>(ParentPath);
    }
    if (!Parent && !ParentPath.StartsWith(TEXT("/Script/")))
    {
        const FString Candidate = TEXT("/Script/Engine.") + ParentPath;
        Parent = LoadObject<UClass>(nullptr, *Candidate);
    }
    if (!Parent || !FKismetEditorUtilities::CanCreateBlueprintOfClass(Parent))
    { Error = TEXT("Cannot create Blueprint from parent class: ") + ParentPath; return false; }
    return true;
}

FNexusToolResult FNexusToolCreateBlueprint::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());
    FString Path, Error;
    UClass* Parent = nullptr;
    if (!ValidateCreation(Arguments, Path, Parent, Error)) return FNexusToolResult::Fail(Error);
    UPackage* Package = CreatePackage(*Path);
    if (!Package) return FNexusToolResult::Fail(TEXT("Could not create Blueprint package."));
    Package->Modify();
    UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(Parent, Package,
        FName(*FPackageName::GetShortName(Path)), BPTYPE_Normal, FName(TEXT("MotionSmithNexus")));
    if (!Blueprint) return FNexusToolResult::Fail(TEXT("Could not create Blueprint."));
    Blueprint->SetFlags(RF_Transactional);
    Blueprint->MarkPackageDirty();
    FAssetRegistryModule::AssetCreated(Blueprint);
    auto Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("asset_path"), Path);
    Data->SetStringField(TEXT("object_path"), Blueprint->GetPathName());
    Data->SetStringField(TEXT("parent_class"), Parent->GetPathName());
    return FNexusToolResult::Ok(Data, TEXT("Created Blueprint at ") + Path);
}

FNexusToolResult FNexusToolCreateBlueprint::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());
    FString Path, Error;
    UClass* Parent = nullptr;
    if (!ValidateCreation(Arguments, Path, Parent, Error)) return FNexusToolResult::Fail(Error);
    auto Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), Path);
    Change->SetStringField(TEXT("field"), TEXT("blueprint"));
    Change->SetField(TEXT("before"), MakeShared<FJsonValueNull>());
    Change->SetStringField(TEXT("after"), Parent->GetPathName());
    auto Data = MakeShared<FJsonObject>();
    Data->SetArrayField(TEXT("changes"), {MakeShared<FJsonValueObject>(Change)});
    return FNexusToolResult::Ok(Data, TEXT("Would create Blueprint at ") + Path);
}
