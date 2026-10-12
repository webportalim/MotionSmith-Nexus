#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Write tool that spawns a new actor in the active level from a class or asset path.
 * If a StaticMesh asset is provided, spawns a StaticMeshActor with the mesh assigned.
 */
class FNexusToolSpawnActor : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("spawn_actor");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Spawns an actor in the active level from a class or asset path. If a StaticMesh is given, spawns a StaticMeshActor with that mesh. Requires user approval. Example arguments: {\"class_path\":\"/Script/Engine.StaticMeshActor\",\"asset_path\":\"/Engine/BasicShapes/Cube\",\"label\":\"NewCube\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Write;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;

    virtual bool SupportsPreview() const override { return true; }
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments) override;
};
