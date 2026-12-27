#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimVegetationActor.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UProceduralMeshComponent;

/**
 * Populates La Romaniere Provence vegetation from aerial-imagery-derived
 * `sites/romaniere-barres-rouges/landcover/vegetation_instances.csv` using
 * UHierarchicalInstancedStaticMeshComponent (HISM) with distance culling for 90 Hz VR budget.
 *
 * Also draws the landing T of Landing 1876 while keeping
 * both clearance zones free of trees and shrubs.
 */
UCLASS()
class WINDSIMUE_API AWindSimVegetationActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimVegetationActor();

    virtual void BeginPlay() override;

    /**
     * Load vegetation instances from CSV (`east_m,north_m,up_m,class_id,height_m,crown_radius_m,yaw_deg`)
     * and populate HISM components. Returns total instance count added.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Vegetation")
    int32 PopulateFromCsv(const FString& CsvPath);

    /** Point the actor at a site's assets, data and places. Call before PopulateFromCsv. */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Vegetation")
    void ConfigureSite(const FString& InAssetDir, const FString& InSiteId, double InLandingEastM,
                       double InLandingNorthM);

    /** Convenience loader for `sites/<SiteId>/landcover/vegetation_instances.csv`. */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Vegetation")
    int32 PopulateDefaultSite();

    /** Build the ground marker of Landing 1876. */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Vegetation")
    void BuildLaunchAndLandingMarkers(float LaunchElevationM = 251.0f, float LandingElevationM = 109.0f);

    int32 GetTotalInstanceCount() const { return TotalInstances; }
    int32 GetInstancesInClearZones() const { return RejectedClearZoneInstances; }

    // The launch is the site origin.
    static constexpr double LaunchEastM = 0.0;
    static constexpr double LaunchNorthM = 0.0;
    static constexpr double LaunchClearRadiusM = 30.0;
    static constexpr double LandingClearRadiusM = 60.0;

    /** The plants of a site with a far area come from AWindSimForestStreamActor. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WindSim|Site")
    bool bRocksOnly = false;

    // Defaults are La Romaniere, so its existing map needs no regeneration.
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Site")
    FString SiteAssetDir = TEXT("/Game/Generated/Romaniere");

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Site")
    FString SiteId = TEXT("romaniere-barres-rouges");

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Site")
    double LandingEastM = 104.80;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Site")
    double LandingNorthM = -699.97;

private:
    void ConfigureHismMeshesAndMaterials();

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    TObjectPtr<USceneComponent> RootScene = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    TObjectPtr<UHierarchicalInstancedStaticMeshComponent> PineForestHism = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    TObjectPtr<UHierarchicalInstancedStaticMeshComponent> ScatteredOakHism = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    TObjectPtr<UHierarchicalInstancedStaticMeshComponent> GarrigueShrubHism = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    TObjectPtr<UHierarchicalInstancedStaticMeshComponent> LimestoneRockHism = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    TObjectPtr<UProceduralMeshComponent> LandmarksMesh = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    int32 TotalInstances = 0;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Vegetation")
    int32 RejectedClearZoneInstances = 0;
};
