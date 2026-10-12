#include "Tools/NexusToolGetSelection.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"

TSharedPtr<FJsonObject> FNexusToolGetSelection::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));
    
    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();
    
    TSharedPtr<FJsonObject> LimitProp = MakeShared<FJsonObject>();
    LimitProp->SetStringField(TEXT("type"), TEXT("integer"));
    LimitProp->SetStringField(TEXT("description"), TEXT("Maximum number of selected actors to return (default 100)."));
    Properties->SetObjectField(TEXT("limit"), LimitProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

FNexusToolResult FNexusToolGetSelection::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    int32 Limit = 100;
    if (Arguments.IsValid())
    {
        double LimitNumber = 100.0;
        if (Arguments->TryGetNumberField(TEXT("limit"), LimitNumber))
        {
            Limit = FMath::Clamp(static_cast<int32>(LimitNumber), 1, 500);
        }
    }

    TArray<TSharedPtr<FJsonValue>> SelectedActors;
    USelection* SelectedActorSet = GEditor->GetSelectedActors();
    if (SelectedActorSet)
    {
        for (FSelectionIterator It(*SelectedActorSet); It && SelectedActors.Num() < Limit; ++It)
        {
            AActor* Actor = Cast<AActor>(*It);
            if (!Actor)
            {
                continue;
            }

            TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
            Entry->SetStringField(TEXT("label"), Actor->GetActorLabel());
            Entry->SetStringField(TEXT("name"), Actor->GetName());
            Entry->SetStringField(TEXT("path"), Actor->GetPathName());
            Entry->SetStringField(TEXT("class"), Actor->GetClass() ? Actor->GetClass()->GetPathName() : TEXT("Unknown"));
            
            const FTransform Transform = Actor->GetActorTransform();
            TSharedRef<FJsonObject> TransformObj = MakeShared<FJsonObject>();
            
            const FVector Location = Transform.GetLocation();
            TSharedRef<FJsonObject> LocObj = MakeShared<FJsonObject>();
            LocObj->SetNumberField(TEXT("x"), Location.X);
            LocObj->SetNumberField(TEXT("y"), Location.Y);
            LocObj->SetNumberField(TEXT("z"), Location.Z);
            TransformObj->SetObjectField(TEXT("location"), LocObj);

            const FRotator Rotator = Transform.Rotator();
            TSharedRef<FJsonObject> RotObj = MakeShared<FJsonObject>();
            RotObj->SetNumberField(TEXT("pitch"), Rotator.Pitch);
            RotObj->SetNumberField(TEXT("yaw"), Rotator.Yaw);
            RotObj->SetNumberField(TEXT("roll"), Rotator.Roll);
            TransformObj->SetObjectField(TEXT("rotation"), RotObj);

            const FVector Scale = Transform.GetScale3D();
            TSharedRef<FJsonObject> ScaleObj = MakeShared<FJsonObject>();
            ScaleObj->SetNumberField(TEXT("x"), Scale.X);
            ScaleObj->SetNumberField(TEXT("y"), Scale.Y);
            ScaleObj->SetNumberField(TEXT("z"), Scale.Z);
            TransformObj->SetObjectField(TEXT("scale"), ScaleObj);

            Entry->SetObjectField(TEXT("transform"), TransformObj);

            TArray<TSharedPtr<FJsonValue>> TagsArray;
            for (const FName& Tag : Actor->Tags)
            {
                TagsArray.Add(MakeShared<FJsonValueString>(Tag.ToString()));
            }
            Entry->SetArrayField(TEXT("tags"), TagsArray);

            SelectedActors.Add(MakeShared<FJsonValueObject>(Entry));
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetNumberField(TEXT("count"), SelectedActors.Num());
    Data->SetArrayField(TEXT("actors"), SelectedActors);

    const FString Summary = FString::Printf(TEXT("Retrieved %d selected actor(s) from current level."), SelectedActors.Num());
    return FNexusToolResult::Ok(Data, Summary);
}
