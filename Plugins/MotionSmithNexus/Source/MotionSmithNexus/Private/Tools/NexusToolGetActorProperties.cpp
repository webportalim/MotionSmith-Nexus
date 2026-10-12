#include "Tools/NexusToolGetActorProperties.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "UObject/UnrealType.h"
#include "Dom/JsonObject.h"

TSharedPtr<FJsonObject> FNexusToolGetActorProperties::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ActorProp = MakeShared<FJsonObject>();
    ActorProp->SetStringField(TEXT("type"), TEXT("string"));
    ActorProp->SetStringField(TEXT("description"), TEXT("Actor path (e.g. '/Game/Maps/NexusTest.NexusTest:PersistentLevel.Cube_2') or Actor Label (e.g. 'Nexus_TestCube')."));
    Properties->SetObjectField(TEXT("actor"), ActorProp);

    TSharedPtr<FJsonObject> PropFilterProp = MakeShared<FJsonObject>();
    PropFilterProp->SetStringField(TEXT("type"), TEXT("string"));
    PropFilterProp->SetStringField(TEXT("description"), TEXT("Optional property name substring filter."));
    Properties->SetObjectField(TEXT("property_filter"), PropFilterProp);

    TSharedPtr<FJsonObject> LimitProp = MakeShared<FJsonObject>();
    LimitProp->SetStringField(TEXT("type"), TEXT("integer"));
    LimitProp->SetStringField(TEXT("description"), TEXT("Maximum number of properties to return (default 50)."));
    Properties->SetObjectField(TEXT("limit"), LimitProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> RequiredArray;
    RequiredArray.Add(MakeShared<FJsonValueString>(TEXT("actor")));
    Schema->SetArrayField(TEXT("required"), RequiredArray);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("actor"), TEXT("actor_reference"));
    return Schema;
}

FNexusToolResult FNexusToolGetActorProperties::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    if (!Arguments.IsValid())
    {
        return FNexusToolResult::Fail(TEXT("Missing required parameter 'actor'."));
    }

    FString ActorRef;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_reference"), ActorRef);
    ActorRef = ActorRef.TrimStartAndEnd();
    if (ActorRef.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' cannot be empty."));
    }

    FString PropFilter;
    Arguments->TryGetStringField(TEXT("property_filter"), PropFilter);

    int32 Limit = 50;
    double LimitNum = 50.0;
    if (Arguments->TryGetNumberField(TEXT("limit"), LimitNum))
    {
        Limit = FMath::Clamp(static_cast<int32>(LimitNum), 1, 200);
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World)
    {
        return FNexusToolResult::Fail(TEXT("No active editor world found."));
    }

    AActor* TargetActor = nullptr;

    // 1. Try finding by object path
    TargetActor = FindObject<AActor>(nullptr, *ActorRef);
    if (!TargetActor && World)
    {
        // 2. Try iterating by Label or Name
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->GetActorLabel().Equals(ActorRef, ESearchCase::IgnoreCase) ||
                It->GetName().Equals(ActorRef, ESearchCase::IgnoreCase) ||
                It->GetPathName().Equals(ActorRef, ESearchCase::IgnoreCase))
            {
                TargetActor = *It;
                break;
            }
        }
    }

    if (!TargetActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Actor '%s' not found in current world."), *ActorRef));
    }

    TSharedRef<FJsonObject> PropertiesObj = MakeShared<FJsonObject>();
    int32 Count = 0;

    for (TFieldIterator<FProperty> PropIt(TargetActor->GetClass()); PropIt; ++PropIt)
    {
        FProperty* Property = *PropIt;
        if (!Property) continue;

        // Focus on editable or blueprint visible properties
        const bool bIsEditable = Property->HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible);
        if (!bIsEditable) continue;

        const FString PropName = Property->GetName();
        if (!PropFilter.IsEmpty() && !PropName.Contains(PropFilter, ESearchCase::IgnoreCase))
        {
            continue;
        }

        FString ValueStr;
        Property->ExportTextItem_Direct(ValueStr, Property->ContainerPtrToValuePtr<void>(TargetActor), nullptr, TargetActor, PPF_None);

        TSharedRef<FJsonObject> PropDetails = MakeShared<FJsonObject>();
        PropDetails->SetStringField(TEXT("type"), Property->GetCPPType());
        PropDetails->SetStringField(TEXT("value"), ValueStr);

        PropertiesObj->SetObjectField(PropName, PropDetails);
        Count++;
        if (Count >= Limit)
        {
            break;
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("actor_label"), TargetActor->GetActorLabel());
    Data->SetStringField(TEXT("actor_name"), TargetActor->GetName());
    Data->SetStringField(TEXT("actor_class"), TargetActor->GetClass()->GetPathName());
    Data->SetStringField(TEXT("actor_path"), TargetActor->GetPathName());
    Data->SetNumberField(TEXT("properties_count"), Count);
    Data->SetObjectField(TEXT("properties"), PropertiesObj);

    const FString Summary = FString::Printf(TEXT("Retrieved %d properties for actor '%s'."), Count, *TargetActor->GetActorLabel());
    return FNexusToolResult::Ok(Data, Summary);
}
