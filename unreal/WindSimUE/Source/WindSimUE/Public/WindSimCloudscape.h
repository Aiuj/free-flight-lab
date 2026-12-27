#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WindSimSessionAdapter.h"
#include "WindSimCloudscape.generated.h"

class UMaterialInstanceDynamic;
class UTexture2D;
class UVolumetricCloudComponent;
class UVolumeTexture;

/** One cumulus. It has a flat base and rounded lobes above it. */
struct FWindSimCloud
{
    FVector2D CentreM = FVector2D::ZeroVector; // East, north
    double BaseM = 0.0;                        // Altitude of the flat base
    double RadiusM = 0.0;                      // Fully grown
    double HeightM = 0.0;                      // Fully grown, base to highest lobe
    double Amount = 1.0;                       // [0, 1] growth, 0 is no cloud
    int32 Seed = 0;
};

/** Heights of the mountains around a site, out to the skyline (`terrain/horizon.r16`). */
struct FWindSimHorizonHeights
{
    bool Load(const FString& SiteId);
    /** False outside the grid. Inside the far area the values are 300 m too low: ask the session there. */
    bool Sample(double EastM, double NorthM, double& OutHeightM) const;

private:
    TArray<uint16> Heights;
    int32 Nx = 0, Ny = 0;
    double CellM = 1.0, WestM = 0.0, NorthM = 0.0, ScaleM = 0.1;
};

/**
 * Volumetric cumulus of the day (design §4.3): one above each active thermal, at the base the simulation
 * gives it, and fair-weather cumulus beyond the thermals at the same level. No base is lower than
 * GroundClearanceM above the ground below the cloud. The clouds are drawn into a map (height, base, growth and slope) that the cloud
 * material turns into volumes. Strictly visual: reads the session and never changes the simulation.
 */
UCLASS()
class WINDSIMUE_API UWindSimCloudscapeComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    static constexpr int32 MapSize = 1024;
    static constexpr double MapSpanM = 64000.0;
    static constexpr double GroundClearanceM = 150.0;
    /** Decorative clouds stay this far from every thermal, so that none promises lift that is not there. */
    static constexpr double DecorDistanceM = 2500.0;

    void SetRenderer(UVolumetricCloudComponent* InRenderer) { Renderer = InRenderer; }

    /** Clouds of a new day. bThermalClouds: the session has thermals that carry clouds. */
    void Rebuild(const FWindSimSessionAdapter& Session, EWindSimWeatherCondition Weather, bool bThermalClouds);
    void Clear();
    /** Clouds grow and fade with their thermals. Called every frame, redraws about once per second. */
    void UpdateFromSession(const FWindSimSessionAdapter& Session, bool bForce = false);
    void SetShown(bool bInShown);

    /** Thermal clouds first, in the order of the thermals, then the distant ones. */
    const TArray<FWindSimCloud>& GetClouds() const { return Clouds; }
    int32 GetThermalCloudCount() const { return ThermalClouds; }
    /** Usual base of the day, in metres of altitude. */
    double GetLevelM() const { return LevelM; }
    /** Height of the cloud drawn above a point, 0 without one. */
    double GetDrawnHeightM(double EastM, double NorthM) const;
    /** Highest ground below a cloud, or a very low value where no terrain is known. */
    double HighestGroundM(const FWindSimSessionAdapter& Session, const FVector2D& CentreM, double RadiusM) const;

private:
    FIntRect Footprint(const FWindSimCloud& Cloud) const;
    static void Draw(const FWindSimCloud& Cloud, const FIntRect& Clip, TArray<FFloat16Color>& Into);
    void Upload(const FIntRect& Rect);
    void ApplyToRenderer();

    UPROPERTY(Transient)
    TObjectPtr<UVolumetricCloudComponent> Renderer = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> MapTexture = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> Material = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UVolumeTexture> Billows = nullptr;

    TArray<FWindSimCloud> Clouds;
    TArray<FWindSimCloud> Drawn; // Thermal clouds as they are in the map
    TArray<FFloat16Color> DistantMap; // Only the distant clouds
    TArray<FFloat16Color> Map;
    FWindSimHorizonHeights Horizon;
    FString HorizonSite;
    FVector DriftMs = FVector::ZeroVector;
    int32 ThermalClouds = 0;
    double LevelM = 0.0;
    double UpdatedS = -1.0;
    bool bShown = true;
};
