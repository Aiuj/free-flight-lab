#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimPathOverlayActor.generated.h"

class UProceduralMeshComponent;

struct FWindSimTrackPoint
{
    double TimeS = 0.0;
    double EastM = 0.0;
    double NorthM = 0.0;
    double UpM = 0.0;
};

/**
 * Visual-only 3D recorded path overlay (design §5.4 / P1 exit criterion).
 * Loads a site-frame track (JSON/CSV) or generates a default synthetic ridge-soaring reference
 * track and renders it as a 3D ribbon coloured by climb/sink rate.
 *
 * STRICT INVARIANT: This actor NEVER reads or writes libwindsim simulation state.
 * Toggling visibility leaves replay hashes bit-for-bit identical.
 */
UCLASS()
class WINDSIMUE_API AWindSimPathOverlayActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimPathOverlayActor();

    virtual void BeginPlay() override;

    /** Load site-frame track points from CSV (time_s,east_m,north_m,up_m). Returns true on success. */
    bool LoadTrackFromCsv(const FString& FilePath);

    /** Populate a built-in synthetic Barres Rouges reference ridge track if no external file is present. */
    void BuildDefaultSyntheticRidgeTrack();

    void SetOverlayVisible(bool bVisible);
    bool IsOverlayVisible() const { return bOverlayVisible; }
    void ToggleOverlayVisible() { SetOverlayVisible(!bOverlayVisible); }

    int32 GetPointCount() const { return TrackPoints.Num(); }

private:
    void RebuildRibbonMesh();

    UPROPERTY(VisibleAnywhere)
    TObjectPtr<UProceduralMeshComponent> RibbonMesh = nullptr;

    TArray<FWindSimTrackPoint> TrackPoints;
    bool bOverlayVisible = false;
};
