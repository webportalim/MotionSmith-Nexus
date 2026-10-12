#include "Tools/NexusToolListLevelActors.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"

TSharedPtr<FJsonObject> FNexusToolListLevelActors::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ClassFilterProp = MakeShared<FJsonObject>();
    ClassFilterProp->SetStringField(TEXT("type"), TEXT("string"));
    ClassFilterProp->SetStringField(TEXT("description"), TEXT("Optional actor class name filter (e.g. 'StaticMeshActor', 'PointLight'). Case-insensitive."));
    Properties->SetObjectField(TEXT("class_filter"), ClassFilterProp);

    TSharedPtr<FJsonObject> NameFilterProp = MakeShared<FJsonObject>();
    NameFilterProp->SetStringField(TEXT("type"), TEXT("string"));
    NameFilterProp->SetStringField(TEXT("description"), TEXT("Optional actor label or object name substring filter. Case-insensitive."));
    Properties->SetObjectField(TEXT("name_filter"), NameFilterProp);

    TSharedPtr<FJsonObject> LimitProp = MakeShared<FJsonObject>();
    LimitProp->SetStringField(TEXT("type"), TEXT("integer"));
    LimitProp->SetStringField(TEXT("description"), TEXT("Maximum number of actors to return (default 100, max 1000)."));
    Properties->SetObjectField(TEXT("limit"), LimitProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

FNexusToolResult FNexusToolListLevelActors::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World)
    {
        return FNexusToolResult::Fail(TEXT("No active editor world found."));
    }

    FString ClassFilter;
    FString NameFilter;
    int32 Limit = 100;

    if (Arguments.IsValid())
    {
        Arguments->TryGetStringField(TEXT("class_filter"), ClassFilter);
        Arguments->TryGetStringField(TEXT("name_filter"), NameFilter);
        double LimitNum = 100.0;
        if (Arguments->TryGetNumberField(TEXT("limit"), LimitNum))
        {
            Limit = FMath::Clamp(static_cast<int32>(LimitNum), 1, 1000);
        }
    }

    TArray<TSharedPtr<FJsonValue>> ActorList;
    int32 TotalMatched = 0;

    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (!IsValid(Actor))
        {
            continue;
        }

        const FString ActorName = Actor->GetName();
        const FString ActorLabel = Actor->GetActorLabel();
        const FString ClassName = Actor->GetClass() ? Actor->GetClass()->GetName() : TEXT("");

        if (!ClassFilter.IsEmpty())
        {
            if (!ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase))
            {
                continue;
            }
        }

        if (!NameFilter.IsEmpty())
        {
            if (!ActorLabel.Contains(NameFilter, ESearchCase::IgnoreCase) &&
                !ActorName.Contains(NameFilter, ESearchCase::IgnoreCase))
            {
                continue;
            }
        }

        TotalMatched++;
        if (ActorList.Num() >= Limit)
        {
            continue;
        }

        TSharedRef<FJsonObject> ActorObj = MakeShared<FJsonObject>();
        ActorObj->SetStringField(TEXT("label"), ActorLabel);
        ActorObj->SetStringField(TEXT("name"), ActorName);
        ActorObj->SetStringField(TEXT("class"), ClassName);
        ActorObj->SetStringField(TEXT("path"), Actor->GetPathName());

        const FVector Location = Actor->GetActorLocation();
        TSharedRef<FJsonObject> LocObj = MakeShared<FJsonObject>();
        LocObj->SetNumberField(TEXT("x"), Location.X);
        LocObj->SetNumberField(TEXT("y"), Location.Y);
        LocObj->SetNumberField(TEXT("z"), Location.Z);
        ActorObj->SetObjectField(TEXT("location"), LocObj);

        ActorObj->SetBoolField(TEXT("is_hidden"), Actor->IsHiddenEd());

        ActorList.Add(MakeShared<FJsonValueObject>(ActorObj));
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetNumberField(TEXT("returned_count"), ActorList.Num());
    Data->SetNumberField(TEXT("total_matched"), TotalMatched);
    Data->SetArrayField(TEXT("actors"), ActorList);

    const FString Summary = FString::Printf(TEXT("Listed %d actor(s) (total matched: %d) from level '%s'."),
        ActorList.Num(), TotalMatched, *World->GetName());
    return FNexusToolResult::Ok(Data, Summary);
}
