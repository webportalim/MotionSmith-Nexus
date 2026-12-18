#pragma once
#include "Tools/NexusEditorTool.h"

class FNexusToolCreateBlueprint : public INexusEditorTool
{
public:
    virtual FString GetName() const override { return TEXT("create_blueprint"); }
    virtual FString GetDescription() const override
    {
        return TEXT("Creates a Blueprint without overwriting existing assets. Requires approval. Example arguments: {\"asset_path\":\"/Game/NexusTests/BP_LiveTest\",\"parent_class\":\"/Script/Engine.Actor\"}");
    }
    virtual ENexusToolClass GetClass() const override { return ENexusToolClass::Write; }
    virtual TArray<FString> GetWritePathArguments() const override { return {TEXT("asset_path"), TEXT("blueprint_path")}; }
    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;
    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
    virtual bool SupportsPreview() const override { return true; }
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments) override;
};
