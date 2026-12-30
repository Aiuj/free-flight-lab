#include "ProceduralMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "WindSimPilotRig.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/PackageName.h"
#include "WindSimUE.h"

#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "WindSimAerologyActor.h"
#include "WindSimCanopyComponent.h"
#include "WindSimEquipmentLibrary.h"
#include "WindSimCloudscape.h"
#include "WindSimFlightPawn.h"
#include "WindSimHarnessComponent.h"
#include "WindSimLanguage.h"
#include "WindSimSessionAdapter.h"
#include "WindSimVarioComponent.h"
#include "WindSimVrControls.h"

#if WITH_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2VrFreeLookIsolationTest,
    "WindSim.P2.VrFreeLookIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2VrFreeLookIsolationTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimRawInputs NeutralRaw;
    FWindSimVrPoseInput BasePose;
    BasePose.bHmdActive = true;
    BasePose.bLeftControllerTracked = true;
    BasePose.bRightControllerTracked = true;

    FWindSimVrCalibration Calib;
    FWindSimVrControls::CalibrateFromPose(BasePose, Calib);

    // 1. With headset lean OFF (default), looking anywhere (including yaw/pitch/roll) must never steer
    FWindSimComfortSettings ComfortOff;
    ComfortOff.bHeadsetLeanEnabled = false;

    const FWindSimControlInput Baseline =
        AWindSimFlightPawn::ComputeMappedControlsP2(NeutralRaw, BasePose, Calib, ComfortOff);

    const float TestYaws[] = {-160.0f, -90.0f, -35.0f, 35.0f, 90.0f, 160.0f};
    const float TestPitches[] = {-70.0f, -25.0f, 25.0f, 70.0f};
    for (float Yaw : TestYaws)
    {
        for (float Pitch : TestPitches)
        {
            FWindSimVrPoseInput LookPose = BasePose;
            LookPose.HmdLocalRot = FRotator(Pitch, Yaw, 18.0f);
            LookPose.HmdLocalPosCm = FVector(5.0f, 15.0f, 3.0f);

            const FWindSimControlInput Mapped =
                AWindSimFlightPawn::ComputeMappedControlsP2(NeutralRaw, LookPose, Calib, ComfortOff);
            TestEqual(TEXT("Free look (lean OFF) must not alter LeftBrake"), Mapped.LeftBrake, Baseline.LeftBrake);
            TestEqual(TEXT("Free look (lean OFF) must not alter RightBrake"), Mapped.RightBrake, Baseline.RightBrake);
            TestEqual(TEXT("Free look (lean OFF) must not alter WeightShift"), Mapped.WeightShift, Baseline.WeightShift);
            TestEqual(TEXT("Free look (lean OFF) must not alter SpeedBar"), Mapped.SpeedBar, Baseline.SpeedBar);
        }
    }

    // 2. With calibrated headset lean ON, pure Yaw/Pitch look must STILL produce 0.0 weight shift
    FWindSimComfortSettings ComfortLean;
    ComfortLean.bHeadsetLeanEnabled = true;

    for (float Yaw : TestYaws)
    {
        FWindSimVrPoseInput PureLookPose = BasePose;
        PureLookPose.HmdLocalRot = FRotator(40.0f, Yaw, 0.0f);
        const FWindSimControlInput Mapped =
            AWindSimFlightPawn::ComputeMappedControlsP2(NeutralRaw, PureLookPose, Calib, ComfortLean);
        TestTrue(TEXT("Pure HMD Yaw/Pitch look must produce zero weight shift even when lean is ON"),
                 FMath::IsNearlyZero(Mapped.WeightShift, 1e-5f));
    }

    // 3. Explicit lateral lean (+14 cm right, +12 deg roll) with lean ON produces positive right weight shift
    FWindSimVrPoseInput LeanRightPose = BasePose;
    LeanRightPose.HmdLocalPosCm = FVector(0.0f, 14.0f, 0.0f);
    LeanRightPose.HmdLocalRot = FRotator(0.0f, 85.0f, 12.0f); // looking right while leaning right
    const FWindSimControlInput LeanMapped =
        AWindSimFlightPawn::ComputeMappedControlsP2(NeutralRaw, LeanRightPose, Calib, ComfortLean);
    TestTrue(TEXT("Calibrated right headset lean produces positive weight shift"),
             LeanMapped.WeightShift > 0.35f && LeanMapped.WeightShift <= 1.0f);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2VirtualToggleAndHapticsTest,
    "WindSim.P2.VrVirtualToggleAndHaptics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2VirtualToggleAndHapticsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // 1. Virtual toggle pull travel below calibrated hands-up Z (25 cm -> -2.5 cm = 50% of 55 cm travel)
    const float BrakeHandsUp = FWindSimVrControls::ComputeVirtualToggleBrake(25.0f, 25.0f, 55.0f, 0.8f, true);
    const float BrakeHalf = FWindSimVrControls::ComputeVirtualToggleBrake(-2.5f, 25.0f, 55.0f, 0.8f, true);
    const float BrakeFull = FWindSimVrControls::ComputeVirtualToggleBrake(-35.0f, 25.0f, 55.0f, 0.8f, true);
    const float BrakeUngripped = FWindSimVrControls::ComputeVirtualToggleBrake(-35.0f, 25.0f, 55.0f, 0.0f, true);
    const float BrakeUntracked = FWindSimVrControls::ComputeVirtualToggleBrake(-35.0f, 25.0f, 55.0f, 0.9f, false);

    TestTrue(TEXT("Hands-up gripped toggle stays at trim (0.10)"), FMath::IsNearlyEqual(BrakeHandsUp, 0.10f, 1e-3f));
    TestTrue(TEXT("Half-pulled toggle maps near 0.55"), FMath::IsNearlyEqual(BrakeHalf, 0.55f, 1e-2f));
    TestTrue(TEXT("Full-pulled toggle saturates at 1.0"), FMath::IsNearlyEqual(BrakeFull, 1.0f, 1e-3f));
    TestTrue(TEXT("Ungripped toggle returns 0"), FMath::IsNearlyZero(BrakeUngripped, 1e-4f));
    TestTrue(TEXT("Untracked toggle returns 0"), FMath::IsNearlyZero(BrakeUntracked, 1e-4f));

    // 2. Haptic feedback scales monotonically with brake travel & airspeed and zeroes when untracked
    const FWindSimBrakeHaptics HIdle = FWindSimVrControls::ComputeBrakeHaptics(0.10f, 0.10f, 10.5f, true, true);
    const FWindSimBrakeHaptics HMid = FWindSimVrControls::ComputeBrakeHaptics(0.50f, 0.10f, 10.5f, true, true);
    const FWindSimBrakeHaptics HDeep = FWindSimVrControls::ComputeBrakeHaptics(0.90f, 0.10f, 10.5f, true, true);
    const FWindSimBrakeHaptics HUntracked = FWindSimVrControls::ComputeBrakeHaptics(0.90f, 0.90f, 10.5f, false, true);

    TestTrue(TEXT("Hands-up trim produces zero haptic amplitude"), FMath::IsNearlyZero(HIdle.LeftAmplitude, 1e-4f));
    TestTrue(TEXT("Mid brake produces nonzero haptic amplitude"), HMid.LeftAmplitude > 0.10f);
    TestTrue(TEXT("Deep brake produces stronger haptic amplitude than mid brake"),
             HDeep.LeftAmplitude > HMid.LeftAmplitude + 0.15f);
    TestTrue(TEXT("Deep brake produces higher frequency than mid brake"),
             HDeep.LeftFrequency > HMid.LeftFrequency + 0.15f);
    TestTrue(TEXT("Untracked left controller zeroes left haptics while right stays active"),
             FMath::IsNearlyZero(HUntracked.LeftAmplitude, 1e-4f) && HUntracked.RightAmplitude > 0.30f);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2TrackingLossFallbackTest,
    "WindSim.P2.VrTrackingLossFallback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2TrackingLossFallbackTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    const FWindSimLanguageScope English(EWindSimLanguage::English); // The words expected below
    FWindSimTrackingLossState GuardState;
    FWindSimControlInput ActiveInput;
    ActiveInput.LeftBrake = 0.75f;
    ActiveInput.RightBrake = 0.20f;
    ActiveInput.WeightShift = -0.50f;
    ActiveInput.SpeedBar = 0.40f;

    // 1. Tracked baseline
    const FWindSimControlInput OutTracked = FWindSimVrControls::ApplyTrackingLossGuard(
        ActiveInput, true, true, true, 0.016f, GuardState);
    TestTrue(TEXT("Tracked left brake passes through"), FMath::IsNearlyEqual(OutTracked.LeftBrake, 0.75f, 1e-4f));
    TestFalse(TEXT("No tracking-loss warning when both tracked"), GuardState.IsAnyTrackingLost());
    TestTrue(TEXT("HUD warning text empty when tracked"), GuardState.HudWarningText.IsEmpty());

    // 2. Left controller loses tracking while pilot held 0.75 brake -> grace period holds smoothly (no snap!)
    FWindSimControlInput RawZeroAfterDrop;
    RawZeroAfterDrop.LeftBrake = 0.10f;
    RawZeroAfterDrop.RightBrake = 0.20f;

    const FWindSimControlInput OutDrop1 = FWindSimVrControls::ApplyTrackingLossGuard(
        RawZeroAfterDrop, true, false, true, 0.05f, GuardState);
    TestTrue(TEXT("Left tracking loss detected"), GuardState.bLeftTrackingLost);
    TestTrue(TEXT("HUD warning mentions left tracking loss"), GuardState.HudWarningText.Contains(TEXT("TRACKING LOST (L)")));
    TestTrue(TEXT("Grace window holds last valid brake without violent snap"),
             FMath::IsNearlyEqual(OutDrop1.LeftBrake, 0.75f, 1e-3f));

    // 3. Step 2.0 seconds after drop in 0.02s increments -> gently neutralizes to 0.10 with bounded per-step delta
    float PrevBrake = OutDrop1.LeftBrake;
    float MaxStepJump = 0.0f;
    for (int32 Step = 0; Step < 100; ++Step)
    {
        const FWindSimControlInput OutStep = FWindSimVrControls::ApplyTrackingLossGuard(
            RawZeroAfterDrop, true, false, true, 0.02f, GuardState);
        MaxStepJump = FMath::Max(MaxStepJump, FMath::Abs(OutStep.LeftBrake - PrevBrake));
        PrevBrake = OutStep.LeftBrake;
    }
    TestTrue(TEXT("Neutralization per-frame delta stays bounded (no violent snap)"), MaxStepJump < 0.03f);
    TestTrue(TEXT("After 2s tracking loss, left brake reaches safe hands-up trim (0.10)"),
             FMath::IsNearlyEqual(PrevBrake, FWindSimVrControls::SafeHandsUpBrake, 0.02f));

    // 4. Both controllers lost -> weight shift & speed bar also neutralize cleanly
    for (int32 Step = 0; Step < 100; ++Step)
    {
        FWindSimVrControls::ApplyTrackingLossGuard(
            ActiveInput, true, false, false, 0.02f, GuardState);
    }
    TestTrue(TEXT("HUD warning mentions L+R tracking loss"), GuardState.HudWarningText.Contains(TEXT("L+R")));
    TestTrue(TEXT("Weight shift neutralized when both controllers lost"),
             FMath::IsNearlyZero(GuardState.HeldWeightShift, 0.02f));
    TestTrue(TEXT("Speed bar neutralized when both controllers lost"),
             FMath::IsNearlyZero(GuardState.HeldSpeedBar, 0.02f));

    // 5. Recovery -> clears warning and blends smoothly without single-frame snap
    const FWindSimControlInput OutRec1 = FWindSimVrControls::ApplyTrackingLossGuard(
        ActiveInput, true, true, true, 0.02f, GuardState);
    TestFalse(TEXT("Tracking loss flag cleared on recovery"), GuardState.IsAnyTrackingLost());
    TestTrue(TEXT("Recovery blends smoothly instead of snapping directly to 0.75"),
             OutRec1.LeftBrake < 0.25f);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2RecenterAndComfortProfilesTest,
    "WindSim.P2.VrRecenterAndComfortProfiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2RecenterAndComfortProfilesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // 1. Recenter calibration
    FWindSimVrPoseInput Pose;
    Pose.bHmdActive = true;
    Pose.HmdLocalPosCm = FVector(3.0f, -4.0f, 115.0f);
    Pose.HmdLocalRot = FRotator(5.0f, 30.0f, -2.5f);
    Pose.bLeftControllerTracked = true;
    Pose.bRightControllerTracked = true;
    Pose.LeftControllerLocalPosCm = FVector(20.0f, -28.0f, 32.0f);
    Pose.RightControllerLocalPosCm = FVector(20.0f, 28.0f, 34.0f);

    FWindSimVrCalibration Calib;
    FWindSimVrControls::CalibrateFromPose(Pose, Calib);
    TestTrue(TEXT("Calibration marked valid after recenter"), Calib.bCalibrated);
    TestEqual(TEXT("RecenterCount incremented"), Calib.RecenterCount, 1);
    TestTrue(TEXT("Left toggle top Z captured"), FMath::IsNearlyEqual(Calib.LeftToggleTopZCm, 32.0f, 1e-3f));
    TestTrue(TEXT("Right toggle top Z captured"), FMath::IsNearlyEqual(Calib.RightToggleTopZCm, 34.0f, 1e-3f));

    // 2. Comfort options: dynamic vignette & stabilized horizon
    FWindSimComfortSettings Comfort;
    Comfort.bDynamicVignetteEnabled = false;
    TestTrue(TEXT("Vignette is 0 when disabled"),
             FMath::IsNearlyZero(FWindSimVrControls::ComputeDynamicVignette(Comfort, 60.0f, 4.0f, true), 1e-4f));

    Comfort.bDynamicVignetteEnabled = true;
    Comfort.TunnelMode = EWindSimComfortTunnelMode::Medium;
    const float VigCalm = FWindSimVrControls::ComputeDynamicVignette(Comfort, 5.0f, 0.2f, true);
    const float VigTurn = FWindSimVrControls::ComputeDynamicVignette(Comfort, 65.0f, 0.2f, true);
    TestTrue(TEXT("Dynamic vignette increases during turns"), VigTurn > VigCalm + 0.25f);
    Comfort.TunnelMode = EWindSimComfortTunnelMode::Strong;
    const float VigStrong = FWindSimVrControls::ComputeDynamicVignette(Comfort, 65.0f, 0.2f, true);
    TestTrue(TEXT("Strong comfort tunnel exceeds Medium"), VigStrong > VigTurn + 0.05f);
    Comfort.TunnelMode = EWindSimComfortTunnelMode::Medium;

    Comfort.bStabilizedHorizonEnabled = true;
    const FRotator Stabilized = FWindSimVrControls::ComputeStabilizedHorizonOffset(
        FRotator(10.0f, 120.0f, 20.0f), Comfort);
    TestTrue(TEXT("Stabilized horizon leaves Yaw at 0"), FMath::IsNearlyZero(Stabilized.Yaw, 1e-4f));
    TestTrue(TEXT("Stabilized horizon counter-rolls pawn bank"), Stabilized.Roll < -10.0f);
    TestTrue(TEXT("Stabilized horizon counter-pitches pawn pitch"), Stabilized.Pitch < -5.0f);

    // 3. Quality profiles preserve VR rendering constraints (no Lumen, no RT, no InstancedStereo)
    const EWindSimQualityProfile Profiles[] = {
        EWindSimQualityProfile::VrComfort72Hz,
        EWindSimQualityProfile::VrQuality90Hz,
        EWindSimQualityProfile::FlatScreen
    };
    const int32 ExpectedHz[] = {72, 90, 0};

    for (int32 i = 0; i < 3; ++i)
    {
        FWindSimVrControls::ApplyQualityProfile(Profiles[i], Comfort, true);
        TestEqual(TEXT("Both VR profiles stabilize the horizon"), Comfort.bStabilizedHorizonEnabled, i < 2);
        if (i < 2)
        {
            const FRotator Bank(42.0, 123.0, -57.0);
            const FRotator Offset = FWindSimVrControls::ComputeStabilizedHorizonOffset(Bank, Comfort);
            TestTrue(TEXT("Combined pitch and bank leave only heading"),
                     (Bank.Quaternion() * Offset.Quaternion()).Equals(FRotator(0, 123, 0).Quaternion(), 1e-5));
        }
        TestEqual(TEXT("Quality profile target Hz"),
                  FWindSimVrControls::GetQualityProfileTargetHz(Profiles[i]), ExpectedHz[i]);

        if (IConsoleVariable* GiVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod")))
        {
            TestEqual(TEXT("Lumen GI remains disabled (0)"), GiVar->GetInt(), 0);
        }
        if (IConsoleVariable* ReflVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionMethod")))
        {
            TestEqual(TEXT("Lumen Reflections remain disabled (0)"), ReflVar->GetInt(), 0);
        }
        if (IConsoleVariable* InstStereoVar = IConsoleManager::Get().FindConsoleVariable(TEXT("vr.InstancedStereo")))
        {
            TestEqual(TEXT("vr.InstancedStereo remains disabled (0)"), InstStereoVar->GetInt(), 0);
        }
        if (IConsoleVariable* MaxFpsVar = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
        {
            TestTrue(TEXT("t.MaxFPS is uncapped (0) so OpenXR paces VR frames cleanly"),
                     FMath::IsNearlyZero(MaxFpsVar->GetFloat(), 1e-3f));
        }
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2CanopyAndDeterminismTest,
    "WindSim.P2.CanopyStatesAndReplayHashInvariance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2CanopyAndDeterminismTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimControlInput ScriptedInput;
    ScriptedInput.LeftBrake = 0.15f;
    ScriptedInput.RightBrake = 0.15f;

    FWindSimSessionAdapter AdapterA;
    FWindSimSessionAdapter AdapterB;
    if (!AdapterA.CreateAirborneSession(EWindSimWindMode::Uniform) ||
        !AdapterB.CreateAirborneSession(EWindSimWindMode::Uniform))
    {
        AddError(FString::Printf(TEXT("Failed to create uniform sessions: %s"), *AdapterA.GetLastError()));
        return false;
    }

    // Run AdapterA with zero comfort/profile changes; run AdapterB while cycling profiles,
    // vignette, stabilized horizon, and canopy visual phases -> replay hash MUST remain identical.
    FWindSimComfortSettings Comfort;
    UWindSimCanopyComponent* Canopy = NewObject<UWindSimCanopyComponent>();

    const EWindSimFlightPhase Phases[] = {
        EWindSimFlightPhase::PreLaunch,
        EWindSimFlightPhase::Inflating,
        EWindSimFlightPhase::GroundHandling,
        EWindSimFlightPhase::LaunchRun,
        EWindSimFlightPhase::Airborne,
        EWindSimFlightPhase::LandingRun,
        EWindSimFlightPhase::Landed,
        EWindSimFlightPhase::Crashed
    };
    const float Inflations[] = {0.0f, 0.45f, 0.90f, 1.0f, 1.0f, 0.5f, 0.0f, 0.3f};

    for (int32 i = 0; i < UE_ARRAY_COUNT(Phases); ++i)
    {
        TestTrue(TEXT("AdapterA step"), AdapterA.StepExactTicks(250, ScriptedInput));

        FWindSimVrControls::ApplyQualityProfile(
            static_cast<EWindSimQualityProfile>(i % 3), Comfort, false);
        Comfort.bStabilizedHorizonEnabled = (i % 2 == 1);
        Canopy->UpdateVisualState(0.15f, 0.15f, 0.0f, Phases[i], Inflations[i], 5.0f);
        TestEqual(TEXT("Canopy records current visual phase"), Canopy->GetCurrentVisualPhase(), Phases[i]);

        TestTrue(TEXT("AdapterB step"), AdapterB.StepExactTicks(250, ScriptedInput));
    }

    TestEqual(TEXT("Comfort/profile/canopy visuals must leave simulation replay hash bit-for-bit identical"),
              AdapterB.GetStateHash(), AdapterA.GetStateHash());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2LaunchToLandingLoopTest,
    "WindSim.P2.LaunchToLandingLoop",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2LaunchToLandingLoopTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimSessionAdapter Adapter;
    if (!Adapter.CreateGroundLaunchSession(EWindSimWindMode::RidgeWindNinja))
    {
        AddError(FString::Printf(TEXT("Failed to create P2 ground-launch session: %s"),
                                 *Adapter.GetLastError()));
        return false;
    }

    const FWindSimTelemetry InitTel = Adapter.GetTelemetry();
    const uint64 InitHash = Adapter.GetStateHash();
    TestTrue(TEXT("Initial ground-launch telemetry must be valid"), InitTel.bValid);
    TestEqual(TEXT("Initial phase must be PreLaunch"), InitTel.FlightPhase, EWindSimFlightPhase::PreLaunch);
    TestTrue(TEXT("Pilot starts on ground at launch patch"), InitTel.bOnGround);
    TestTrue(TEXT("Initial inflation is 0"), InitTel.InflationProgress < 0.05f);

    // 1. Pull A-risers + gentle walk -> inflation progresses to overhead
    FWindSimControlInput InflateCmd;
    InflateCmd.LeftBrake = 0.0f;
    InflateCmd.RightBrake = 0.0f;
    InflateCmd.InflationPull = 1.0f;
    InflateCmd.LaunchThrottle = 0.2f;

    bool bSawInflating = false;
    bool bSawOverhead = false;
    for (int32 i = 0; i < 40; ++i)
    {
        TestTrue(TEXT("Step inflation 100 ticks"), Adapter.StepExactTicks(100, InflateCmd));
        const FWindSimTelemetry& T = Adapter.GetTelemetry();
        if (T.FlightPhase == EWindSimFlightPhase::Inflating)
        {
            bSawInflating = true;
        }
        if (T.FlightPhase == EWindSimFlightPhase::GroundHandling ||
            T.FlightPhase == EWindSimFlightPhase::LaunchRun)
        {
            bSawOverhead = true;
            break;
        }
    }
    TestTrue(TEXT("Session transitioned through Inflating state"), bSawInflating);
    TestTrue(TEXT("Canopy reached overhead GroundHandling state"), bSawOverhead);
    TestTrue(TEXT("Inflation progress reached ~1.0"), Adapter.GetTelemetry().InflationProgress > 0.95f);

    // 2. Release A-risers and run forward downslope -> liftoff into Airborne
    FWindSimControlInput RunCmd;
    RunCmd.LeftBrake = 0.15f;
    RunCmd.RightBrake = 0.15f;
    RunCmd.InflationPull = 0.0f;
    RunCmd.LaunchThrottle = 0.9f;

    bool bSawAirborne = false;
    for (int32 i = 0; i < 60; ++i)
    {
        TestTrue(TEXT("Step launch run 100 ticks"), Adapter.StepExactTicks(100, RunCmd));
        const FWindSimTelemetry& T = Adapter.GetTelemetry();
        if (T.FlightPhase == EWindSimFlightPhase::Airborne && !T.bOnGround)
        {
            bSawAirborne = true;
            break;
        }
    }
    TestTrue(TEXT("Launch run achieved Airborne liftoff"), bSawAirborne);

    // 3. Fly ridge pass then apply speed bar to descend to touchdown (Landed)
    FWindSimControlInput GlideCmd;
    GlideCmd.LeftBrake = 0.10f;
    GlideCmd.RightBrake = 0.10f;
    TestTrue(TEXT("Fly 5s airborne after launch"), Adapter.StepExactTicks(5000, GlideCmd));

    FWindSimControlInput DescendCmd;
    DescendCmd.LeftBrake = 0.0f;
    DescendCmd.RightBrake = 0.0f;
    DescendCmd.SpeedBar = 1.0f;

    bool bSawLanded = false;
    bool bSawRun = false;
    for (int32 i = 0; i < 360; ++i)
    {
        TestTrue(TEXT("Step descent 1000 ticks"), Adapter.StepExactTicks(1000, DescendCmd));
        const FWindSimTelemetry& T = Adapter.GetTelemetry();
        bSawRun |= T.FlightPhase == EWindSimFlightPhase::LandingRun && !T.bTouchdown;
        if (T.FlightPhase == EWindSimFlightPhase::Landed && T.bTouchdown)
        {
            bSawLanded = true;
            break;
        }
    }
    TestTrue(TEXT("The pilot runs before the flight ends"), bSawRun);
    TestTrue(TEXT("Flight completed touchdown into Landed state"), bSawLanded);

    AddInfo(FString::Printf(TEXT("P2 Launch->Landing completed at t=%.2fs, MSL=%.1fm, AGL=%.2fm"),
                            Adapter.GetTelemetry().SimTimeS,
                            Adapter.GetTelemetry().AltitudeMslM,
                            Adapter.GetTelemetry().AltitudeAglM));

    // 4. Reset restores exact initial PreLaunch state and replay hash
    TestTrue(TEXT("ResetSession after landing must succeed"), Adapter.ResetSession());
    TestEqual(TEXT("Reset restores PreLaunch phase"),
              Adapter.GetTelemetry().FlightPhase, EWindSimFlightPhase::PreLaunch);
    TestEqual(TEXT("Reset restores exact initial replay hash"), Adapter.GetStateHash(), InitHash);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2PracticeTest, "WindSim.P2.PracticeApproach",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2PracticeTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    FWindSimSessionAdapter Adapter;
    if (!TestTrue(TEXT("Practice ground start"), Adapter.CreateGroundLaunchSession(EWindSimWindMode::Uniform)))
    {
        return false;
    }
    FWindSimRawInputs Raw;
    const uint64 PracticeHash = Adapter.GetStateHash();
    Raw.bLaunchGrips = true;
    Raw.VrLeftGrip = Raw.VrRightGrip = Raw.VrRightStickY = 1.0f;
    const auto Launch = AWindSimFlightPawn::ComputeMappedControls(Raw);
    TestTrue(TEXT("Both grips inflate without braking"),
             Launch.InflationPull == 1 && Launch.LeftBrake <= 0.1f && Launch.RightBrake <= 0.1f);
    TestTrue(TEXT("Run"), Adapter.StepExactTicks(6000, Launch));
    const auto Trim = AWindSimFlightPawn::ComputeMappedControls(FWindSimRawInputs{});
    TestTrue(TEXT("Glide"), Adapter.StepExactTicks(24000, Trim));
    const auto& T = Adapter.GetTelemetry();
    TestTrue(TEXT("Clear ridge at trim"), T.PositionUeCm.Y > 11000 && T.AltitudeAglM > 10);
    for (int32 i = 0; i < 170 && !T.bTouchdown; ++i)
    {
        if (!Adapter.StepExactTicks(1000, Trim)) return false;
    }
    // FFVL 1876 relative to launch in UE east/south centimetres.
    TestTrue(TEXT("Touch down within 40 m of field reference"),
             T.bTouchdown && FVector::Dist2D(T.PositionUeCm, FVector(10500, 70000, 0)) < 4000);
    TestTrue(TEXT("Restore practice after ridge"),
             Adapter.ToggleWindMode() && Adapter.ResetSession() && Adapter.GetStateHash() != PracticeHash &&
             Adapter.ToggleWindMode() && Adapter.ToggleWindMode() && Adapter.GetStateHash() == PracticeHash &&
             Adapter.StepExactTicks(6000, Launch));
    // Above the surface layer, which slows the wind next to the ground (ADR-0017).
    FVector FreeWind;
    TestTrue(TEXT("Practice wind restored"), Adapter.QueryWindEnuMs(T.EastM, T.NorthM, T.TerrainElevationM + 80.0, FreeWind) &&
             FMath::IsNearlyEqual(FreeWind.Size2D(), 3.5, 0.05));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimSoaringTest, "WindSim.P2.SoaringRightTurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimSoaringTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    FWindSimSessionAdapter Adapter;
    if (!TestTrue(TEXT("Default launch"), Adapter.CreateGroundLaunchSession()))
    {
        return false;
    }
    const auto& T = Adapter.GetTelemetry();
    const double Launch = T.AltitudeMslM;
    const auto Trim = AWindSimFlightPawn::ComputeMappedControls(FWindSimRawInputs{});
    auto Run = Trim;
    Run.InflationPull = Run.LaunchThrottle = 1;
    auto Right = Trim;
    Right.RightBrake = 0.55f;
    Right.WeightShift = 0.4f;
    TestTrue(TEXT("Lift above takeoff at trim"), Adapter.StepExactTicks(6000, Run) &&
             Adapter.StepExactTicks(14000, Trim) && T.AltitudeMslM > Launch + 10);
    TestTrue(TEXT("Right turn reaches thermal west of launch"), Adapter.StepExactTicks(7000, Right) &&
             Adapter.StepExactTicks(23000, Trim) && T.PositionUeCm.X < -15000 &&
             T.AmbientWindUpMs > 1.8 && T.AltitudeMslM > Launch + 20);
    const auto Hash = Adapter.GetStateHash();
    TestTrue(TEXT("Wind time resets with replay"), Adapter.ResetSession() &&
             Adapter.StepExactTicks(6000, Run) && Adapter.StepExactTicks(14000, Trim) &&
             Adapter.StepExactTicks(7000, Right) && Adapter.StepExactTicks(23000, Trim) &&
             Adapter.GetStateHash() == Hash);
    // A live switch to soaring must load exactly the scenario's field, not a copy of it.
    FString WindJson;
    TestTrue(TEXT("Soaring wind block readable"),
             FWindSimSessionAdapter::LoadScenarioWindJson(FWindSimSessionAdapter::GetSoaringScenarioPath(), WindJson) &&
             WindJson.Contains(TEXT("synthetic_soaring")));
    TestTrue(TEXT("Live soaring switch matches the scenario field"), Adapter.ResetSession() &&
             Adapter.SetWindMode(EWindSimWindMode::Soaring) && Adapter.StepExactTicks(6000, Run) &&
             Adapter.StepExactTicks(14000, Trim) && Adapter.StepExactTicks(7000, Right) &&
             Adapter.StepExactTicks(23000, Trim) && Adapter.GetStateHash() == Hash);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimHarnessTest, "WindSim.P2.HarnessClearance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimHarnessTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    auto* Pawn = GetMutableDefault<AWindSimFlightPawn>();
    auto Component = [Pawn](const TCHAR* Name)
    {
        return Cast<USceneComponent>(Pawn->GetDefaultSubobjectByName(FName(Name)));
    };
    const auto* Harness = Component(TEXT("HarnessPivot"));
    const auto* Canopy = Component(TEXT("CanopyComponent"));
    const auto* HarnessVisual = Component(TEXT("HarnessComponent"));
    const auto* Gimbal = Component(TEXT("CameraGimbal"));
    TestTrue(TEXT("Wing, harness mesh, and tracking space share stabilized harness pivot"),
             Harness && Canopy && HarnessVisual && Gimbal && Canopy->GetAttachParent() == Harness &&
             HarnessVisual->GetAttachParent() == Harness && Gimbal->GetAttachParent() == Harness);
    TestTrue(TEXT("Harness pivot lifts pilot eye cleanly above ground contact (AGL = 0)"),
             Harness && Harness->GetRelativeLocation().Z >= 150.0);
    // The eye must stay straight above the contact point in world up in any attitude, so a
    // roll into a turn never swings the head sideways around the simulated point.
    for (const FRotator Attitude : {FRotator(0, 171.5, 0), FRotator(-12, 40, 45), FRotator(18, -95, -60)})
    {
        const FVector Ground = Attitude.RotateVector(AWindSimFlightPawn::ComputeHarnessOffsetCm(Attitude, 0.0));
        const FVector Flight = Attitude.RotateVector(AWindSimFlightPawn::ComputeHarnessOffsetCm(Attitude, 50.0));
        const FVector SeatedGround = Attitude.RotateVector(AWindSimFlightPawn::ComputeHarnessOffsetCm(Attitude, 0.0, true));
        const FVector SeatedFlight = Attitude.RotateVector(AWindSimFlightPawn::ComputeHarnessOffsetCm(Attitude, 50.0, true));
        TestTrue(TEXT("Standing eye straight above ground contact"),
                 Ground.Equals(FVector(0, 0, AWindSimFlightPawn::PilotStandingEyeHeightCm), 0.01));
        TestTrue(TEXT("Seated eye straight above the pilot in flight"),
                 Flight.Equals(FVector(0, 0, AWindSimFlightPawn::PilotSeatedEyeHeightCm), 0.01));
        TestTrue(TEXT("Seated VR eye height stays constant across takeoff"),
                 SeatedGround.Equals(SeatedFlight, 0.01));
    }
    // The menus are placed from the camera: the rig update must keep the tracked head.
    USceneComponent* Camera = NewObject<USceneComponent>();
    const FVector Head(8.0, -3.0, 118.0);
    Camera->SetRelativeLocation(Head);
    AWindSimFlightPawn::SetPilotCameraOffset(*Camera, false, true);
    TestTrue(TEXT("The rig update keeps the head position in the headset"),
             Camera->GetRelativeLocation().Equals(Head));
    AWindSimFlightPawn::SetPilotCameraOffset(*Camera, false, false);
    TestTrue(TEXT("On a screen the camera is at the pilot eye"), Camera->GetRelativeLocation().IsZero());

    FWindSimComfortSettings Settings;
    FWindSimVrControls::ApplyQualityProfile(EWindSimQualityProfile::VrComfort72Hz, Settings, false);
    for (const double Side : {-1.0, 1.0})
    {
        const FVector Anchor = UWindSimCanopyComponent::RiserAnchor(Side);
        TestTrue(TEXT("Risers clear eye level and head movement"),
                 Anchor.Z >= 20 && Side * Anchor.Y >= 35);
        // The view is levelled and the seat, risers and wing turn about the eye with the real bank.
        const FRotator Turn(22, 158, 48 * Side);
        const FQuat CraftInRig =
            FWindSimVrControls::ComputeStabilizedHorizonOffset(Turn, Settings).Quaternion().Inverse();
        for (const double Lean : {-15.0, 15.0})
        {
            const FVector Eye = CraftInRig.UnrotateVector(FVector(5, Lean, 8));
            TestTrue(TEXT("Raised, leaning eye stays clear of the risers in banked turns"),
                     FMath::PointDistToSegment(Eye, Anchor, Anchor + FVector(0, 0, 50)) > 18);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimEquipmentLibraryTest, "WindSim.P2.EquipmentLibraryAndLightWing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimEquipmentLibraryTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimEquipmentLibrary Library;
    TestTrue(TEXT("Equipment catalog loads from disk"), Library.LoadFromDisk());
    TestTrue(TEXT("At least 2 gliders registered in library"), Library.GetGliders().Num() >= 2);
    TestTrue(TEXT("At least 2 harnesses registered in library"), Library.GetHarnesses().Num() >= 2);

    const FWindSimGliderVisualSpec* LightWing = Library.FindGliderById(TEXT("light-en-b-24"));
    for (const TPair<const TCHAR*, const TCHAR*>& Class : {TPair<const TCHAR*, const TCHAR*>(TEXT("generic-en-a-24"), TEXT("EN-A")),
                                                           TPair<const TCHAR*, const TCHAR*>(TEXT("generic-en-c-24"), TEXT("EN-C"))})
    {
        const FWindSimGliderVisualSpec* Wing = Library.FindGliderById(Class.Key);
        if (!TestNotNull(FString::Printf(TEXT("%s in the catalog"), Class.Key), Wing)) continue;
        TestEqual(TEXT("Its class"), Wing->WingClass, FString(Class.Value));
        TestTrue(TEXT("Its class is in its name"), Wing->DisplayName.Contains(Class.Value));
        FWindSimSessionAdapter Flight;
        Flight.SetEquipmentOverride(Wing->Id, Wing->EquipmentFilePath);
        TestTrue(TEXT("It flies"), Flight.CreateAirborneSession(EWindSimWindMode::Uniform) &&
                 Flight.StepExactTicks(3000, FWindSimControlInput()) && Flight.GetTelemetry().FlightPhase == EWindSimFlightPhase::Airborne);
    }
    if (TestNotNull(TEXT("Light EN-B 24 present in catalog"), LightWing))
    {
        TestEqual(TEXT("Light EN-B 24 cell count"), LightWing->Cells, 55);
        TestEqual(TEXT("Light EN-B 24 livery pattern"), LightWing->LiveryPattern, FString(TEXT("swept_panels")));
        TestTrue(TEXT("Light EN-B 24 projected span matches 9.22 m"), FMath::IsNearlyEqual(LightWing->ProjectedSpanM, 9.22f, 0.02f));
        TestTrue(TEXT("Light EN-B 24 equipment file exists"), FPaths::FileExists(LightWing->EquipmentFilePath));

        // Verify Light EN-B 24 runs deterministically through FWindSimSessionAdapter via equipment override
        FWindSimSessionAdapter AdapterA;
        FWindSimSessionAdapter AdapterB;
        AdapterA.SetEquipmentOverride(LightWing->Id, LightWing->EquipmentFilePath);
        AdapterB.SetEquipmentOverride(LightWing->Id, LightWing->EquipmentFilePath);
        TestTrue(TEXT("Light EN-B 24 airborne session A creates cleanly"),
                 AdapterA.CreateAirborneSession(EWindSimWindMode::Uniform));
        TestTrue(TEXT("Light EN-B 24 airborne session B creates cleanly"),
                 AdapterB.CreateAirborneSession(EWindSimWindMode::Uniform));

        FWindSimControlInput Trim;
        Trim.LeftBrake = 0.12f;
        Trim.RightBrake = 0.12f;

        // Visual-only canopy & harness updates must never alter simulation state hash
        UWindSimCanopyComponent* Canopy = NewObject<UWindSimCanopyComponent>();
        UWindSimHarnessComponent* Harness = NewObject<UWindSimHarnessComponent>();
        Canopy->ApplyGliderSpec(*LightWing);
        if (const FWindSimHarnessSpec* Pod = Library.FindHarnessById(TEXT("light-pod-xc")))
        {
            Harness->ApplyHarnessSpec(*Pod);
        }

        TestTrue(TEXT("AdapterA steps 1000 ticks"), AdapterA.StepExactTicks(1000, Trim));
        Canopy->UpdateVisualState(0.4f, 0.1f, 0.5f, EWindSimFlightPhase::Airborne, 1.0f, 3.0f, -5.0f, 0.3f);
        Harness->UpdateHarnessState(25.0f, 0.5f, 0.3f, EWindSimFlightPhase::Airborne,
                                    Canopy->GetBrakeTogglePosition(-1.0), Canopy->GetBrakeTogglePosition(1.0), true);
        TestTrue(TEXT("AdapterB steps 1000 ticks"), AdapterB.StepExactTicks(1000, Trim));

        TestEqual(TEXT("Light EN-B 24 canopy/harness visuals leave replay hash bit-for-bit identical"),
                  AdapterB.GetStateHash(), AdapterA.GetStateHash());
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimCockpitVarioAndPilotTest, "WindSim.P2.CockpitVarioAndPilot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimCockpitVarioAndPilotTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimSessionAdapter AdapterA;
    FWindSimSessionAdapter AdapterB;
    TestTrue(TEXT("Session A created"), AdapterA.CreateAirborneSession(EWindSimWindMode::Uniform));
    TestTrue(TEXT("Session B created"), AdapterB.CreateAirborneSession(EWindSimWindMode::Uniform));

    UWindSimVarioComponent* Vario = NewObject<UWindSimVarioComponent>();
    Vario->RebuildTerrainCache(AdapterA);
    TestTrue(TEXT("Vario caches real site terrain grid"), Vario->IsTerrainCacheReady());

    float LaunchTerrainM = 0.0f;
    TestTrue(TEXT("Cached terrain at Barres Rouges launch is valid"),
             Vario->SampleCachedTerrainM(0.0, 0.0, LaunchTerrainM) &&
             LaunchTerrainM > 220.0f && LaunchTerrainM < 280.0f);

    FWindSimControlInput Trim;
    Trim.LeftBrake = 0.12f;
    Trim.RightBrake = 0.12f;

    UWindSimVarioComponent* Instrument = NewObject<UWindSimVarioComponent>();
    FWindSimTelemetry Sample;
    Sample.bValid = true;
    Sample.FlightPhase = EWindSimFlightPhase::Airborne;
    Sample.VarioMs = 1.5;
    Instrument->UpdateVario(0, Sample, false, FString(), 90);
    Sample.VarioMs = -3;
    Sample.SimTimeS = 0.1;
    Sample.CollapseLeft = 0.27f;
    Instrument->UpdateVario(0.1f, Sample, false, FString(), 90);
    TestTrue(TEXT("Short sink spike does not reverse indication"), Instrument->GetIndicatedVarioMs() > 1);
    Sample.CollapseLeft = 0;
    Sample.SimTimeS = 3;
    Instrument->UpdateVario(2.9f, Sample, false, FString(), 90);
    TestTrue(TEXT("Sustained sink registered"), Instrument->GetIndicatedVarioMs() < -2.5);
    TestTrue(TEXT("Left collapse remains readable after reopening"), Instrument->GetIncidentText().Contains(TEXT("GAUCHE")));
    Sample.SimTimeS = 5;
    Instrument->UpdateVario(2, Sample, false, FString(), 90);
    TestTrue(TEXT("Recovered incident clears"), Instrument->GetIncidentText().IsEmpty());
    Sample.SimTimeS = 6;
    Sample.AttitudeUe = FRotator(0, 0, 55).Quaternion();
    Instrument->UpdateVario(1, Sample, false, FString(), 90);
    TestTrue(TEXT("Bank alone never reports a collapse"), Instrument->GetIncidentText().Contains(TEXT("INCLINAISON")));

    // Step 4 seconds while feeding the vario and articulated pilot/cockpit harness
    UWindSimHarnessComponent* Harness = NewObject<UWindSimHarnessComponent>();
    Harness->ApplyHarnessSpec(FWindSimHarnessSpec::MakeOpenProgressionDefault());

    for (int32 Sec = 0; Sec < 4; ++Sec)
    {
        TestTrue(TEXT("AdapterA steps 1s"), AdapterA.StepExactTicks(1000, Trim));
        const FWindSimTelemetry& T = AdapterA.GetTelemetry();
        Vario->UpdateVario(1.0f, T, false, FString(), 90.0f);
        Harness->UpdateHarnessState(
            static_cast<float>(T.AltitudeAglM), T.AppliedSpeedBar, T.AppliedWeightShift,
            T.FlightPhase, FVector(12.0f, -34.0f, 18.0f), FVector(12.0f, 34.0f, 18.0f),
            false, static_cast<float>(T.GroundspeedMs), static_cast<float>(T.SimTimeS));
    }

    TestTrue(TEXT("Vario recorded live GPS track breadcrumbs"), Vario->GetGpsTrackPointCount() >= 4);
    TestTrue(TEXT("Cockpit vario sits in front of pilot and below eye level"),
             Harness->GetCockpitVarioLocalCenterCm().X > 30.0f &&
             Harness->GetCockpitVarioLocalCenterCm().Z < -20.0f);

    // Determinism check: stepping AdapterB without any vario/pilot queries yields bit-for-bit identical hash
    TestTrue(TEXT("AdapterB steps 4s"), AdapterB.StepExactTicks(4000, Trim));
    TestEqual(TEXT("Cockpit vario & articulated pilot never alter simulation hash"),
              AdapterB.GetStateHash(), AdapterA.GetStateHash());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimVrBrakeModesAndAerologyTest, "WindSim.P2.VrBrakeModesAndAerology",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimVrBrakeModesAndAerologyTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // 1. DirectHands vs ButtonsOnly VR brake mode
    FWindSimRawInputs Raw;
    Raw.VrLeftTrigger = 0.0f;
    Raw.VrLeftGrip = 0.0f;

    FWindSimVrPoseInput HandPulledPose;
    HandPulledPose.bHmdActive = true;
    HandPulledPose.bLeftControllerTracked = true;
    HandPulledPose.bRightControllerTracked = true;
    HandPulledPose.LeftControllerLocalPosCm = FVector(15.0f, -30.0f, -15.0f); // 40 cm below calibrated 25 cm top
    HandPulledPose.RightControllerLocalPosCm = FVector(15.0f, 30.0f, 25.0f);

    FWindSimVrCalibration Calib;
    Calib.bCalibrated = true;
    Calib.LeftToggleTopZCm = 25.0f;
    Calib.RightToggleTopZCm = 25.0f;
    Calib.ToggleFullTravelCm = 55.0f;

    FWindSimComfortSettings DirectHandsComfort;
    DirectHandsComfort.VrBrakeMode = EWindSimVrBrakeMode::DirectHands;
    const FWindSimControlInput DirectOut =
        AWindSimFlightPawn::ComputeMappedControlsP2(Raw, HandPulledPose, Calib, DirectHandsComfort);
    TestTrue(TEXT("DirectHands mode pulls left brake from downward arm motion without grip"),
             DirectOut.LeftBrake > 0.65f && DirectOut.RightBrake < 0.15f);

    FWindSimComfortSettings ButtonsOnlyComfort;
    ButtonsOnlyComfort.VrBrakeMode = EWindSimVrBrakeMode::ButtonsOnly;
    const FWindSimControlInput ButtonsNoTrigger =
        AWindSimFlightPawn::ComputeMappedControlsP2(Raw, HandPulledPose, Calib, ButtonsOnlyComfort);
    TestTrue(TEXT("ButtonsOnly mode ignores arm downward movement when triggers are released"),
             ButtonsNoTrigger.LeftBrake <= 0.11f);

    Raw.VrLeftTrigger = 0.80f;
    const FWindSimControlInput ButtonsWithTrigger =
        AWindSimFlightPawn::ComputeMappedControlsP2(Raw, HandPulledPose, Calib, ButtonsOnlyComfort);
    TestTrue(TEXT("ButtonsOnly mode responds to controller trigger"),
             FMath::IsNearlyEqual(ButtonsWithTrigger.LeftBrake, 0.80f, 0.02f));

    // 1b. GrabToggles mode ignores trigger, requires Grip, and maps arm downward pull cleanly
    FWindSimComfortSettings GrabComfort;
    GrabComfort.VrBrakeMode = EWindSimVrBrakeMode::GrabToggles;
    FWindSimRawInputs GrabTrigOnly;
    GrabTrigOnly.VrLeftTrigger = 0.95f;
    GrabTrigOnly.VrLeftGrip = 0.0f;
    const FWindSimControlInput GrabIgnoredTrig =
        AWindSimFlightPawn::ComputeMappedControlsP2(GrabTrigOnly, HandPulledPose, Calib, GrabComfort);
    TestTrue(TEXT("GrabToggles mode ignores trigger so trigger never overrides hand gestures"),
             GrabIgnoredTrig.LeftBrake <= 0.11f);

    FWindSimRawInputs GrabHandsUp;
    GrabHandsUp.VrLeftGrip = 1.0f;
    FWindSimVrPoseInput HandsUpPose = HandPulledPose;
    HandsUpPose.LeftControllerLocalPosCm = FVector(15.0f, -30.0f, 25.0f);
    const FWindSimControlInput GrabUpOut =
        AWindSimFlightPawn::ComputeMappedControlsP2(GrabHandsUp, HandsUpPose, Calib, GrabComfort);
    TestTrue(TEXT("GrabToggles mode with Grip held & hand UP stays at trim (0.10), not 1.0"),
             FMath::IsNearlyEqual(GrabUpOut.LeftBrake, 0.10f, 0.02f));

    const FWindSimControlInput GrabPulledOut =
        AWindSimFlightPawn::ComputeMappedControlsP2(GrabHandsUp, HandPulledPose, Calib, GrabComfort);
    TestTrue(TEXT("GrabToggles mode with Grip held & hand pulled down brakes smoothly (> 0.65)"),
             GrabPulledOut.LeftBrake > 0.65f);

    // 1c. Hybrid (Both) mode with tracked hand: squeezing Grip hands-up does NOT slam 100% brake!
    FWindSimComfortSettings HybridComfort;
    HybridComfort.VrBrakeMode = EWindSimVrBrakeMode::Both;
    const FWindSimControlInput HybridGripUp =
        AWindSimFlightPawn::ComputeMappedControlsP2(GrabHandsUp, HandsUpPose, Calib, HybridComfort);
    TestTrue(TEXT("Hybrid mode with tracked hand gripping hands-up stays at trim (0.10)"),
             FMath::IsNearlyEqual(HybridGripUp.LeftBrake, 0.10f, 0.02f));

    FWindSimTriggerGrab Grab;
    FWindSimRawInputs Near;
    Near.VrLeftTrigger = 1.0f;
    Near.bLeftTriggerGrab = Grab.Update(Near.VrLeftTrigger, true, 12.0);
    TestTrue(TEXT("Trigger captures nearby loop without analog braking"), Near.bLeftTriggerGrab && Near.VrLeftTrigger == 0);
    const auto HeldUp = AWindSimFlightPawn::ComputeMappedControlsP2(Near, HandsUpPose, Calib, HybridComfort);
    TestTrue(TEXT("Trigger grab starts at trim"), HeldUp.LeftBrake <= 0.11f);
    Near.VrLeftTrigger = 0.9f;
    Near.bLeftTriggerGrab = Grab.Update(Near.VrLeftTrigger, true, 45.0);
    const auto HeldDown = AWindSimFlightPawn::ComputeMappedControlsP2(Near, HandPulledPose, Calib, HybridComfort);
    TestTrue(TEXT("Held grab follows arm beyond capture radius"), Near.bLeftTriggerGrab && HeldDown.LeftBrake > 0.65f && HeldDown.RightBrake <= 0.11f);
    float Trigger = 0.0f;
    TestFalse(TEXT("Trigger releases loop"), Grab.Update(Trigger, true, 0));
    Trigger = 0.7f;
    TestFalse(TEXT("Away from loop trigger remains analog"), Grab.Update(Trigger, true, 30));
    TestTrue(TEXT("Passing loop during analog pull keeps pressure"), !Grab.Update(Trigger, true, 5) && Trigger == 0.7f);

    // 1d. Vario Tablet & GPS Map Zoom cycles cleanly
    AWindSimFlightPawn* ZoomPawn = NewObject<AWindSimFlightPawn>();
    TestEqual(TEXT("Default vario zoom is CockpitOnly"),
              ZoomPawn->GetVarioZoomMode(), EWindSimVarioZoomMode::CockpitOnly);
    ZoomPawn->ActionCycleVarioZoom();
    TestEqual(TEXT("1st zoom step is Zoomed1x"),
              ZoomPawn->GetVarioZoomMode(), EWindSimVarioZoomMode::Zoomed1x);
    ZoomPawn->ActionCycleVarioZoom();
    TestEqual(TEXT("2nd zoom step is Zoomed2p5x"),
              ZoomPawn->GetVarioZoomMode(), EWindSimVarioZoomMode::Zoomed2p5x);
    ZoomPawn->ActionCycleVarioZoom();
    TestEqual(TEXT("3rd zoom step is Zoomed5x"),
              ZoomPawn->GetVarioZoomMode(), EWindSimVarioZoomMode::Zoomed5x);
    ZoomPawn->ActionCycleVarioZoom();
    TestEqual(TEXT("4th zoom step wraps back to CockpitOnly"),
              ZoomPawn->GetVarioZoomMode(), EWindSimVarioZoomMode::CockpitOnly);

    // 2. Aerology visualization samples soaring field read-only without mutating replay hash
    FWindSimSessionAdapter SoarA;
    FWindSimSessionAdapter SoarB;
    TestTrue(TEXT("Soaring session A created"), SoarA.CreateGroundLaunchSession(EWindSimWindMode::Soaring));
    TestTrue(TEXT("Soaring session B created"), SoarB.CreateGroundLaunchSession(EWindSimWindMode::Soaring));

    AWindSimAerologyActor* Aero = NewObject<AWindSimAerologyActor>();
    Aero->RebuildFromSession(SoarA);
    TestTrue(TEXT("Aerology detects thermals or dynamic ridge lift in soaring field"),
             Aero->GetThermalMarkerCount() > 0 || Aero->GetDynamicRibbonCount() > 0);

    FWindSimControlInput Neutral;
    TestTrue(TEXT("Soaring shows multiple sustained rising streamlines"), Aero->GetLiftPathCount() >= 2);
    TestTrue(TEXT("Lift paths show a visible climb"), Aero->GetMaxLiftRiseM() > 15);
    TestTrue(TEXT("Soaring shows green and gold together"), Aero->GetConvectivePathCount() > 0 &&
             Aero->GetConvectivePathCount() < Aero->GetLiftPathCount());
    auto* Mesh = CastChecked<UProceduralMeshComponent>(Aero->GetRootComponent());
    auto RibbonPositions = [Mesh]()
    {
        TArray<FVector> Result;
        if (const auto* Section = Mesh->GetProcMeshSection(1))
            for (const auto& Vertex : Section->ProcVertexBuffer) Result.Add(Vertex.Position);
        return Result;
    };
    const auto Before = RibbonPositions();
    TestTrue(TEXT("Lift ribbons have geometry"), !Before.IsEmpty());
    TestTrue(TEXT("SoarA steps 250 ticks"), SoarA.StepExactTicks(250, Neutral));
    Aero->AdvanceFlow(SoarA);
    const auto Moving = RibbonPositions();
    TestTrue(TEXT("Pulses move between field samples"), Moving.Num() == Before.Num() && Moving != Before);
    Aero->AdvanceFlow(SoarA);
    TestTrue(TEXT("Paused pulses stay still"), Moving == RibbonPositions());
    TestTrue(TEXT("SoarA reaches 500 ticks"), SoarA.StepExactTicks(250, Neutral));
    TestTrue(TEXT("SoarB steps 500 ticks"), SoarB.StepExactTicks(500, Neutral));
    Aero->AdvanceFlow(SoarA);
    const double Distance = Aero->GetFlowDistanceM();
    TestTrue(TEXT("Flow tracers advect with sampled wind"), Aero->GetTracerCount() > 0 && Distance > 0);
    Aero->AdvanceFlow(SoarA);
    TestEqual(TEXT("Paused simulation freezes flow"), Aero->GetFlowDistanceM(), Distance);
    TestEqual(TEXT("Aerology wind queries never alter simulation state hash"),
              SoarA.GetStateHash(), SoarB.GetStateHash());

    FWindSimSessionAdapter Flat;
    TestTrue(TEXT("Uniform session created"), Flat.CreateAirborneSession(EWindSimWindMode::Uniform));
    Aero->RebuildFromSession(Flat);
    TestTrue(TEXT("Uniform session removes old ribbons"), RibbonPositions().IsEmpty());
    TestEqual(TEXT("Horizontal wind clears all lift paths"), Aero->GetLiftPathCount(), 0);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimAerologyTurbulenceAndMenuTest, "WindSim.P2.AerologyTurbulenceAndMenu",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimAerologyTurbulenceAndMenuTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimSessionAdapter AdapterA;
    FWindSimSessionAdapter AdapterB;
    TestTrue(TEXT("Session A created"), AdapterA.CreateGroundLaunchSession(EWindSimWindMode::Soaring));
    TestTrue(TEXT("Session B created"), AdapterB.CreateGroundLaunchSession(EWindSimWindMode::Soaring));

    // 1. Apply strong breeze + unstable afternoon aerology -> detects lee rotors behind Barres Rouges
    FWindSimAerologySettings StrongRotorSettings;
    StrongRotorSettings.BreezeSpeedMs = 32.0f / 3.6f; // ~8.9 m/s southerly
    StrongRotorSettings.BreezeFromDeg = 180.0f;
    StrongRotorSettings.InstabilityLevel = 3;
    StrongRotorSettings.TimeOfDayHours = 15.0f;
    StrongRotorSettings.TurbulenceMode = 2;

    TestTrue(TEXT("ApplyCustomAerology succeeds for strong rotor day"),
             AdapterA.ApplyCustomAerology(StrongRotorSettings) &&
             AdapterB.ApplyCustomAerology(StrongRotorSettings));

    AWindSimAerologyActor* Aero = NewObject<AWindSimAerologyActor>();
    Aero->RebuildFromSession(AdapterA);
    TestTrue(TEXT("Afternoon shows persistent lift paths"), Aero->GetConvectivePathCount() > 0);
    TestTrue(TEXT("Aerology overlay detects leaning thermals in unstable afternoon"),
             Aero->GetThermalMarkerCount() > 0);
    TestTrue(TEXT("Aerology overlay detects turbulent lee rotors behind ridge in strong breeze"),
             Aero->GetRotorMarkerCount() > 0);
    TestTrue(TEXT("Thermals are drawn as columns"), Aero->GetColumnCount() > 0);
    TestTrue(TEXT("Lee rollers are drawn behind the ridge"), Aero->GetRollerCount() > 0);
    FWindSimThermalSection Low, High;
    TestTrue(TEXT("Column sections"), AdapterA.QueryThermal(0, 350.0, Low) && AdapterA.QueryThermal(0, 750.0, High));
    TestTrue(TEXT("A column widens and leans downwind (north)"),
             High.RadiusM > Low.RadiusM + 10.0 && High.CenterEnuM.Y > Low.CenterEnuM.Y + 50.0);
    auto* AeroMesh = CastChecked<UProceduralMeshComponent>(Aero->GetRootComponent());
    for (const int32 Section : {2, 3})
    {
        const FProcMeshSection* S = AeroMesh->GetProcMeshSection(Section);
        TestTrue(TEXT("Columns and rollers have geometry"), S != nullptr && !S->ProcVertexBuffer.IsEmpty());
    }

    // Smooth weather still has rollers behind the relief, because the air there is never laminar.
    FWindSimAerologySettings Smooth = StrongRotorSettings;
    Smooth.TurbulenceMode = 0;
    FWindSimSessionAdapter SmoothDay;
    TestTrue(TEXT("Smooth windy day"), SmoothDay.CreateGroundLaunchSession(EWindSimWindMode::Soaring) &&
             SmoothDay.ApplyCustomAerology(Smooth));
    Aero->RebuildFromSession(SmoothDay);
    TestTrue(TEXT("Rollers without general turbulence"), Aero->GetRollerCount() > 0);

    // 2. Morning calm preset produces dramatically weaker thermals than peak afternoon
    FVector AfternoonThermalWind = FVector::ZeroVector;
    TestTrue(TEXT("Query afternoon thermal core"),
             AdapterA.QueryWindEnuMs(-180.0, -80.0, 260.0, AfternoonThermalWind));

    FWindSimAerologySettings CalmMorning = StrongRotorSettings;
    CalmMorning.BreezeSpeedMs = 10.0f / 3.6f;
    CalmMorning.InstabilityLevel = 1;
    CalmMorning.TimeOfDayHours = 8.0f;
    TestTrue(TEXT("ApplyCustomAerology succeeds for calm morning"),
             AdapterA.ApplyCustomAerology(CalmMorning));
    FVector MorningThermalWind = FVector::ZeroVector;
    TestTrue(TEXT("Query morning thermal core"),
             AdapterA.QueryWindEnuMs(-180.0, -80.0, 260.0, MorningThermalWind));
    TestTrue(TEXT("Afternoon unstable thermal updraft exceeds calm morning"),
             AfternoonThermalWind.Z > MorningThermalWind.Z + 1.0);

    // 3. Re-apply identical settings and verify canopy visual collapse + aerology queries preserve exact replay hash
    TestTrue(TEXT("Re-apply strong settings to A"), AdapterA.ApplyCustomAerology(StrongRotorSettings));
    UWindSimCanopyComponent* Canopy = NewObject<UWindSimCanopyComponent>();
    Canopy->UpdateVisualState(0.15f, 0.15f, 0.0f, EWindSimFlightPhase::Airborne, 1.0f, 0.0f, -15.0f, 0.0f, 0.55f, 0.0f, 22.0f);

    FWindSimControlInput Neutral;
    TestTrue(TEXT("Step A 500 ticks"), AdapterA.StepExactTicks(500, Neutral));
    TestTrue(TEXT("Step B 500 ticks"), AdapterB.StepExactTicks(500, Neutral));
    TestEqual(TEXT("Canopy collapse visuals & turbulence queries never alter replay hash"),
              AdapterA.GetStateHash(), AdapterB.GetStateHash());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimIntroPageAndPilotSelectionTest, "WindSim.P2.IntroPageWeatherAndPilotSelection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimIntroPageAndPilotSelectionTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // 1. Solar geometry responds realistically to Month & Hour at La Romaniere (43.7 deg N)
    float JuneNoonElev = 0.0f, JuneNoonAz = 0.0f;
    float DecNoonElev = 0.0f, DecNoonAz = 0.0f;
    AWindSimFlightPawn::ComputeSolarAnglesDeg(43.7021f, 6, 13.5f, JuneNoonElev, JuneNoonAz);
    AWindSimFlightPawn::ComputeSolarAnglesDeg(43.7021f, 12, 13.5f, DecNoonElev, DecNoonAz);
    TestTrue(TEXT("June solar noon at La Romaniere is > 30 deg higher than December solar noon"),
             JuneNoonElev > DecNoonElev + 30.0f);

    // 2. Seasonal (Month) & Meteo conditions realistically modulate thermal strength
    FWindSimAerologySettings SummerCumulus;
    SummerCumulus.BreezeSpeedMs = 4.5f;
    SummerCumulus.BreezeFromDeg = 180.0f;
    SummerCumulus.InstabilityLevel = 3;
    SummerCumulus.Month = 7;
    SummerCumulus.TimeOfDayHours = 14.0f;
    SummerCumulus.Weather = EWindSimWeatherCondition::ScatteredCumulus;
    SummerCumulus.TurbulenceMode = 2;

    FWindSimAerologySettings WinterOvercast = SummerCumulus;
    WinterOvercast.Month = 1;
    WinterOvercast.Weather = EWindSimWeatherCondition::Overcast;

    FWindSimSessionAdapter AdapterA;
    FWindSimSessionAdapter AdapterB;
    TestTrue(TEXT("Session A created"), AdapterA.CreateGroundLaunchSession(EWindSimWindMode::Soaring));
    TestTrue(TEXT("Session B created"), AdapterB.CreateGroundLaunchSession(EWindSimWindMode::Soaring));

    TestTrue(TEXT("Apply July Cumulus conditions"), AdapterA.ApplyCustomAerology(SummerCumulus));
    FVector SummerThermal = FVector::ZeroVector;
    TestTrue(TEXT("Query summer thermal core"), AdapterA.QueryWindEnuMs(-180.0, -80.0, 260.0, SummerThermal));

    TestTrue(TEXT("Apply January Overcast conditions"), AdapterA.ApplyCustomAerology(WinterOvercast));
    FVector WinterThermal = FVector::ZeroVector;
    TestTrue(TEXT("Query winter overcast thermal core"), AdapterA.QueryWindEnuMs(-180.0, -80.0, 260.0, WinterThermal));

    TestTrue(TEXT("July Cumulus produces stronger thermal lift than January Overcast"),
             SummerThermal.Z > WinterThermal.Z + 0.8);

    // 3. Male/Female 3D pilot visual switching never alters simulation replay hash
    TestTrue(TEXT("Re-apply SummerCumulus to A & B"),
             AdapterA.ApplyCustomAerology(SummerCumulus) && AdapterB.ApplyCustomAerology(SummerCumulus));

    UWindSimHarnessComponent* Harness = NewObject<UWindSimHarnessComponent>();
    Harness->ApplyHarnessSpec(FWindSimHarnessSpec::MakeOpenProgressionDefault());
    Harness->SetPilotGender(EWindSimPilotGender::Male);
    TestEqual(TEXT("Harness pilot gender set to Male"), Harness->GetPilotGender(), EWindSimPilotGender::Male);
    Harness->SetPilotGender(EWindSimPilotGender::Female);
    TestEqual(TEXT("Harness pilot gender switched to Female"), Harness->GetPilotGender(), EWindSimPilotGender::Female);

    FWindSimControlInput Neutral;
    TestTrue(TEXT("Step A 500 ticks"), AdapterA.StepExactTicks(500, Neutral));
    Harness->UpdateHarnessState(25.0f, 0.0f, 0.0f, EWindSimFlightPhase::Airborne,
                                FVector(12.0f, -34.0f, 18.0f), FVector(12.0f, 34.0f, 18.0f), true);
    TestTrue(TEXT("Step B 500 ticks"), AdapterB.StepExactTicks(500, Neutral));
    TestEqual(TEXT("Pilot Male/Female visual switch leaves replay hash bit-for-bit identical"),
              AdapterA.GetStateHash(), AdapterB.GetStateHash());

    // 4. Full-screen Start Page state machine, site-scene hiding, stick menu navigation, and Pilot Menu return
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    Pawn->ActionOpenIntroPage();
    TestTrue(TEXT("Start page opens cleanly and pauses simulation"),
             Pawn->IsIntroPageOpen() && Pawn->IsMenuOpen() && Pawn->IsSimulationPausedForUi());
    TestTrue(TEXT("Start page hides the 3D site & paraglider scene"), Pawn->IsSiteSceneHidden());
    TestEqual(TEXT("The way to the site is selected by default on Start Page"), Pawn->GetMenuSelectedIndex(),
              static_cast<int32>(AWindSimFlightPawn::RowIntroContinue));
    TestTrue(TEXT("The page of the site offers the take-off"),
             Pawn->GetMenuItemLabel(AWindSimFlightPawn::RowIntroTakeOff).Contains(TEXT("ALLER AU DECOLLAGE")));
    TestEqual(TEXT("Default pilot gender is Male"), Pawn->GetPilotGender(), EWindSimPilotGender::Male);
    TestEqual(TEXT("Default month is June (6)"), Pawn->GetAerologySettings().Month, 6);
    TestEqual(TEXT("Default weather is ScatteredCumulus"),
              Pawn->GetAerologySettings().Weather, EWindSimWeatherCondition::ScatteredCumulus);
    // The page offers the default wing of the catalog. This pawn has not begun play, so it only has a neutral name.
    FWindSimEquipmentLibrary Wings;
    TestTrue(TEXT("Default wing of the catalog is Light EN-B 24"),
             Wings.LoadFromDisk() && Wings.GetGliders()[Wings.GetDefaultGliderIndex()].DisplayName.Contains(TEXT("plume EN-B 24")));
    TestTrue(TEXT("The page names a wing"), Pawn->GetIntroGliderDisplayName().Contains(TEXT("EN-B")));

    // Toggle the pilot with stick right, then the weather and the month
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowIntroPilot);
    Pawn->ProcessStickMenuNavigation(0.0f, 0.0f, 0.0f, 0.016f); // center reset
    Pawn->ProcessStickMenuNavigation(1.0f, 0.0f, 0.0f, 0.016f); // stick right -> Female
    TestEqual(TEXT("Start Page stick-right toggles pilot to Female"), Pawn->GetPilotGender(), EWindSimPilotGender::Female);
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowIntroWeather);
    Pawn->ProcessStickMenuNavigation(0.0f, 0.0f, 0.0f, 0.016f);
    Pawn->ProcessStickMenuNavigation(1.0f, 0.0f, 0.0f, 0.016f);
    TestEqual(TEXT("Start Page adjusts weather to PartlyCloudy"),
              Pawn->GetAerologySettings().Weather, EWindSimWeatherCondition::PartlyCloudy);
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowIntroMonth);
    Pawn->ProcessStickMenuNavigation(0.0f, 0.0f, 0.0f, 0.016f);
    Pawn->ProcessStickMenuNavigation(1.0f, 0.0f, 0.0f, 0.016f);
    TestEqual(TEXT("Start Page adjusts month to July (7)"), Pawn->GetAerologySettings().Month, 7);

    // Two presses from the Start Page: the page of the site, then the take-off, which unpauses the simulation
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowIntroContinue);
    Pawn->ActionMenuActivate();
    TestTrue(TEXT("First the page of the site, still paused"), Pawn->IsSitePageOpen() && Pawn->IsSimulationPausedForUi());
    TestFalse(TEXT("The site shows behind its page"), Pawn->IsSiteSceneHidden());
    Pawn->ActionMenuActivate();
    TestFalse(TEXT("Quick launch closes Start Page"), Pawn->IsIntroPageOpen());
    TestFalse(TEXT("Quick launch closes Menu"), Pawn->IsMenuOpen());
    TestFalse(TEXT("Quick launch unpauses simulation"), Pawn->IsSimulationPausedForUi());
    TestFalse(TEXT("Quick launch restores 3D site & paraglider scene"), Pawn->IsSiteSceneHidden());
    TestTrue(TEXT("HasLaunchedOnce is set after launch"), Pawn->HasLaunchedOnce());

    auto* Clouds = Pawn->FindComponentByClass<UWindSimCloudscapeComponent>();
    if (TestNotNull(TEXT("Cloud component"), Clouds))
    {
        TestTrue(TEXT("Midday cloud instances on launch"), Clouds->GetClouds().Num() > 0);
        for (int32 Mode = 0; Mode < 3; ++Mode)
        {
            const auto Before = Pawn->GetTelemetry().WindMode;
            Pawn->ActionToggleWindMode();
            TestTrue(TEXT("Wind mode actually changed"), Before != Pawn->GetTelemetry().WindMode);
            TestTrue(TEXT("Switching wind retains cloudy weather"), Clouds->GetClouds().Num() > 0);
        }
    }

    // Open Pilot Menu -> pauses simulation, stick navigates to the main menu row, trigger opens Start Page
    Pawn->ActionToggleMenu();
    TestTrue(TEXT("Pilot Menu opens and pauses simulation"),
             Pawn->IsMenuOpen() && !Pawn->IsIntroPageOpen() && Pawn->IsSimulationPausedForUi());
    TestTrue(TEXT("Pilot Menu links back to full Start Page"),
             Pawn->GetMenuItemLabel(AWindSimFlightPawn::RowFlightMainMenu).Contains(TEXT("Menu principal")));
    for (int32 Row = AWindSimFlightPawn::RowFlightTakeOff; Row <= AWindSimFlightPawn::RowFlightMainMenu; ++Row)
    {
        Pawn->ProcessStickMenuNavigation(0.0f, 0.0f, 0.0f, 0.016f);
        Pawn->ProcessStickMenuNavigation(0.0f, -0.9f, 0.0f, 0.016f); // stick down
        TestEqual(TEXT("Stick down selects the next Pilot Menu row"), Pawn->GetMenuSelectedIndex(), Row);
    }
    Pawn->ProcessStickMenuNavigation(0.0f, 0.0f, 0.9f, 0.016f);  // right trigger activates the row
    TestTrue(TEXT("Activating the main menu row opens full-screen Start Page & hides site scene"),
             Pawn->IsIntroPageOpen() && Pawn->IsSiteSceneHidden());
    TestEqual(TEXT("Selected pilot Female is preserved when returning to Start Page"),
              Pawn->GetPilotGender(), EWindSimPilotGender::Female);

    // Opening the menu in flight never ends the flight by itself.
    AWindSimFlightPawn* Flying = NewObject<AWindSimFlightPawn>();
    FWindSimSessionAdapter& Flight = Flying->GetSessionAdapter();
    TestTrue(TEXT("Airborne session created"), Flight.CreateAirborneSession(EWindSimWindMode::Uniform));
    TestTrue(TEXT("Fly for one second"), Flight.StepExactTicks(1000, FWindSimControlInput()));
    const uint64 InFlight = Flight.GetStateHash();
    const auto Untouched = [&]() { return Flight.GetStateHash() == InFlight; };
    Flying->ActionToggleMenu();
    TestEqual(TEXT("Resume is selected in flight"), Flying->GetMenuSelectedIndex(),
              static_cast<int32>(AWindSimFlightPawn::RowFlightResume));
    Flying->ProcessStickMenuNavigation(1.0f, -1.0f, 1.0f, 0.016f); // brake and stick still held
    Flying->ProcessStickMenuNavigation(1.0f, -1.0f, 1.0f, 0.5f);
    TestTrue(TEXT("Held flight controls do not act on the menu"),
             Flying->IsMenuOpen() && Flying->GetMenuSelectedIndex() == AWindSimFlightPawn::RowFlightResume);
    for (const int32 Row : {AWindSimFlightPawn::RowFlightTakeOff, AWindSimFlightPawn::RowFlightReplay,
                            AWindSimFlightPawn::RowFlightQuit})
    {
        Flying->SetMenuSelectedIndex(Row);
        Flying->ActionMenuAdjust(1);
        TestFalse(TEXT("Left/right does not ask to end the flight"), Flying->IsMenuConfirmPending(Row));
        Flying->ActionMenuActivate();
        TestTrue(TEXT("The first press only asks"), Flying->IsMenuConfirmPending(Row) && Untouched());
        Flying->ActionMenuNavigate(-1);
        TestFalse(TEXT("Moving away cancels"), Flying->IsMenuConfirmPending(Row));
    }
    Flying->SetMenuSelectedIndex(AWindSimFlightPawn::RowFlightTakeOff);
    Flying->ActionMenuActivate();
    Flying->ActionToggleMenu();
    Flying->ActionToggleMenu();
    TestFalse(TEXT("Closing the menu cancels"), Flying->IsMenuConfirmPending(AWindSimFlightPawn::RowFlightTakeOff));
    TestTrue(TEXT("The flight is intact"), Untouched());
    Flying->SetMenuSelectedIndex(AWindSimFlightPawn::RowFlightTakeOff);
    Flying->ActionMenuActivate();
    Flying->ActionMenuActivate();
    TestTrue(TEXT("The second press restarts and closes the menu"), !Untouched() && !Flying->IsMenuOpen());

    // Reset defaults restores Male / June / ScatteredCumulus
    Pawn->ActionResetIntroDefaults();
    TestEqual(TEXT("Reset defaults restores Male pilot"), Pawn->GetPilotGender(), EWindSimPilotGender::Male);
    TestEqual(TEXT("Reset defaults restores June"), Pawn->GetAerologySettings().Month, 6);
    TestEqual(TEXT("Reset defaults restores ScatteredCumulus"),
              Pawn->GetAerologySettings().Weather, EWindSimWeatherCondition::ScatteredCumulus);

    // 5. Calibrated Light EN-B 24 penetrates 16 km/h SSW headwind (even with zero lift!) to reach Landing FFVL 1876
    FWindSimEquipmentLibrary Lib;
    TestTrue(TEXT("Load equipment library for Light EN-B 24 SSW glide test"), Lib.LoadFromDisk());
    const FWindSimGliderVisualSpec* LightWingSpec = Lib.FindGliderById(TEXT("light-en-b-24"));
    if (TestNotNull(TEXT("Light EN-B 24 spec available"), LightWingSpec))
    {
        FWindSimSessionAdapter GlideAdapter;
        GlideAdapter.SetEquipmentOverride(LightWingSpec->Id, LightWingSpec->EquipmentFilePath);
        TestTrue(TEXT("Light EN-B 24 ground-launch session created"),
                 GlideAdapter.CreateGroundLaunchSession(EWindSimWindMode::Soaring));

        // 16 km/h (4.444 m/s) SSW (202.5 deg) with Stable air (0 thermals)
        FWindSimAerologySettings Ssw16;
        Ssw16.BreezeSpeedMs = 16.0f / 3.6f;
        Ssw16.BreezeFromDeg = 202.5f;
        Ssw16.InstabilityLevel = 0;
        Ssw16.TurbulenceMode = 0;
        TestTrue(TEXT("Apply 16 km/h SSW stable wind"), GlideAdapter.ApplyCustomAerology(Ssw16));

        FWindSimControlInput RunCmd;
        RunCmd.LeftBrake = 0.10f;
        RunCmd.RightBrake = 0.10f;
        RunCmd.InflationPull = 1.0f;
        RunCmd.LaunchThrottle = 1.0f;
        TestTrue(TEXT("Inflate & launch in 16 km/h SSW"), GlideAdapter.StepExactTicks(4000, RunCmd));
        FVector WindAtFour;
        TestTrue(TEXT("Sample stable wind"), GlideAdapter.QueryWindEnuMs(0, 0, 400, WindAtFour));
        TestEqual(TEXT("Light EN-B 24 lifts off cleanly in 16 km/h SSW"),
                  GlideAdapter.GetTelemetry().FlightPhase, EWindSimFlightPhase::Airborne);

        FWindSimControlInput TrimCmd;
        TrimCmd.LeftBrake = 0.10f;
        TrimCmd.RightBrake = 0.10f;
        bool bReachedLandingDistance = false;
        double PeakAirspeedMs = 0.0;
        // Without lift near flat ground the wing takes about 160 s instead of 145 s (ADR-0017).
        for (int32 Sec = 0; Sec < 200; ++Sec)
        {
            TestTrue(TEXT("Glide step 1s"), GlideAdapter.StepExactTicks(1000, TrimCmd));
            const FWindSimTelemetry& GT = GlideAdapter.GetTelemetry();
            PeakAirspeedMs = FMath::Max(PeakAirspeedMs, GT.AirspeedMs);
            if (GT.NorthM <= -700.0 && GT.AltitudeAglM > 5.0)
            {
                bReachedLandingDistance = true;
                break;
            }
            if (GT.bTouchdown)
            {
                break;
            }
        }
        FVector WindLater;
        TestTrue(TEXT("Resample stable wind"), GlideAdapter.QueryWindEnuMs(0, 0, 400, WindLater));
        TestTrue(TEXT("Stable mode stays laminar throughout glide"), WindAtFour.Equals(WindLater, 1.e-5));
        TestTrue(TEXT("Light EN-B 24 trim airspeed is realistic (>= 9.5 m/s / ~34+ km/h)"), PeakAirspeedMs >= 9.5);
        TestTrue(TEXT("Light EN-B 24 reaches FFVL 1876 landing distance (y <= -700 m) in 16 km/h SSW headwind"),
                 bReachedLandingDistance);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimViewStabilityTest, "WindSim.P3.ViewStabilityAndBodyLean",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimViewStabilityTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // Irregular frame times, including sub-tick frames: rendered time must follow real time.
    // Each endpoint pair is (tick count before, after); position is one unit per tick.
    constexpr double Tick = 0.001;
    const double Frames[] = {0.0139, 0.0131, 0.0004, 0.0148, 0.0003, 0.0141, 0.0278, 0.0133, 0.0137};
    double Accumulator = 0.0, Total = 0.0;
    uint64 Prev = 0, Curr = 0, Step = 1;
    for (int32 i = 0; i < 90; ++i)
    {
        const double Dt = Frames[i % UE_ARRAY_COUNT(Frames)];
        Accumulator += Dt;
        Total += Dt;
        if (const uint64 N = static_cast<uint64>(FMath::FloorToDouble(Accumulator / Tick)))
        {
            Prev = Curr;
            Curr += N;
            Step = N;
            Accumulator -= static_cast<double>(N) * Tick;
        }
        const double Shown = FMath::Lerp(static_cast<double>(Prev), static_cast<double>(Curr),
            FWindSimSessionAdapter::ComputeInterpolationAlpha(Accumulator, Tick, Step));
        TestTrue(TEXT("Rendered pose stays exactly one tick behind real time"),
                 FMath::IsNearlyEqual(Shown, Total / Tick - 1.0, 1e-6));
    }

    // The same check on the real adapter: uneven frames give even world speed.
    FWindSimSessionAdapter Adapter;
    if (Adapter.CreateAirborneSession(EWindSimWindMode::Uniform))
    {
        FWindSimControlInput Trim;
        Trim.LeftBrake = Trim.RightBrake = 0.1f;
        Adapter.AdvanceFrame(0.0139, Trim);
        FVector Last = Adapter.GetTelemetry().PositionUeCm;
        for (int32 i = 0; i < 60; ++i)
        {
            const double Dt = (i % 2 == 0) ? 0.0131 : 0.0147;
            Adapter.AdvanceFrame(Dt, Trim);
            const FVector Now = Adapter.GetTelemetry().PositionUeCm;
            const FWindSimTelemetry& T = Adapter.GetTelemetry();
            const double TrueSpeed = 100.0 * FMath::Sqrt(FMath::Square(T.GroundspeedMs) + FMath::Square(T.VarioMs));
            TestTrue(TEXT("Rendered speed matches flight speed every frame"),
                     FMath::Abs(FVector::Distance(Now, Last) / Dt - TrueSpeed) < 0.03 * TrueSpeed);
            Last = Now;
        }
    }

    // Frame pacing removes jitter without losing time.
    FWindSimFramePacer Pacer;
    double Real = 0.0, Paced = 0.0, MinStep = 1.0, MaxStep = 0.0;
    for (int32 i = 0; i < 720; ++i)
    {
        const double Dt = 1.0 / 72.0 + ((i % 2 == 0) ? 0.002 : -0.002);
        const double Out = Pacer.Advance(Dt);
        Real += Dt;
        Paced += Out;
        if (i > 100)
        {
            MinStep = FMath::Min(MinStep, Out);
            MaxStep = FMath::Max(MaxStep, Out);
        }
    }
    TestTrue(TEXT("Paced steps are even"), MaxStep - MinStep < 0.0008);
    TestTrue(TEXT("Paced time does not drift"), FMath::Abs(Real - Paced) < 0.02);

    // Heading: a sudden 40 deg/s turn must ramp in, follow, and never overshoot.
    FWindSimRigHeading Heading;
    float Craft = 170.0f, PrevRate = 0.0f, MaxRateStep = 0.0f, MaxRate = 0.0f;
    Heading.Update(FRotator(0, Craft, 0).Quaternion(), 1.0f / 72.0f);
    for (int32 i = 0; i < 216; ++i)
    {
        Craft += 40.0f / 72.0f;
        Heading.Update(FRotator(-12, Craft, 35).Quaternion(), 1.0f / 72.0f);
        MaxRateStep = FMath::Max(MaxRateStep, FMath::Abs(Heading.YawRateDegS - PrevRate));
        MaxRate = FMath::Max(MaxRate, Heading.YawRateDegS);
        PrevRate = Heading.YawRateDegS;
    }
    TestTrue(TEXT("Rig turn starts gradually"), MaxRateStep < 5.0f);
    TestTrue(TEXT("Rig turn never overshoots the craft"), MaxRate < 41.0f);
    TestTrue(TEXT("Rig follows across +/-180 deg with bounded lag"),
             FMath::Abs(FMath::FindDeltaAngleDegrees(Heading.YawDeg, Craft)) < 16.0f);

    // Left means left for every control, and the visible geometry follows it.
    using C = FWindSimVrControls;
    TestTrue(TEXT("Left brake or trigger leans left"), C::ComputeVisualBodyLean(0.0f, 1.0f, 0.1f) < -0.4f);
    TestTrue(TEXT("Right brake or trigger leans right"), C::ComputeVisualBodyLean(0.0f, 0.1f, 1.0f) > 0.4f);
    TestTrue(TEXT("Left weight shift leans left"), C::ComputeVisualBodyLean(-1.0f, 0.1f, 0.1f) < -0.9f);
    TestTrue(TEXT("Even brakes do not lean"), FMath::IsNearlyZero(C::ComputeVisualBodyLean(0.0f, 0.7f, 0.7f)));

    FWindSimRawInputs LeftTrigger;
    LeftTrigger.VrLeftTrigger = 1.0f;
    const FWindSimControlInput Mapped = AWindSimFlightPawn::ComputeMappedControls(LeftTrigger);
    TestTrue(TEXT("Left trigger pulls the left brake"), Mapped.LeftBrake > 0.95f && Mapped.RightBrake < 0.2f);
    if (Adapter.CreateAirborneSession(EWindSimWindMode::Uniform))
    {
        const FVector Right = Adapter.GetTelemetry().AttitudeUe.GetRightVector();
        TestTrue(TEXT("Step left turn"), Adapter.StepExactTicks(3000, Mapped));
        TestTrue(TEXT("Left trigger turns the craft left in Unreal space"),
                 FVector::DotProduct(Adapter.GetTelemetry().AttitudeUe.GetForwardVector(), Right) < -0.1);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP3PilotRigTest, "WindSim.P3.SkeletalPilotSitsInHarness",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWindSimP3PilotRigTest::RunTest(const FString& Parameters)
{
    // The engine's bundled tutorial character has the same bone names as UE5 and MetaHuman bodies.
    USkeletalMesh* Character = LoadObject<USkeletalMesh>(
        nullptr, TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
    if (!TestNotNull(TEXT("Engine test character"), Character) ||
        !TestTrue(TEXT("Test character is supported"), WindSimPilotRig::IsSupported(*Character)))
    {
        return false;
    }
    UPoseableMeshComponent* Mesh = NewObject<UPoseableMeshComponent>();
    Mesh->SetSkinnedAssetAndUpdate(Character);

    auto InHarness = [Mesh](const TCHAR* Bone) {
        FTransform Xf = FTransform::Identity;
        const FReferenceSkeleton& Skeleton = Mesh->GetSkinnedAsset()->GetRefSkeleton();
        for (int32 B = Skeleton.FindBoneIndex(FName(Bone)); B != INDEX_NONE; B = Skeleton.GetParentIndex(B))
        {
            Xf *= Mesh->BoneSpaceTransforms[B];
        }
        return (Xf * Mesh->GetRelativeTransform()).GetLocation();
    };

    FWindSimPilotPose Pose;
    Pose.LeftHand = FVector(14.0f, -30.0f, 16.0f);
    Pose.RightHand = FVector(16.0f, 28.0f, -25.0f);
    Pose.LeftAnkle = FVector(54.0f, -14.5f, -96.0f);
    Pose.RightAnkle = FVector(54.0f, 14.5f, -96.0f);
    WindSimPilotRig::ApplyPose(*Mesh, Pose);

    TestTrue(TEXT("Left wrist is one grip away from the left toggle"),
             FMath::Abs(FVector::Dist(InHarness(TEXT("hand_l")), Pose.LeftHand) - 8.0) < 1.0);
    TestTrue(TEXT("Right wrist is one grip away from the right toggle"),
             FMath::Abs(FVector::Dist(InHarness(TEXT("hand_r")), Pose.RightHand) - 8.0) < 1.0);
    TestTrue(TEXT("Left boot reaches its target"), FVector::Dist(InHarness(TEXT("foot_l")), Pose.LeftAnkle) < 2.0);
    TestTrue(TEXT("Right boot reaches its target"), FVector::Dist(InHarness(TEXT("foot_r")), Pose.RightAnkle) < 2.0);
    TestTrue(TEXT("Knees point forward"), InHarness(TEXT("calf_l")).X > InHarness(TEXT("thigh_l")).X + 20.0);
    TestTrue(TEXT("Elbows bend outward"), InHarness(TEXT("lowerarm_l")).Y < InHarness(TEXT("upperarm_l")).Y &&
                                              InHarness(TEXT("lowerarm_r")).Y > InHarness(TEXT("upperarm_r")).Y);
    TestTrue(TEXT("Left arm is on the left"), InHarness(TEXT("upperarm_l")).Y < -10.0);
    TestTrue(TEXT("Little finger points outward"), InHarness(TEXT("pinky_01_l")).Y < InHarness(TEXT("index_01_l")).Y);

    // Posing again must give the same result, and a weight shift must move the body sideways.
    const FVector Head = InHarness(TEXT("head"));
    Pose.LateralShiftCm = -9.5f;
    WindSimPilotRig::ApplyPose(*Mesh, Pose);
    TestTrue(TEXT("Left shift moves the body left"), InHarness(TEXT("head")).Equals(Head + FVector(0, -9.5, 0), 0.1));
    Pose.LateralShiftCm = 0.0f;
    WindSimPilotRig::ApplyPose(*Mesh, Pose);
    TestTrue(TEXT("Pose does not drift"), InHarness(TEXT("head")).Equals(Head, 0.01));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP3GeneratedPilotTest, "WindSim.P3.GeneratedPilotIsSelfContained",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWindSimP3GeneratedPilotTest::RunTest(const FString& Parameters)
{
    for (const TCHAR* Name : {TEXT("SK_SuitPilot"), TEXT("SK_SuitPilot_Female")})
    {
        const FString Package = FString(TEXT("/Game/Generated/Pilot/")) + Name;
        if (!FPackageName::DoesPackageExist(Package))
        {
            AddInfo(Package + TEXT(" is not generated here (scripts/unreal.ps1 generate-pilot): skipped"));
            continue;
        }
        const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *(Package + TEXT(".") + Name));
        if (!TestNotNull(Name, Mesh))
        {
            continue;
        }
        TestTrue(TEXT("Has the bones the harness needs"), WindSimPilotRig::IsSupported(*Mesh));
        // A packaged game has no MetaHuman plugin, so the pilot must not refer to its content or code.
        IAssetRegistry& Registry = IAssetRegistry::GetChecked();
        Registry.ScanPathsSynchronous({TEXT("/Game/Generated/Pilot")}, true);
        TArray<FName> Pending{FName(*Package)};
        TSet<FName> Seen;
        while (Pending.Num() > 0)
        {
            const FName Current = Pending.Pop();
            bool bAlready = false;
            Seen.Add(Current, &bAlready);
            const FString Text = Current.ToString();
            TestFalse(Text + TEXT(" is independent of MetaHuman"), Text.Contains(TEXT("MetaHuman")));
            if (!bAlready && Text.StartsWith(TEXT("/Game/")))
            {
                Registry.GetDependencies(Current, Pending);
            }
        }
        TestTrue(TEXT("Uses the suit material"), Seen.Num() > 2);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimWingBankTest, "WindSim.P3.WingStandsOutInSteepTurns",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimWingBankTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // Fly real steep turns with the levelled seat of the headset: only the view may stay level.
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    AWindSimFlightPawn* Pawn = World->SpawnActor<AWindSimFlightPawn>();
    if (TestNotNull(TEXT("Flight pawn"), Pawn))
    {
        Pawn->ActionSetQualityProfile(EWindSimQualityProfile::VrComfort72Hz);
        const auto* Wing = Pawn->FindComponentByClass<UWindSimCanopyComponent>();
        const auto* Seat = Pawn->FindComponentByClass<UWindSimHarnessComponent>();
        const USceneComponent* Rig = Wing->GetAttachParent();
        for (const float Side : {-1.0f, 1.0f})
        {
            FWindSimSessionAdapter& Adapter = Pawn->GetSessionAdapter();
            if (!TestTrue(TEXT("Session"), Adapter.CreateAirborneSession(EWindSimWindMode::Uniform)))
            {
                break;
            }
            FWindSimControlInput Turn;
            Turn.LeftBrake = Side < 0.0f ? 1.0f : 0.0f;
            Turn.RightBrake = Side > 0.0f ? 1.0f : 0.0f;
            // Full brake held is an engaged 360 since ADR-0017: about 2.5 g.
            Adapter.StepExactTicks(16000, Turn);
            Pawn->Tick(1.0f / 72.0f);
            const FWindSimTelemetry& T = Pawn->GetTelemetry();
            TestTrue(TEXT("Banks steeply towards the pulled brake"), T.AttitudeUe.Rotator().Roll * Side > 35.0f);
            TestTrue(TEXT("The turn loads the wing"), T.LoadFactor > 1.2f && T.LoadFactor < 3.5f);

            const FQuat View = Rig->GetComponentQuat();
            TestTrue(TEXT("The view stays level"), View.GetUpVector().Z > 0.9999);
            TestTrue(TEXT("The wing has the simulated attitude"),
                     Wing->GetComponentQuat().AngularDistance(T.AttitudeUe) < 0.001);
            TestTrue(TEXT("The pilot and harness lean with the wing"),
                     Seat->GetComponentQuat().AngularDistance(Wing->GetComponentQuat()) < 0.001 &&
                     Seat->GetComponentLocation().Equals(Wing->GetComponentLocation(), 0.01));

            const FVector Centre = View.UnrotateVector(
                Wing->GetComponentTransform().TransformPosition(Wing->GetWingCentreCm()) - Rig->GetComponentLocation());
            const FVector SeatBase = View.UnrotateVector(
                Seat->GetComponentTransform().TransformPosition(FVector(0, 0, -60)) - Rig->GetComponentLocation());
            TestTrue(TEXT("The wing stands metres to the side of the turn"),
                     Centre.Y * Side > 0.5 * Wing->GetWingCentreCm().Z);
            TestTrue(TEXT("The seat swings out to the other side"), SeatBase.Y * Side < -30.0);
        }
        Pawn->ActionSetQualityProfile(EWindSimQualityProfile::FlatScreen); // restore the console variables
    }
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimDescentManoeuvresTest, "WindSim.P3.DescentManoeuvres",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimDescentManoeuvresTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // Buttons and mapping.
    FWindSimRawInputs Raw;
    FWindSimControlInput Out = AWindSimFlightPawn::ComputeMappedControls(Raw);
    TestTrue(TEXT("Nothing by default"), Out.BigEars == 0.0f && Out.BStall == 0.0f && !Out.bThrowReserve);
    Raw.bBigEarsButton = true;
    Raw.bThrowReserve = true;
    Raw.bKeyRightBrake = true;
    Out = AWindSimFlightPawn::ComputeMappedControls(Raw);
    TestTrue(TEXT("Ears, reserve and a helping brake"),
             Out.BigEars == 1.0f && Out.bThrowReserve && Out.RightBrake == 1.0f);
    Raw.bBStallButton = true;
    Out = AWindSimFlightPawn::ComputeMappedControls(Raw);
    TestTrue(TEXT("B-stall replaces ears and brakes"),
             Out.BStall == 1.0f && Out.BigEars == 0.0f && Out.RightBrake == 0.0f);

    // Riser gesture.
    constexpr float Dt = 1.0f / 72.0f;
    FWindSimVrPoseInput Pose;
    Pose.bHmdActive = Pose.bLeftControllerTracked = Pose.bRightControllerTracked = true;
    const auto Hands = [&Pose](float Z, float Grip)
    {
        Pose.LeftControllerLocalPosCm = FVector(20, -30, Z);
        Pose.RightControllerLocalPosCm = FVector(20, 30, Z);
        Pose.LeftGrip = Pose.RightGrip = Grip;
    };
    FWindSimRiserGrab Risers;
    Hands(-20.0f, 0.0f);
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt);
    Hands(-20.0f, 1.0f);
    TestFalse(TEXT("Gripping the brakes low is not a riser grab"), Risers.Update(Pose, 0, 0, 0.0f, true, Dt));
    Hands(20.0f, 1.0f);
    TestFalse(TEXT("Nor is raising hands that already hold the brakes"), Risers.Update(Pose, 0, 0, 0.0f, true, Dt));
    Hands(20.0f, 0.0f);
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt);
    Hands(20.0f, 1.0f);
    TestTrue(TEXT("Fresh grips above the eyes hold the risers"), Risers.Update(Pose, 0, 0, 0.0f, true, Dt));
    TestTrue(TEXT("Holding alone does nothing"), Risers.BigEars == 0.0f);
    Hands(2.0f, 1.0f);
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt);
    TestTrue(TEXT("Pulling down folds the ears"), Risers.BigEars == 1.0f && Risers.BStall == 0.0f);
    Risers.Update(Pose, 1, 1, 0.0f, true, Dt);
    TestTrue(TEXT("Ears never turn into a B-stall"), Risers.BigEars == 1.0f && Risers.BStall == 0.0f);
    Pose.bLeftControllerTracked = false;
    TestTrue(TEXT("A short tracking dropout keeps the pull"),
             Risers.Update(Pose, 0, 0, 0.0f, true, Dt) && Risers.BigEars == 1.0f);
    for (int32 i = 0; i < 60; ++i) Risers.Update(Pose, 0, 0, 0.0f, true, Dt);
    TestTrue(TEXT("A long dropout lets go"), !Risers.bHeld && Risers.BigEars == 0.0f);
    Pose.bLeftControllerTracked = true;
    Hands(20.0f, 0.0f);
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt);
    Hands(20.0f, 1.0f);
    Risers.Update(Pose, 1, 1, 0.0f, true, Dt);
    Hands(-5.0f, 1.0f);
    Risers.Update(Pose, 1, 1, 0.0f, true, Dt);
    TestTrue(TEXT("Grips and triggers pull the B-risers"), Risers.BStall == 1.0f && Risers.BigEars == 0.0f);
    Hands(-5.0f, 0.0f);
    TestFalse(TEXT("Letting go releases"), Risers.Update(Pose, 0, 0, 0.0f, true, Dt));

    // One hand after the other on the outer A-risers, at any height.
    Risers = FWindSimRiserGrab();
    Hands(3.0f, 0.0f);
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt, true, true);
    Pose.LeftGrip = 1.0f;
    TestTrue(TEXT("One hand takes its riser and no longer brakes"),
             !Risers.Update(Pose, 0, 0, 0.0f, true, Dt, true, true) && Risers.bOnRiser[0] && !Risers.bOnRiser[1]);
    Pose.LeftControllerLocalPosCm.Z -= FWindSimRiserGrab::EarsTravelCm;
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt, false, true);
    TestTrue(TEXT("One side alone does not fold both tips"), Risers.BigEars == 0.0f);
    Pose.RightGrip = 1.0f;
    TestTrue(TEXT("The second hand completes the grab"), Risers.Update(Pose, 0, 0, 0.0f, true, Dt, false, true));
    Pose.RightControllerLocalPosCm.Z -= FWindSimRiserGrab::EarsTravelCm;
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt, false, false);
    TestTrue(TEXT("Both sides pulled: big ears"), Risers.BigEars == 1.0f);
    Pose.RightGrip = 0.0f;
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt, false, false);
    TestTrue(TEXT("Releasing one side reopens; the other hand still does not brake"),
             Risers.BigEars == 0.0f && Risers.bOnRiser[0] && !Risers.bOnRiser[1]);
    Risers = FWindSimRiserGrab();
    Hands(3.0f, 1.0f);
    Risers.Update(Pose, 0, 0, 0.0f, true, Dt, false, false);
    TestFalse(TEXT("A closed hand that passes a riser does not take it"),
              Risers.Update(Pose, 0, 0, 0.0f, true, Dt, true, true) || Risers.bOnRiser[0] || Risers.bOnRiser[1]);
    const UWindSimCanopyComponent* Lines = GetDefault<UWindSimCanopyComponent>();
    for (const double Side : {-1.0, 1.0})
    {
        FVector Low, High;
        Lines->GetOuterARiserCm(Side, Low, High);
        TestTrue(TEXT("The brake loops are out of reach of a riser grab"),
                 FMath::PointDistToSegment(FVector(23, 32 * Side, -12), Low, High) >
                     FWindSimRiserGrab::LineReachCm + 10.0f);
        TestTrue(TEXT("The riser is on its side, above the eyes"), Low.Z > 20.0 && Low.Y * Side > 30.0);
    }

    // Reserve handle and hold button.
    const FVector Handle(16, 28, -61);
    FWindSimReserveGrab Reserve;
    Reserve.Update(true, 0.0f, Handle, Handle);
    Reserve.Update(true, 1.0f, Handle + FVector(0, 0, 25), Handle);
    TestFalse(TEXT("A grip away from the handle does nothing"), Reserve.Update(true, 1.0f, Handle, Handle) || Reserve.bHeld);
    Reserve.Update(true, 0.0f, Handle, Handle);
    TestFalse(TEXT("Touching the handle is not enough"), Reserve.Update(true, 1.0f, Handle, Handle));
    TestTrue(TEXT("Handle held"), Reserve.bHeld);
    TestTrue(TEXT("Pulling it away throws"), Reserve.Update(true, 1.0f, Handle + FVector(10, 30, 10), Handle));
    TestFalse(TEXT("Only once"), Reserve.Update(true, 1.0f, Handle + FVector(10, 40, 10), Handle));
    FWindSimHoldButton Hold;
    TestFalse(TEXT("A tap does not throw"), Hold.Update(true, 0.3f));
    TestTrue(TEXT("Holding does"), Hold.Update(true, 0.6f));

    // The simulation answers through the C API.
    const auto Fly = [this](const FWindSimControlInput& Input, uint64 Ticks, FWindSimTelemetry& T)
    {
        FWindSimSessionAdapter Adapter;
        if (!TestTrue(TEXT("Session"), Adapter.CreateAirborneSession(EWindSimWindMode::Uniform))) return;
        Adapter.StepExactTicks(Ticks, Input);
        T = Adapter.GetTelemetry();
    };
    FWindSimControlInput Trim;
    Trim.LeftBrake = Trim.RightBrake = 0.0f;
    FWindSimControlInput Ears = Trim, BStall = Trim, Throw = Trim;
    Ears.BigEars = 1.0f;
    BStall.BStall = 1.0f;
    Throw.bThrowReserve = true;
    FWindSimTelemetry TTrim, TEars, TB, TReserve;
    Fly(Trim, 8000, TTrim);
    Fly(Ears, 8000, TEars);
    Fly(BStall, 8000, TB);
    Fly(Throw, 8000, TReserve);
    TestTrue(TEXT("Ears fold and sink faster"), TEars.BigEars > 0.9f && TEars.SinkRateMs > TTrim.SinkRateMs + 0.5);
    TestTrue(TEXT("B-stall sinks fast"), TB.BStall > 0.9f && TB.SinkRateMs > 6.0);
    TestTrue(TEXT("Reserve open at a survivable sink rate"),
             TReserve.Reserve > 0.95f && TReserve.SinkRateMs > 3.5 && TReserve.SinkRateMs < 6.8);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimSpiralStallSpinTest, "WindSim.P3.SpiralStallSpin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimSpiralStallSpinTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    const auto Controls = [](float Left, float Right, float Shift)
    {
        FWindSimControlInput C;
        C.LeftBrake = Left;
        C.RightBrake = Right;
        C.WeightShift = Shift;
        return C;
    };
    UWindSimVarioComponent* Vario = NewObject<UWindSimVarioComponent>();
    const auto Message = [Vario](const FWindSimTelemetry& T)
    {
        Vario->UpdateVario(0.1f, T, false, FString(), 72.0f);
        return Vario->GetIncidentText();
    };

    for (const float Side : {-1.0f, 1.0f})
    {
        const float L = Side < 0.0f ? 1.0f : 0.0f;
        const float R = 1.0f - L;
        const FString Name = Side > 0.0f ? TEXT("DROITE") : TEXT("GAUCHE");
        FWindSimSessionAdapter Spiral;
        FWindSimSessionAdapter Spin;
        if (!TestTrue(TEXT("Sessions"), Spiral.CreateHighSession() &&
                                        Spin.CreateHighSession()))
        {
            return false;
        }
        Spiral.StepExactTicks(15000, Controls(L, R, Side));
        FWindSimTelemetry T = Spiral.GetTelemetry();
        TestTrue(TEXT("The high start leaves room"), T.bHighStart && !T.bGroundLaunchStart && T.AltitudeAglM > 700.0);
        TestTrue(TEXT("Brake and weight shift held: spiral dive"),
                 T.Spiral * Side > 0.8f && T.SinkRateMs > 7.0 && T.LoadFactor > 2.0f);
        TestTrue(TEXT("Nose below the horizon"), T.AttitudeUe.Rotator().Pitch < -20.0f);
        TestTrue(TEXT("Spiral announced"), Message(T).Contains(TEXT("SPIRALE ") + Name));
        Spiral.StepExactTicks(14000, Controls(0, 0, 0));
        T = Spiral.GetTelemetry();
        TestTrue(TEXT("Released: straight flight"),
                 FMath::Abs(T.Spiral) < 0.01f && FMath::Abs(T.AttitudeUe.Rotator().Roll) < 15.0f);

        Spin.StepExactTicks(4000, Controls(0.8f, 0.8f, 0));
        Spin.StepExactTicks(4000, Controls(L, R, 0));
        T = Spin.GetTelemetry();
        TestTrue(TEXT("One brake from slow flight: only that side stalls"),
                 (Side > 0 ? T.StallRight : T.StallLeft) == 1.0f && (Side > 0 ? T.StallLeft : T.StallRight) == 0.0f);
        TestTrue(TEXT("Spin announced"), Message(T).Contains(TEXT("VRILLE ") + Name));
    }

    FWindSimSessionAdapter Stall;
    if (!TestTrue(TEXT("Session"), Stall.CreateHighSession()))
    {
        return false;
    }
    Stall.StepExactTicks(7000, Controls(1, 1, 0));
    FWindSimTelemetry T = Stall.GetTelemetry();
    TestTrue(TEXT("Both brakes held: full stall"), T.StallLeft == 1.0f && T.StallRight == 1.0f && T.SinkRateMs > 6.0);
    TestTrue(TEXT("Stall announced"), Message(T).Contains(TEXT("DECROCHAGE")));
    Stall.StepExactTicks(10000, Controls(0, 0, 0));
    T = Stall.GetTelemetry();
    TestTrue(TEXT("Hands up: the wing flies"), T.StallLeft == 0.0f && T.StallRight == 0.0f && T.AirspeedMs > 6.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimChaseViewTest, "WindSim.P3.ChaseViewAndFlightAids",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimChaseViewTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    constexpr float Dt = 1.0f / 72.0f;
    const auto Craft = [](float Yaw) { return FRotator(-10, Yaw, 35).Quaternion(); };

    // Normal turn, across +/-180 deg: the view follows, trailing by a bounded angle.
    FWindSimChaseHeading Chase;
    float Yaw = 170.0f, MaxRate = 0.0f, MaxStep = 0.0f, PrevRate = 0.0f;
    TestTrue(TEXT("First use places the view"), Chase.Update(Craft(Yaw), FVector::ZeroVector, Dt));
    TestTrue(TEXT("View starts behind the glider"), FMath::Abs(FMath::FindDeltaAngleDegrees(Chase.YawDeg, Yaw)) < 0.1f);
    const auto Turn = [&](float RateDegS, float Seconds)
    {
        for (int32 I = 0; I < FMath::RoundToInt(Seconds / Dt); ++I)
        {
            Yaw += RateDegS * Dt;
            Chase.Update(Craft(Yaw), FVector::ZeroVector, Dt);
            MaxRate = FMath::Max(MaxRate, FMath::Abs(Chase.YawRateDegS));
            MaxStep = FMath::Max(MaxStep, FMath::Abs(Chase.YawRateDegS - PrevRate));
            PrevRate = Chase.YawRateDegS;
        }
    };
    Turn(25.0f, 10.0f);
    const float Lag = FMath::FindDeltaAngleDegrees(Chase.YawDeg, Yaw);
    TestTrue(TEXT("View trails the turn"), Lag > 5.0f && Lag < 45.0f);

    // Spin: the view must not whirl around the glider.
    Turn(150.0f, 3.0f);
    const float Before = Chase.YawDeg;
    Turn(150.0f, 10.0f);
    TestTrue(TEXT("View holds still in a spin"), FMath::Abs(FMath::FindDeltaAngleDegrees(Before, Chase.YawDeg)) < 5.0f);
    Turn(0.0f, 10.0f);
    TestTrue(TEXT("View returns behind the glider"), FMath::Abs(FMath::FindDeltaAngleDegrees(Chase.YawDeg, Yaw)) < 2.0f);
    TestTrue(TEXT("View turn rate is bounded and smooth"),
             MaxRate <= FWindSimChaseHeading::MaxYawRateDegS + 0.1f && MaxStep < 5.0f);

    const float Held = Chase.YawDeg;
    Chase.Update(Craft(Yaw + 90.0f), FVector::ZeroVector, 0.0f);
    TestEqual(TEXT("View holds still while paused"), Chase.YawDeg, Held);
    TestTrue(TEXT("Restart elsewhere places the view anew"), Chase.Update(Craft(20.0f), FVector(1.0e5, 0, 0), Dt));
    TestTrue(TEXT("Behind the glider after a restart"), FMath::Abs(Chase.YawDeg - 20.0f) < 0.1f);

    // Right stick in the headset: all sides of the glider, softly, within the height limits.
    FWindSimVrOrbit Orbit;
    float OrbitYaw = 0.0f, OrbitPitch = -8.0f;
    const auto Push = [&](float X, float Y, float Seconds)
    {
        for (int32 I = 0; I < FMath::RoundToInt(Seconds / Dt); ++I) Orbit.Update(X, Y, Dt, OrbitYaw, OrbitPitch);
    };
    Push(0.15f, -0.15f, 2.0f);
    TestTrue(TEXT("A resting thumb does not move the view"), OrbitYaw == 0.0f && OrbitPitch == -8.0f);
    Orbit.Update(1.0f, 0.0f, Dt, OrbitYaw, OrbitPitch);
    TestTrue(TEXT("Starts softly"), OrbitYaw > 0.0f && Orbit.RateDegS.X < 10.0f);
    Push(1.0f, 0.0f, 3.0f);
    TestTrue(TEXT("Reaches the front of the glider in about 3 s"), FMath::Abs(OrbitYaw) > 150.0f);
    Push(0.0f, 0.0f, 2.0f);
    const float Stopped = OrbitYaw;
    Push(0.0f, 0.0f, 1.0f);
    TestEqual(TEXT("Stays where the pilot left it"), OrbitYaw, Stopped);
    Push(0.0f, -1.0f, 5.0f);
    TestEqual(TEXT("Limit from above"), OrbitPitch, FWindSimVrOrbit::MinPitchDeg);
    Push(0.0f, 1.0f, 5.0f);
    TestEqual(TEXT("Limit from below"), OrbitPitch, FWindSimVrOrbit::MaxPitchDeg);

    // One button shows and hides the path and the aerology together, whatever their state.
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    if (AWindSimFlightPawn* Pawn = World->SpawnActor<AWindSimFlightPawn>())
    {
        const auto Both = [Pawn](bool bOn) { return Pawn->IsPathOverlayVisible() == bOn && Pawn->IsAerologyVisible() == bOn; };
        Pawn->ActionTogglePathOverlay();
        TestTrue(TEXT("Shown together"), Both(true));
        Pawn->ActionTogglePathOverlay();
        TestTrue(TEXT("Hidden together"), Both(false));
        Pawn->ActionToggleAerology();
        Pawn->ActionTogglePathOverlay();
        TestTrue(TEXT("Shown together when the aerology was already on"), Both(true));
        Pawn->ActionToggleAerology();
        Pawn->ActionTogglePathOverlay();
        TestTrue(TEXT("Hidden together when the aerology was already off"), Both(false));

        TestFalse(TEXT("Starts in the pilot view"), Pawn->IsExternalCameraActive());
        Pawn->ActionToggleCameraView();
        TestTrue(TEXT("Button selects the chase view"), Pawn->IsExternalCameraActive());
        Pawn->ActionToggleCameraView();
        TestFalse(TEXT("Same button returns to the pilot"), Pawn->IsExternalCameraActive());
    }
    else
    {
        AddError(TEXT("Could not spawn the flight pawn"));
    }
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP2OpenXrMultiControllerBindingsTest,
    "WindSim.P2.OpenXrMultiControllerBindings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP2OpenXrMultiControllerBindingsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    auto HasPrefix = [](const TArray<FKey>& Keys, const TCHAR* Prefix)
    {
        for (const FKey& Key : Keys)
        {
            if (Key.IsValid() && Key.GetFName().ToString().StartsWith(Prefix))
            {
                return true;
            }
        }
        return false;
    };

    const TCHAR* AllProfiles[] = {TEXT("OculusTouch_"), TEXT("ValveIndex_"), TEXT("Vive_"), TEXT("MixedReality_")};
    for (const TCHAR* Profile : AllProfiles)
    {
        TestTrue(FString::Printf(TEXT("Left trigger covers %s"), Profile),
                 HasPrefix(FWindSimOpenXrInput::LeftTriggerAxes(), Profile));
        TestTrue(FString::Printf(TEXT("Right trigger covers %s"), Profile),
                 HasPrefix(FWindSimOpenXrInput::RightTriggerAxes(), Profile));
        TestTrue(FString::Printf(TEXT("Left stick/trackpad X covers %s"), Profile),
                 HasPrefix(FWindSimOpenXrInput::LeftStickXAxes(), Profile));
        TestTrue(FString::Printf(TEXT("Right stick/trackpad Y covers %s"), Profile),
                 HasPrefix(FWindSimOpenXrInput::RightStickYAxes(), Profile));
        TestTrue(FString::Printf(TEXT("Big ears / menu activate covers %s"), Profile),
                 HasPrefix(FWindSimOpenXrInput::BigEarsButtons(), Profile));
        TestTrue(FString::Printf(TEXT("Right back/menu covers %s"), Profile),
                 HasPrefix(FWindSimOpenXrInput::RightBackOrMenuKeys(), Profile));
        TestTrue(FString::Printf(TEXT("Toggle overlay covers %s"), Profile),
                 HasPrefix(FWindSimOpenXrInput::ToggleOverlayKeys(), Profile));

        const bool bLeftGrip = HasPrefix(FWindSimOpenXrInput::LeftGripAxes(), Profile) ||
                               HasPrefix(FWindSimOpenXrInput::LeftGripButtons(), Profile);
        const bool bRightGrip = HasPrefix(FWindSimOpenXrInput::RightGripAxes(), Profile) ||
                                HasPrefix(FWindSimOpenXrInput::RightGripButtons(), Profile);
        TestTrue(FString::Printf(TEXT("Left grip covers %s"), Profile), bLeftGrip);
        TestTrue(FString::Printf(TEXT("Right grip covers %s"), Profile), bRightGrip);
    }

    return true;
}

#endif
