#include "WindSimHarnessComponent.h"

#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Misc/PackageName.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCanopyComponent.h"
#include "WindSimGearMesh.h"
#include "WindSimPilotRig.h"
#include "WindSimUE.h"

namespace
{
    using WindSimPilotRig::SolveTwoBoneIK;

    struct FHarnessMeshBuf
    {
        TArray<FVector> V;
        TArray<int32> T;
        TArray<FVector> N;
        TArray<FVector2D> UV;
        TArray<FColor> C;

        void AddQuad(const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3, const FColor& Col)
        {
            const int32 Base = V.Num();
            FVector Norm = FVector::CrossProduct(P2 - P0, P1 - P0).GetSafeNormal();
            if (Norm.IsNearlyZero())
            {
                Norm = FVector::UpVector;
            }
            V.Add(P0); V.Add(P1); V.Add(P2); V.Add(P3);
            for (int32 i = 0; i < 4; ++i)
            {
                N.Add(Norm);
                UV.Add(FVector2D::ZeroVector);
                C.Add(Col);
            }
            T.Add(Base + 0); T.Add(Base + 1); T.Add(Base + 2);
            T.Add(Base + 0); T.Add(Base + 2); T.Add(Base + 3);
        }

        void AddTexturedQuad(const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3,
                             const FVector2D& UV0, const FVector2D& UV1, const FVector2D& UV2, const FVector2D& UV3,
                             const FVector& ExplicitNormal, const FColor& Col = FColor::White)
        {
            const int32 Base = V.Num();
            V.Add(P0); V.Add(P1); V.Add(P2); V.Add(P3);
            N.Add(ExplicitNormal); N.Add(ExplicitNormal); N.Add(ExplicitNormal); N.Add(ExplicitNormal);
            UV.Add(UV0); UV.Add(UV1); UV.Add(UV2); UV.Add(UV3);
            C.Add(Col); C.Add(Col); C.Add(Col); C.Add(Col);
            // Front-facing toward ExplicitNormal in UE left-handed ProceduralMeshComponent
            T.Add(Base + 0); T.Add(Base + 2); T.Add(Base + 1);
            T.Add(Base + 0); T.Add(Base + 3); T.Add(Base + 2);
        }

        void AddOrientedBox(const FVector& Center, const FVector& HalfExt, const FRotator& Rot, const FColor& Col)
        {
            const FQuat Q = Rot.Quaternion();
            const FVector Local[8] = {
                FVector(-HalfExt.X, -HalfExt.Y, -HalfExt.Z),
                FVector(+HalfExt.X, -HalfExt.Y, -HalfExt.Z),
                FVector(+HalfExt.X, +HalfExt.Y, -HalfExt.Z),
                FVector(-HalfExt.X, +HalfExt.Y, -HalfExt.Z),
                FVector(-HalfExt.X, -HalfExt.Y, +HalfExt.Z),
                FVector(+HalfExt.X, -HalfExt.Y, +HalfExt.Z),
                FVector(+HalfExt.X, +HalfExt.Y, +HalfExt.Z),
                FVector(-HalfExt.X, +HalfExt.Y, +HalfExt.Z)
            };
            FVector W[8];
            for (int32 i = 0; i < 8; ++i)
            {
                W[i] = Center + Q.RotateVector(Local[i]);
            }
            AddQuad(W[0], W[3], W[2], W[1], Col); // bottom
            AddQuad(W[4], W[5], W[6], W[7], Col); // top
            AddQuad(W[1], W[2], W[6], W[5], Col); // front (+X)
            AddQuad(W[3], W[0], W[4], W[7], Col); // back (-X)
            AddQuad(W[0], W[1], W[5], W[4], Col); // left (-Y)
            AddQuad(W[2], W[3], W[7], W[6], Col); // right (+Y)
        }

        void AddTube(const FVector& A, const FVector& B, float RadiusA, float RadiusB,
                     int32 Sides, const FColor& ColA, const FColor& ColB, bool bCapEnds = false)
        {
            const FVector Dir = (B - A).GetSafeNormal();
            if (Dir.IsNearlyZero())
            {
                return;
            }
            const FVector Ref = (FMath::Abs(Dir.Z) < 0.92f) ? FVector::UpVector : FVector::ForwardVector;
            const FVector Right = FVector::CrossProduct(Dir, Ref).GetSafeNormal();
            const FVector Up = FVector::CrossProduct(Right, Dir).GetSafeNormal();

            const int32 Base = V.Num();
            for (int32 s = 0; s < Sides; ++s)
            {
                const float Ang = (2.0f * PI * static_cast<float>(s)) / static_cast<float>(Sides);
                const FVector Normal = Right * FMath::Cos(Ang) + Up * FMath::Sin(Ang);
                V.Add(A + Normal * RadiusA);
                N.Add(Normal);
                UV.Add(FVector2D::ZeroVector);
                C.Add(ColA);

                V.Add(B + Normal * RadiusB);
                N.Add(Normal);
                UV.Add(FVector2D::ZeroVector);
                C.Add(ColB);
            }

            for (int32 s = 0; s < Sides; ++s)
            {
                const int32 Next = (s + 1) % Sides;
                const int32 A0 = Base + s * 2;
                const int32 B0 = A0 + 1;
                const int32 A1 = Base + Next * 2;
                const int32 B1 = A1 + 1;
                T.Add(A0); T.Add(A1); T.Add(B1);
                T.Add(A0); T.Add(B1); T.Add(B0);
            }

            if (bCapEnds)
            {
                const int32 CenterA = V.Num();
                V.Add(A); N.Add(-Dir); UV.Add(FVector2D::ZeroVector); C.Add(ColA);
                const int32 CenterB = V.Num();
                V.Add(B); N.Add(Dir); UV.Add(FVector2D::ZeroVector); C.Add(ColB);
                for (int32 s = 0; s < Sides; ++s)
                {
                    const int32 Next = (s + 1) % Sides;
                    T.Add(CenterA); T.Add(Base + Next * 2); T.Add(Base + s * 2);
                    T.Add(CenterB); T.Add(Base + s * 2 + 1); T.Add(Base + Next * 2 + 1);
                }
            }
        }

        /** Smooth closed surface through a grid of points: Rows rings of Cols points around Axis. */
        void AddSkin(const TArray<FVector>& Points, const TArray<FColor>& Colors, int32 Rows, int32 Cols)
        {
            const int32 Base = V.Num();
            FVector Middle = FVector::ZeroVector;
            for (const FVector& P : Points) Middle += P / Points.Num();
            const auto At = [&Points, Cols](int32 R, int32 K) { return Points[R * Cols + (K + Cols) % Cols]; };
            // One sign for the whole surface, taken where it is widest from the middle.
            double Outward = 0.0;
            for (int32 Pass = 0; Pass < 2; ++Pass)
            {
                for (int32 R = 0; R < Rows; ++R)
                {
                    for (int32 K = 0; K < Cols; ++K)
                    {
                        const FVector Normal = FVector::CrossProduct(
                            At(R, K + 1) - At(R, K - 1),
                            At(FMath::Min(R + 1, Rows - 1), K) - At(FMath::Max(R - 1, 0), K)).GetSafeNormal();
                        if (Pass == 0)
                        {
                            Outward += FVector::DotProduct(Normal, At(R, K) - Middle);
                            continue;
                        }
                        V.Add(At(R, K));
                        N.Add(Outward >= 0.0 ? Normal : -Normal);
                        UV.Add(FVector2D::ZeroVector);
                        C.Add(Colors[R * Cols + K]);
                    }
                }
            }
            for (int32 R = 0; R + 1 < Rows; ++R)
            {
                for (int32 K = 0; K < Cols; ++K)
                {
                    const int32 A0 = Base + R * Cols + K;
                    const int32 A1 = Base + R * Cols + (K + 1) % Cols;
                    const int32 B0 = A0 + Cols;
                    const int32 B1 = A1 + Cols;
                    if (Outward >= 0.0) { T.Append({A0, B1, A1, A0, B0, B1}); }
                    else { T.Append({A0, A1, B1, A0, B1, B0}); }
                }
            }
        }

        void AddStrap(const FVector& A, const FVector& B, float WidthCm, float ThickCm,
                      const FVector& WidthHint, const FColor& Col)
        {
            const FVector Dir = (B - A).GetSafeNormal();
            if (Dir.IsNearlyZero())
            {
                return;
            }
            FVector Wide = (WidthHint - Dir * FVector::DotProduct(WidthHint, Dir)).GetSafeNormal();
            if (Wide.IsNearlyZero())
            {
                Wide = FVector::CrossProduct(Dir, FVector::UpVector).GetSafeNormal();
            }
            const FVector Thin = FVector::CrossProduct(Dir, Wide).GetSafeNormal();

            const FVector W = Wide * (WidthCm * 0.5f);
            const FVector Th = Thin * (ThickCm * 0.5f);
            const FVector RA[4] = {A - W - Th, A + W - Th, A + W + Th, A - W + Th};
            const FVector RB[4] = {B - W - Th, B + W - Th, B + W + Th, B - W + Th};
            for (int32 f = 0; f < 4; ++f)
            {
                const int32 fn = (f + 1) % 4;
                AddQuad(RA[f], RA[fn], RB[fn], RB[f], Col);
            }
        }

        void AddEllipsoid(const FVector& Center, const FVector& Radii, int32 LonSegs, int32 LatSegs, const FColor& Col)
        {
            const int32 Base = V.Num();
            for (int32 lat = 0; lat <= LatSegs; ++lat)
            {
                const float VFrac = static_cast<float>(lat) / static_cast<float>(LatSegs);
                const float Phi = -0.5f * PI + VFrac * PI;
                const float CosP = FMath::Cos(Phi);
                const float SinP = FMath::Sin(Phi);

                for (int32 lon = 0; lon <= LonSegs; ++lon)
                {
                    const float Theta = (2.0f * PI * static_cast<float>(lon)) / static_cast<float>(LonSegs);
                    const FVector Unit(CosP * FMath::Cos(Theta), CosP * FMath::Sin(Theta), SinP);
                    V.Add(Center + FVector(Unit.X * Radii.X, Unit.Y * Radii.Y, Unit.Z * Radii.Z));
                    N.Add(Unit.GetSafeNormal());
                    UV.Add(FVector2D::ZeroVector);
                    C.Add(Col);
                }
            }
            const int32 Stride = LonSegs + 1;
            for (int32 lat = 0; lat < LatSegs; ++lat)
            {
                for (int32 lon = 0; lon < LonSegs; ++lon)
                {
                    const int32 I00 = Base + lat * Stride + lon;
                    const int32 I10 = I00 + 1;
                    const int32 I01 = I00 + Stride;
                    const int32 I11 = I01 + 1;
                    T.Add(I00); T.Add(I01); T.Add(I11);
                    T.Add(I00); T.Add(I11); T.Add(I10);
                }
            }
        }
    };
}

/** Harness without weight shift. Valid for one posture, pilot and equipment sheet. */
struct FWindSimHarnessShape
{
    WindSimGear::FMeshBuf Bufs[3];
    FHarnessMeshBuf Screen;
    FVector ReserveHandleCm = FVector::ZeroVector;
    FVector ScreenCenterCm = FVector::ZeroVector;
    float SeatedBlend = 0.0f;
    float SpeedBar = 0.0f;
    EWindSimPilotGender Gender = EWindSimPilotGender::Male;
    bool bValid = false;
};

UWindSimHarnessComponent::UWindSimHarnessComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UWindSimHarnessComponent::OnRegister()
{
    Super::OnRegister();

    AActor* Owner = GetOwner();
    if (Owner == nullptr)
    {
        return;
    }

    if (HarnessMesh == nullptr)
    {
        HarnessMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("WindSimHarnessMesh"));
        HarnessMesh->SetupAttachment(this);
        HarnessMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        HarnessMesh->SetCastShadow(true);
        HarnessMesh->bUseAsyncCooking = false;
        HarnessMesh->RegisterComponent();
    }

    if (VarioScreenMesh == nullptr)
    {
        VarioScreenMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("WindSimCockpitVarioScreen"));
        VarioScreenMesh->SetupAttachment(this);
        VarioScreenMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        VarioScreenMesh->SetCastShadow(false);
        VarioScreenMesh->bUseAsyncCooking = false;
        VarioScreenMesh->RegisterComponent();
    }

    if (PilotBodyMesh == nullptr)
    {
        PilotBodyMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("WindSimPilotBodyMesh"));
        PilotBodyMesh->SetupAttachment(this);
        PilotBodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        PilotBodyMesh->SetCastShadow(true);
        PilotBodyMesh->bUseAsyncCooking = false;
        PilotBodyMesh->RegisterComponent();
    }

    if (ExternalHeadMesh == nullptr)
    {
        ExternalHeadMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("WindSimExternalHeadMesh"));
        ExternalHeadMesh->SetupAttachment(this);
        ExternalHeadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ExternalHeadMesh->SetCastShadow(true);
        ExternalHeadMesh->bUseAsyncCooking = false;
        ExternalHeadMesh->SetVisibility(false);
        ExternalHeadMesh->RegisterComponent();
    }

    EnsureMaterials();
    TryLoadPhotorealisticOverrides();

    if (!bBuilt)
    {
        RebuildHarnessGeometry(1.0f, 0.0f, 0.0f);
        RebuildPilotBodyGeometry(1.0f, 0.0f, 0.0f, FVector(12.0f, -34.0f, 18.0f), FVector(12.0f, 34.0f, 18.0f), 0.0f, 0.0f, false);
        RebuildExternalHeadGeometry(0.0f);
    }
}

void UWindSimHarnessComponent::TryLoadPhotorealisticOverrides()
{
    // Mesh components can only be registered in a world. The harness build calls this again there.
    AActor* Owner = GetOwner();
    if (Owner == nullptr || GetWorld() == nullptr)
    {
        return;
    }

    auto TryLoadOptionalSkeletal = [](const TCHAR* AssetPath) -> USkeletalMesh*
    {
        const FString PkgName = FPackageName::ObjectPathToPackageName(FString(AssetPath));
        return FPackageName::DoesPackageExist(PkgName) ? LoadObject<USkeletalMesh>(nullptr, AssetPath) : nullptr;
    };
    auto TryLoadOptionalStatic = [](const TCHAR* AssetPath) -> UStaticMesh*
    {
        const FString PkgName = FPackageName::ObjectPathToPackageName(FString(AssetPath));
        return FPackageName::DoesPackageExist(PkgName) ? LoadObject<UStaticMesh>(nullptr, AssetPath) : nullptr;
    };

    // 1. Optional photorealistic SkeletalMesh pilot (MetaHuman / Fab character)
    //    Place at /Game/Assets/Pilot/SK_Pilot (or SK_Pilot_Female when Female is selected).
    const TCHAR* PilotPath = (PilotGender == EWindSimPilotGender::Female)
        ? TEXT("/Game/Assets/Pilot/SK_Pilot_Female.SK_Pilot_Female")
        : TEXT("/Game/Assets/Pilot/SK_Pilot.SK_Pilot");
    USkeletalMesh* PilotSkel = TryLoadOptionalSkeletal(PilotPath);
    if (PilotSkel == nullptr && PilotGender == EWindSimPilotGender::Female)
    {
        PilotSkel = TryLoadOptionalSkeletal(TEXT("/Game/Assets/Pilot/SK_Pilot.SK_Pilot"));
    }

    bCustomPilotNeedsGear = false;
    if (PilotSkel == nullptr)
    {
        PilotSkel = TryLoadOptionalSkeletal((PilotGender == EWindSimPilotGender::Female)
            ? TEXT("/Game/Generated/Pilot/SK_SuitPilot_Female.SK_SuitPilot_Female")
            : TEXT("/Game/Generated/Pilot/SK_SuitPilot.SK_SuitPilot"));
        bCustomPilotNeedsGear = (PilotSkel != nullptr);
    }

    if (PilotSkel != nullptr && !WindSimPilotRig::IsSupported(*PilotSkel))
    {
        UE_LOG(LogWindSimUE, Warning,
               TEXT("WindSim: %s has no UE humanoid skeleton (head, upperarm_l, thigh_l, ...). Keeping the "
                    "built-in pilot. Retarget it to the UE5 or MetaHuman skeleton."), *PilotSkel->GetPathName());
        PilotSkel = nullptr;
        bCustomPilotNeedsGear = false;
    }

    bHasCustomPilotMesh = (PilotSkel != nullptr);
    if (bHasCustomPilotMesh)
    {
        if (CustomPilotMesh == nullptr)
        {
            CustomPilotMesh = NewObject<UPoseableMeshComponent>(Owner, TEXT("WindSimCustomPilotMesh"));
            CustomPilotMesh->SetupAttachment(this);
            CustomPilotMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            CustomPilotMesh->SetCastShadow(true);
            CustomPilotMesh->RegisterComponent();
        }
        CustomPilotMesh->SetSkinnedAssetAndUpdate(PilotSkel);

        // A MetaHuman is several meshes on one skeleton. The extra parts copy the body's pose.
        static const TCHAR* const PartNames[] = {TEXT("Face"), TEXT("Outfit"), TEXT("Feet")};
        for (int32 i = 0; i < static_cast<int32>(UE_ARRAY_COUNT(PartNames)); ++i)
        {
            const FString PartName = PilotSkel->GetName() + TEXT("_") + PartNames[i];
            const FString PartPath = FString::Printf(TEXT("/Game/Assets/Pilot/%s.%s"), *PartName, *PartName);
            USkeletalMesh* Part = TryLoadOptionalSkeletal(*PartPath);
            if (CustomPilotParts.Num() <= i)
            {
                CustomPilotParts.Add(nullptr);
            }
            if (Part != nullptr && CustomPilotParts[i] == nullptr)
            {
                USkeletalMeshComponent* PartMesh = NewObject<USkeletalMeshComponent>(Owner);
                PartMesh->SetupAttachment(CustomPilotMesh);
                PartMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                PartMesh->SetCastShadow(true);
                PartMesh->RegisterComponent();
                CustomPilotParts[i] = PartMesh;
            }
            if (CustomPilotParts[i] != nullptr)
            {
                CustomPilotParts[i]->SetSkeletalMesh(Part);
                CustomPilotParts[i]->SetLeaderPoseComponent(CustomPilotMesh);
            }
        }
        ShowCustomPilot(true, bLastExternalHead);
        LastSeatedBlend = -1.0f; // pose the new mesh on the next update
        if (PilotBodyMesh != nullptr) PilotBodyMesh->SetVisibility(bCustomPilotNeedsGear);
        if (ExternalHeadMesh != nullptr) ExternalHeadMesh->SetVisibility(false);
    }
    else
    {
        ShowCustomPilot(false, false);
    }

    // 2. Optional photorealistic StaticMesh harness (Pod or Open)
    const TCHAR* HarnessPath = ActiveSpec.Style.Equals(TEXT("pod"), ESearchCase::IgnoreCase)
        ? TEXT("/Game/Assets/Equipment/SM_HarnessPod.SM_HarnessPod")
        : TEXT("/Game/Assets/Equipment/SM_HarnessOpen.SM_HarnessOpen");
    UStaticMesh* HarnessSm = TryLoadOptionalStatic(HarnessPath);
    bHasCustomHarnessMesh = (HarnessSm != nullptr);
    if (bHasCustomHarnessMesh)
    {
        if (CustomHarnessMesh == nullptr)
        {
            CustomHarnessMesh = NewObject<UStaticMeshComponent>(Owner, TEXT("WindSimCustomHarnessMesh"));
            CustomHarnessMesh->SetupAttachment(this);
            CustomHarnessMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            CustomHarnessMesh->SetCastShadow(true);
            CustomHarnessMesh->RegisterComponent();
        }
        CustomHarnessMesh->SetStaticMesh(HarnessSm);
        CustomHarnessMesh->SetVisibility(true);
        if (HarnessMesh != nullptr) HarnessMesh->SetVisibility(false);
    }
    else if (CustomHarnessMesh != nullptr)
    {
        CustomHarnessMesh->SetVisibility(false);
    }
}

void UWindSimHarnessComponent::ShowCustomPilot(bool bShow, bool bShowFace)
{
    if (CustomPilotMesh != nullptr)
    {
        CustomPilotMesh->SetVisibility(bShow);
    }
    for (int32 i = 0; i < CustomPilotParts.Num(); ++i)
    {
        if (CustomPilotParts[i] != nullptr)
        {
            const bool bIsFace = (i == 0);
            CustomPilotParts[i]->SetVisibility(bShow && (bShowFace || !bIsFace));
        }
    }
}

void UWindSimHarnessComponent::EnsureMaterials()
{
    UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/Generated/Equipment/M_HarnessFabric.M_HarnessFabric"));
    UMaterialInterface* FallbackMat = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor"));
    UMaterialInterface* ScreenMat = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/Generated/Equipment/M_VarioScreen.M_VarioScreen"));

    if (BaseMat != nullptr)
    {
        if (CorduraMatInst == nullptr)
        {
            CorduraMatInst = UMaterialInstanceDynamic::Create(BaseMat, this);
            CorduraMatInst->SetScalarParameterValue(FName(TEXT("Metallic")), 0.0f);
            CorduraMatInst->SetScalarParameterValue(FName(TEXT("Roughness")), 0.72f);
            CorduraMatInst->SetScalarParameterValue(FName(TEXT("Specular")), 0.28f);
            CorduraMatInst->SetScalarParameterValue(FName(TEXT("Weave")), 1.0f);
            CorduraMatInst->SetScalarParameterValue(FName(TEXT("Wrinkles")), 1.0f);
        }
        if (CarbonGlassMatInst == nullptr)
        {
            CarbonGlassMatInst = UMaterialInstanceDynamic::Create(BaseMat, this);
            CarbonGlassMatInst->SetScalarParameterValue(FName(TEXT("Metallic")), 0.12f);
            CarbonGlassMatInst->SetScalarParameterValue(FName(TEXT("Roughness")), 0.46f);
            CarbonGlassMatInst->SetScalarParameterValue(FName(TEXT("Specular")), 0.40f);
            CarbonGlassMatInst->SetScalarParameterValue(FName(TEXT("Weave")), 0.35f);
        }
        if (HardwareMatInst == nullptr)
        {
            HardwareMatInst = UMaterialInstanceDynamic::Create(BaseMat, this);
            HardwareMatInst->SetScalarParameterValue(FName(TEXT("Metallic")), 0.88f);
            HardwareMatInst->SetScalarParameterValue(FName(TEXT("Roughness")), 0.34f);
            HardwareMatInst->SetScalarParameterValue(FName(TEXT("Specular")), 0.70f);
        }
    }

    if (ScreenMat != nullptr && VarioScreenMatInst == nullptr)
    {
        VarioScreenMatInst = UMaterialInstanceDynamic::Create(ScreenMat, this);
        VarioScreenMatInst->SetScalarParameterValue(FName(TEXT("Brightness")), 1.30f);
        if (PendingVarioTexture != nullptr)
        {
            VarioScreenMatInst->SetTextureParameterValue(FName(TEXT("ScreenTexture")), PendingVarioTexture);
        }
    }

    UMaterialInterface* M0 = (CorduraMatInst != nullptr) ? static_cast<UMaterialInterface*>(CorduraMatInst) : FallbackMat;
    UMaterialInterface* M1 = (CarbonGlassMatInst != nullptr) ? static_cast<UMaterialInterface*>(CarbonGlassMatInst) : FallbackMat;
    UMaterialInterface* M2 = (HardwareMatInst != nullptr) ? static_cast<UMaterialInterface*>(HardwareMatInst) : FallbackMat;

    if (HarnessMesh != nullptr && M0 != nullptr)
    {
        HarnessMesh->SetMaterial(0, M0);
        HarnessMesh->SetMaterial(1, M1);
        HarnessMesh->SetMaterial(2, M2);
    }
    if (VarioScreenMesh != nullptr)
    {
        UMaterialInterface* ScreenMatFinal = (VarioScreenMatInst != nullptr)
            ? static_cast<UMaterialInterface*>(VarioScreenMatInst)
            : M1;
        if (ScreenMatFinal != nullptr)
        {
            VarioScreenMesh->SetMaterial(0, ScreenMatFinal);
        }
    }
    if (PilotBodyMesh != nullptr && M0 != nullptr)
    {
        PilotBodyMesh->SetMaterial(0, M0); // Fabric: softshell jacket, flight pants, gloves
        PilotBodyMesh->SetMaterial(1, M1); // Rubber/leather accents: boot soles, glove palms, knee pads
    }
    if (ExternalHeadMesh != nullptr && M0 != nullptr)
    {
        ExternalHeadMesh->SetMaterial(0, M0);
        ExternalHeadMesh->SetMaterial(1, M1);
    }
}

void UWindSimHarnessComponent::SetVarioScreenTexture(UTexture* InScreenTexture)
{
    PendingVarioTexture = InScreenTexture;
    EnsureMaterials();
    if (VarioScreenMatInst != nullptr && PendingVarioTexture != nullptr)
    {
        VarioScreenMatInst->SetTextureParameterValue(FName(TEXT("ScreenTexture")), PendingVarioTexture);
        if (VarioScreenMesh != nullptr)
        {
            VarioScreenMesh->SetMaterial(0, VarioScreenMatInst);
        }
    }
}

void UWindSimHarnessComponent::SetPilotGender(EWindSimPilotGender NewGender)
{
    if (PilotGender == NewGender && LastBuiltPilotGender == NewGender && bBuilt)
    {
        return;
    }
    PilotGender = NewGender;
    LastBuiltPilotGender = NewGender;
    TryLoadPhotorealisticOverrides();
    if (PilotBodyMesh != nullptr)
    {
        const float SBlend = FMath::Clamp(LastSeatedBlend < 0.0f ? 1.0f : LastSeatedBlend, 0.0f, 1.0f);
        const float SBar = FMath::Max(LastSpeedBar, 0.0f);
        const float WShift = FMath::Clamp(LastWeightShift < -2.0f ? 0.0f : LastWeightShift, -1.0f, 1.0f);
        RebuildPilotBodyGeometry(SBlend, SBar, WShift,
                                 LastLeftHand.IsNearlyZero() ? FVector(12.0f, -34.0f, 18.0f) : LastLeftHand,
                                 LastRightHand.IsNearlyZero() ? FVector(12.0f, 34.0f, 18.0f) : LastRightHand,
                                 0.0f, 0.0f, false);
        RebuildExternalHeadGeometry(WShift);
    }
}

void UWindSimHarnessComponent::ApplyHarnessSpec(const FWindSimHarnessSpec& NewSpec)
{
    ActiveSpec = NewSpec;
    bBuilt = false;
    Shape.Reset();
    EnsureMaterials();
    TryLoadPhotorealisticOverrides();
    if (HarnessMesh != nullptr)
    {
        const float SBlend = FMath::Clamp(LastSeatedBlend < 0.0f ? 1.0f : LastSeatedBlend, 0.0f, 1.0f);
        const float SBar = FMath::Max(LastSpeedBar, 0.0f);
        const float WShift = FMath::Clamp(LastWeightShift < -2.0f ? 0.0f : LastWeightShift, -1.0f, 1.0f);
        RebuildHarnessGeometry(SBlend, SBar, WShift);
        RebuildPilotBodyGeometry(SBlend, SBar, WShift,
                                 LastLeftHand.IsNearlyZero() ? FVector(12.0f, -34.0f, 18.0f) : LastLeftHand,
                                 LastRightHand.IsNearlyZero() ? FVector(12.0f, 34.0f, 18.0f) : LastRightHand,
                                 0.0f, 0.0f, false);
    }
}

void UWindSimHarnessComponent::SetHarnessVisible(bool bInVisible)
{
    SetVisibility(bInVisible, true);
    if (HarnessMesh != nullptr)
    {
        HarnessMesh->SetVisibility(bInVisible && !bHasCustomHarnessMesh);
    }
    if (CustomHarnessMesh != nullptr)
    {
        CustomHarnessMesh->SetVisibility(bInVisible && bHasCustomHarnessMesh);
    }
    if (VarioScreenMesh != nullptr)
    {
        VarioScreenMesh->SetVisibility(bInVisible);
    }
    if (PilotBodyMesh != nullptr)
    {
        PilotBodyMesh->SetVisibility(bInVisible && (!bHasCustomPilotMesh || bCustomPilotNeedsGear));
    }
    if (ExternalHeadMesh != nullptr)
    {
        ExternalHeadMesh->SetVisibility(bInVisible && bLastExternalHead && (!bHasCustomPilotMesh || bCustomPilotNeedsGear));
    }
    ShowCustomPilot(bInVisible && bHasCustomPilotMesh, bLastExternalHead);
}

FVector UWindSimHarnessComponent::ComputeAnkleTargetCm(float SideF, bool bIsPod, bool bFemale, float SeatedBlend,
                                                       float SpeedBar, float ShiftY, float SeatZ, float GroundspeedMs,
                                                       float StridePhase, bool bCrashed)
{
    if (bCrashed)
    {
        // Relaxed, slightly bent legs on the ground when the pilot has fallen onto their side.
        return (SideF < 0.0f)
            ? FVector(24.0f, ShiftY - 18.0f, SeatZ - 58.0f)
            : FVector(42.0f, ShiftY + 15.0f, SeatZ - 46.0f);
    }

    const float RunningWeight = (SeatedBlend < 0.15f)
        ? FMath::Clamp((GroundspeedMs - 0.15f) / 0.65f, 0.0f, 1.0f)
        : 0.0f;
    const float StrideAmp = RunningWeight * FMath::Clamp(GroundspeedMs * 6.5f, 8.0f, 38.0f);

    // Standing / running foot target: ankle at -157 cm so the boot sole (~7.9 cm below) rests flush on ground.
    const float Phase = StridePhase + (SideF > 0.0f ? PI : 0.0f);
    const float StrideX = FMath::Sin(Phase) * StrideAmp;
    const float StrideLiftZ = FMath::Max(0.0f, FMath::Cos(Phase)) * (StrideAmp * 0.48f);
    const FVector StandingFoot(6.0f + StrideX, ShiftY + SideF * (bFemale ? 12.2f : 13.5f), -157.0f + StrideLiftZ);

    // Open harness: seated, boots move forward onto the speed bar. Pod: legs stretched in the cocoon.
    const FVector SeatedFoot = bIsPod
        ? FVector(86.0f + SpeedBar * 6.0f, ShiftY + SideF * 9.0f, SeatZ + 11.0f)
        : FVector(54.0f + SpeedBar * 24.0f, ShiftY + SideF * (bFemale ? 13.0f : 14.5f),
                  SeatZ - 24.0f + SpeedBar * 16.0f);
    return FMath::Lerp(StandingFoot, SeatedFoot, SeatedBlend);
}

void UWindSimHarnessComponent::UpdateHarnessState(float AltitudeAglM, float SpeedBar, float WeightShift,
                                                  EWindSimFlightPhase Phase,
                                                  const FVector& LeftHandTargetPos, const FVector& RightHandTargetPos,
                                                  bool bExternalCameraActive,
                                                  float GroundspeedMs,
                                                  float SimTimeS)
{
    const bool bAirborne = (Phase == EWindSimFlightPhase::Airborne);
    const bool bCrashed = (Phase == EWindSimFlightPhase::Crashed);
    const float SeatedBlend = bAirborne ? FMath::SmoothStep(1.0f, 5.0f, AltitudeAglM) : 0.0f;
    SpeedBar = FMath::Clamp(SpeedBar, 0.0f, 1.0f);
    WeightShift = FMath::Clamp(WeightShift, -1.0f, 1.0f);

    const bool bHarnessDirty = !bBuilt ||
        FMath::Abs(SeatedBlend - LastSeatedBlend) > 0.015f ||
        FMath::Abs(SpeedBar - LastSpeedBar) > 0.015f ||
        FMath::Abs(WeightShift - LastWeightShift) > 0.02f;

    if (bHarnessDirty)
    {
        RebuildHarnessGeometry(SeatedBlend, SpeedBar, WeightShift);
    }

    // Integrate stride phase from delta time so decelerating after a long flight never aliases or runs backwards.
    const bool bRunning = !bAirborne && !bCrashed && GroundspeedMs > 0.15f;
    if (LastSimTimeS < 0.0f || SimTimeS < LastSimTimeS || bAirborne || bCrashed)
    {
        AccumulatedStridePhase = 0.0f;
    }
    else if (bRunning)
    {
        const float DtSim = FMath::Clamp(SimTimeS - LastSimTimeS, 0.0f, 0.2f);
        const float StrideFreq = FMath::Clamp(GroundspeedMs * 2.1f, 3.2f, 11.0f);
        AccumulatedStridePhase += DtSim * StrideFreq;
        if (AccumulatedStridePhase > UE_TWO_PI * 1000.0f)
        {
            AccumulatedStridePhase = FMath::Fmod(AccumulatedStridePhase, UE_TWO_PI);
        }
    }
    LastSimTimeS = SimTimeS;

    const float RunningWeight = bRunning ? FMath::Clamp((GroundspeedMs - 0.15f) / 0.65f, 0.0f, 1.0f) : 0.0f;
    const float BobAmp = RunningWeight * FMath::Clamp(GroundspeedMs * 0.7f, 1.0f, 4.2f);
    LastRunningBobCm = BobAmp * FMath::Abs(FMath::Sin(AccumulatedStridePhase));

    const bool bGenderDirty = (PilotGender != LastBuiltPilotGender);
    const bool bPhaseDirty = (Phase != LastPhase);
    const bool bBodyDirty = bHarnessDirty || bGenderDirty || bPhaseDirty ||
        FVector::DistSquared(LeftHandTargetPos, LastLeftHand) > 0.25f ||
        FVector::DistSquared(RightHandTargetPos, LastRightHand) > 0.25f ||
        FMath::Abs(AccumulatedStridePhase - LastStridePhase) > 0.04f;

    if (bBodyDirty)
    {
        if (!bHasCustomPilotMesh || bCustomPilotNeedsGear)
        {
            RebuildPilotBodyGeometry(SeatedBlend, SpeedBar, WeightShift,
                                     LeftHandTargetPos, RightHandTargetPos,
                                     GroundspeedMs, AccumulatedStridePhase, bCrashed);
        }
    }
    if (CustomPilotMesh != nullptr && bHasCustomPilotMesh && (bBodyDirty || bExternalCameraActive != bLastExternalHead))
    {
        const bool bIsPod = (ActiveSpec.Style == TEXT("pod"));
        const bool bFemale = (PilotGender == EWindSimPilotGender::Female);
        const float SeatZ = -ActiveSpec.SeatDepthBelowEyeM * 100.0f;
        FWindSimPilotPose Pose;
        Pose.LeftHand = LeftHandTargetPos;
        Pose.RightHand = RightHandTargetPos;
        Pose.LateralShiftCm = WeightShift * 9.5f;
        Pose.LeftAnkle = ComputeAnkleTargetCm(-1.0f, bIsPod, bFemale, SeatedBlend, SpeedBar, Pose.LateralShiftCm,
                                              SeatZ, GroundspeedMs, AccumulatedStridePhase, bCrashed);
        Pose.RightAnkle = ComputeAnkleTargetCm(1.0f, bIsPod, bFemale, SeatedBlend, SpeedBar, Pose.LateralShiftCm,
                                               SeatZ, GroundspeedMs, AccumulatedStridePhase, bCrashed);
        Pose.bHideHead = !bExternalCameraActive;
        Pose.bHideShins = bIsPod && SeatedBlend >= 0.35f;
        Pose.bHideFeet = bCustomPilotNeedsGear;
        WindSimPilotRig::ApplyPose(*CustomPilotMesh, Pose);
        ShowCustomPilot(IsVisible(), bExternalCameraActive);
    }
    if (bBodyDirty)
    {
        LastLeftHand = LeftHandTargetPos;
        LastRightHand = RightHandTargetPos;
        LastStridePhase = AccumulatedStridePhase;
        LastBuiltPilotGender = PilotGender;
        LastPhase = Phase;
    }

    // External-camera-only helmet/head so it never clips the 1st-person camera
    if (ExternalHeadMesh != nullptr)
    {
        const bool bBuiltInHead = bExternalCameraActive && (!bHasCustomPilotMesh || bCustomPilotNeedsGear);
        ExternalHeadMesh->SetVisibility(bBuiltInHead && IsVisible());
        if (bBuiltInHead && (!bLastExternalHead || bHarnessDirty || bGenderDirty))
        {
            RebuildExternalHeadGeometry(WeightShift);
        }
    }
    bLastExternalHead = bExternalCameraActive;
}

void UWindSimHarnessComponent::RebuildHarnessGeometry(float SeatedBlend, float SpeedBar, float WeightShift)
{
    LastSeatedBlend = SeatedBlend;
    LastSpeedBar = SpeedBar;
    LastWeightShift = WeightShift;
    bBuilt = true;

    if (HarnessMesh == nullptr)
    {
        return;
    }

    using WindSimGear::Linear;

    // Weight shift changes almost every frame, and only slides the harness sideways. So the shape is kept
    // centred and moved, and just the straps that lead to the fixed risers are made again.
    if (!Shape.IsValid())
    {
        Shape = MakeShared<FWindSimHarnessShape>();
    }
    if (!Shape->bValid || Shape->SeatedBlend != SeatedBlend || Shape->SpeedBar != SpeedBar || Shape->Gender != PilotGender)
    {
        BuildHarnessShape(SeatedBlend, SpeedBar);
    }
    const float ShiftY = WeightShift * 9.5f;
    const FVector Shift(0.0f, ShiftY, 0.0f);
    LastReserveHandleCm = Shape->ReserveHandleCm + Shift;
    LastCockpitScreenCenterCm = Shape->ScreenCenterCm + Shift;

    WindSimGear::FMeshBuf Bufs[3];
    for (int32 I = 0; I < 3; ++I)
    {
        Bufs[I] = Shape->Bufs[I];
        for (FVector& P : Bufs[I].V) P += Shift;
    }
    for (const float SideF : {-1.0f, 1.0f})
    {
        const FVector Anchor = UWindSimCanopyComponent::RiserAnchor(SideF);
        const FVector Hook = UWindSimCanopyComponent::CarabinerCm(SideF, WeightShift);
        // Oval carabiner, its gate and locking sleeve. The canopy component draws the risers from here.
        const FVector Lean = (Anchor - Hook).GetSafeNormal();
        const FVector Fore = FVector::VectorPlaneProject(FVector::ForwardVector, Lean).GetSafeNormal();
        const FVector Middle = Hook + Lean * 1.2f;
        Bufs[2].AddCord(WindSimGear::Loop(Middle, Fore * 2.6f, Lean * 5.1f, 0.72f, 32), 0.42f, Linear(FColor(118, 124, 136)), 10, true);
        Bufs[2].AddCord({Middle + Fore * 2.6f - Lean * 2.0f, Middle + Fore * 2.6f + Lean * 1.7f}, 0.66f, Linear(FColor(70, 74, 82)), 12);
    }

    for (int32 I = 0; I < 3; ++I)
    {
        WindSimGear::FMeshBuf& Buf = Bufs[I];
        // Reuse the GPU buffers unless the topology changed. Triangles can follow the shape when it folds.
        const FProcMeshSection* Old = HarnessMesh->GetProcMeshSection(I);
        if (Old != nullptr && Old->ProcVertexBuffer.Num() == Buf.V.Num() && HarnessTriangles[I] == Buf.T)
        {
            HarnessMesh->UpdateMeshSection(I, Buf.V, Buf.N, Buf.UV, Buf.C, Buf.Tangents());
        }
        else
        {
            HarnessMesh->CreateMeshSection(I, Buf.V, Buf.T, Buf.N, Buf.UV, Buf.C, Buf.Tangents(), false);
            HarnessTriangles[I] = MoveTemp(Buf.T);
        }
    }

    if (VarioScreenMesh != nullptr)
    {
        TArray<FVector> Corners = Shape->Screen.V;
        for (FVector& P : Corners) P += Shift;
        const TArray<FProcMeshTangent> EmptyTangents;
        VarioScreenMesh->CreateMeshSection(0, Corners, Shape->Screen.T, Shape->Screen.N, Shape->Screen.UV, Shape->Screen.C, EmptyTangents, false);
        if (VarioScreenMatInst != nullptr)
        {
            VarioScreenMesh->SetMaterial(0, VarioScreenMatInst);
        }
    }
}

void UWindSimHarnessComponent::BuildHarnessShape(float SeatedBlend, float SpeedBar)
{
    using WindSimGear::Linear;
    using WindSimGear::Spline;

    *Shape = FWindSimHarnessShape();
    Shape->bValid = true;
    Shape->SeatedBlend = SeatedBlend;
    Shape->SpeedBar = SpeedBar;
    Shape->Gender = PilotGender;
    WindSimGear::FMeshBuf& CorduraBuf = Shape->Bufs[0];   // shell fabric, webbing, padding
    WindSimGear::FMeshBuf& CarbonBuf = Shape->Bufs[1];    // footplate, speed bar, instrument housing
    WindSimGear::FMeshBuf& HardwareBuf = Shape->Bufs[2];  // carabiners, buckles, zip pullers
    FHarnessMeshBuf& ScreenBuf = Shape->Screen;           // live 16:10 screen

    constexpr float ShiftY = 0.0f;
    const float SeatZ = -ActiveSpec.SeatDepthBelowEyeM * 100.0f; // ~ -72 cm below eye
    const bool bIsPod = (ActiveSpec.Style == TEXT("pod"));
    const float HalfW = ActiveSpec.PodWidthM * 50.0f;
    const FColor Shell = Linear(ActiveSpec.ShellPrimaryColor);
    const FColor Panel = Linear(ActiveSpec.ShellSecondaryColor);
    const FColor Accent = Linear(ActiveSpec.AccentStripeColor);
    const FColor Piping = Linear(ActiveSpec.AccentPipingColor);
    const FColor Webbing = Linear(ActiveSpec.WebbingColor);
    const FColor Carbon = Linear(ActiveSpec.CarbonColor);
    const FColor Metal = Linear(ActiveSpec.HardwareColor);
    const FColor Red = Linear(ActiveSpec.ReserveHandleColor);
    const FColor Bezel = Linear(ActiveSpec.InstrumentBezelColor);
    // Points below are given relative to the seat height and to the middle of the harness.
    const auto At = [ShiftY, SeatZ](float X, float Y, float Z) { return FVector(X, ShiftY + Y, SeatZ + Z); };

    // --- 1. Sewn shell: tail fairing, back, seat and (pod) cocoon in one skin ---
    // Each key is a cross-section: position, bottom, top, half width, and how far the section closes
    // over the top. Below 1 it stays open for the body. Standing up folds the seat and pod behind the legs.
    struct FHullKey { float X, Bottom, Top, Width, Closed; };
    static const FHullKey Seated[] = {
        {-62, 27, 35, 2.0f, 1}, {-55, 15, 44, 9, 1},   {-43, 1, 52, 16.5f, 1}, {-30, -8, 56, 21, 1},
        {-20, -13, 56, 23, 1},  {-12, -15, 48, 24, 0.80f}, {-2, -16, 37, 24.5f, 0.64f}, {10, -15, 35, 24, 0.61f},
        {20, -12, 29, 23, 0.72f}, {29, -9, 26, 21.5f, 1}, {43, -5, 28, 19.5f, 1}, {63, -1, 29, 17, 1},
        {83, 4, 30, 14.5f, 1},  {99, 8, 31, 12, 1},    {107, 10, 31, 11, 1}};
    static const FHullKey Standing[] = {
        {-62, 27, 35, 2.0f, 1}, {-55, 15, 44, 9, 1},   {-43, 1, 52, 16.5f, 1}, {-30, -8, 56, 21, 1},
        {-20, -13, 56, 23, 1},  {-15, -14, 42, 23.5f, 0.80f}, {-13, -17, 30, 22, 0.55f}, {-12, -18, 24, 20, 0.46f},
        {-11.5f, -18, 18, 18, 0.46f}, {-12, -26, 12, 17, 1}, {-13, -31, 0, 15, 1}, {-14, -35, -6, 13, 1},
        {-15, -36, -10, 12, 1}, {-16, -34, -14, 10, 1}, {-17, -30, -20, 6, 1}};
    TArray<FVector> Outline, Section; // (X, bottom, top) and (half width, closed, 0)
    const float TailScale = FMath::Max(0.1f, (ActiveSpec.BackFairingLengthM * 100.0f - 12.0f) / 42.0f);
    const float PodScale = ActiveSpec.PodLengthM / 1.32f;
    const int32 HullKeys = bIsPod ? UE_ARRAY_COUNT(Seated) : 9;
    for (int32 I = 0; I < HullKeys; ++I)
    {
        FHullKey S = Seated[I];
        if (I < 4) S.X = -20.0f + (S.X + 20.0f) * TailScale;
        if (I > 9) S.X = 28.0f + (S.X - 28.0f) * PodScale;
        const FHullKey& U = Standing[I];
        const float B = SeatedBlend;
        Outline.Add(FVector(FMath::Lerp(I < 4 ? S.X : U.X, S.X, B), FMath::Lerp(U.Bottom, S.Bottom, B),
                            FMath::Lerp(U.Top, S.Top, B)));
        Section.Add(FVector(FMath::Lerp(U.Width, S.Width, B) * HalfW / 22.0f, FMath::Lerp(U.Closed, S.Closed, B), 0.0f));
    }
    const float HullEnd = static_cast<float>(HullKeys - 1);
    // Neighbouring points share the same cross-section, so keep the last one.
    float LastT = -1.0f;
    FVector LastOutline, LastSection;
    const auto Cut = [&](float T) {
        if (T != LastT)
        {
            LastT = T;
            LastOutline = WindSimGear::SplineAt(Outline, T);
            LastSection = WindSimGear::SplineAt(Section, T);
        }
    };
    const auto HullCentre = [&](float T) {
        Cut(T);
        const FVector& O = LastOutline;
        return At(O.X, 0.0f, 0.5f * (O.Y + O.Z));
    };
    // A goes from -1 to 1: 0 is the keel, +-1 the rim of the opening or the seam on top.
    const auto Hull = [&](float T, float A, float Out) {
        Cut(T);
        const FVector& O = LastOutline;
        const FVector& S = LastSection;
        float Sin, Cos;
        FMath::SinCos(&Sin, &Cos, A * UE_PI * FMath::Clamp(S.Y, 0.0, 1.0));
        const float Y = FMath::Sign(Sin) * FMath::Pow(FMath::Abs(Sin), 0.8f);
        const float Z = -FMath::Sign(Cos) * FMath::Pow(FMath::Abs(Cos), 0.8f);
        // The padding swells a little between the cross seams, and the cloth creases along the body.
        const float Puff = 0.8f * FMath::Sqrt(FMath::Abs(FMath::Sin(UE_PI * T))) +
                           0.22f * FMath::Sin(T * 9.0f + 3.0f * A) * FMath::Sin(A * 17.0f);
        return At(O.X, Y * (S.X + Puff + Out), 0.5f * (O.Y + O.Z) + Z * (0.5f * (O.Z - O.Y) + Puff + Out));
    };
    // Same as A, but counted around the whole section, so that a line runs smoothly past the opening.
    const auto Around = [&](float T, float Part) {
        Cut(T);
        return Part / FMath::Clamp(static_cast<float>(LastSection.Y), 0.3f, 1.0f);
    };
    const auto HullPath = [&](float T0, float T1, int32 Count, float Out, TFunctionRef<float(float)> A) {
        TArray<FVector> Path;
        for (int32 I = 0; I <= Count; ++I)
        {
            const float T = FMath::Lerp(T0, T1, static_cast<float>(I) / Count);
            Path.Add(Hull(T, A(T), Out));
        }
        return Path;
    };
    // Panel sewn on the shell between two lines, slightly above it.
    const auto HullPanel = [&](float T0, float T1, int32 Rows, int32 Cols, float Out, const FColor& Col,
                               TFunctionRef<FVector2D(float)> Edges) {
        const auto TAt = [=](int32 R) { return FMath::Lerp(T0, T1, static_cast<float>(R) / (Rows - 1)); };
        CorduraBuf.AddGrid(
            Rows, Cols,
            [&](int32 R, int32 K) {
                const FVector2D E = Edges(TAt(R));
                return Hull(TAt(R), FMath::Lerp(E.X, E.Y, static_cast<double>(K) / (Cols - 1)), Out);
            },
            [&](int32 R) { return HullCentre(TAt(R)); }, [&Col](int32, int32) { return Col; }, false);
    };
    HullPanel(0.0f, HullEnd, 5 * (HullKeys - 1) + 1, 49, 0.0f, Shell, [](float) { return FVector2D(-1.0, 1.0); });
    // Tougher cloth under the seat and pod.
    HullPanel(1.2f, HullEnd - 0.3f, 48, 13, 0.18f, Carbon,
              [&](float T) { return FVector2D(-Around(T, 0.24f), Around(T, 0.24f)); });
    for (const float SideF : {-1.0f, 1.0f})
    {
        CorduraBuf.AddCord(HullPath(1.2f, HullEnd - 0.3f, 60, 0.22f, [&](float T) { return SideF * Around(T, 0.24f); }), 0.2f, Piping, 6);
        // Coloured flash along the flank, thin at both ends.
        const float FlashEnd = HullEnd - 0.6f;
        const auto Flash = [&, SideF, FlashEnd](float T) {
            const float U = (T - 1.0f) / (FlashEnd - 1.0f);
            const float Mid = 0.56f - 0.30f * U + 0.22f * U * U;
            const float Half = 0.008f + 0.040f * FMath::Pow(FMath::Sin(UE_PI * FMath::Pow(FMath::Clamp(U, 0.0f, 1.0f), 0.7f)), 1.4f);
            return FVector2D(SideF * Around(T, Mid - Half), SideF * Around(T, Mid + Half));
        };
        HullPanel(1.0f, FlashEnd, 60, 7, 0.16f, Accent, Flash);
        CorduraBuf.AddCord(HullPath(1.0f, FlashEnd, 60, 0.16f, [&Flash](float T) { return static_cast<float>(Flash(T).X); }), 0.16f, Panel, 5);

        // Padded rim of the opening. On the pod both sides meet over the thighs.
        CorduraBuf.AddCord(HullPath(4.15f, bIsPod ? 9.0f : HullEnd, 40, 0.0f, [SideF](float) { return SideF; }), 1.05f, Panel, 10);
    }
    // Cross seams of the padding.
    for (int32 I = 2; I < HullKeys - 1; ++I)
    {
        TArray<FVector> Seam;
        for (int32 K = 0; K <= 40; ++K) Seam.Add(Hull(I, -1.0f + K / 20.0f, 0.08f));
        CorduraBuf.AddCord(Seam, 0.17f, Panel, 5);
    }
    // Back panel in front of the storage space.
    CorduraBuf.AddGrid(
        6, 41,
        [&](int32 R, int32 K) { return FMath::Lerp(HullCentre(4.2f), Hull(4.2f, -1.0f + (K % 40) / 20.0f, -0.4f), R / 5.0f); },
        [&](int32) { return HullCentre(3.0f); }, [&Panel](int32, int32) { return Panel; }, true);
    // Storage zip over the fairing.
    {
        TArray<FVector> Zip;
        for (int32 K = 0; K <= 30; ++K) Zip.Add(Hull(2.55f, 0.66f + K * 0.68f / 30.0f, 0.25f));
        CorduraBuf.AddWebbing(Zip, FVector::ForwardVector, 1.5f, 0.35f, Webbing);
        HardwareBuf.AddRounded(Zip[2], FVector(0.35f, 0.3f, 0.9f), FQuat::Identity, 0.6f, Metal, 7, 10);
    }

    if (bIsPod)
    {
        // Closing zip on top, bungee and carbon footplate.
        CorduraBuf.AddWebbing(HullPath(9.1f, HullEnd - 0.1f, 40, 0.15f, [](float) { return 1.0f; }), FVector::RightVector, 2.4f, 0.4f, Panel);
        CorduraBuf.AddCord(HullPath(9.1f, HullEnd - 0.4f, 40, 0.45f, [](float) { return 1.0f; }), 0.22f, Carbon, 6);
        HardwareBuf.AddRounded(Hull(9.4f, 1.0f, 0.8f), FVector(1.1f, 0.4f, 0.3f), FQuat::Identity, 0.6f, Metal, 7, 10);
        const FVector Nose = WindSimGear::SplineAt(Outline, HullEnd);
        const float NoseW = WindSimGear::SplineAt(Section, HullEnd).X;
        CarbonBuf.AddRounded(At(Nose.X + 0.4f, 0.0f, 0.5f * (Nose.Y + Nose.Z)),
                             FVector(1.5f, NoseW + 0.9f, 0.5f * (Nose.Z - Nose.Y) + 0.9f), FQuat::Identity, 0.72f, Carbon, 17, 40);
    }
    else
    {
        // Seat board edge and front roll under the knees.
        TArray<FVector> Front;
        for (int32 K = 0; K <= 24; ++K) Front.Add(Hull(HullEnd, -1.0f + K / 12.0f, 0.0f));
        CorduraBuf.AddCord(Front, 1.3f, Panel, 10);

        // Speed bar on its cords.
        const FVector BarMiddle = FMath::Lerp(At(-4.0f, 0.0f, -34.0f), At(64.0f + SpeedBar * 18.0f, 0.0f, -6.0f), SeatedBlend);
        TArray<FVector> Bar;
        for (int32 K = -8; K <= 8; ++K) Bar.Add(BarMiddle + FVector(-0.022f * K * K, 2.0f * K, 0.0f));
        CarbonBuf.AddCord(Bar, 1.15f, Carbon, 12);
        for (const float SideF : {-1.0f, 1.0f})
        {
            const FVector End = BarMiddle + FVector(-1.2f, SideF * 14.5f, 0.0f);
            const FVector Pulley = Hull(7.4f, SideF * 0.85f, 1.0f);
            CorduraBuf.AddCord(Spline({Pulley, FMath::Lerp(Pulley, End, 0.5f) - FVector(0, 0, 2.5f * SeatedBlend), End}, 8), 0.28f, Webbing, 6);
            CorduraBuf.AddCord({End + FVector(0, -SideF * 1.6f, 0), End + FVector(0, SideF * 1.0f, 0)}, 1.35f, Accent, 12);
            HardwareBuf.AddRounded(Pulley, FVector(1.1f, 0.45f, 1.1f), FQuat::Identity, 0.9f, Metal, 9, 14);
        }
    }

    // --- 2. Webbing: main straps, carabiners, shoulders, chest and legs ---
    const bool bFemale = (PilotGender == EWindSimPilotGender::Female);
    const float ChestX = bFemale ? 2.8f : 3.6f; // hugs the front of the flight jacket
    for (const float SideF : {-1.0f, 1.0f})
    {
        const FVector Hook = UWindSimCanopyComponent::CarabinerCm(SideF, 0.0f);
        // Two load straps rise from the seat to the carabiner.
        CorduraBuf.AddWebbing(Spline({Hull(5.7f, SideF * 0.92f, 0.5f), At(1.5f, SideF * 24.6f, 12.0f), Hook - FVector(0.8f, 0, 3.6f)}, 8),
                              FVector::ForwardVector, 2.6f, 0.45f, Webbing);
        CorduraBuf.AddWebbing(Spline({Hull(7.2f, SideF * 0.92f, 0.5f), At(11.5f, SideF * 24.2f, 12.0f), Hook - FVector(-0.8f, 0, 3.6f)}, 8),
                              FVector::ForwardVector, 2.6f, 0.45f, Webbing);
        // Folded and stitched end of the load straps.
        CorduraBuf.AddRounded(Hook - FVector(0, 0, 5.0f), FVector(1.7f, 0.65f, 2.2f), FQuat::Identity, 0.4f, Accent, 9, 16);

        // Padded shoulder strap: over the shoulder, hugging the chest, back to the hip.
        const TArray<FVector> Shoulder = Spline({At(-22.5f, SideF * 13.0f, 34.0f), At(-20.0f, SideF * 13.0f, 45.5f),
                                                 At(-12.5f, SideF * 13.4f, 51.0f), At(-3.0f, SideF * 13.8f, 47.0f),
                                                 At(ChestX - 1.0f, SideF * 14.0f, 36.5f)}, 8);
        CorduraBuf.AddSweep(Shoulder, FVector::RightVector, 2.9f, 0.75f, 0.6f, 14, Panel);
        CorduraBuf.AddWebbing(Spline({At(-12.5f, SideF * 13.4f, 51.9f), At(-2.5f, SideF * 13.8f, 47.8f), At(ChestX - 0.2f, SideF * 14.0f, 36.5f),
                                      At(ChestX + 0.2f, SideF * 16.0f, 24.5f), At(3.5f, SideF * 21.5f, 10.0f)}, 8),
                              FVector::RightVector, 2.0f, 0.35f, Webbing);
        HardwareBuf.AddCord(WindSimGear::Loop(At(ChestX, SideF * 14.0f, 35.5f), FVector(0, 1.7f, 0), FVector(0, 0, 1.3f), 0.35f, 20),
                            0.28f, Metal, 8, true);

        // Chest strap half, from the carabiner to the buckle, hugging the front of the torso.
        CorduraBuf.AddWebbing(Spline({Hook - FVector(-1.0f, 0, 3.0f), At(ChestX + 1.0f, SideF * 14.5f, 24.0f), At(ChestX + 1.4f, SideF * 2.4f, 23.0f)}, 8),
                              FVector::UpVector, 2.5f, 0.4f, Webbing);

        // Leg strap snugly around the thigh. The pod hides the shins, so a padded cap closes the knee.
        const float HipX = FMath::Lerp(-6.5f, -1.5f, SeatedBlend);
        const FVector HipPoint = At(HipX, SideF * (bFemale ? 10.5f : 11.0f), 6.5f);
        const FVector Knee = SolveTwoBoneIK(HipPoint,
            ComputeAnkleTargetCm(SideF, bIsPod, bFemale, SeatedBlend, SpeedBar, ShiftY, SeatZ, 0.0f, 0.0f), 43.0f, 42.0f,
            FVector(34.0f, SideF * 8.0f, 18.0f));
        const FVector Thigh = (Knee - HipPoint).GetSafeNormal();
        const FVector Out = FVector::VectorPlaneProject(FVector(0, SideF, 0), Thigh).GetSafeNormal();
        if (bIsPod && SeatedBlend >= 0.35f)
        {
            CorduraBuf.AddRounded(Knee - Thigh * 3.0f, FVector(9.0f, 6.8f, 6.8f), FRotationMatrix::MakeFromXY(Thigh, Out).ToQuat(), 1.0f,
                                  FColor(3, 3, 4), 13, 24);
        }
        const float Girth = bFemale ? 7.6f : 8.2f;
        const FVector Ring = HipPoint + Thigh * 14.0f;
        CorduraBuf.AddSweep(WindSimGear::Loop(Ring, Out * Girth, FVector::CrossProduct(Thigh, Out) * Girth, 1.0f, 28), Thigh,
                            2.0f, 0.4f, 0.55f, 10, Webbing, true);
    }
    // Quick-release buckle in the middle of the chest strap.
    {
        const FVector Buckle = At(ChestX + 1.6f, 0.0f, 23.0f);
        HardwareBuf.AddCord(WindSimGear::Loop(Buckle, FVector(0, 2.9f, 0), FVector(0, 0, 1.9f), 0.35f, 28), 0.42f, Metal, 8, true);
        HardwareBuf.AddRounded(Buckle, FVector(0.45f, 1.9f, 1.25f), FQuat::Identity, 0.4f, Linear(FColor(70, 74, 82)), 9, 20);
        CorduraBuf.AddRounded(Buckle + FVector(0.5f, 0, 0), FVector(0.25f, 0.8f, 0.6f), FQuat::Identity, 0.6f, Red, 7, 14);
    }

    // --- 3. Reserve container on the right flank, with its red handle ---
    {
        CorduraBuf.AddRounded(At(6.0f, HalfW + 1.3f, 2.5f), FVector(11.5f, 3.4f, 7.5f), FQuat::Identity, 0.45f, Panel, 15, 32);
        const FVector HandlePos = At(16.0f, HalfW + 5.8f, 11.0f);
        Shape->ReserveHandleCm = HandlePos;
        // Webbing loop that stands off the container, padded where the hand closes.
        const TArray<FVector> Grip = Spline({At(5.0f, HalfW + 4.4f, 6.0f), At(9.5f, HalfW + 5.4f, 10.5f), HandlePos + FVector(-3.6f, 0, 0.6f),
                                             HandlePos + FVector(3.6f, 0, 0.0f), At(20.0f, HalfW + 4.6f, 7.0f), At(14.0f, HalfW + 3.8f, 3.5f)}, 8);
        CorduraBuf.AddWebbing(Grip, FVector::RightVector, 2.2f, 0.4f, Red);
        CorduraBuf.AddCord(Spline({HandlePos + FVector(-4.2f, 0, 0.3f), HandlePos + FVector(0, 0, 0.6f), HandlePos + FVector(4.2f, 0, -0.3f)}, 6),
                           1.25f, Red, 14);
        for (const float X : {2.0f, 9.5f})
        {
            HardwareBuf.AddCord(WindSimGear::Loop(At(X, HalfW + 4.7f, 3.0f), FVector(0.9f, 0, 0), FVector(0, 0, 0.9f), 1.0f, 14), 0.16f, Metal, 6, true);
        }
    }

    // --- 4. Cockpit: soft pouch on the knees with the GPS vario ---
    {
        const float DeckX = ActiveSpec.CockpitForwardM * 100.0f * FMath::Lerp(0.84f, 1.02f, SeatedBlend);
        const float DeckZ = -ActiveSpec.CockpitBelowEyeM * 100.0f + 7.5f - (1.0f - SeatedBlend) * 8.0f;
        const FVector DeckCenter(DeckX, ShiftY, DeckZ);
        const FRotator DeckRot(48.0f, 0.0f, 0.0f); // tilts local +Z toward the pilot
        const FQuat DeckQ = DeckRot.Quaternion();
        const FVector DeckUpAlong = DeckQ.RotateVector(FVector::ForwardVector); // up the screen
        const FVector DeckRight = DeckQ.RotateVector(FVector::RightVector);
        const FVector DeckNormal = DeckQ.RotateVector(FVector::UpVector);       // toward the eyes

        CorduraBuf.AddRounded(DeckCenter - DeckNormal * 4.0f, FVector(10.2f, 16.0f, 4.2f), DeckQ, 0.45f, Shell, 17, 44);
        CorduraBuf.AddCord(WindSimGear::Loop(DeckCenter - DeckNormal * 1.1f, DeckUpAlong * 9.95f, DeckRight * 15.75f, 0.38f, 48), 0.28f, Accent, 6, true);
        CorduraBuf.AddWebbing({DeckCenter + DeckUpAlong * 10.0f - DeckRight * 11.0f - DeckNormal * 4.0f,
                               DeckCenter + DeckUpAlong * 10.2f - DeckNormal * 4.0f,
                               DeckCenter + DeckUpAlong * 10.0f + DeckRight * 11.0f - DeckNormal * 4.0f},
                              DeckNormal, 1.3f, 0.4f, Webbing);

        // Side straps run back to the rim of the seat.
        for (const float SideF : {-1.0f, 1.0f})
        {
            const FVector Side = DeckCenter - DeckUpAlong * 4.0f + DeckRight * (SideF * 15.4f) - DeckNormal * 3.0f;
            const FVector Rim = Hull(7.0f, SideF * 0.96f, 1.0f);
            CorduraBuf.AddWebbing(Spline({Side, FMath::Lerp(Side, Rim, 0.5f) + FVector(0, SideF * 2.0f, -2.0f), Rim}, 8), FVector::UpVector, 1.8f, 0.35f, Webbing);
            CarbonBuf.AddRounded(Side + (Rim - Side).GetSafeNormal() * 4.0f, FVector(1.5f, 0.55f, 1.2f), FQuat::Identity, 0.4f, Bezel, 9, 16);
        }

        // Instrument with rounded housing, rubber bumper and side buttons.
        const FVector HousingCenter = DeckCenter + DeckNormal * 1.15f;
        CarbonBuf.AddRounded(HousingCenter, FVector(8.7f, 13.4f, 1.15f), DeckQ, 0.22f, Bezel, 13, 56);
        CarbonBuf.AddCord(WindSimGear::Loop(HousingCenter + DeckNormal * 0.7f, DeckUpAlong * 8.35f, DeckRight * 13.0f, 0.2f, 56), 0.62f, Bezel, 8, true);
        for (int32 B = 0; B < 4; ++B)
        {
            CarbonBuf.AddRounded(HousingCenter + DeckUpAlong * (-4.2f + 2.8f * B) + DeckRight * 13.7f, FVector(0.95f, 0.45f, 0.5f), DeckQ, 0.5f,
                                 B == 3 ? Red : Panel, 7, 14);
        }
        // Safety lanyard.
        const FVector Eyelet = HousingCenter - DeckUpAlong * 8.3f - DeckRight * 11.0f;
        CorduraBuf.AddCord(Spline({Eyelet, Eyelet - DeckUpAlong * 2.2f - DeckRight * 1.2f + DeckNormal * 0.8f,
                                   DeckCenter - DeckUpAlong * 8.6f - DeckRight * 14.6f - DeckNormal * 1.5f}, 8), 0.2f, Red, 6);

        // Live 16:10 screen, 24 x 15 cm, just above the housing.
        const float ScreenHalfW = 12.0f;
        const float ScreenHalfH = 7.5f;
        const FVector ScreenCenter = HousingCenter + DeckNormal * 1.30f;
        Shape->ScreenCenterCm = ScreenCenter;
        ScreenBuf.AddTexturedQuad(
            ScreenCenter - DeckUpAlong * ScreenHalfH - DeckRight * ScreenHalfW, ScreenCenter + DeckUpAlong * ScreenHalfH - DeckRight * ScreenHalfW,
            ScreenCenter + DeckUpAlong * ScreenHalfH + DeckRight * ScreenHalfW, ScreenCenter - DeckUpAlong * ScreenHalfH + DeckRight * ScreenHalfW,
            FVector2D(0.0f, 1.0f), FVector2D(0.0f, 0.0f), FVector2D(1.0f, 0.0f), FVector2D(1.0f, 1.0f), DeckNormal, FColor::White);
    }
}

void UWindSimHarnessComponent::RebuildPilotBodyGeometry(float SeatedBlend, float SpeedBar, float WeightShift,
                                                        const FVector& LeftHandPos, const FVector& RightHandPos,
                                                        float GroundspeedMs, float StridePhase, bool bCrashed)
{
    if (PilotBodyMesh == nullptr)
    {
        return;
    }

    FHarnessMeshBuf FabricBuf;  // Section 0: softshell flight jacket, technical flight pants, glove uppers
    FHarnessMeshBuf AccentBuf;  // Section 1: leather glove palms, knee pads, mountain boot shells & soles

    const float ShiftY = WeightShift * 9.5f;
    const float SeatZ = -ActiveSpec.SeatDepthBelowEyeM * 100.0f; // -72 cm
    const bool bIsPod = (ActiveSpec.Style == TEXT("pod"));
    const bool bFemale = (PilotGender == EWindSimPilotGender::Female);

    // Realistic mountain/paragliding pilot clothing palette & anatomical proportions
    const FColor JacketMain = bFemale ? FColor(30, 96, 114, 255) : FColor(38, 46, 62, 255);
    const FColor JacketPanel = bFemale ? FColor(46, 126, 144, 255) : FColor(54, 64, 82, 255);
    const FColor JacketZip = bFemale ? FColor(242, 92, 126, 255) : FColor(228, 38, 102, 255);
    const FColor PantsMain = bFemale ? FColor(36, 40, 48, 255) : FColor(42, 44, 48, 255);
    const FColor KneePad = FColor(28, 30, 34, 255);
    const FColor GloveUpper = bFemale ? FColor(36, 40, 48, 255) : FColor(32, 34, 40, 255);
    const FColor GlovePalm = FColor(20, 22, 26, 255);
    const FColor BootUpper = bFemale ? FColor(48, 52, 62, 255) : FColor(56, 44, 38, 255);
    const FColor BootSole = FColor(22, 22, 24, 255);

    const float ShoulderHalfW = bFemale ? 17.2f : 20.5f;
    const float UpperArmLen = bFemale ? 27.5f : 29.0f;
    const float ForearmLen = bFemale ? 25.5f : 27.0f;
    const float LimbScale = bFemale ? 0.84f : 1.0f;
    const float BootLen = bFemale ? 13.6f : 15.5f;

    // --- 1. Sculpted Softshell Jacket Torso (cleanly below Z = -20 cm so 1st-person camera never clips!) ---
    {
        if (bFemale)
        {
            // Tailored athletic feminine torso: slimmer shoulders, sculpted chest, tapered waist, contoured hips
            FabricBuf.AddEllipsoid(FVector(-6.2f, ShiftY, -34.5f), FVector(11.4f, 15.6f, 14.2f), 14, 8, JacketMain);
            FabricBuf.AddEllipsoid(FVector(-4.5f, ShiftY, -52.5f), FVector(9.6f, 13.0f, 13.8f), 12, 8, JacketMain);
            FabricBuf.AddEllipsoid(FVector(0.0f, ShiftY, SeatZ + 7.5f), FVector(11.4f, 16.4f, 10.4f), 12, 6, PantsMain);
        }
        else
        {
            // Upper chest / ribcage & lower waist
            FabricBuf.AddEllipsoid(FVector(-6.5f, ShiftY, -35.0f), FVector(12.0f, 18.5f, 15.5f), 14, 8, JacketMain);
            FabricBuf.AddEllipsoid(FVector(-4.5f, ShiftY, -53.0f), FVector(11.5f, 16.5f, 15.0f), 12, 8, JacketMain);
            // Padded pelvis / seat contact
            FabricBuf.AddEllipsoid(FVector(0.0f, ShiftY, SeatZ + 7.0f), FVector(12.0f, 16.0f, 10.5f), 12, 6, PantsMain);
        }

        // Softshell collar & subtle front chest zipper
        FabricBuf.AddTube(FVector(-6.5f, ShiftY, -21.5f), FVector(-6.0f, ShiftY, -17.5f),
                          bFemale ? 6.2f : 7.2f, bFemale ? 5.5f : 6.4f, 10, JacketPanel, JacketPanel, true);
        FabricBuf.AddStrap(FVector(5.0f, ShiftY, -23.0f), FVector(6.5f, ShiftY, -46.0f), 0.9f, 0.4f, FVector::RightVector, JacketZip);
    }

    // --- 2. Realistic 2-Bone IK Articulated Arms & Gloved Hands ---
    for (int32 SideIdx = 0; SideIdx < 2; ++SideIdx)
    {
        const float SideF = (SideIdx == 0) ? -1.0f : 1.0f;
        const FVector Shoulder(-6.5f, ShiftY + SideF * ShoulderHalfW, -22.5f);
        const FVector Hand = (SideIdx == 0) ? LeftHandPos : RightHandPos;

        // Anatomical elbow pole: outward, slightly down & back
        const FVector ElbowPole(-10.0f, SideF * 30.0f, -24.0f);
        const FVector Elbow = SolveTwoBoneIK(Shoulder, Hand, UpperArmLen, ForearmLen, ElbowPole);

        // Rounded deltoid shoulder cap
        FabricBuf.AddEllipsoid(Shoulder, FVector(5.8f, 5.4f, 5.8f) * LimbScale, 10, 6, JacketPanel);
        // Upper arm (bicep/tricep softshell sleeve)
        FabricBuf.AddTube(Shoulder, Elbow, 5.3f * LimbScale, 4.4f * LimbScale, 10, JacketPanel, JacketMain, true);
        // Elbow joint articulation
        FabricBuf.AddEllipsoid(Elbow, FVector(4.4f, 4.4f, 4.4f) * LimbScale, 8, 6, JacketMain);

        // Forearm tapering to wrist cuff
        const FVector ForearmDir = (Hand - Elbow).GetSafeNormal();
        const FVector Wrist = Hand - ForearmDir * (5.2f * LimbScale);
        FabricBuf.AddTube(Elbow, Wrist, 4.3f * LimbScale, 3.2f * LimbScale, 10, JacketMain, GloveUpper, true);
        // Insulated glove gauntlet cuff
        FabricBuf.AddTube(Wrist - ForearmDir * 3.0f, Wrist + ForearmDir * 0.8f,
                          3.8f * LimbScale, 3.5f * LimbScale, 8, GloveUpper, GloveUpper, true);

        // Sculpted gloved hand wrapping naturally around brake toggle / controller
        const FVector HandUp = (FMath::Abs(ForearmDir.Z) < 0.9f) ? FVector::UpVector : FVector::ForwardVector;
        const FVector HandSide = FVector::CrossProduct(ForearmDir, HandUp).GetSafeNormal();
        const FVector HandBack = FVector::CrossProduct(HandSide, ForearmDir).GetSafeNormal();

        // Palm + curled finger block + thumb
        AccentBuf.AddEllipsoid(Hand - ForearmDir * 0.8f, FVector(3.8f, 3.4f, 4.2f) * LimbScale, 8, 6, GloveUpper);
        AccentBuf.AddTube(Hand - HandSide * (2.2f * LimbScale) + ForearmDir * (2.4f * LimbScale),
                          Hand + HandSide * (2.2f * LimbScale) + ForearmDir * (2.4f * LimbScale),
                          2.2f * LimbScale, 2.0f * LimbScale, 6, GlovePalm, GlovePalm, true);
        // Opposable thumb on medial side
        const FVector ThumbBase = Hand - ForearmDir * 1.5f - HandSide * (SideF * 2.8f * LimbScale) + HandBack * 1.2f;
        const FVector ThumbTip = Hand + ForearmDir * 1.5f - HandSide * (SideF * 2.2f * LimbScale) + HandBack * 2.2f;
        AccentBuf.AddTube(ThumbBase, ThumbTip, 1.45f * LimbScale, 1.15f * LimbScale, 6, GloveUpper, GlovePalm, true);
    }

    // The skeletal pilot brings its own body. Keep the boots plus an opaque inner collar/chest cap
    // so looking straight down in first-person never reveals a hollow interior through the collapsed neck.
    const bool bBootsOnly = bHasCustomPilotMesh && bCustomPilotNeedsGear;
    if (bBootsOnly)
    {
        FabricBuf = FHarnessMeshBuf();
        AccentBuf = FHarnessMeshBuf();
        const FColor CollarDark = bFemale ? FColor(8, 22, 29, 255) : FColor(9, 13, 21, 255);
        const FColor CollarInner = FColor(5, 6, 9, 255);
        const float CollarScale = bFemale ? 0.90f : 1.0f;
        // Solid fleece neck-gaiter / jacket collar plug sitting cleanly inside the shoulders below the camera.
        AccentBuf.AddEllipsoid(FVector(-12.5f, ShiftY, -21.5f), FVector(7.2f, 9.2f, 4.8f) * CollarScale, 12, 8, CollarInner);
        AccentBuf.AddEllipsoid(FVector(-11.0f, ShiftY, -28.0f), FVector(10.5f, 15.5f, 8.5f) * CollarScale, 14, 8, CollarDark);
    }

    // --- 3. Realistic 2-Bone IK Articulated Legs, Knees, Shins & Mountain Flying Boots ---
    for (int32 SideIdx = 0; SideIdx < 2; ++SideIdx)
    {
        const float SideF = (SideIdx == 0) ? -1.0f : 1.0f;
        const FVector Hip(2.5f, ShiftY + SideF * (bFemale ? 11.8f : 11.5f), SeatZ + 6.5f);

        const FVector Ankle = ComputeAnkleTargetCm(SideF, bIsPod, bFemale, SeatedBlend, SpeedBar, ShiftY, SeatZ,
                                                   GroundspeedMs, StridePhase, bCrashed);

        // Forward knee pole hint
        const FVector KneePole(34.0f, SideF * 8.0f, 18.0f);
        const FVector Knee = SolveTwoBoneIK(Hip, Ankle, 43.0f, 42.0f, KneePole);

        const float LegScale = bFemale ? 0.88f : 1.0f;
        // Always render thighs & knees (visible entering pod in Pod harness, and full legs in Open harness / standing!)
        if (!bBootsOnly)
        {
            FabricBuf.AddEllipsoid(Hip, FVector(7.2f, 6.8f, 6.8f) * LegScale, 10, 6, PantsMain);
            FabricBuf.AddTube(Hip, Knee, 7.8f * LegScale, 5.8f * LegScale, 10, PantsMain, PantsMain, true);
            // Sculpted knee joint + dark reinforced knee pad
            AccentBuf.AddEllipsoid(Knee + FVector(1.2f, 0.0f, 0.5f), FVector(5.6f, 5.4f, 5.8f) * LegScale, 10, 6, KneePad);
        }

        // Render lower legs (shins/calves) & detailed mountain flying boots whenever standing OR in open harness!
        if (!bIsPod || SeatedBlend < 0.35f)
        {
            const FVector ShinDir = (Ankle - Knee).GetSafeNormal();
            const FVector BootTop = Ankle - ShinDir * 7.5f;
            if (!bBootsOnly) FabricBuf.AddTube(Knee, BootTop, 5.6f * LegScale, 4.2f * LegScale, 10, PantsMain, PantsMain, true);

            // Detailed Mountain / Paragliding Boot (ankle collar, upper, toe box, Vibram lug sole)
            const FVector FootFwd = FMath::Lerp(FVector(1.0f, 0.0f, 0.0f),
                                                FVector(0.55f, 0.0f, 0.84f), SeatedBlend * (bIsPod ? 0.85f : 0.45f)).GetSafeNormal();
            const FVector FootDown = FVector::CrossProduct(FVector::RightVector, FootFwd).GetSafeNormal();

            if (bBootsOnly)
            {
                // Mid-height boot: rounded sections from heel to toe on a flat lugged sole.
                struct FSection { float Along, HalfWidth, Top; };
                static const FSection Sections[] = {
                    {-6.6f, 0.4f, 2.0f}, {-6.2f, 2.6f, 5.0f}, {-4.5f, 3.6f, 7.5f}, {-1.0f, 3.9f, 8.5f},
                    {3.0f, 3.9f, 8.0f}, {7.0f, 4.3f, 6.2f}, {11.0f, 4.8f, 5.0f}, {14.5f, 4.5f, 4.4f},
                    {17.2f, 3.2f, 3.4f}, {18.6f, 0.4f, 1.6f}};
                constexpr int32 Around = 20;
                const FVector Side = FVector::RightVector;
                const FVector Ground = Ankle + FootDown * 7.0f;
                const FColor Leather = bFemale ? FColor(9, 10, 13, 255) : FColor(12, 9, 7, 255);
                const float Len = BootLen / 15.5f;
                TArray<FVector> Upper, Sole;
                TArray<FColor> UpperCol, SoleCol;
                for (const FSection& Section : Sections)
                {
                    for (int32 K = 0; K < Around; ++K)
                    {
                        float Sin, Cos;
                        FMath::SinCos(&Sin, &Cos, UE_TWO_PI * K / Around);
                        const FVector Spine = Ground + FootFwd * (Section.Along * Len);
                        Upper.Add(Spine + Side * (Cos * Section.HalfWidth * LegScale) -
                                  FootDown * (Section.Top * 0.5f * (1.0f + Sin)));
                        UpperCol.Add(Leather);
                        Sole.Add(Spine + Side * (FMath::Sign(Cos) * FMath::Pow(FMath::Abs(Cos), 0.5f) * (Section.HalfWidth + 0.35f) * LegScale) -
                                 FootDown * (0.9f * FMath::Sign(Sin) * FMath::Pow(FMath::Abs(Sin), 0.5f)));
                        SoleCol.Add(FColor(4, 4, 5, 255));
                    }
                }
                AccentBuf.AddSkin(Upper, UpperCol, UE_ARRAY_COUNT(Sections), Around);
                AccentBuf.AddSkin(Sole, SoleCol, UE_ARRAY_COUNT(Sections), Around);
                // The shaft goes up inside the trouser leg.
                AccentBuf.AddTube(Ankle - ShinDir * 11.0f, Ankle + FootDown * 3.0f, 4.6f * LegScale, 4.3f * LegScale,
                                  16, Leather, Leather, true);
                continue;
            }

            // Ankle cuff & boot shaft
            AccentBuf.AddTube(BootTop, Ankle, 4.6f * LegScale, 4.4f * LegScale, 10, BootUpper, BootUpper, true);
            // Heel counter
            const FVector Heel = Ankle - FootFwd * (3.8f * LegScale) + FootDown * 2.5f;
            const FVector Toe = Ankle + FootFwd * BootLen + FootDown * 3.0f;
            AccentBuf.AddTube(Heel, Toe, 4.4f * LegScale, 3.6f * LegScale, 10, BootUpper, BootUpper, true);
            AccentBuf.AddEllipsoid(Toe, FVector(4.0f, 4.2f, 3.2f) * LegScale, 8, 6, BootUpper);
            // Rugged Vibram lug sole underneath
            const FRotator BootRot = FRotationMatrix::MakeFromXZ(FootFwd, -FootDown).Rotator();
            const FVector SoleCenter = FMath::Lerp(Heel, Toe, 0.52f) + FootDown * 3.2f;
            AccentBuf.AddOrientedBox(SoleCenter, FVector(BootLen * 0.74f, 4.8f * LegScale, 1.3f), BootRot, BootSole);
        }
    }

    if (!bBootsOnly)
    {
        for (FColor& Col : FabricBuf.C) Col = WindSimGear::Linear(Col);
        for (FColor& Col : AccentBuf.C) Col = WindSimGear::Linear(Col);
    }

    TArray<FProcMeshTangent> EmptyTangents;
    // The hands move almost every frame. Reuse the GPU buffers unless the topology changed.
    const int32 FabricCount = bBootsOnly ? 0 : FabricBuf.V.Num();
    if (FabricCount == PilotVertexCount[0] && AccentBuf.V.Num() == PilotVertexCount[1] &&
        PilotBodyMesh->GetNumSections() > 1)
    {
        if (FabricCount > 0) PilotBodyMesh->UpdateMeshSection(0, FabricBuf.V, FabricBuf.N, FabricBuf.UV, FabricBuf.C, EmptyTangents);
        PilotBodyMesh->UpdateMeshSection(1, AccentBuf.V, AccentBuf.N, AccentBuf.UV, AccentBuf.C, EmptyTangents);
        return;
    }
    PilotVertexCount[0] = FabricCount;
    PilotVertexCount[1] = AccentBuf.V.Num();
    PilotBodyMesh->ClearAllMeshSections();
    if (bBootsOnly && AccentBuf.V.IsEmpty())
    {
        return;
    }
    if (!bBootsOnly) PilotBodyMesh->CreateMeshSection(0, FabricBuf.V, FabricBuf.T, FabricBuf.N, FabricBuf.UV, FabricBuf.C, EmptyTangents, false);
    PilotBodyMesh->CreateMeshSection(1, AccentBuf.V, AccentBuf.T, AccentBuf.N, AccentBuf.UV, AccentBuf.C, EmptyTangents, false);
}

void UWindSimHarnessComponent::RebuildExternalHeadGeometry(float WeightShift)
{
    if (ExternalHeadMesh == nullptr)
    {
        return;
    }

    FHarnessMeshBuf NeckBuf;
    FHarnessMeshBuf HelmetVisorBuf;

    const float ShiftY = WeightShift * 9.5f;
    const bool bFemale = (PilotGender == EWindSimPilotGender::Female);
    const FColor NeckGaiterColor = bFemale ? FColor(44, 62, 74, 255) : FColor(34, 38, 46, 255);
    const FColor HelmetShellColor = bFemale ? FColor(246, 238, 244, 255) : FColor(238, 240, 244, 255);
    const FColor HelmetTrimColor = FColor(240, 88, 122, 255);
    const FColor HairColor = FColor(68, 42, 28, 255);
    const FColor VisorColor(22, 26, 38, 255);

    if (bCustomPilotNeedsGear)
    {
        // Full-face helmet and a gaiter that widens into the jacket collar. The pilot has no face
        // mesh, so the visor and the chin bar cover everything.
        constexpr int32 Around = 48;
        constexpr int32 Rings = 30;
        const float Size = bFemale ? 0.95f : 1.0f;
        const FColor Accent = bFemale ? HelmetTrimColor : FColor(214, 62, 24, 255);
        // Vertex colours are linear here, so dark parts need very low values.
        const FColor Seal(3, 3, 4, 255);
        const FColor Tint(5, 6, 9, 255);
        const FColor Fleece = bFemale ? FColor(10, 17, 22, 255) : FColor(8, 9, 12, 255);
        const FVector Centre(-3.5f, ShiftY, 1.5f);
        TArray<FVector> Shell;
        TArray<FColor> ShellCol;
        for (int32 R = 0; R < Rings; ++R)
        {
            // From the crown down to the neck opening.
            const float Elevation = FMath::Lerp(89.5f, -58.0f, static_cast<float>(R) / (Rings - 1));
            for (int32 K = 0; K < Around; ++K)
            {
                const float Azimuth = -180.0f + 360.0f * K / Around;
                float SinE, CosE, SinA, CosA;
                FMath::SinCos(&SinE, &CosE, FMath::DegreesToRadians(Elevation));
                FMath::SinCos(&SinA, &CosA, FMath::DegreesToRadians(Azimuth));
                FVector P(CosE * CosA * 13.2f, CosE * SinA * 11.6f, SinE * (SinE > 0.0f ? 13.0f : 14.5f));
                // Chin bar in front, a slight tail behind.
                const float Low = FMath::SmoothStep(5.0f, -30.0f, Elevation);
                P.X += 3.6f * Low * FMath::Square(FMath::Max(CosA, 0.0f));
                P.X -= 1.6f * FMath::Max(-CosA, 0.0f) * FMath::Max(0.0f, 1.0f - FMath::Abs(Elevation - 15.0f) / 40.0f);

                const float Side = FMath::Abs(Azimuth) / 74.0f;
                const float Mid = 4.0f + 4.0f * Side * Side;
                const float HalfOpen = 21.0f * FMath::Sqrt(FMath::Max(0.0f, 1.0f - FMath::Pow(Side, 4.0f)));
                const float FromEdge = HalfOpen - FMath::Abs(Elevation - Mid);
                FColor Col = HelmetShellColor;
                if (Side < 1.0f && FromEdge > 0.0f)
                {
                    Col = FromEdge < 3.5f ? Seal : Tint;
                    P *= FromEdge < 3.5f ? 0.985f : 1.01f;
                }
                else if (Elevation > 38.0f && FMath::Abs(P.Y) < 2.2f)
                {
                    Col = Accent;
                }
                else if (Elevation < -50.0f)
                {
                    Col = Seal;
                }
                Shell.Add(Centre + P * Size);
                ShellCol.Add(Col);
            }
        }
        HelmetVisorBuf.AddSkin(Shell, ShellCol, Rings, Around);

        struct FRing { float X, Z, Rx, Ry; };
        static const FRing Gaiter[] = {{-7.5f, -25.0f, 8.6f, 10.5f}, {-7.0f, -21.0f, 7.8f, 8.8f},
                                       {-6.2f, -17.5f, 7.0f, 7.4f}, {-5.6f, -14.5f, 7.1f, 7.2f},
                                       {-5.0f, -11.5f, 6.9f, 7.0f}, {-4.4f, -6.0f, 7.0f, 7.0f}};
        TArray<FVector> Neck;
        TArray<FColor> NeckCol;
        for (const FRing& Ring : Gaiter)
        {
            for (int32 K = 0; K < Around; ++K)
            {
                float Sin, Cos;
                FMath::SinCos(&Sin, &Cos, UE_TWO_PI * K / Around);
                const float Fold = 1.0f + 0.025f * FMath::Sin(3.0f * UE_TWO_PI * K / Around + Ring.Z);
                Neck.Add(FVector(Ring.X + Cos * Ring.Rx * Fold * Size, ShiftY + Sin * Ring.Ry * Fold * Size, Ring.Z));
                NeckCol.Add(Fleece);
            }
        }
        NeckBuf.AddSkin(Neck, NeckCol, UE_ARRAY_COUNT(Gaiter), Around);

        const TArray<FProcMeshTangent> NoTangents;
        ExternalHeadMesh->CreateMeshSection(0, NeckBuf.V, NeckBuf.T, NeckBuf.N, NeckBuf.UV, NeckBuf.C, NoTangents, false);
        ExternalHeadMesh->CreateMeshSection(1, HelmetVisorBuf.V, HelmetVisorBuf.T, HelmetVisorBuf.N, HelmetVisorBuf.UV, HelmetVisorBuf.C, NoTangents, false);
        return;
    }

    // Neck gaiter connecting collar to helmet base
    NeckBuf.AddTube(FVector(-6.0f, ShiftY, -18.5f), FVector(-4.5f, ShiftY, -6.5f),
                    bFemale ? 4.9f : 5.8f, bFemale ? 4.6f : 5.4f, 10, NeckGaiterColor, NeckGaiterColor, true);

    // Aerodynamic paragliding helmet + dark tinted visor (only visible in external camera)
    const float HelmetScale = bFemale ? 0.93f : 1.0f;
    HelmetVisorBuf.AddEllipsoid(FVector(-4.0f, ShiftY, 2.5f), FVector(13.5f, 11.2f, 12.2f) * HelmetScale, 14, 10, HelmetShellColor);
    HelmetVisorBuf.AddEllipsoid(FVector(5.0f, ShiftY, 1.0f), FVector(6.4f, 9.4f, 5.0f) * HelmetScale, 10, 6, VisorColor);

    if (bFemale)
    {
        // Subtle coral side accent stripe + sculpted ponytail emerging behind helmet base
        HelmetVisorBuf.AddStrap(FVector(-12.0f, ShiftY, 10.5f), FVector(3.5f, ShiftY, 11.8f),
                                2.2f, 0.8f, FVector::RightVector, HelmetTrimColor);
        NeckBuf.AddEllipsoid(FVector(-15.5f, ShiftY, -3.5f), FVector(3.4f, 3.0f, 3.0f), 8, 6, HairColor);
        NeckBuf.AddTube(FVector(-16.2f, ShiftY, -4.5f), FVector(-20.5f, ShiftY, -17.5f),
                        3.0f, 1.6f, 8, HairColor, HairColor, true);
    }

    for (FColor& Col : NeckBuf.C) Col = WindSimGear::Linear(Col);
    for (FColor& Col : HelmetVisorBuf.C) Col = WindSimGear::Linear(Col);
    TArray<FProcMeshTangent> EmptyTangents;
    ExternalHeadMesh->CreateMeshSection(0, NeckBuf.V, NeckBuf.T, NeckBuf.N, NeckBuf.UV, NeckBuf.C, EmptyTangents, false);
    ExternalHeadMesh->CreateMeshSection(1, HelmetVisorBuf.V, HelmetVisorBuf.T, HelmetVisorBuf.N, HelmetVisorBuf.UV, HelmetVisorBuf.C, EmptyTangents, false);
}
