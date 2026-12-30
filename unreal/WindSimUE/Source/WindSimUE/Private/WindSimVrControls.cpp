#include "WindSimVrControls.h"

#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "WindSimLanguage.h"
#include "WindSimUE.h"

namespace
{
    void SetConsoleIntIfPresent(const TCHAR* Name, int32 Value)
    {
        if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
        {
            Var->Set(Value, ECVF_SetByCode);
        }
    }

    void SetConsoleFloatIfPresent(const TCHAR* Name, float Value)
    {
        if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
        {
            Var->Set(Value, ECVF_SetByCode);
        }
    }

    void ComputeSingleHandHaptic(float AppliedBrake, float AirspeedMs, bool bTracked,
                                 float& OutFreq, float& OutAmp)
    {
        if (!bTracked || AppliedBrake <= 0.12f)
        {
            OutFreq = 0.0f;
            OutAmp = 0.0f;
            return;
        }

        const float NormTravel = FMath::Clamp((AppliedBrake - 0.12f) / 0.88f, 0.0f, 1.0f);
        // Aerodynamic pressure scales roughly with V^2 normalized around 10.5 m/s trim airspeed
        const float AirspeedFactor = FMath::Clamp(FMath::Square(AirspeedMs / 10.5f), 0.35f, 1.45f);

        // Smooth progressive rumble + subtle high-frequency deep-brake warning above 0.82
        const float BaseAmp = FMath::Lerp(0.06f, 0.62f, FMath::Pow(NormTravel, 1.25f)) * AirspeedFactor;
        const float DeepBrakeBonus = (AppliedBrake > 0.82f)
            ? FMath::Clamp((AppliedBrake - 0.82f) / 0.18f, 0.0f, 1.0f) * 0.18f
            : 0.0f;

        OutAmp = FMath::Clamp(BaseAmp + DeepBrakeBonus, 0.0f, 0.85f);
        OutFreq = FMath::Clamp(FMath::Lerp(0.18f, 0.80f, NormTravel) + DeepBrakeBonus, 0.0f, 1.0f);
    }
}

void FWindSimVrOrbit::Update(float StickX, float StickY, float DeltaSeconds, float& InOutYawDeg, float& InOutPitchDeg)
{
    const auto Shape = [](float V)
    {
        return FMath::Sign(V) * FMath::Clamp((FMath::Abs(V) - DeadZone) / (1.0f - DeadZone), 0.0f, 1.0f);
    };
    const float Dt = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
    const FVector2f Wanted(Shape(StickX) * YawRateDegS, Shape(StickY) * PitchRateDegS);
    RateDegS += (Wanted - RateDegS) * (1.0f - FMath::Exp(-Dt / 0.15f));
    if (Wanted.IsZero() && RateDegS.Size() < 0.5f)
    {
        RateDegS = FVector2f::ZeroVector;
    }
    InOutYawDeg = FMath::UnwindDegrees(InOutYawDeg + RateDegS.X * Dt);
    InOutPitchDeg = FMath::Clamp(InOutPitchDeg + RateDegS.Y * Dt, MinPitchDeg, MaxPitchDeg);
}

bool FWindSimRiserGrab::Update(const FWindSimVrPoseInput& Pose, float LeftTrigger, float RightTrigger,
                               float EyeZCm, bool bAllowed, float DeltaSeconds, bool bNearLeft, bool bNearRight)
{
    const bool bTracked[2] = {Pose.bLeftControllerTracked, Pose.bRightControllerTracked};
    const bool bLost = (bOnRiser[0] && !bTracked[0]) || (bOnRiser[1] && !bTracked[1]);
    if (bAllowed && bLost && LostS + DeltaSeconds <= LostGraceS)
    {
        // A short dropout must not reopen the wing. Keep the last pull.
        LostS += DeltaSeconds;
        return bHeld;
    }
    LostS = 0.0f;

    const float Grips[2] = {Pose.LeftGrip, Pose.RightGrip};
    const bool bNear[2] = {bNearLeft, bNearRight};
    const float HandZ[2] = {static_cast<float>(Pose.LeftControllerLocalPosCm.Z),
                            static_cast<float>(Pose.RightControllerLocalPosCm.Z)};
    bool bReady = true;
    for (int32 i = 0; i < 2; ++i)
    {
        // Only a fresh grip on the riser or above the eyes counts, so braking hands never pull a riser.
        const bool bDown = Grips[i] >= (bGripDown[i] ? 0.25f : 0.5f);
        const bool bHigh = HandZ[i] >= EyeZCm + ReachAboveEyeCm;
        if (!bDown || !bTracked[i] || !bAllowed)
        {
            bGrippedHigh[i] = bOnRiser[i] = false;
        }
        else if (!bGripDown[i])
        {
            bOnRiser[i] = bNear[i];
            bGrippedHigh[i] = bHigh;
            AnchorZCm[i] = HandZ[i];
        }
        bGripDown[i] = bDown;
        bReady &= bOnRiser[i] || (bGrippedHigh[i] && bHigh);
    }

    if (!bHeld && bReady)
    {
        bHeld = true;
        bBRisers = false;
        for (int32 i = 0; i < 2; ++i)
        {
            if (!bOnRiser[i]) AnchorZCm[i] = HandZ[i];
            bOnRiser[i] = true;
        }
    }
    else if (!bOnRiser[0] || !bOnRiser[1])
    {
        bHeld = false;
    }
    if (!bHeld)
    {
        BigEars = BStall = 0.0f;
        return false;
    }

    // Choose the B-risers before pulling: ears never turn into a B-stall by accident.
    if (!bBRisers && BigEars < 0.2f && LeftTrigger > 0.5f && RightTrigger > 0.5f)
    {
        bBRisers = true;
    }
    // The model folds both tips together, so the hand that pulls least decides.
    const float DropCm = FMath::Max(0.0f, FMath::Min(AnchorZCm[0] - HandZ[0], AnchorZCm[1] - HandZ[1]));
    BigEars = bBRisers ? 0.0f : FMath::Clamp(DropCm / EarsTravelCm, 0.0f, 1.0f);
    BStall = bBRisers ? FMath::Clamp(DropCm / BStallTravelCm, 0.0f, 1.0f) : 0.0f;
    return true;
}

bool FWindSimEarsButton::Update(bool bDown, bool bAllowed, float DeltaSeconds)
{
    if (!bAllowed)
    {
        *this = FWindSimEarsButton();
        bWasDown = bDown; // Held through the lift-off is not a new press
        bOpens = true;
        return false;
    }
    if (bDown && !bWasDown)
    {
        bOpens = bLatched;
        DownS = 0.0f;
    }
    else if (!bDown && bWasDown)
    {
        bLatched = !bOpens && DownS < ShortPressS;
    }
    if (bDown) DownS += DeltaSeconds;
    bWasDown = bDown;
    return bLatched || (bDown && !bOpens);
}

FVector2f FWindSimVrControls::StretchDiagonal(float X, float Y)
{
    const FVector2f In(X, Y);
    const float Longest = FMath::Max(FMath::Abs(X), FMath::Abs(Y));
    const float R = In.Size();
    if (Longest < 1.0e-3f) return In;
    const float Stretch = FMath::Lerp(1.0f, R / Longest, FMath::SmoothStep(0.75f, 0.98f, R));
    return FVector2f(FMath::Clamp(X * Stretch, -1.0f, 1.0f), FMath::Clamp(Y * Stretch, -1.0f, 1.0f));
}

bool FWindSimReserveGrab::Update(bool bAllowed, float Grip, const FVector& HandCm, const FVector& HandleCm)
{
    const bool bDown = Grip >= (bGripDown ? 0.25f : 0.5f);
    const bool bPressed = bDown && !bGripDown;
    bGripDown = bDown;
    const double Distance = FVector::Distance(HandCm, HandleCm);
    if (!bAllowed || !bDown)
    {
        bHeld = false;
        return false;
    }
    if (bPressed && Distance <= ReachCm)
    {
        bHeld = true;
    }
    if (bHeld && Distance >= PullCm)
    {
        bHeld = false;
        return true;
    }
    return false;
}

float FWindSimVrControls::ComputeSwingingBodyLean(float ControlLean, float AppliedWeightShift, float HarnessRollDeg)
{
    // The simulated swing already contains about 8 deg at full weight shift, which ControlLean shows.
    return FMath::Clamp(ControlLean + (HarnessRollDeg - 8.0f * AppliedWeightShift) / 20.0f, -1.4f, 1.4f);
}

float FWindSimVrControls::ComputeVirtualToggleBrake(
    float ControllerZCm,
    float ToggleTopZCm,
    float FullTravelCm,
    float GripValue,
    bool bTracked,
    bool bRequireGrip)
{
    if (!bTracked || (bRequireGrip && GripValue < 0.25f) || FullTravelCm <= 1.0f)
    {
        return 0.0f;
    }

    // Downward pull below calibrated hands-up toggle height
    const float PullCm = FMath::Max(0.0f, ToggleTopZCm - ControllerZCm);
    const float NormPull = FMath::Clamp(PullCm / FullTravelCm, 0.0f, 1.0f);
    return FMath::Lerp(SafeHandsUpBrake, 1.0f, NormPull);
}

double FWindSimFramePacer::Advance(double DeltaSeconds)
{
    // Start, pause or long hitch: resynchronise instead of replaying the gap.
    if (SmoothedS <= 0.0 || DeltaSeconds > 0.1 || FMath::Abs(DebtS) > 0.05)
    {
        SmoothedS = FMath::Clamp(DeltaSeconds, 0.0, 0.1);
        DebtS = 0.0;
        return SmoothedS;
    }
    SmoothedS += (DeltaSeconds - SmoothedS) * 0.05;
    DebtS += DeltaSeconds;
    const double Step = FMath::Max(0.0, SmoothedS + (DebtS - SmoothedS) * 0.10);
    DebtS -= Step;
    return Step;
}

float FWindSimRigHeading::Update(const FQuat& CraftAttitude, float DeltaSeconds)
{
    const FVector Forward = CraftAttitude.GetForwardVector();
    const bool bHeadingDefined = Forward.Size2D() > 0.25;
    const float Target = bHeadingDefined
        ? static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Forward.Y, Forward.X)))
        : YawDeg;
    if (!bValid)
    {
        bValid = bHeadingDefined;
        YawDeg = Target;
        YawRateDegS = 0.0f;
        return YawDeg;
    }

    const float Dt = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
    float Error = FMath::FindDeltaAngleDegrees(YawDeg, Target);
    if (FMath::Abs(Error) > 90.0f)
    {
        // Session reset or relocation, not a turn.
        YawDeg = Target;
        YawRateDegS = 0.0f;
        return YawDeg;
    }
    // Exact critically damped spring: no overshoot, continuous rate, frame-rate independent.
    const float Omega = 2.0f / SmoothTimeS;
    const float Decay = FMath::Exp(-Omega * Dt);
    const float Offset = -Error;
    const float Temp = (YawRateDegS + Omega * Offset) * Dt;
    YawRateDegS = (YawRateDegS - Omega * Temp) * Decay;
    float NewOffset = (Offset + Temp) * Decay;
    NewOffset = FMath::Clamp(NewOffset, -MaxLagDeg, MaxLagDeg);
    YawDeg = FMath::UnwindDegrees(Target + NewOffset);
    return YawDeg;
}

bool FWindSimChaseHeading::Update(const FQuat& CraftAttitude, const FVector& CraftPositionCm, float DeltaSeconds)
{
    const FVector Forward = CraftAttitude.GetForwardVector();
    FVector2D Heading(Forward.X, Forward.Y);
    const bool bHeadingDefined = Heading.Size() > 0.25;
    Heading = bHeadingDefined ? Heading.GetSafeNormal() : MeanHeading;

    const bool bRelocated = bValid && FVector::Dist(CraftPositionCm, LastPositionCm) > RelocationCm;
    LastPositionCm = CraftPositionCm;
    if (!bValid || bRelocated)
    {
        bValid = true;
        MeanHeading = bHeadingDefined ? Heading : FVector2D(1.0, 0.0);
        YawDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(MeanHeading.Y, MeanHeading.X)));
        YawRateDegS = 0.0f;
        return true;
    }

    const float Dt = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
    MeanHeading += (Heading - MeanHeading) * (1.0f - FMath::Exp(-Dt / SmoothTimeS));
    // The mean of a fast rotating heading is short: hold the view instead of circling.
    const float Follow = FMath::SmoothStep(0.55f, 0.85f, static_cast<float>(MeanHeading.Size()));
    const float Target = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(MeanHeading.Y, MeanHeading.X)));
    const float WantedRate = Follow *
        FMath::Clamp(2.0f * FMath::FindDeltaAngleDegrees(YawDeg, Target), -MaxYawRateDegS, MaxYawRateDegS);
    YawRateDegS += (WantedRate - YawRateDegS) * (1.0f - FMath::Exp(-Dt / 0.25f));
    YawDeg = FMath::UnwindDegrees(YawDeg + YawRateDegS * Dt);
    return false;
}

float FWindSimVrControls::ComputeVisualBodyLean(float WeightShift, float LeftBrake, float RightBrake)
{
    return FMath::Clamp(WeightShift + 0.6f * (RightBrake - LeftBrake), -1.0f, 1.0f);
}

FString FWindSimVrControls::GetVrBrakeModeLabel(EWindSimVrBrakeMode Mode)
{
    switch (Mode)
    {
        case EWindSimVrBrakeMode::ButtonsOnly: return WsTr(TEXT("Boutons seuls (Gachettes L/R)"), TEXT("Buttons only (L/R triggers)"));
        case EWindSimVrBrakeMode::GrabToggles: return WsTr(TEXT("Attraper poignees (Grip + bras)"), TEXT("Grab the toggles (Grip + arm)"));
        case EWindSimVrBrakeMode::DirectHands: return WsTr(TEXT("Bras directs (sans bouton)"), TEXT("Direct arms (no button)"));
        case EWindSimVrBrakeMode::Both:
        default:                               return WsTr(TEXT("Hybride (Gachettes + Grip-bras)"), TEXT("Hybrid (triggers + Grip and arm)"));
    }
}

FString FWindSimVrControls::GetVrBrakeModeHint(EWindSimVrBrakeMode Mode)
{
    switch (Mode)
    {
        case EWindSimVrBrakeMode::ButtonsOnly:
            return WsTr(TEXT("Gachettes gauche/droite uniquement (mouvements des bras ignores)"), TEXT("Left/right triggers only (arm movements ignored)"));
        case EWindSimVrBrakeMode::GrabToggles:
            return WsTr(TEXT("Maintenez la gachette pres de la boucle ou Grip, puis baissez la main"), TEXT("Hold the trigger near the toggle, or Grip, then lower the hand"));
        case EWindSimVrBrakeMode::DirectHands:
            return WsTr(TEXT("Levez les mains = bras hauts, tirez vers le bas = freiner (sans bouton)"), TEXT("Hands up = no brake, pull down = brake (no button)"));
        case EWindSimVrBrakeMode::Both:
        default:
            return WsTr(TEXT("Gachette pres de la boucle ou Grip : saisir et baisser la main. Loin : freiner"), TEXT("Trigger near the toggle, or Grip: grab and lower the hand. Away from it: brake"));
    }
}

EWindSimVrBrakeMode FWindSimVrControls::NextVrBrakeMode(EWindSimVrBrakeMode Current)
{
    switch (Current)
    {
        case EWindSimVrBrakeMode::Both:        return EWindSimVrBrakeMode::GrabToggles;
        case EWindSimVrBrakeMode::GrabToggles: return EWindSimVrBrakeMode::DirectHands;
        case EWindSimVrBrakeMode::DirectHands: return EWindSimVrBrakeMode::ButtonsOnly;
        case EWindSimVrBrakeMode::ButtonsOnly:
        default:                               return EWindSimVrBrakeMode::Both;
    }
}

float FWindSimVrControls::ComputeHeadsetLeanWeightShift(
    const FWindSimVrPoseInput& Pose,
    const FWindSimVrCalibration& Calibration,
    bool bHeadsetLeanEnabled)
{
    if (!bHeadsetLeanEnabled || !Pose.bHmdActive)
    {
        return 0.0f;
    }

    // STRICT FREE-LOOK INVARIANT:
    // Only lateral head translation (Y) and calibrated head roll are used.
    // Pose.HmdLocalRot.Yaw and Pose.HmdLocalRot.Pitch are intentionally NEVER read here.
    const float RefY = Calibration.bCalibrated ? Calibration.NeutralHmdPosCm.Y : 0.0f;
    const float RefRoll = Calibration.bCalibrated ? Calibration.NeutralHmdRollDeg : 0.0f;

    const float LateralNorm = FMath::Clamp((Pose.HmdLocalPosCm.Y - RefY) / 18.0f, -1.0f, 1.0f);
    const float RollDeltaDeg = FMath::FindDeltaAngleDegrees(RefRoll, Pose.HmdLocalRot.Roll);
    const float RollNorm = FMath::Clamp(RollDeltaDeg / 22.0f, -1.0f, 1.0f);

    const float Combined = FMath::Clamp(0.65f * LateralNorm + 0.35f * RollNorm, -1.0f, 1.0f);

    // Apply deadzone so natural micro-movements do not cause drift
    constexpr float Deadzone = 0.12f;
    if (FMath::Abs(Combined) <= Deadzone)
    {
        return 0.0f;
    }

    const float Sign = (Combined >= 0.0f) ? 1.0f : -1.0f;
    return Sign * FMath::Clamp((FMath::Abs(Combined) - Deadzone) / (1.0f - Deadzone), 0.0f, 1.0f);
}

void FWindSimVrControls::CalibrateFromPose(
    const FWindSimVrPoseInput& Pose,
    FWindSimVrCalibration& InOutCalibration)
{
    InOutCalibration.bCalibrated = true;
    InOutCalibration.NeutralHmdPosCm = Pose.HmdLocalPosCm;
    InOutCalibration.NeutralHmdRollDeg = Pose.HmdLocalRot.Roll;

    if (Pose.bLeftControllerTracked)
    {
        InOutCalibration.LeftToggleTopZCm = Pose.LeftControllerLocalPosCm.Z;
    }
    if (Pose.bRightControllerTracked)
    {
        InOutCalibration.RightToggleTopZCm = Pose.RightControllerLocalPosCm.Z;
    }

    ++InOutCalibration.RecenterCount;
}

FWindSimControlInput FWindSimVrControls::ApplyTrackingLossGuard(
    const FWindSimControlInput& RawTarget,
    bool bHmdActive,
    bool bLeftTracked,
    bool bRightTracked,
    float DeltaSeconds,
    FWindSimTrackingLossState& InOutState)
{
    const float Dt = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);

    if (!bHmdActive)
    {
        InOutState.bLeftTracked = true;
        InOutState.bRightTracked = true;
        InOutState.bLeftTrackingLost = false;
        InOutState.bRightTrackingLost = false;
        InOutState.LeftLostDurationS = 0.0f;
        InOutState.RightLostDurationS = 0.0f;
        InOutState.LeftRecoveryBlend = 1.0f;
        InOutState.RightRecoveryBlend = 1.0f;
        InOutState.HeldLeftBrake = RawTarget.LeftBrake;
        InOutState.HeldRightBrake = RawTarget.RightBrake;
        InOutState.HeldWeightShift = RawTarget.WeightShift;
        InOutState.HeldSpeedBar = RawTarget.SpeedBar;
        InOutState.HudWarningText.Reset();
        return RawTarget;
    }

    FWindSimControlInput Out = RawTarget;

    auto ProcessHand = [&](bool bTrackedNow, bool& bWasTracked, bool& bLostFlag,
                           float& LostDuration, float& RecoveryBlend,
                           float TargetBrake, float& HeldBrake) -> float
    {
        if (!bTrackedNow)
        {
            bLostFlag = true;
            LostDuration += Dt;
            RecoveryBlend = 0.0f;
            if (LostDuration > TrackingLossGraceS)
            {
                // Gently ramp toward safe hands-up trim without violent snap
                HeldBrake = FMath::FInterpConstantTo(
                    HeldBrake, SafeHandsUpBrake, Dt, TrackingLossNeutralizeRate);
            }
            bWasTracked = false;
            return HeldBrake;
        }

        // Controller is tracked now
        if (!bWasTracked)
        {
            RecoveryBlend = 0.0f;
        }
        bWasTracked = true;
        bLostFlag = false;
        LostDuration = 0.0f;

        if (RecoveryBlend < 1.0f)
        {
            RecoveryBlend = FMath::Clamp(
                RecoveryBlend + (Dt / FMath::Max(TrackingRecoveryDurationS, 0.05f)), 0.0f, 1.0f);
            HeldBrake = FMath::Lerp(HeldBrake, TargetBrake, RecoveryBlend);
            return HeldBrake;
        }

        HeldBrake = TargetBrake;
        return TargetBrake;
    };

    Out.LeftBrake = ProcessHand(
        bLeftTracked, InOutState.bLeftTracked, InOutState.bLeftTrackingLost,
        InOutState.LeftLostDurationS, InOutState.LeftRecoveryBlend,
        RawTarget.LeftBrake, InOutState.HeldLeftBrake);

    Out.RightBrake = ProcessHand(
        bRightTracked, InOutState.bRightTracked, InOutState.bRightTrackingLost,
        InOutState.RightLostDurationS, InOutState.RightRecoveryBlend,
        RawTarget.RightBrake, InOutState.HeldRightBrake);

    // If BOTH controllers lose tracking, also gently neutralize weight shift, speed bar, and launch inputs
    if (InOutState.bLeftTrackingLost && InOutState.bRightTrackingLost)
    {
        const float BothLostS = FMath::Min(InOutState.LeftLostDurationS, InOutState.RightLostDurationS);
        if (BothLostS > TrackingLossGraceS)
        {
            InOutState.HeldWeightShift = FMath::FInterpConstantTo(
                InOutState.HeldWeightShift, 0.0f, Dt, TrackingLossNeutralizeRate);
            InOutState.HeldSpeedBar = FMath::FInterpConstantTo(
                InOutState.HeldSpeedBar, 0.0f, Dt, TrackingLossNeutralizeRate);
        }
        Out.WeightShift = InOutState.HeldWeightShift;
        Out.SpeedBar = InOutState.HeldSpeedBar;
        Out.LaunchThrottle = 0.0f;
        Out.InflationPull = 0.0f;
    }
    else
    {
        InOutState.HeldWeightShift = RawTarget.WeightShift;
        InOutState.HeldSpeedBar = RawTarget.SpeedBar;
    }

    if (InOutState.bLeftTrackingLost && InOutState.bRightTrackingLost)
    {
        InOutState.HudWarningText = WsTr(TEXT("SUIVI PERDU (G+D) - COMMANDES GARDEES"), TEXT("TRACKING LOST (L+R) - SAFE HOLD"));
    }
    else if (InOutState.bLeftTrackingLost)
    {
        InOutState.HudWarningText = WsTr(TEXT("SUIVI PERDU (G) - COMMANDES GARDEES"), TEXT("TRACKING LOST (L) - SAFE HOLD"));
    }
    else if (InOutState.bRightTrackingLost)
    {
        InOutState.HudWarningText = WsTr(TEXT("SUIVI PERDU (D) - COMMANDES GARDEES"), TEXT("TRACKING LOST (R) - SAFE HOLD"));
    }
    else
    {
        InOutState.HudWarningText.Reset();
    }

    return Out;
}

FWindSimBrakeHaptics FWindSimVrControls::ComputeBrakeHaptics(
    float AppliedLeftBrake,
    float AppliedRightBrake,
    float AirspeedMs,
    bool bLeftTracked,
    bool bRightTracked)
{
    FWindSimBrakeHaptics Out;
    ComputeSingleHandHaptic(AppliedLeftBrake, AirspeedMs, bLeftTracked, Out.LeftFrequency, Out.LeftAmplitude);
    ComputeSingleHandHaptic(AppliedRightBrake, AirspeedMs, bRightTracked, Out.RightFrequency, Out.RightAmplitude);
    return Out;
}

float FWindSimVrControls::ComputeDynamicVignette(
    const FWindSimComfortSettings& Comfort,
    float AngularSpeedDegPerSec,
    float VerticalAccelMs2,
    bool bHmdActive)
{
    if (!Comfort.bDynamicVignetteEnabled || Comfort.TunnelMode == EWindSimComfortTunnelMode::Off)
    {
        return 0.0f;
    }

    float ModeScale = 0.80f;
    switch (Comfort.TunnelMode)
    {
        case EWindSimComfortTunnelMode::Light:  ModeScale = 0.55f; break;
        case EWindSimComfortTunnelMode::Medium: ModeScale = 0.82f; break;
        case EWindSimComfortTunnelMode::Strong: ModeScale = 1.00f; break;
        default:                                return 0.0f;
    }

    // Ramps smoothly with turn rate (>8 deg/s) and vertical jerk (>1.2 m/s^2) to suppress peripheral vection.
    const float AngNorm = FMath::Clamp((FMath::Abs(AngularSpeedDegPerSec) - 8.0f) / 52.0f, 0.0f, 1.0f);
    const float AccelNorm = FMath::Clamp((FMath::Abs(VerticalAccelMs2) - 1.2f) / 5.5f, 0.0f, 1.0f);
    const float MotionFactor = FMath::Max(AngNorm, AccelNorm);
    const float BaseMin = bHmdActive ? (0.08f * ModeScale) : 0.0f;
    const float TargetMax = Comfort.MaxVignetteIntensity * ModeScale;

    return FMath::Clamp(
        FMath::Lerp(BaseMin, TargetMax, MotionFactor),
        0.0f,
        Comfort.MaxVignetteIntensity);
}

FString FWindSimVrControls::GetComfortTunnelLabel(EWindSimComfortTunnelMode Mode)
{
    switch (Mode)
    {
        case EWindSimComfortTunnelMode::Off:    return TEXT("Off");
        case EWindSimComfortTunnelMode::Light:  return TEXT("Light");
        case EWindSimComfortTunnelMode::Medium: return TEXT("Medium");
        case EWindSimComfortTunnelMode::Strong: return TEXT("Strong");
        default:                                return TEXT("Medium");
    }
}

EWindSimComfortTunnelMode FWindSimVrControls::NextComfortTunnelMode(EWindSimComfortTunnelMode Current)
{
    switch (Current)
    {
        case EWindSimComfortTunnelMode::Off:    return EWindSimComfortTunnelMode::Light;
        case EWindSimComfortTunnelMode::Light:  return EWindSimComfortTunnelMode::Medium;
        case EWindSimComfortTunnelMode::Medium: return EWindSimComfortTunnelMode::Strong;
        case EWindSimComfortTunnelMode::Strong: return EWindSimComfortTunnelMode::Off;
        default:                                return EWindSimComfortTunnelMode::Medium;
    }
}

FRotator FWindSimVrControls::ComputeStabilizedHorizonOffset(
    const FRotator& PawnWorldRotation,
    const FWindSimComfortSettings& Comfort)
{
    if (!Comfort.bStabilizedHorizonEnabled)
    {
        return FRotator::ZeroRotator;
    }

    const float Factor = FMath::Clamp(Comfort.HorizonStabilizeFactor, 0.0f, 1.0f);
    if (Factor >= 1.0f)
    {
        // Relative rotation must undo the composed bank and pitch in reverse order.
        const FQuat Level = FRotator(0, PawnWorldRotation.Yaw, 0).Quaternion();
        return (PawnWorldRotation.Quaternion().Inverse() * Level).Rotator();
    }
    // Counter-rotate pitch and roll on CameraGimbal while preserving heading yaw
    const float CounterPitch = FMath::Clamp(-PawnWorldRotation.Pitch * Factor, -35.0f, 35.0f);
    const float CounterRoll = FMath::Clamp(-PawnWorldRotation.Roll * Factor, -45.0f, 45.0f);
    return FRotator(CounterPitch, 0.0f, CounterRoll);
}

FString FWindSimVrControls::GetQualityProfileName(EWindSimQualityProfile Profile)
{
    switch (Profile)
    {
        case EWindSimQualityProfile::VrComfort72Hz: return TEXT("VR comfort (72 Hz)");
        case EWindSimQualityProfile::VrQuality90Hz: return TEXT("VR quality (90 Hz)");
        case EWindSimQualityProfile::FlatScreen:    return TEXT("Flat screen");
        default:                                    return TEXT("Unknown");
    }
}

FString FWindSimVrControls::GetQualityProfileShortLabel(EWindSimQualityProfile Profile)
{
    switch (Profile)
    {
        case EWindSimQualityProfile::VrComfort72Hz: return TEXT("VR 72Hz");
        case EWindSimQualityProfile::VrQuality90Hz: return TEXT("VR 90Hz");
        case EWindSimQualityProfile::FlatScreen:    return TEXT("FLAT");
        default:                                    return TEXT("UNK");
    }
}

int32 FWindSimVrControls::GetQualityProfileTargetHz(EWindSimQualityProfile Profile)
{
    switch (Profile)
    {
        case EWindSimQualityProfile::VrComfort72Hz: return 72;
        case EWindSimQualityProfile::VrQuality90Hz: return 90;
        case EWindSimQualityProfile::FlatScreen:    return 0;
        default:                                    return 0;
    }
}

EWindSimQualityProfile FWindSimVrControls::NextQualityProfile(EWindSimQualityProfile Current)
{
    switch (Current)
    {
        case EWindSimQualityProfile::VrComfort72Hz: return EWindSimQualityProfile::VrQuality90Hz;
        case EWindSimQualityProfile::VrQuality90Hz: return EWindSimQualityProfile::FlatScreen;
        case EWindSimQualityProfile::FlatScreen:    return EWindSimQualityProfile::VrComfort72Hz;
        default:                                    return EWindSimQualityProfile::VrComfort72Hz;
    }
}

bool FWindSimVrControls::ParseQualityProfileFromCommandLine(EWindSimQualityProfile& OutProfile)
{
    FString ProfileArg;
    if (!FParse::Value(FCommandLine::Get(), TEXT("WindSimProfile="), ProfileArg))
    {
        return false;
    }

    ProfileArg = ProfileArg.TrimStartAndEnd();
    if (ProfileArg.Equals(TEXT("VrComfort72Hz"), ESearchCase::IgnoreCase) ||
        ProfileArg.Equals(TEXT("vr-comfort"), ESearchCase::IgnoreCase) ||
        ProfileArg.Equals(TEXT("72"), ESearchCase::IgnoreCase))
    {
        OutProfile = EWindSimQualityProfile::VrComfort72Hz;
        return true;
    }
    if (ProfileArg.Equals(TEXT("VrQuality90Hz"), ESearchCase::IgnoreCase) ||
        ProfileArg.Equals(TEXT("vr-quality"), ESearchCase::IgnoreCase) ||
        ProfileArg.Equals(TEXT("90"), ESearchCase::IgnoreCase))
    {
        OutProfile = EWindSimQualityProfile::VrQuality90Hz;
        return true;
    }
    if (ProfileArg.Equals(TEXT("FlatScreen"), ESearchCase::IgnoreCase) ||
        ProfileArg.Equals(TEXT("flat"), ESearchCase::IgnoreCase) ||
        ProfileArg.Equals(TEXT("desktop"), ESearchCase::IgnoreCase))
    {
        OutProfile = EWindSimQualityProfile::FlatScreen;
        return true;
    }

    return false;
}

void FWindSimVrControls::ApplyQualityProfile(
    EWindSimQualityProfile Profile,
    FWindSimComfortSettings& InOutComfort,
    bool bApplyConsoleVars)
{
    InOutComfort.bStabilizedHorizonEnabled = Profile != EWindSimQualityProfile::FlatScreen;
    InOutComfort.HorizonStabilizeFactor = 1.0f;
    switch (Profile)
    {
        case EWindSimQualityProfile::VrComfort72Hz:
            InOutComfort.bDynamicVignetteEnabled = true;
            InOutComfort.TunnelMode = EWindSimComfortTunnelMode::Medium;
            break;
        case EWindSimQualityProfile::VrQuality90Hz:
            InOutComfort.bDynamicVignetteEnabled = true;
            InOutComfort.TunnelMode = EWindSimComfortTunnelMode::Light;
            break;
        case EWindSimQualityProfile::FlatScreen:
            InOutComfort.bDynamicVignetteEnabled = false;
            InOutComfort.TunnelMode = EWindSimComfortTunnelMode::Off;
            break;
    }

    if (!bApplyConsoleVars)
    {
        return;
    }

    // Always enforce AGENTS.md §6 / design §3.1 VR rendering constraints
    SetConsoleIntIfPresent(TEXT("r.DynamicGlobalIlluminationMethod"), 0);
    SetConsoleIntIfPresent(TEXT("r.ReflectionMethod"), 0);
    SetConsoleIntIfPresent(TEXT("r.RayTracing"), 0);
    SetConsoleIntIfPresent(TEXT("vr.InstancedStereo"), 0);

    switch (Profile)
    {
        case EWindSimQualityProfile::VrComfort72Hz:
            // Full native resolution: undersampling blurred the terrain and made it shimmer.
            SetConsoleFloatIfPresent(TEXT("r.ScreenPercentage"), 100.0f);
            SetConsoleFloatIfPresent(TEXT("vr.PixelDensity"), 1.0f);
            SetConsoleIntIfPresent(TEXT("sg.ShadowQuality"), 2);
            SetConsoleIntIfPresent(TEXT("sg.FoliageQuality"), 2);
            SetConsoleIntIfPresent(TEXT("sg.PostProcessQuality"), 2);
            // Never software-cap t.MaxFPS in OpenXR: the VR compositor paces frames;
            // adding a UE FPS cap causes frame-pacing jitter and ASW wobble (nausea).
            SetConsoleFloatIfPresent(TEXT("t.MaxFPS"), 0.0f);
            break;

        case EWindSimQualityProfile::VrQuality90Hz:
            SetConsoleFloatIfPresent(TEXT("r.ScreenPercentage"), 100.0f);
            SetConsoleFloatIfPresent(TEXT("vr.PixelDensity"), 1.0f);
            SetConsoleIntIfPresent(TEXT("sg.ShadowQuality"), 2);
            SetConsoleIntIfPresent(TEXT("sg.FoliageQuality"), 2);
            SetConsoleIntIfPresent(TEXT("sg.PostProcessQuality"), 2);
            SetConsoleFloatIfPresent(TEXT("t.MaxFPS"), 0.0f);
            break;

        case EWindSimQualityProfile::FlatScreen:
            SetConsoleFloatIfPresent(TEXT("r.ScreenPercentage"), 100.0f);
            SetConsoleIntIfPresent(TEXT("sg.ShadowQuality"), 3);
            SetConsoleIntIfPresent(TEXT("sg.FoliageQuality"), 3);
            SetConsoleIntIfPresent(TEXT("sg.PostProcessQuality"), 2);
            SetConsoleFloatIfPresent(TEXT("t.MaxFPS"), 0.0f);
            break;
    }

    UE_LOG(LogWindSimUE, Log, TEXT("Applied quality profile: %s (targetHz=%d, vignette=%s)"),
           *GetQualityProfileName(Profile),
           GetQualityProfileTargetHz(Profile),
           InOutComfort.bDynamicVignetteEnabled ? TEXT("ON") : TEXT("OFF"));
}

const TArray<FKey>& FWindSimOpenXrInput::LeftTriggerAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_Trigger_Axis,
        EKeys::ValveIndex_Left_Trigger_Axis,
        EKeys::Vive_Left_Trigger_Axis,
        EKeys::MixedReality_Left_Trigger_Axis,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::RightTriggerAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Right_Trigger_Axis,
        EKeys::ValveIndex_Right_Trigger_Axis,
        EKeys::Vive_Right_Trigger_Axis,
        EKeys::MixedReality_Right_Trigger_Axis,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::LeftGripAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_Grip_Axis,
        EKeys::ValveIndex_Left_Grip_Axis,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::RightGripAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Right_Grip_Axis,
        EKeys::ValveIndex_Right_Grip_Axis,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::LeftGripButtons()
{
    static const TArray<FKey> Keys = {
        EKeys::Vive_Left_Grip_Click,
        EKeys::MixedReality_Left_Grip_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::RightGripButtons()
{
    static const TArray<FKey> Keys = {
        EKeys::Vive_Right_Grip_Click,
        EKeys::MixedReality_Right_Grip_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::LeftStickXAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_Thumbstick_X,
        EKeys::ValveIndex_Left_Thumbstick_X,
        EKeys::MixedReality_Left_Thumbstick_X,
        EKeys::Vive_Left_Trackpad_X,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::LeftStickYAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_Thumbstick_Y,
        EKeys::ValveIndex_Left_Thumbstick_Y,
        EKeys::MixedReality_Left_Thumbstick_Y,
        EKeys::Vive_Left_Trackpad_Y,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::RightStickXAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Right_Thumbstick_X,
        EKeys::ValveIndex_Right_Thumbstick_X,
        EKeys::MixedReality_Right_Thumbstick_X,
        EKeys::Vive_Right_Trackpad_X,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::RightStickYAxes()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Right_Thumbstick_Y,
        EKeys::ValveIndex_Right_Thumbstick_Y,
        EKeys::MixedReality_Right_Thumbstick_Y,
        EKeys::Vive_Right_Trackpad_Y,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::BigEarsButtons()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Right_A_Click,
        EKeys::ValveIndex_Right_A_Click,
        EKeys::MixedReality_Right_Trackpad_Click,
        EKeys::Vive_Right_Trackpad_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::MenuActivateKeys()
{
    return BigEarsButtons();
}

const TArray<FKey>& FWindSimOpenXrInput::RightBackOrMenuKeys()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Right_B_Click,
        EKeys::ValveIndex_Right_B_Click,
        EKeys::MixedReality_Right_Menu_Click,
        EKeys::Vive_Right_Menu_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::ToggleOverlayKeys()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_X_Click,
        EKeys::ValveIndex_Left_A_Click,
        EKeys::MixedReality_Left_Trackpad_Click,
        EKeys::Vive_Left_Trackpad_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::RecenterKeys()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_Y_Click,
        EKeys::ValveIndex_Left_B_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::VarioZoomKeys()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_Thumbstick_Click,
        EKeys::ValveIndex_Left_Thumbstick_Click,
        EKeys::MixedReality_Left_Thumbstick_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::CameraViewKeys()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Right_Thumbstick_Click,
        EKeys::ValveIndex_Right_Thumbstick_Click,
        EKeys::MixedReality_Right_Thumbstick_Click,
    };
    return Keys;
}

const TArray<FKey>& FWindSimOpenXrInput::FlightMenuKeys()
{
    static const TArray<FKey> Keys = {
        EKeys::OculusTouch_Left_Menu_Click,
        EKeys::MixedReality_Left_Menu_Click,
        EKeys::Vive_Left_Menu_Click,
    };
    return Keys;
}
