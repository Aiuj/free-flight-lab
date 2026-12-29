#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimSessionAdapter.h"
#include "WindSimSign.h"
#include "WindSimAerologyActor.generated.h"

class UProceduralMeshComponent;

/**
 * Visual 3D aerology overlay, sampled read-only from libwindsim's active wind field: advected wind
 * tracers, ridge lift streamlines, thermals as widening and leaning columns of rising rings, and the
 * turbulent rollers behind the relief as turning red coils. Thermals and rollers carry their name.
 * It holds everything about the air and nothing about where to go (P4-B10).
 *
 * Strictly visual: never mutates simulation state or replay hashes.
 */
UCLASS()
class WINDSIMUE_API AWindSimAerologyActor : public AActor
{
    GENERATED_BODY()

public:
    AWindSimAerologyActor();

    virtual void BeginPlay() override;
    void AdvanceFlow(const FWindSimSessionAdapter& SessionAdapter);
    int32 GetTracerCount() const { return Tracers.Num(); }
    double GetFlowDistanceM() const { return FlowDistanceM; }

    /** Sample the active wind & terrain field read-only and rebuild 3D thermal + ridge-lift ribbons. */
    void RebuildFromSession(const FWindSimSessionAdapter& SessionAdapter);

    void SetAerologyVisible(bool bInVisible);
    bool IsAerologyVisible() const { return bAerologyVisible; }
    void ToggleAerologyVisible() { SetAerologyVisible(!bAerologyVisible); }

    int32 GetThermalMarkerCount() const { return ThermalColumnCount; }
    int32 GetDynamicRibbonCount() const { return DynamicRibbonCount; }
    int32 GetRotorMarkerCount() const { return RotorMarkerCount; }

    int32 GetLiftPathCount() const { return LiftPaths.Num(); }
    int32 GetConvectivePathCount() const { return ConvectivePathCount; }
    /** Text on a sign, empty when hidden: thermals first, the roller last. */
    FString GetSignText(int32 Index) const { return Signs.IsValidIndex(Index) && Signs[Index].IsShown() ? Signs[Index].GetText() : FString(); }
    double GetMaxLiftRiseM() const { return MaxLiftRiseM; }
    /** Thermals drawn as columns, and 60 m lengths of roller drawn behind the relief. */
    int32 GetColumnCount() const { return ColumnCount; }
    int32 GetRollerCount() const { return RollerCount; }

private:
    struct FLiftPath
    {
        TArray<FVector> Points;
        bool bConvective;
    };
    void SampleLiftPaths(const FWindSimSessionAdapter& Session, const FVector& Pilot);
    /** Two-sided camera-facing ribbons in one mesh section of constant size. */
    struct FRibbonSection
    {
        TArray<FVector> Vertices, Normals;
        TArray<FVector2D> UV;
        TArray<FColor> Colors;
        TArray<int32> Indices;
        bool bCreated = false;
        void Reset();
        void Add(const TArray<FVector>& PointsUe, const TArray<double>& HalfWidthsCm, const TArray<FColor>& PointColors,
                 const FVector& EyeUe);
    };
    void UpdateColumns(const FWindSimSessionAdapter& Session, const FVector& Pilot);
    void UpdateRollers(const FWindSimSessionAdapter& Session, const FVector& Pilot);
    /** Pads the section to Capacity vertices, so that later updates keep the buffers. */
    void Submit(FRibbonSection& Section, int32 SectionIndex, int32 Capacity, const FVector& PadUe);
    FRibbonSection ColumnRibbons;
    FRibbonSection RollerRibbons;
    int32 ColumnCount = 0;
    int32 RollerCount = 0;
    /** Names on the thermals, then one on the nearest roller. */
    void UpdateSigns(const FWindSimSessionAdapter& Session, const FVector& Pilot);
    UPROPERTY(Transient)
    TArray<FWindSimSign> Signs;
    TArray<int32> ShownThermals;
    FVector NearestRollerM = FVector::ZeroVector;
    FVector RollerSignM = FVector::ZeroVector;
    double RollerSignS = -1.0;

    TArray<FLiftPath> LiftPaths;
    int32 ConvectivePathCount = 0;
    double MaxLiftRiseM = 0;
    double NextSampleS = 0;
    UPROPERTY(VisibleAnywhere, Category = "WindSim|Aerology")
    TObjectPtr<UProceduralMeshComponent> AerologyMesh = nullptr;

    bool bAerologyVisible = false;
    int32 ThermalColumnCount = 0;
    int32 DynamicRibbonCount = 0;
    int32 RotorMarkerCount = 0;
    struct FTracer
    {
        FVector Position;
        FVector Wind;
        FVector PreviousWind;
        double RemainingS;
        bool bRotor;
        bool bGroundLayer;
        bool bThermal;
    };
    TArray<FTracer> Tracers;
    FRandomStream Random;
    double LastTimeS = -1;
    double FlowDistanceM = 0;
    int32 Frame = 0;
};
