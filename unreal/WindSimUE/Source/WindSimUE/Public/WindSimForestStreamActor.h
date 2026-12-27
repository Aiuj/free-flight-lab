#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimForestStreamActor.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;

/** Plants of `landcover/forest.bin` (tools.site_pipeline.far): square cells, filled from the south-west. */
struct WINDSIMUE_API FWindSimForestFile
{
    struct FPlant
    {
        FVector EnuM;
        float HeightM = 0.0f;
        float RadiusM = 0.0f;
        float YawDeg = 0.0f;
        int32 Species = 0; // 0 shrub, 1 broadleaf, 2 conifer
    };
    static constexpr int32 SpeciesCount = 3;

    int32 Nx = 0;
    int32 Ny = 0;
    double XMinM = 0.0;
    double YMinM = 0.0;
    double CellM = 0.0;

    bool Load(const FString& Path);
    int32 GetPlantCount() const { return PlantCount; }
    void ReadCell(int32 Cell, TArray<FPlant>& Out) const;
    FVector2D GetCellCenterM(int32 Cell) const
    {
        return FVector2D(XMinM + (Cell % Nx + 0.5) * CellM, YMinM + (Cell / Nx + 0.5) * CellM);
    }

private:
    TArray<uint8> Bytes;
    int32 PlantCount = 0;
};

/**
 * Trees of a site with a far area. There are too many for one level, so only the cells around the
 * camera hold instances. Visual only.
 */
UCLASS()
class WINDSIMUE_API AWindSimForestStreamActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimForestStreamActor();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UFUNCTION(BlueprintCallable, Category = "WindSim|Vegetation")
    void ConfigureSite(const FString& InAssetDir, const FString& InSiteId);

    int32 GetLoadedCellCount() const { return Loaded.Num(); }

    static constexpr double ShowRadiusM = 2500.0;
    static constexpr double DropRadiusM = 2900.0;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Site")
    FString SiteAssetDir;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Site")
    FString SiteId;

private:
    void ShowCell(int32 Cell);
    void DropCell(int32 Cell);

    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMesh>> Meshes;

    // Every component made so far. Those of dropped cells are used again.
    UPROPERTY(Transient)
    TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Components;

    TMap<int32, TArray<UHierarchicalInstancedStaticMeshComponent*>> Loaded;
    TArray<UHierarchicalInstancedStaticMeshComponent*> Free[FWindSimForestFile::SpeciesCount];
    FWindSimForestFile Forest;
};
