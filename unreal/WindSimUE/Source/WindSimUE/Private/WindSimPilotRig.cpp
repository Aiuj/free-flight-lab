#include "WindSimPilotRig.h"

#include "Components/PoseableMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "ReferenceSkeleton.h"

namespace
{
    /** Offset from the eyes to the base of the skull, where UE humanoids place the head bone. */
    const FVector EyeToHeadBone(-9.0f, 0.0f, -8.0f);
    /** Distance from the wrist joint to the centre of a closed fist. */
    constexpr float WristToGripCm = 8.0f;
    /** Joint hidden by collapsing it. Exactly zero would make the skinning matrix singular. */
    constexpr float HiddenBoneScale = 0.001f;

    /**
     * Pose under construction. UPoseableMeshComponent copies every bone on each access, which adds
     * up for a character with hundreds of bones, so the work happens here and is written back once.
     */
    struct FPoseBuffer
    {
        const FReferenceSkeleton& Skeleton;
        TArray<FTransform> Local;

        explicit FPoseBuffer(const FReferenceSkeleton& InSkeleton)
            : Skeleton(InSkeleton), Local(InSkeleton.GetRefBonePose())
        {
        }

        FTransform ComponentSpace(int32 Bone) const
        {
            FTransform Xf = Local[Bone];
            for (int32 P = Skeleton.GetParentIndex(Bone); P != INDEX_NONE; P = Skeleton.GetParentIndex(P))
            {
                Xf *= Local[P];
            }
            return Xf;
        }
    };

    bool HasBone(const FPoseBuffer& Mesh, const FString& Bone)
    {
        return Mesh.Skeleton.FindBoneIndex(FName(*Bone)) != INDEX_NONE;
    }

    FVector BonePos(const FPoseBuffer& Mesh, const FString& Bone)
    {
        return Mesh.ComponentSpace(Mesh.Skeleton.FindBoneIndex(FName(*Bone))).GetLocation();
    }

    /** Rotates a bone about its own joint. Children keep their local pose, so they follow. */
    void RotateBone(FPoseBuffer& Mesh, const FString& Bone, const FQuat& Delta)
    {
        const int32 Index = Mesh.Skeleton.FindBoneIndex(FName(*Bone));
        const int32 Parent = Mesh.Skeleton.GetParentIndex(Index);
        const FQuat ParentRot = Parent != INDEX_NONE ? Mesh.ComponentSpace(Parent).GetRotation() : FQuat::Identity;
        const FQuat Rot = Delta * ParentRot * Mesh.Local[Index].GetRotation();
        Mesh.Local[Index].SetRotation((ParentRot.Inverse() * Rot).GetNormalized());
    }

    void CollapseBone(FPoseBuffer& Mesh, const FString& Bone)
    {
        Mesh.Local[Mesh.Skeleton.FindBoneIndex(FName(*Bone))].SetScale3D(FVector(HiddenBoneScale));
    }

    /** Swings a bone so that its child joint lies in the direction of Target. */
    void AimBone(FPoseBuffer& Mesh, const FString& Bone, const FString& Child, const FVector& Target)
    {
        const FVector Joint = BonePos(Mesh, Bone);
        const FVector From = (BonePos(Mesh, Child) - Joint).GetSafeNormal();
        const FVector To = (Target - Joint).GetSafeNormal();
        if (!From.IsNearlyZero() && !To.IsNearlyZero())
        {
            RotateBone(Mesh, Bone, FQuat::FindBetweenNormals(From, To));
        }
    }

    void PoseArm(FPoseBuffer& Mesh, const FString& Side, const FVector& Grip, const FVector& Outward,
                 const FVector& Back)
    {
        const FString Upper = TEXT("upperarm") + Side;
        const FString Lower = TEXT("lowerarm") + Side;
        const FString Hand = TEXT("hand") + Side;
        const FVector Shoulder = BonePos(Mesh, Upper);
        const float UpperLen = FVector::Dist(Shoulder, BonePos(Mesh, Lower));
        const float LowerLen = FVector::Dist(BonePos(Mesh, Lower), BonePos(Mesh, Hand));
        const FVector Pole = Outward * 30.0f + Back * 10.0f - FVector::UpVector * 24.0f;

        // The target is the fist, the chain ends at the wrist. Two passes settle the difference.
        FVector Wrist = Grip;
        FVector Elbow = Shoulder;
        for (int32 Pass = 0; Pass < 2; ++Pass)
        {
            Elbow = WindSimPilotRig::SolveTwoBoneIK(Shoulder, Wrist, UpperLen, LowerLen, Pole);
            Wrist = Grip - (Grip - Elbow).GetSafeNormal() * WristToGripCm;
        }
        Elbow = WindSimPilotRig::SolveTwoBoneIK(Shoulder, Wrist, UpperLen, LowerLen, Pole);
        AimBone(Mesh, Upper, Lower, Elbow);
        AimBone(Mesh, Lower, Hand, Wrist);

        const FString Index = TEXT("index_01") + Side;
        const FString Pinky = TEXT("pinky_01") + Side;
        const FString Middle = TEXT("middle_01") + Side;
        if (!HasBone(Mesh, Index) || !HasBone(Mesh, Pinky) || !HasBone(Mesh, Middle))
        {
            return;
        }
        AimBone(Mesh, Hand, Middle, Grip);

        // Turn the knuckles level with the little finger outward, as when holding a brake toggle.
        // The forearm takes half of the turn so that the wrist does not pinch.
        const FVector Axis = (Grip - Elbow).GetSafeNormal();
        const FVector Knuckles =
            FVector::VectorPlaneProject(BonePos(Mesh, Pinky) - BonePos(Mesh, Index), Axis).GetSafeNormal();
        const FVector Wanted = FVector::VectorPlaneProject(Outward, Axis).GetSafeNormal();
        if (!Knuckles.IsNearlyZero() && !Wanted.IsNearlyZero())
        {
            const float Twist = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Knuckles, Wanted), Axis),
                                             FVector::DotProduct(Knuckles, Wanted));
            const FQuat Half(Axis, Twist * 0.5f);
            RotateBone(Mesh, Lower, Half);
            RotateBone(Mesh, Hand, Half);
        }

        // Relaxed fingers already bend slightly toward the palm. That bend gives the curl axis.
        for (const TCHAR* Finger : {TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")})
        {
            const FString J1 = FString(Finger) + TEXT("_01") + Side;
            const FString J2 = FString(Finger) + TEXT("_02") + Side;
            const FString J3 = FString(Finger) + TEXT("_03") + Side;
            if (!HasBone(Mesh, J1) || !HasBone(Mesh, J2) || !HasBone(Mesh, J3))
            {
                continue;
            }
            const FVector D1 = (BonePos(Mesh, J2) - BonePos(Mesh, J1)).GetSafeNormal();
            const FVector D2 = (BonePos(Mesh, J3) - BonePos(Mesh, J2)).GetSafeNormal();
            FVector CurlAxis = FVector::CrossProduct(D1, D2);
            if (CurlAxis.SizeSquared() < FMath::Square(0.02f))
            {
                continue;
            }
            const FQuat Curl(CurlAxis.GetSafeNormal(), FMath::DegreesToRadians(52.0f));
            RotateBone(Mesh, J1, Curl);
            RotateBone(Mesh, J2, Curl);
            RotateBone(Mesh, J3, Curl);
        }
    }

    void PoseLeg(FPoseBuffer& Mesh, const FString& Side, const FVector& Ankle, const FVector& Forward,
                 const FVector& Outward)
    {
        const FString Thigh = TEXT("thigh") + Side;
        const FString Calf = TEXT("calf") + Side;
        const FString Foot = TEXT("foot") + Side;
        const FVector Hip = BonePos(Mesh, Thigh);
        const float ThighLen = FVector::Dist(Hip, BonePos(Mesh, Calf));
        const float CalfLen = FVector::Dist(BonePos(Mesh, Calf), BonePos(Mesh, Foot));
        const FVector Pole = Forward * 34.0f + Outward * 8.0f + FVector::UpVector * 18.0f;
        AimBone(Mesh, Thigh, Calf, WindSimPilotRig::SolveTwoBoneIK(Hip, Ankle, ThighLen, CalfLen, Pole));
        AimBone(Mesh, Calf, Foot, Ankle);
    }
}

FVector WindSimPilotRig::SolveTwoBoneIK(const FVector& Root, const FVector& Target, float Len1, float Len2,
                                        const FVector& PoleHint)
{
    const FVector ToTarget = Target - Root;
    const float RawDist = ToTarget.Size();
    if (RawDist < 1e-3f)
    {
        return Root + PoleHint.GetSafeNormal() * Len1;
    }

    const float MaxReach = (Len1 + Len2) * 0.992f;
    const float MinReach = FMath::Max(2.0f, FMath::Abs(Len1 - Len2) + 1.0f);
    const float Dist = FMath::Clamp(RawDist, MinReach, MaxReach);
    const FVector Dir = ToTarget / RawDist;

    // Law of cosines for angle at Root
    const float CosAngle =
        FMath::Clamp((Len1 * Len1 + Dist * Dist - Len2 * Len2) / (2.0f * Len1 * Dist), -1.0f, 1.0f);
    const float SinAngle = FMath::Sqrt(FMath::Max(0.0f, 1.0f - CosAngle * CosAngle));

    FVector BendDir = PoleHint - Dir * FVector::DotProduct(PoleHint, Dir);
    if (!BendDir.Normalize())
    {
        BendDir = FVector::CrossProduct(Dir, FVector::UpVector).GetSafeNormal();
        if (BendDir.IsNearlyZero())
        {
            BendDir = FVector::RightVector;
        }
    }
    return Root + Dir * (Len1 * CosAngle) + BendDir * (Len1 * SinAngle);
}

bool WindSimPilotRig::IsSupported(const USkinnedAsset& Asset)
{
    for (const TCHAR* Bone : {TEXT("head"), TEXT("neck_01"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"),
                              TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("thigh_l"), TEXT("calf_l"),
                              TEXT("foot_l"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r")})
    {
        if (Asset.GetRefSkeleton().FindBoneIndex(FName(Bone)) == INDEX_NONE)
        {
            return false;
        }
    }
    return true;
}

void WindSimPilotRig::ApplyPose(UPoseableMeshComponent& Component, const FWindSimPilotPose& Pose)
{
    const USkinnedAsset* Asset = Component.GetSkinnedAsset();
    if (Asset == nullptr || !IsSupported(*Asset))
    {
        return;
    }

    // Start from the reference pose every time, so that no error builds up.
    FPoseBuffer Mesh(Asset->GetRefSkeleton());

    // UE humanoids face +Y in their own space. The harness frame has +X forward and +Y right.
    // In first-person, pull the torso slightly back and down so the collar stays behind the camera near-clip plane
    // when looking straight down toward the cockpit and legs.
    const FQuat Facing(FVector::UpVector, -HALF_PI);
    const FVector FirstPersonOffset = Pose.bHideHead ? FVector(-3.5f, 0.0f, -2.0f) : FVector::ZeroVector;
    const FVector HeadTarget = EyeToHeadBone + FirstPersonOffset + FVector(0.0f, Pose.LateralShiftCm, 0.0f);
    const FTransform MeshToHarness(Facing, HeadTarget - Facing.RotateVector(BonePos(Mesh, TEXT("head"))));
    Component.SetRelativeTransform(MeshToHarness);

    auto ToMesh = [&MeshToHarness](const FVector& P) { return MeshToHarness.InverseTransformPosition(P); };
    const FVector Forward = Facing.UnrotateVector(FVector::ForwardVector);
    const FVector Right = Facing.UnrotateVector(FVector::RightVector);

    PoseLeg(Mesh, TEXT("_l"), ToMesh(Pose.LeftAnkle), Forward, -Right);
    PoseLeg(Mesh, TEXT("_r"), ToMesh(Pose.RightAnkle), Forward, Right);
    PoseArm(Mesh, TEXT("_l"), ToMesh(Pose.LeftHand), -Right, -Forward);
    PoseArm(Mesh, TEXT("_r"), ToMesh(Pose.RightHand), Right, -Forward);

    if (Pose.bHideHead)
    {
        CollapseBone(Mesh, TEXT("neck_01"));
    }
    if (Pose.bHideShins)
    {
        CollapseBone(Mesh, TEXT("calf_l"));
        CollapseBone(Mesh, TEXT("calf_r"));
    }
    if (Pose.bHideFeet)
    {
        CollapseBone(Mesh, TEXT("foot_l"));
        CollapseBone(Mesh, TEXT("foot_r"));
    }
    Component.BoneSpaceTransforms = MoveTemp(Mesh.Local);
    Component.MarkRefreshTransformDirty();
}
