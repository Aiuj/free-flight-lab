#pragma once

#include "Components/SceneComponent.h"
#include "CoreMinimal.h"
#include "WindSimCanopyShape.h"
#include "WindSimEquipmentLibrary.h"
#include "WindSimSessionAdapter.h"
#include "WindSimCanopyComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UTexture2D;

/**
 * High-detail procedural paraglider canopy, A/A'/B/C risers, maillons, pulleys,
 * 3-tier branching suspension line cascade, and dynamic brake toggles driven by
 * the equipment/paragliding/ Glider Library.
 *
 * Purely visual: responds to brake deflection, speed bar, weight shift, and P2
 * launch/inflation/landing state without ever affecting simulation state or replay hashes.
 */
UCLASS(ClassGroup = (WindSim), meta = (BlueprintSpawnableComponent))
class WINDSIMUE_API UWindSimCanopyComponent : public USceneComponent
{
    GENERATED_BODY()

public:
    UWindSimCanopyComponent();

    // Visual riser starts in the neutral eye frame, clear of the head (checked by WindSim.P2.HarnessClearance).
    static FVector RiserAnchor(double Side) { return FVector(-8, Side * 38, 24); }

    /** Main carabiner at chest height. It slides with the seat, and the riser webbing starts there. */
    static FVector CarabinerCm(double Side, float WeightShift) { return FVector(8, Side * 22.5 + WeightShift * 9.5, -45); }

    virtual void OnRegister() override;

    /** Load a new glider specification from the library and rebuild livery texture & geometry. */
    void ApplyGliderSpec(const FWindSimGliderVisualSpec& NewSpec);

    const FWindSimGliderVisualSpec& GetActiveGliderSpec() const { return ActiveSpec; }

    /** Legacy airborne-only wrapper (calls UpdateVisualState with Airborne & inflation=1.0). */
    void UpdateControlVisuals(float LeftBrake, float RightBrake, float SpeedBar);

    /** Full P2/P3 visual update reflecting inflation, ground handling, launch, airborne, landed,
     *  asymmetric collapses, and canopy pitch surges ("abattées"). */
    void UpdateVisualState(float LeftBrake, float RightBrake, float SpeedBar,
                           EWindSimFlightPhase Phase, float InflationProgress,
                           float CanopyPitchDeg = 0.0f, float CanopyRollDeg = 0.0f,
                           float WeightShift = 0.0f,
                           float LeftCollapse = 0.0f, float RightCollapse = 0.0f,
                           float CanopySurgeDeg = 0.0f);

    /** Heading of the wing relative to the pilot, who can turn under it on the ground (+ to the right). The
     *  time carries the swing of the wing over the lift-off. Applied by the next UpdateVisualState. */
    void SetWingHeading(float YawDeg, float DeltaSeconds);

    /** Middle of the leading edge in the frame of the component, as drawn (for tests). */
    FVector GetLeadingEdgeCm() const;

    /** Folded tips, B-stall crease, reserve parachute and stalled halves, all [0, 1]. Applied by the next
     *  UpdateVisualState. */
    void SetManoeuvreState(float BigEars, float BStall, float Reserve, float StallLeft = 0.0f, float StallRight = 0.0f);

    /** Ground for the wing to lie on once the flight is over: eye height above the feet, and the height of
     *  the ground above the feet at the GroundPointCm places, all in cm. */
    static constexpr int32 GroundRows = 7;
    static constexpr int32 GroundColumns = 13;
    static FVector2D GroundPointCm(int32 Row, int32 Column) { return FVector2D(150.0 - 225.0 * Row, (Column - 6) * 110.0); }
    void SetGroundCm(float EyeHeightCm, const TArray<float>& RiseCm);

    /** Centre of the wing's middle section in this component's space (cm), for tests. */
    FVector GetWingCentreCm() const { return FVector(0.0, 0.0, ActiveSpec.CanopyHeightM * 100.0); }

    /** Outer A-riser (A') and the first part of its line, without any pull: the part a hand can take
     *  for big ears. In this component's space (cm). */
    void GetOuterARiserCm(double Side, FVector& OutLow, FVector& OutHigh) const;
    /** Where a hand holds that riser, including the current pull. */
    FVector GetOuterARiserGripCm(double Side) const;
    /** Moves the top of the outer A-riser with the hand that pulls it (cm). */
    void SetOuterARiserPull(double Side, const FVector& PullCm);

    void SetCanopyVisible(bool bInVisible);

    /** World-local positions of the left/right brake toggles in HarnessPivot space (for external pilot hands). */
    FVector GetBrakeTogglePosition(double Side) const;
    void SetHeldToggle(int32 Index, bool bHeld, const FVector& HandCm);

    EWindSimFlightPhase GetCurrentVisualPhase() const { return LastPhase; }
    float GetCurrentInflationProgress() const { return LastInflationProgress; }

private:
    struct FCanopyTabGrid
    {
        // Attachment tabs per side: rows A (0), B (1), C (2), Brake TE (3), plus tip stabilo
        TArray<FVector> LeftRowA;
        TArray<FVector> LeftRowB;
        TArray<FVector> LeftRowC;
        TArray<FVector> LeftBrakeTE;
        FVector LeftStabilo = FVector::ZeroVector;

        TArray<FVector> RightRowA;
        TArray<FVector> RightRowB;
        TArray<FVector> RightRowC;
        TArray<FVector> RightBrakeTE;
        FVector RightStabilo = FVector::ZeroVector;
    };

    FCanopyTabGrid LastTabs;
    float LastTiltRad = 0.0f;
    float LastSmoothInflation = 0.0f;
    bool bToggleMoved = false;

    FVector OuterARiserPullCm[2] = {FVector::ZeroVector, FVector::ZeroVector};
    float BigEarsShown = 0.0f;
    float BStallShown = 0.0f;
    float ReserveShown = 0.0f;
    float StallLeftShown = 0.0f;
    float StallRightShown = 0.0f;
    float WingYawDeg = 0.0f;
    float GroundTiltDeg = 0.0f;   // Last tilt on the ground
    float LiftoffTiltDeg = 0.0f;  // What is left of it after the lift-off
    bool bManoeuvreMoved = false;
    float GroundBelowEyeCm = 165.0f;
    TArray<float> GroundRiseCm;
    float GroundRiseAt(float X, float Y) const;
    int32 RiggingVertexCount[2] = {-1, -1};

    void BuildReserveMesh();
    void UpdateReserveMesh();

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> ReserveMesh = nullptr;

    void EnsureMaterialsAndTexture();
    void RebuildLiveryTexture();
    void BuildCanopyTopology();
    void RebuildCanopyGeometry(float LeftBrake, float RightBrake, float SpeedBar,
                               EWindSimFlightPhase Phase, float InflationProgress,
                               float CanopyPitchDeg, float CanopyRollDeg, float WeightShift,
                               float LeftCollapse, float RightCollapse, float CanopySurgeDeg);
    void BuildRiggingAndLinesGeometry(const FCanopyTabGrid& Tabs, float LeftBrake, float RightBrake,
                                      float SpeedBar, float BackTiltRad, float SmoothInfl);

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> CanopyMesh = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> RiggingMesh = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> LiveryTexture = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> CanopyMaterialInst = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> LinesMaterialInst = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> HardwareMaterialInst = nullptr;

    FWindSimGliderVisualSpec ActiveSpec = FWindSimGliderVisualSpec::MakeEnB24Default();

    // Cached canopy mesh buffers to avoid reallocations and index rebuilds on control updates
    TArray<FVector> CachedVerts;
    TArray<FVector> CachedNormals;
    TArray<FVector2D> CachedUVs;
    TArray<FColor> CachedColors;
    TArray<int32> CachedTriangles;

    /** Vertex of a rib wall or cell lining, placed between two skin vertices. */
    struct FInnerVertex
    {
        int32 A;
        int32 B;
        float Alpha;
        int32 NormalFrom; // INDEX_NONE: opposite of the skin normal at A
        int32 NormalTo;
    };
    TArray<FInnerVertex> InnerVerts;
    FWindSimCanopyShape Shape;
    bool bTopologyCreated = false;

    bool Held[2] = {};
    FVector HeldHandCm[2] = {};
    FVector LastLeftTogglePos = FVector(12.0, -34.0, 22.0);
    FVector LastRightTogglePos = FVector(12.0, 34.0, 22.0);

    float LastLeftBrake = -1.0f;
    float LastRightBrake = -1.0f;
    float LastSpeedBar = -1.0f;
    EWindSimFlightPhase LastPhase = EWindSimFlightPhase::Airborne;
    float LastInflationProgress = -1.0f;
    float LastCanopyPitchDeg = 0.0f;
    float LastCanopyRollDeg = 0.0f;
    float LastWeightShift = 0.0f;
    /** Riser geometry, kept while only the brakes or the wing move. */
    TSharedPtr<struct FWindSimRiserShape> Risers;
    float LastLeftCollapse = 0.0f;
    float LastRightCollapse = 0.0f;
    float LastCanopySurgeDeg = 0.0f;
    bool bGeometryBuilt = false;
};
