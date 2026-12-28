#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimSite.h"
#include "WindSimRegionMap.generated.h"

class ACameraActor;
class UProceduralMeshComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * Relief map of the south-east of France behind the start page, with one pin per site (ADR-0025).
 * On a screen a camera glides over it. In the headset it lies still like a table top, because a
 * moving view that the head does not follow makes people sick.
 * The relief comes from `scripts/unreal.ps1 generate-region`. Without it the start page keeps its
 * plain background.
 */
UCLASS()
class WINDSIMUE_API AWindSimRegionMap : public AActor
{
    GENERATED_BODY()

public:
    // The square of tools/site_pipeline/region.py, Lambert-93 metres.
    static constexpr double WestM = 700000.0;
    static constexpr double SouthM = 6190000.0;
    static constexpr double SpanM = 400000.0;
    static constexpr double MapSizeCm = 10000.0; // Width of the mesh at scale 1
    static constexpr double ReliefFactor = 2.5;  // Heights are drawn larger than life
    static constexpr const TCHAR* MeshPath = TEXT("/Game/Generated/Region/SM_SouthFrance");

    AWindSimRegionMap();

    /** Lambert-93 easting and northing of a WGS84 position (metres). */
    static FVector2D ToLambert93(double LatitudeDeg, double LongitudeDeg);
    /** Position on the map mesh (cm at scale 1, x east, y south). */
    static FVector ToMapCm(double LatitudeDeg, double LongitudeDeg, double UpM);
    static FVector PlaceOnMapCm(const FWindSimSiteOption& Site, const FWindSimPlace& Place);

    bool HasRelief() const { return bHasRelief; }
    void SetSites(const TArray<FWindSimSiteOption>& InSites);
    void Select(int32 SiteIndex, int32 LaunchIndex);
    /** Screen mode: every site in view, or the launches of the selected one. */
    /**
     * View from the south that puts every place inside a part of the screen, in [-1, 1] with y up.
     * TanX and TanY are the tangents of the half angles of view.
     */
    static void FrameCm(const TArray<FVector>& PlacesCm, double PitchDeg, double TanX, double TanY, const FBox2D& Free,
                        FVector& OutFocusCm, double& OutDistanceCm, double NearestCm = 3500.0);
    void SetWholeMap(bool bWhole) { bWholeMap = bWhole; }
    int32 GetSiteCount() const { return Sites.Num(); }

    /** Screen mode: the map far above the site, and a camera that glides over it. */
    void ShowOnScreen(const FVector& OriginCm);
    /**
     * Headset mode: a map 2.6 m wide in front of the pilot. The far sites (Annecy) must show below the
     * menu, checked by WindSim.P4.MapBelowMenu.
     */
    static constexpr double TableScale = 0.026;
    static constexpr double TableAheadCm = 185.0;
    static constexpr double TableBelowCm = 88.0;
    /** Angle below the eyes (degrees) of the top of a pin and its name on the table. */
    static double GetTablePinBelowDeg(const FVector& PlaceCm);
    void ShowAsTable(const FVector& EyeCm, const FVector& Forward);
    void Advance(float DeltaSeconds);

    ACameraActor* GetMapCamera() const { return Camera; }
    FVector GetPinTopCm(int32 SiteIndex) const;
    FVector GetLaunchCm(int32 LaunchIndex) const;

protected:
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    void BuildPins();

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Relief = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<ACameraActor> Camera = nullptr;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UProceduralMeshComponent>> Pins;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UTextRenderComponent>> Labels;
    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> LaunchMarks = nullptr;

    TArray<FWindSimSiteOption> Sites;
    int32 SelectedSite = 0;
    int32 SelectedLaunch = 0;
    bool bHasRelief = false;
    bool bTable = false;
    bool bWholeMap = true;
    bool bLaunchMarksDirty = true;
    double AgeS = 0.0;
    FVector FocusCm = FVector::ZeroVector; // On the map, at scale 1
    double DistanceCm = 0.0;
    double PitchDeg = 0.0;
};
