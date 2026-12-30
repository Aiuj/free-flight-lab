#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "WindSimSessionAdapter.h"

/**
 * Explicit quality and refresh-rate profiles per design §8 and P2 plan.
 * All VR profiles keep Lumen GI, Lumen Reflections, Ray Tracing, and vr.InstancedStereo disabled.
 */
enum class EWindSimQualityProfile : uint8
{
    VrComfort72Hz = 0,
    VrQuality90Hz = 1,
    FlatScreen = 2
};

/**
 * Selectable VR brake input mode so pilots can fly with controller buttons,
 * grabbing virtual handles (Grip + arm pull), direct arm/hand downward pull, or hybrid.
 */
enum class EWindSimVrBrakeMode : uint8
{
    Both = 0,
    ButtonsOnly = 1,
    DirectHands = 2,
    GrabToggles = 3
};

/** Vario tablet inspection & GPS map zoom mode (VR Stereo Loupe + Desktop enlarged bezel). */
enum class EWindSimVarioZoomMode : uint8
{
    CockpitOnly = 0,
    Zoomed1x = 1,
    Zoomed2p5x = 2,
    Zoomed5x = 3,
    ZoomedArea = 4 // 12 km across, on sites with a far area
};

/** Peripheral VR comfort blinders / tunnel intensity (purely visual anti-nausea aid). */
enum class EWindSimComfortTunnelMode : uint8
{
    Off = 0,
    Light = 1,
    Medium = 2,
    Strong = 3
};

/**
 * Runtime comfort options per design §7.3.
 * Purely visual/ergonomic: never alter simulation state or replay hashes.
 */
struct FWindSimComfortSettings
{
    bool bDynamicVignetteEnabled = false;
    bool bStabilizedHorizonEnabled = false;
    bool bSeatedModeEnabled = true;
    bool bHeadsetLeanEnabled = false;
    EWindSimVrBrakeMode VrBrakeMode = EWindSimVrBrakeMode::Both;
    EWindSimComfortTunnelMode TunnelMode = EWindSimComfortTunnelMode::Medium;
    float MaxVignetteIntensity = 0.85f;
    float HorizonStabilizeFactor = 0.65f;
};

/**
 * Snapshot of HMD and motion controller poses in Pawn-local space (cm / deg).
 * Pure struct so VR free-look isolation, virtual toggle travel, headset lean,
 * and tracking-loss handling can be unit-tested headlessly.
 */
struct FWindSimVrPoseInput
{
    bool bHmdActive = false;
    FVector HmdLocalPosCm = FVector::ZeroVector;
    FRotator HmdLocalRot = FRotator::ZeroRotator;

    bool bLeftControllerTracked = false;
    bool bRightControllerTracked = false;
    FVector LeftControllerLocalPosCm = FVector::ZeroVector;
    FVector RightControllerLocalPosCm = FVector::ZeroVector;
    float LeftGrip = 0.0f;
    float RightGrip = 0.0f;
};

/**
 * Calibrated reference poses captured on VR recenter (seated or standing).
 */
struct FWindSimVrCalibration
{
    bool bCalibrated = false;
    FVector NeutralHmdPosCm = FVector::ZeroVector;
    float NeutralHmdRollDeg = 0.0f;
    float LeftToggleTopZCm = 25.0f;
    float RightToggleTopZCm = 25.0f;
    float ToggleFullTravelCm = 55.0f;
    int32 RecenterCount = 0;
};

/**
 * Stateful guard that detects controller tracking loss, holds briefly against momentary
 * dropouts, gently neutralizes toward safe hands-up trim without violent snap, and
 * smoothly blends back on re-acquisition.
 */
struct FWindSimTrackingLossState
{
    bool bLeftTracked = true;
    bool bRightTracked = true;
    bool bLeftTrackingLost = false;
    bool bRightTrackingLost = false;
    float LeftLostDurationS = 0.0f;
    float RightLostDurationS = 0.0f;
    float LeftRecoveryBlend = 1.0f;
    float RightRecoveryBlend = 1.0f;

    float HeldLeftBrake = 0.10f;
    float HeldRightBrake = 0.10f;
    float HeldWeightShift = 0.0f;
    float HeldSpeedBar = 0.0f;

    FString HudWarningText;

    bool IsAnyTrackingLost() const { return bLeftTrackingLost || bRightTrackingLost; }
};

/**
 * Computed haptic feedback outputs for left and right Touch controllers.
 */
struct FWindSimBrakeHaptics
{
    float LeftFrequency = 0.0f;
    float LeftAmplitude = 0.0f;
    float RightFrequency = 0.0f;
    float RightAmplitude = 0.0f;
};

/**
 * Evens out wall-clock frame deltas so world motion matches the evenly paced HMD display.
 * The error is fed back, so simulated time never drifts from real time.
 */
struct WINDSIMUE_API FWindSimFramePacer
{
    double SmoothedS = 0.0;
    double DebtS = 0.0;

    double Advance(double DeltaSeconds);
};

/**
 * Smoothed heading of the levelled VR rig. The cockpit, wing and tracking space turn together
 * without the sudden angular acceleration of the raw craft yaw. Visual only.
 */
struct WINDSIMUE_API FWindSimRigHeading
{
    static constexpr float SmoothTimeS = 0.35f;
    static constexpr float MaxLagDeg = 25.0f;

    bool bValid = false;
    float YawDeg = 0.0f;
    float YawRateDegS = 0.0f;

    void Reset() { *this = FWindSimRigHeading(); }
    /** Follows the horizontal heading of CraftAttitude; holds the heading near vertical. */
    float Update(const FQuat& CraftAttitude, float DeltaSeconds);
};

/**
 * Heading of the chase ("drone") view. It trails behind the craft in turns with a bounded turn
 * rate, and stops circling when the craft spins or spirals faster than a drone could follow.
 * All values are estimates. Visual only.
 */
struct WINDSIMUE_API FWindSimChaseHeading
{
    static constexpr float SmoothTimeS = 0.8f;
    static constexpr float MaxYawRateDegS = 45.0f;
    static constexpr float RelocationCm = 5000.0f;

    bool bValid = false;
    float YawDeg = 0.0f;
    float YawRateDegS = 0.0f;

    void Reset() { *this = FWindSimChaseHeading(); }
    /** Returns true when the view was placed anew: first use, or the craft was relocated. */
    bool Update(const FQuat& CraftAttitude, const FVector& CraftPositionCm, float DeltaSeconds);

private:
    FVector2D MeanHeading = FVector2D::ZeroVector;
    FVector LastPositionCm = FVector::ZeroVector;
};

/**
 * Orbit of the chase view with the right Touch stick: the pilot chooses the side and height from which
 * the glider is seen. The horizon stays level. Rates and limits are estimates. Visual only.
 */
struct WINDSIMUE_API FWindSimVrOrbit
{
    static constexpr float DeadZone = 0.2f;
    static constexpr float YawRateDegS = 60.0f;
    static constexpr float PitchRateDegS = 35.0f;
    static constexpr float MinPitchDeg = -55.0f; // from above
    static constexpr float MaxPitchDeg = 30.0f;  // from below

    FVector2f RateDegS = FVector2f::ZeroVector; // yaw, pitch

    /** Same directions as the gamepad stick. Starts and stops softly. */
    void Update(float StickX, float StickY, float DeltaSeconds, float& InOutYawDeg, float& InOutPitchDeg);
};

/**
 * The hands take the risers and pull them down. Two ways to take them:
 * - squeeze the grip with the hand on the outer A-riser (A') or its line, one hand after the other;
 * - squeeze both grips with both hands above the eyes, without aiming.
 * Pulling both sides folds the outer A-lines (big ears); with both triggers as well they pull the B-risers.
 * A hand on a riser does not brake, as on a real wing. Letting go of either side ends the manoeuvre.
 */
struct WINDSIMUE_API FWindSimRiserGrab
{
    static constexpr float ReachAboveEyeCm = 5.0f;
    static constexpr float LineReachCm = 14.0f;
    static constexpr float EarsTravelCm = 16.0f;
    static constexpr float BStallTravelCm = 20.0f;
    static constexpr float LostGraceS = 0.5f;

    bool bHeld = false;        // both hands
    bool bOnRiser[2] = {};     // left, right
    float BigEars = 0.0f; // [0, 1]
    float BStall = 0.0f;  // [0, 1]

    /** Returns true while both risers are held. EyeZCm uses the same tracking space as the hands.
     *  bNearLeft and bNearRight: that hand is within LineReachCm of its outer A-riser. */
    bool Update(const FWindSimVrPoseInput& Pose, float LeftTrigger, float RightTrigger,
                float EyeZCm, bool bAllowed, float DeltaSeconds, bool bNearLeft = false, bool bNearRight = false);

private:
    bool bGripDown[2] = {true, true};
    bool bGrippedHigh[2] = {};
    bool bBRisers = false;
    float AnchorZCm[2] = {};
    float LostS = 0.0f;
};

/** The right hand grips the red handle on the harness, then pulls it well away to throw the reserve. */
struct WINDSIMUE_API FWindSimReserveGrab
{
    static constexpr double ReachCm = 13.0;
    static constexpr double PullCm = 30.0;

    bool bHeld = false;

    /** Positions share one space. Returns true once, when the handle has been pulled out. */
    bool Update(bool bAllowed, float Grip, const FVector& HandCm, const FVector& HandleCm);

private:
    bool bGripDown = true;
};

/** A button that must stay down on purpose. Returns true from HoldS until it is released. */
struct WINDSIMUE_API FWindSimHoldButton
{
    static constexpr float HoldS = 0.8f;
    float DownS = 0.0f;

    bool Update(bool bDown, float DeltaSeconds)
    {
        DownS = bDown ? DownS + DeltaSeconds : 0.0f;
        return DownS >= HoldS;
    }
};

/**
 * Big ears with one button. A short press keeps them folded, so that the thumb goes back to the stick for the
 * speed bar and the harness, and another press opens them. A long press folds them only while it lasts.
 */
struct WINDSIMUE_API FWindSimEarsButton
{
    static constexpr float ShortPressS = 0.4f;

    bool bLatched = false;

    /** Returns true while the ears are wanted. bAllowed: in the air, without B-stall or reserve. */
    bool Update(bool bDown, bool bAllowed, float DeltaSeconds);
    /** A menu took the button. A press under way counts for nothing, kept ears stay. */
    void ForgetPress() { bWasDown = false; }

private:
    bool bWasDown = false;
    bool bOpens = false;
    float DownS = 0.0f;
};

/**
 * Pure, deterministic helpers for P2 VR controls, tracking-loss safety, haptics,
 * comfort options, and quality profile management.
 */
class WINDSIMUE_API FWindSimVrControls
{
public:
    static constexpr float SafeHandsUpBrake = 0.10f;
    static constexpr float TrackingLossGraceS = 0.25f;
    static constexpr float TrackingLossNeutralizeRate = 0.65f;
    static constexpr float TrackingRecoveryDurationS = 0.35f;

    /**
     * Maps downward virtual toggle pull below calibrated hands-up height to brake [0.0, 1.0].
     * When bRequireGrip is true (default), grip >= 0.25 is required; when false (DirectHands mode),
     * pulling the tracked hand downward directly applies brake without holding grip.
     */
    static float ComputeVirtualToggleBrake(
        float ControllerZCm,
        float ToggleTopZCm,
        float FullTravelCm,
        float GripValue,
        bool bTracked,
        bool bRequireGrip = true);

    /**
     * Visible sideways lean of the pilot [-1 left, +1 right]. Pilots lean towards the brake
     * they pull, so a brake or trigger alone also moves the body to its own side. Visual only.
     */
    static float ComputeVisualBodyLean(float WeightShift, float LeftBrake, float RightBrake);

    /** Visible lean including the simulated swing of the pilot under the wing (degrees, + right). */
    static float ComputeSwingingBodyLean(float ControlLean, float AppliedWeightShift, float HarnessRollDeg);

    /**
     * A round stick cannot reach both corners: pushed to the side and forward it gives 0.7 of each. Near its rim
     * the diagonal is stretched, so that full speed bar and full weight shift go together. Straight pushes and
     * the inner three quarters of the travel do not change.
     */
    static FVector2f StretchDiagonal(float X, float Y);

    static FString GetVrBrakeModeLabel(EWindSimVrBrakeMode Mode);
    static FString GetVrBrakeModeHint(EWindSimVrBrakeMode Mode);
    static EWindSimVrBrakeMode NextVrBrakeMode(EWindSimVrBrakeMode Current);

    /**
     * Computes optional calibrated headset lean weight shift [-1, +1].
     * STRICT FREE-LOOK INVARIANT: HMD Yaw and Pitch are NEVER read; looking around
     * with the headset cannot steer the wing regardless of whether lean is enabled.
     */
    static float ComputeHeadsetLeanWeightShift(
        const FWindSimVrPoseInput& Pose,
        const FWindSimVrCalibration& Calibration,
        bool bHeadsetLeanEnabled);

    /**
     * Captures neutral HMD and controller toggle reference poses on recenter.
     */
    static void CalibrateFromPose(
        const FWindSimVrPoseInput& Pose,
        FWindSimVrCalibration& InOutCalibration);

    /**
     * Applies tracking-loss detection, safe hold, gentle neutralization (no violent snap),
     * and smooth re-acquisition blending. Updates InOutState.HudWarningText.
     */
    static FWindSimControlInput ApplyTrackingLossGuard(
        const FWindSimControlInput& RawTarget,
        bool bHmdActive,
        bool bLeftTracked,
        bool bRightTracked,
        float DeltaSeconds,
        FWindSimTrackingLossState& InOutState);

    /**
     * Computes progressive haptic feedback scaling with brake travel and airspeed pressure.
     * Zeroes haptics on untracked controllers.
     */
    static FWindSimBrakeHaptics ComputeBrakeHaptics(
        float AppliedLeftBrake,
        float AppliedRightBrake,
        float AirspeedMs,
        bool bLeftTracked,
        bool bRightTracked);

    /**
     * Computes dynamic comfort vignette intensity [0, MaxVignetteIntensity] driven by
     * angular rotation speed and vertical acceleration. Returns 0 when disabled.
     */
    static float ComputeDynamicVignette(
        const FWindSimComfortSettings& Comfort,
        float AngularSpeedDegPerSec,
        float VerticalAccelMs2,
        bool bHmdActive);

    static FString GetComfortTunnelLabel(EWindSimComfortTunnelMode Mode);
    static EWindSimComfortTunnelMode NextComfortTunnelMode(EWindSimComfortTunnelMode Current);

    /**
     * Computes visual counter-roll / counter-pitch rotation for CameraGimbal when
     * stabilized horizon is enabled. Purely visual, zero effect on simulation.
     */
    static FRotator ComputeStabilizedHorizonOffset(
        const FRotator& PawnWorldRotation,
        const FWindSimComfortSettings& Comfort);

    static FString GetQualityProfileName(EWindSimQualityProfile Profile);
    static FString GetQualityProfileShortLabel(EWindSimQualityProfile Profile);
    static int32 GetQualityProfileTargetHz(EWindSimQualityProfile Profile);
    static EWindSimQualityProfile NextQualityProfile(EWindSimQualityProfile Current);

    /**
     * Parses `-WindSimProfile=VrComfort72Hz|VrQuality90Hz|FlatScreen` from command line.
     */
    static bool ParseQualityProfileFromCommandLine(EWindSimQualityProfile& OutProfile);

    /**
     * Applies CVar settings for the selected quality profile while enforcing VR rendering
     * constraints (no Lumen GI, no Lumen Reflections, no Ray Tracing, vr.InstancedStereo=0).
     */
    static void ApplyQualityProfile(
        EWindSimQualityProfile Profile,
        FWindSimComfortSettings& InOutComfort,
        bool bApplyConsoleVars = true);
};

/**
 * OpenXR motion-controller key mappings across standard UE OpenXR interaction profiles
 * (Meta Quest / Oculus Touch, Valve Index, HTC Vive, Windows Mixed Reality).
 */
struct FWindSimOpenXrInput
{
    static const TArray<FKey>& LeftTriggerAxes();
    static const TArray<FKey>& RightTriggerAxes();
    static const TArray<FKey>& LeftGripAxes();
    static const TArray<FKey>& RightGripAxes();
    static const TArray<FKey>& LeftGripButtons();
    static const TArray<FKey>& RightGripButtons();
    static const TArray<FKey>& LeftStickXAxes();
    static const TArray<FKey>& LeftStickYAxes();
    static const TArray<FKey>& RightStickXAxes();
    static const TArray<FKey>& RightStickYAxes();

    static const TArray<FKey>& BigEarsButtons();
    static const TArray<FKey>& MenuActivateKeys();
    static const TArray<FKey>& RightBackOrMenuKeys();
    static const TArray<FKey>& ToggleOverlayKeys();
    static const TArray<FKey>& RecenterKeys();
    static const TArray<FKey>& VarioZoomKeys();
    static const TArray<FKey>& CameraViewKeys();
    static const TArray<FKey>& FlightMenuKeys();
};
