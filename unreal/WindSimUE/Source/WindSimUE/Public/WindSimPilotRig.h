#pragma once

#include "CoreMinimal.h"

class UPoseableMeshComponent;
class USkinnedAsset;

/** Body targets for a skeletal pilot, in cm in the harness frame (origin at the pilot's eyes). */
struct FWindSimPilotPose
{
    FVector LeftHand = FVector::ZeroVector;
    FVector RightHand = FVector::ZeroVector;
    FVector LeftAnkle = FVector::ZeroVector;
    FVector RightAnkle = FVector::ZeroVector;
    float LateralShiftCm = 0.0f;
    /** First person: the camera sits inside the head, so collapse it. */
    bool bHideHead = false;
    /** Pod harness in flight: the pod covers the lower legs. */
    bool bHideShins = false;
    /** The harness draws boots over the ankles instead of the mesh's own feet. */
    bool bHideFeet = false;
};

namespace WindSimPilotRig
{
    /** Two-bone inverse kinematics: middle joint position for the given lengths and bend direction. */
    WINDSIMUE_API FVector SolveTwoBoneIK(const FVector& Root, const FVector& Target, float Len1, float Len2,
                                         const FVector& PoleHint);

    /** True when the mesh has the UE4/UE5/MetaHuman humanoid bone names that ApplyPose needs. */
    WINDSIMUE_API bool IsSupported(const USkinnedAsset& Asset);

    /**
     * Seats a humanoid mesh in the harness: head at the eyes, feet on their targets, hands closed on
     * the brake toggles. Visual only. The component must be a direct child of the harness frame.
     */
    WINDSIMUE_API void ApplyPose(UPoseableMeshComponent& Component, const FWindSimPilotPose& Pose);
}
