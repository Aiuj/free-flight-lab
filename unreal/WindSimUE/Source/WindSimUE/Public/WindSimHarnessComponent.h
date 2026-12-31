#pragma once

#include "Components/SceneComponent.h"
#include "CoreMinimal.h"
#include "WindSimEquipmentLibrary.h"
#include "WindSimSessionAdapter.h"
#include "WindSimHarnessComponent.generated.h"

class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UTexture;

/**
 * Procedural 3D paragliding harness, realistic articulated pilot body, and cockpit flight deck
 * attached to HarnessPivot (pilot eye origin).
 *
 * Purely visual: never affects simulation state or replay hashes.
 * - First-person & External modes: renders harness seat/pod, carabiners, chest strap, reserve handle,
 *   front cockpit flight deck with a large-screen live GPS-vario display, AND a realistic articulated
 *   pilot body (softshell jacket torso, 2-bone IK arms + gloved hands gripping brake toggles or VR
 *   controllers, 2-bone IK legs + knees + hiking/flying boots animating with launch run & speed-bar).
 * - External camera mode: additionally renders the pilot's aerodynamic helmet, tinted visor, and neck
 *   gaiter (hidden in 1st-person so it never obstructs the pilot camera).
 */
UCLASS(ClassGroup = (WindSim), meta = (BlueprintSpawnableComponent))
class WINDSIMUE_API UWindSimHarnessComponent : public USceneComponent
{
    GENERATED_BODY()

public:
    UWindSimHarnessComponent();

    virtual void OnRegister() override;

    void ApplyHarnessSpec(const FWindSimHarnessSpec& NewSpec);
    const FWindSimHarnessSpec& GetActiveHarnessSpec() const { return ActiveSpec; }

    /** Select the visual pilot avatar (Male / Female). Purely visual, zero effect on physics. */
    void SetPilotGender(EWindSimPilotGender NewGender);
    EWindSimPilotGender GetPilotGender() const { return PilotGender; }

    /** Bind the live UCanvasRenderTarget2D from UWindSimVarioComponent onto the 3D cockpit vario screen. */
    void SetVarioScreenTexture(UTexture* InScreenTexture);

    void UpdateHarnessState(float AltitudeAglM, float SpeedBar, float WeightShift,
                            EWindSimFlightPhase Phase,
                            const FVector& LeftHandTargetPos, const FVector& RightHandTargetPos,
                            bool bExternalCameraActive,
                            float GroundspeedMs = 0.0f,
                            float SimTimeS = 0.0f);

    void SetHarnessVisible(bool bInVisible);

    /** Boot ankle target in harness frame (cm), shared by built-in and skeletal pilots (unit-testable). */
    static FVector ComputeAnkleTargetCm(float SideF, bool bIsPod, bool bFemale, float SeatedBlend, float SpeedBar,
                                        float ShiftY, float SeatZ, float GroundspeedMs, float StridePhase,
                                        bool bCrashed = false);

    /** Current integrated running stride phase (rad) and vertical bob (cm, desktop visual only). */
    float GetLastStridePhase() const { return AccumulatedStridePhase; }
    float GetLastRunningBobCm() const { return LastRunningBobCm; }

    /** Returns the cockpit vario screen center in HarnessPivot local space (cm) for inspection/tests. */
    FVector GetCockpitVarioLocalCenterCm() const { return LastCockpitScreenCenterCm; }

    /** Red reserve handle in this component's space (cm): where the right hand must reach. */
    FVector GetReserveHandleLocalCm() const { return LastReserveHandleCm; }

    /** True if a photorealistic SkeletalMesh pilot (/Game/Assets/Pilot/SK_Pilot) is loaded. */
    bool HasCustomPilotMesh() const { return bHasCustomPilotMesh; }

    /** True if a photorealistic StaticMesh harness (/Game/Assets/Equipment/SM_Harness*) is loaded. */
    bool HasCustomHarnessMesh() const { return bHasCustomHarnessMesh; }

private:
    void EnsureMaterials();
    void TryLoadPhotorealisticOverrides();
    void RebuildHarnessGeometry(float SeatedBlend, float SpeedBar, float WeightShift);
    void BuildHarnessShape(float SeatedBlend, float SpeedBar);
    void RebuildPilotBodyGeometry(float SeatedBlend, float SpeedBar, float WeightShift,
                                  const FVector& LeftHandPos, const FVector& RightHandPos,
                                  float GroundspeedMs, float StridePhase, bool bCrashed);
    void RebuildExternalHeadGeometry(float WeightShift);

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> HarnessMesh = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> VarioScreenMesh = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> PilotBodyMesh = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> ExternalHeadMesh = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UPoseableMeshComponent> CustomPilotMesh = nullptr;

    /** Optional MetaHuman parts (face, outfit, feet) that follow the pilot body's pose. */
    UPROPERTY(Transient)
    TArray<TObjectPtr<USkeletalMeshComponent>> CustomPilotParts;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> CustomHarnessMesh = nullptr;

    void ShowCustomPilot(bool bShow, bool bShowFace);
    bool bHasCustomPilotMesh = false;
    /** The skeletal pilot is our generated suited body: add the built-in boots and helmet. */
    bool bCustomPilotNeedsGear = false;
    bool bHasCustomHarnessMesh = false;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> CorduraMatInst = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> CarbonGlassMatInst = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> HardwareMatInst = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> VarioScreenMatInst = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UTexture> PendingVarioTexture = nullptr;

    FWindSimHarnessSpec ActiveSpec = FWindSimHarnessSpec::MakeLightPodXcDefault();
    EWindSimPilotGender PilotGender = EWindSimPilotGender::Male;
    EWindSimPilotGender LastBuiltPilotGender = EWindSimPilotGender::Male;

    float LastSeatedBlend = -1.0f;
    float LastSpeedBar = -1.0f;
    float LastWeightShift = -10.0f;
    FVector LastLeftHand = FVector::ZeroVector;
    FVector LastRightHand = FVector::ZeroVector;
    float LastStridePhase = -100.0f;
    float AccumulatedStridePhase = 0.0f;
    float LastSimTimeS = -1.0f;
    float LastRunningBobCm = 0.0f;
    EWindSimFlightPhase LastPhase = EWindSimFlightPhase::Airborne;
    bool bLastExternalHead = false;
    bool bBuilt = false;
    FVector LastCockpitScreenCenterCm = FVector(44.0f, 0.0f, -38.0f);
    int32 PilotVertexCount[2] = {0, 0};
    TArray<int32> HarnessTriangles[3];
    TSharedPtr<struct FWindSimHarnessShape> Shape;
    FVector LastReserveHandleCm = FVector(16.0f, 28.0f, -61.0f);
};
