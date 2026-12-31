#include "WindSimCanopyComponent.h"

#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"
#include "WindSimGearMesh.h"

namespace
{
    /** Point of the riser set: offset from the carabiner, tilted back with the wing on the ground. */
    FVector RiserPointCm(double Side, const FVector& Offset, float BackTiltRad)
    {
        const double CosT = FMath::Cos(BackTiltRad);
        const double SinT = FMath::Sin(BackTiltRad);
        return UWindSimCanopyComponent::RiserAnchor(Side) + FVector(
            Offset.X * CosT - Offset.Z * SinT, Offset.Y, Offset.X * SinT + Offset.Z * CosT);
    }
    // Folding hinge of the big ears, as a fraction of the half span (estimate).
    constexpr float EarHingeS = 0.72f;
    // The tips lie flat under the wing, which flattens inwards: 174 degrees around a rounded fold of this arc length. Its
    // diameter (about 36 cm) leaves room for the lower skins of both layers (estimates).
    constexpr float EarFoldRad = 3.03f;
    constexpr float EarFoldArcCm = 54.0f;

    constexpr int32 ChordSamples = FWindSimCanopyShape::ChordSamples;
    constexpr int32 ColumnsPerCell = FWindSimCanopyShape::ColumnsPerCell;

    FLinearColor BlendColor(const FLinearColor& A, const FLinearColor& B, float Alpha)
    {
        return FMath::Lerp(A, B, FMath::Clamp(Alpha, 0.0f, 1.0f));
    }

    float SmoothEdge(float Edge0, float Edge1, float X)
    {
        const float T = FMath::Clamp((X - Edge0) / FMath::Max(1e-5f, Edge1 - Edge0), 0.0f, 1.0f);
        return T * T * (3.0f - 2.0f * T);
    }

    // Size of the drawing on the wing, in metres. Fixed, so the map is the same on every wing that uses it.
    constexpr float LiveryHalfSpanM = 5.7f;
    constexpr float LiveryChordM = 2.3f;

    /** Height of the relief drawn on the contour livery, about 0 to 1. X along the span, Y from the leading edge. */
    float LiveryRelief(float X, float Y)
    {
        struct FHill { float X, Y, RadiusX, RadiusY, Height; };
        static constexpr FHill Hills[] = {
            {-4.3f, 1.50f, 1.50f, 0.75f, 0.80f},
            {-2.2f, 0.55f, 1.30f, 0.65f, 0.70f},
            {0.4f, 1.55f, 1.50f, 0.60f, 0.52f},
            {2.7f, 0.95f, 1.25f, 0.85f, 1.00f},
            {4.9f, 1.60f, 0.90f, 0.70f, 0.62f},
        };
        float H = 0.0f;
        for (const FHill& Hill : Hills)
        {
            const float Dx = X - Hill.X;
            const float Dy = Y - Hill.Y - 0.18f * Dx;
            H += Hill.Height * FMath::Exp(-FMath::Square(Dx / Hill.RadiusX) - FMath::Square(Dy / Hill.RadiusY));
        }
        return H;
    }

    FColor EvalLiveryPixel(const FWindSimGliderVisualSpec& Spec, float S, float Ct, bool bUpper)
    {
        const float AbsS = FMath::Abs(S);
        const FLinearColor UpperBase(Spec.UpperBaseColor);
        const FLinearColor LowerBase(Spec.LowerBaseColor);
        const FLinearColor Accent1(Spec.AccentPrimaryColor);
        const FLinearColor Accent2(Spec.AccentSecondaryColor);
        const FLinearColor LeCol(Spec.LeadingEdgeColor);
        const FLinearColor TipCol(Spec.TipColor);
        const FLinearColor IntakeCol(Spec.IntakeInteriorColor);

        FLinearColor Col = bUpper ? UpperBase : LowerBase;
        const int32 Cell = FMath::Clamp(FMath::FloorToInt32(0.5f * (S + 1.0f) * Spec.Cells), 0, Spec.Cells - 1);
        const bool bOpenCell = FWindSimCanopyShape::IsOpenCell(Spec, Cell, Spec.Cells);

        if (Spec.LiveryPattern == TEXT("contour_map"))
        {
            // A relief map across the whole wing, the same on both skins: valleys, slopes and summits in flat
            // colours, with contour lines. Drawn for this project, not after a real place or a commercial wing.
            const float X = S * LiveryHalfSpanM;
            const float Y = Ct * LiveryChordM;
            const float H = LiveryRelief(X, Y);
            constexpr float StepM = 0.01f;
            const float Slope = FMath::Sqrt(FMath::Square(LiveryRelief(X + StepM, Y) - H) +
                                            FMath::Square(LiveryRelief(X, Y + StepM) - H)) / StepM;
            Col = BlendColor(Col, TipCol, SmoothEdge(0.36f, 0.39f, H));
            Col = BlendColor(Col, Accent1, SmoothEdge(0.735f, 0.765f, H));

            // Eight lines from bottom to top, every third one wider. Dividing by the slope keeps their width in metres.
            const float Level = H * 8.0f;
            const int32 Line = FMath::RoundToInt32(Level);
            const float DistM = FMath::Abs(Level - Line) / FMath::Max(8.0f * Slope, 1.6f);
            const float HalfWidthM = Line % 3 == 0 ? 0.032f : 0.018f;
            const float InLine = Line > 0 ? 1.0f - SmoothEdge(HalfWidthM - 0.008f, HalfWidthM + 0.008f, DistM) : 0.0f;
            Col = BlendColor(Col, Accent2, InLine * 0.9f);

            // The mouth is a hole in the skin. Its texels colour the inside of the cell and the lip.
            if (!bUpper && bOpenCell)
            {
                const float MouthMask = SmoothEdge(Spec.SharknoseIntakeStart - 0.005f, Spec.SharknoseIntakeStart + 0.008f, Ct) *
                                        (1.0f - SmoothEdge(Spec.SharknoseIntakeEnd - 0.010f, Spec.SharknoseIntakeEnd + 0.008f, Ct));
                Col = BlendColor(Col, IntakeCol, MouthMask * 0.88f);
            }
        }
        else if (Spec.LiveryPattern == TEXT("swept_panels"))
        {
            // Large flat colours with a ribbon swept from the trailing edge to the tip of the leading edge, and a
            // panel outside it. Drawn for this project: the taste of a modern light wing, not the drawing of one.
            const float Swept = 0.44f + 0.46f * FMath::Pow(1.0f - Ct, 1.25f);
            const float RibbonHalf = 0.012f + 0.070f * Ct;
            const float Ribbon = 1.0f - SmoothEdge(RibbonHalf - 0.003f, RibbonHalf + 0.003f, FMath::Abs(AbsS - Swept));
            const float PanelIn = Swept + RibbonHalf + 0.045f;
            const float PanelOut = PanelIn + 0.27f * FMath::Clamp((Ct - 0.30f) / 0.70f, 0.0f, 1.0f);
            const float Panel = SmoothEdge(PanelIn - 0.003f, PanelIn + 0.003f, AbsS) *
                                (1.0f - SmoothEdge(PanelOut - 0.003f, PanelOut + 0.003f, AbsS)) * SmoothEdge(0.30f, 0.32f, Ct);
            // The lower skin is pale, so the panel is dark there.
            Col = BlendColor(Col, bUpper ? Accent2 : UpperBase, Panel);
            Col = BlendColor(Col, Accent1, Ribbon);
            Col = BlendColor(Col, LeCol, 1.0f - SmoothEdge(0.030f, 0.036f, Ct));
            Col = BlendColor(Col, TipCol, SmoothEdge(0.965f, 0.972f, AbsS));
            if (!bUpper && bOpenCell)
            {
                const float MouthMask = SmoothEdge(Spec.SharknoseIntakeStart - 0.005f, Spec.SharknoseIntakeStart + 0.008f, Ct) *
                                        (1.0f - SmoothEdge(Spec.SharknoseIntakeEnd - 0.010f, Spec.SharknoseIntakeEnd + 0.008f, Ct));
                Col = BlendColor(Col, IntakeCol, MouthMask * 0.88f);
            }
        }
        else
        {
            // Clean classic banded livery (e.g. Generic EN-B P0 Provence)
            const float LeBand = 1.0f - SmoothEdge(0.22f, 0.25f, Ct);
            const float TipBand = SmoothEdge(0.72f, 0.75f, AbsS);
            Col = BlendColor(Col, TipCol, TipBand);
            Col = BlendColor(Col, LeCol, LeBand);
            if (!bUpper && bOpenCell)
            {
                const float MouthMask = SmoothEdge(Spec.SharknoseIntakeStart, Spec.SharknoseIntakeStart + 0.01f, Ct) *
                                        (1.0f - SmoothEdge(Spec.SharknoseIntakeEnd - 0.01f, Spec.SharknoseIntakeEnd + 0.008f, Ct));
                Col = BlendColor(Col, IntakeCol, MouthMask * 0.85f);
            }
        }

        // --- Universal hyper-real structural ripstop details across all gliders ---
        const float CellCoord = 0.5f * (S + 1.0f) * static_cast<float>(Spec.Cells);
        const float CellFrac = FMath::Frac(CellCoord);
        const float DistToRib = FMath::Min(CellFrac, 1.0f - CellFrac);

        // 1. Crisp internal structural rib seam line along every cell wall
        const float RibSeam = 1.0f - SmoothEdge(0.018f, 0.055f, DistToRib);
        // Soft ambient crease right beside each rib
        const float RibShadow = 1.0f - SmoothEdge(0.04f, 0.16f, DistToRib);
        // Subtle internal diagonal V-rib shadow visible through sunlit lower surface
        const float DiagRibDist = FMath::Abs(CellFrac - 0.5f);
        const float DiagShadow = (!bUpper) ? (1.0f - SmoothEdge(0.02f, 0.09f, DiagRibDist)) * 0.10f * SmoothEdge(0.12f, 0.25f, Ct) * (1.0f - SmoothEdge(0.65f, 0.82f, Ct)) : 0.0f;

        // 2. Chordwise panel shaping seams (3DL nose seam, mid-chord seam, trailing-edge mini-rib seam)
        const float Seam3DL = 1.0f - SmoothEdge(0.002f, 0.008f, FMath::Abs(Ct - 0.125f));
        const float SeamMid = 1.0f - SmoothEdge(0.002f, 0.007f, FMath::Abs(Ct - 0.48f));
        const float SeamTE = 1.0f - SmoothEdge(0.002f, 0.007f, FMath::Abs(Ct - 0.87f));
        // Mini-rib half-cell stitch near trailing edge
        const float MiniRib = (Ct > 0.86f) ? (1.0f - SmoothEdge(0.02f, 0.06f, FMath::Abs(CellFrac - 0.5f))) * 0.16f : 0.0f;

        // 3. Subtle Porcher Skytex ripstop nylon micro-grid weave
        const float GridU = FMath::Abs(FMath::Sin(CellCoord * PI * 14.0f));
        const float GridV = FMath::Abs(FMath::Sin(Ct * PI * 190.0f));
        const float Ripstop = 1.0f - 0.025f * ((GridU > 0.92f || GridV > 0.92f) ? 1.0f : 0.0f);

        const float Shade = FMath::Clamp(
            (1.0f - Spec.RibSeamDarken * RibSeam - 0.07f * RibShadow - DiagShadow -
             0.11f * Seam3DL - 0.08f * SeamMid - 0.09f * SeamTE - MiniRib) * Ripstop,
            0.35f, 1.05f);

        // Subtle sunlit translucency brightness boost on the center undersurface
        const float BacklitLift = (!bUpper && Ct > 0.12f && Ct < 0.92f) ? 1.06f : 1.0f;

        Col.R = FMath::Clamp(Col.R * Shade * BacklitLift, 0.0f, 1.0f);
        Col.G = FMath::Clamp(Col.G * Shade * BacklitLift, 0.0f, 1.0f);
        Col.B = FMath::Clamp(Col.B * Shade * BacklitLift, 0.0f, 1.0f);
        return Col.ToFColor(true);
    }
}

/** Straps and fittings between the carabiners and the lines, with the pose they were made for. */
struct FWindSimRiserShape
{
    WindSimGear::FMeshBuf Fabric;
    WindSimGear::FMeshBuf Hardware;
    FVector BrakePulley[2];
    FVector Pull[2];
    float Tilt = 0.0f;
    float SpeedBar = 0.0f;
    float WeightShift = 0.0f;
};

UWindSimCanopyComponent::UWindSimCanopyComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UWindSimCanopyComponent::OnRegister()
{
    Super::OnRegister();

    AActor* Owner = GetOwner();
    if (Owner == nullptr)
    {
        return;
    }

    if (CanopyMesh == nullptr)
    {
        CanopyMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("WindSimCanopyMesh"));
        CanopyMesh->SetupAttachment(this);
        CanopyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        CanopyMesh->SetCastShadow(true);
        CanopyMesh->bUseAsyncCooking = false;
        CanopyMesh->RegisterComponent();
    }

    if (RiggingMesh == nullptr)
    {
        RiggingMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("WindSimLinesMesh"));
        RiggingMesh->SetupAttachment(this);
        RiggingMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        RiggingMesh->SetCastShadow(false);
        RiggingMesh->bUseAsyncCooking = false;
        RiggingMesh->RegisterComponent();
    }

    if (ReserveMesh == nullptr)
    {
        ReserveMesh = NewObject<UProceduralMeshComponent>(Owner, TEXT("WindSimReserveMesh"));
        ReserveMesh->SetupAttachment(this);
        ReserveMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ReserveMesh->SetCastShadow(true);
        ReserveMesh->bUseAsyncCooking = false;
        ReserveMesh->SetVisibility(false);
        ReserveMesh->RegisterComponent();
    }

    EnsureMaterialsAndTexture();

    if (!bGeometryBuilt)
    {
        RebuildCanopyGeometry(0.12f, 0.12f, 0.0f, EWindSimFlightPhase::Airborne, 1.0f,
                              0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    }
}

void UWindSimCanopyComponent::EnsureMaterialsAndTexture()
{
    if (LiveryTexture == nullptr)
    {
        RebuildLiveryTexture();
    }

    if (CanopyMesh != nullptr)
    {
        if (CanopyMaterialInst == nullptr)
        {
            UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Generated/Equipment/M_ParagliderFabric.M_ParagliderFabric"));
            if (BaseMat != nullptr)
            {
                CanopyMaterialInst = UMaterialInstanceDynamic::Create(BaseMat, this);
            }
        }

        if (CanopyMaterialInst != nullptr)
        {
            if (LiveryTexture != nullptr)
            {
                CanopyMaterialInst->SetTextureParameterValue(FName(TEXT("LiveryTexture")), LiveryTexture);
            }
            CanopyMaterialInst->SetScalarParameterValue(FName(TEXT("SubsurfaceStrength")), ActiveSpec.SubsurfaceStrength);
            CanopyMaterialInst->SetScalarParameterValue(FName(TEXT("Roughness")), ActiveSpec.Roughness);
            CanopyMaterialInst->SetScalarParameterValue(FName(TEXT("Specular")), 0.48f);
            CanopyMesh->SetMaterial(0, CanopyMaterialInst);
        }
        else if (UMaterialInterface* FallbackMat = LoadObject<UMaterialInterface>(
                     nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor")))
        {
            CanopyMesh->SetMaterial(0, FallbackMat);
        }
    }

    if (RiggingMesh != nullptr)
    {
        UMaterialInterface* HarnessBaseMat = LoadObject<UMaterialInterface>(
            nullptr, TEXT("/Game/Generated/Equipment/M_HarnessFabric.M_HarnessFabric"));
        if (HarnessBaseMat != nullptr)
        {
            if (LinesMaterialInst == nullptr)
            {
                LinesMaterialInst = UMaterialInstanceDynamic::Create(HarnessBaseMat, this);
                LinesMaterialInst->SetScalarParameterValue(FName(TEXT("Metallic")), 0.0f);
                LinesMaterialInst->SetScalarParameterValue(FName(TEXT("Roughness")), 0.56f);
                LinesMaterialInst->SetScalarParameterValue(FName(TEXT("Specular")), 0.35f);
                LinesMaterialInst->SetScalarParameterValue(FName(TEXT("Weave")), 1.0f);
            }
            if (HardwareMaterialInst == nullptr)
            {
                HardwareMaterialInst = UMaterialInstanceDynamic::Create(HarnessBaseMat, this);
                HardwareMaterialInst->SetScalarParameterValue(FName(TEXT("Metallic")), 0.88f);
                HardwareMaterialInst->SetScalarParameterValue(FName(TEXT("Roughness")), 0.22f);
                HardwareMaterialInst->SetScalarParameterValue(FName(TEXT("Specular")), 0.65f);
            }
            RiggingMesh->SetMaterial(0, LinesMaterialInst);
            RiggingMesh->SetMaterial(1, HardwareMaterialInst);
        }
        else if (UMaterialInterface* FallbackMat = LoadObject<UMaterialInterface>(
                     nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor")))
        {
            RiggingMesh->SetMaterial(0, FallbackMat);
            RiggingMesh->SetMaterial(1, FallbackMat);
        }
    }
}

void UWindSimCanopyComponent::RebuildLiveryTexture()
{
    constexpr int32 TexW = 2048;
    constexpr int32 TexH = 512;

    if (LiveryTexture == nullptr)
    {
        LiveryTexture = UTexture2D::CreateTransient(TexW, TexH, PF_B8G8R8A8);
        if (LiveryTexture == nullptr)
        {
            return;
        }
        LiveryTexture->SRGB = true;
        LiveryTexture->AddressX = TA_Clamp;
        LiveryTexture->AddressY = TA_Clamp;
        LiveryTexture->Filter = TF_Trilinear;
        LiveryTexture->CompressionSettings = TC_Default;
    }

    FTexturePlatformData* PlatformData = LiveryTexture->GetPlatformData();
    if (PlatformData == nullptr || PlatformData->Mips.Num() == 0)
    {
        return;
    }

    FTexture2DMipMap& Mip = PlatformData->Mips[0];
    uint8* Dest = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
    if (Dest != nullptr)
    {
        const int32 HalfH = TexH / 2;
        for (int32 Y = 0; Y < TexH; ++Y)
        {
            const bool bUpper = (Y < HalfH);
            const float Ct = bUpper
                ? (static_cast<float>(Y) / static_cast<float>(HalfH - 1))
                : (static_cast<float>(Y - HalfH) / static_cast<float>(HalfH - 1));
            for (int32 X = 0; X < TexW; ++X)
            {
                const float U = static_cast<float>(X) / static_cast<float>(TexW - 1);
                const float S = -1.0f + 2.0f * U;
                const FColor Px = EvalLiveryPixel(ActiveSpec, S, Ct, bUpper);
                const int32 Idx = (Y * TexW + X) * 4;
                Dest[Idx + 0] = Px.B;
                Dest[Idx + 1] = Px.G;
                Dest[Idx + 2] = Px.R;
                Dest[Idx + 3] = 255;
            }
        }
        Mip.BulkData.Unlock();
        LiveryTexture->UpdateResource();
    }

    if (CanopyMaterialInst != nullptr)
    {
        CanopyMaterialInst->SetTextureParameterValue(FName(TEXT("LiveryTexture")), LiveryTexture);
        CanopyMaterialInst->SetScalarParameterValue(FName(TEXT("SubsurfaceStrength")), ActiveSpec.SubsurfaceStrength);
        CanopyMaterialInst->SetScalarParameterValue(FName(TEXT("Roughness")), ActiveSpec.Roughness);
    }
}

void UWindSimCanopyComponent::ApplyGliderSpec(const FWindSimGliderVisualSpec& NewSpec)
{
    ActiveSpec = NewSpec;
    Risers.Reset();
    bTopologyCreated = false;
    bGeometryBuilt = false;
    RebuildLiveryTexture();
    EnsureMaterialsAndTexture();

    if (CanopyMesh != nullptr)
    {
        RebuildCanopyGeometry(
            FMath::Max(LastLeftBrake, 0.0f),
            FMath::Max(LastRightBrake, 0.0f),
            FMath::Max(LastSpeedBar, 0.0f),
            LastPhase,
            (LastInflationProgress < 0.0f) ? 1.0f : LastInflationProgress,
            LastCanopyPitchDeg,
            LastCanopyRollDeg,
            LastWeightShift,
            LastLeftCollapse,
            LastRightCollapse,
            LastCanopySurgeDeg);
    }
}

void UWindSimCanopyComponent::SetCanopyVisible(bool bInVisible)
{
    SetVisibility(bInVisible, true);
    if (CanopyMesh != nullptr)
    {
        CanopyMesh->SetVisibility(bInVisible);
    }
    if (RiggingMesh != nullptr)
    {
        RiggingMesh->SetVisibility(bInVisible);
    }
    UpdateReserveMesh();
}

void UWindSimCanopyComponent::GetOuterARiserCm(double Side, FVector& OutLow, FVector& OutHigh) const
{
    OutLow = RiserPointCm(Side, FVector(0.0, Side * 1.2, 9.0), LastTiltRad);
    const FVector Top = RiserPointCm(Side, FVector(7.0, Side * 5.2, ActiveSpec.RiserLengthM * 100.0), LastTiltRad);
    OutHigh = Top + (Top - OutLow).GetSafeNormal() * 25.0;
}

FVector UWindSimCanopyComponent::GetOuterARiserGripCm(double Side) const
{
    FVector Low, High;
    GetOuterARiserCm(Side, Low, High);
    return FMath::Lerp(Low, High, 0.18) + OuterARiserPullCm[Side < 0.0 ? 0 : 1];
}

void UWindSimCanopyComponent::SetOuterARiserPull(double Side, const FVector& PullCm)
{
    FVector& Pull = OuterARiserPullCm[Side < 0.0 ? 0 : 1];
    const FVector Wanted = PullCm.GetClampedToMaxSize(35.0);
    if (!Pull.Equals(Wanted, 0.3) || (Wanted.IsZero() && !Pull.IsZero()))
    {
        Pull = Wanted;
        bToggleMoved = true;
    }
}

void UWindSimCanopyComponent::SetManoeuvreState(float BigEars, float BStall, float Reserve,
                                                float StallLeft, float StallRight)
{
    StallLeft = FMath::Clamp(StallLeft, 0.0f, 1.0f);
    StallRight = FMath::Clamp(StallRight, 0.0f, 1.0f);
    BigEars = FMath::Clamp(BigEars, 0.0f, 1.0f);
    BStall = FMath::Clamp(BStall, 0.0f, 1.0f);
    Reserve = FMath::Clamp(Reserve, 0.0f, 1.0f);
    if (FMath::Abs(BigEars - BigEarsShown) > 0.005f || FMath::Abs(BStall - BStallShown) > 0.005f ||
        FMath::Abs(Reserve - ReserveShown) > 0.005f || (Reserve <= 0.0f && ReserveShown > 0.0f) ||
        FMath::Abs(StallLeft - StallLeftShown) > 0.005f || FMath::Abs(StallRight - StallRightShown) > 0.005f)
    {
        StallLeftShown = StallLeft;
        StallRightShown = StallRight;
        BigEarsShown = BigEars;
        BStallShown = BStall;
        ReserveShown = Reserve;
        bManoeuvreMoved = true;
    }
    UpdateReserveMesh();
}

void UWindSimCanopyComponent::SetWingHeading(float YawDeg, float DeltaSeconds)
{
    YawDeg = FMath::UnwindDegrees(YawDeg);
    if (FMath::Abs(FMath::FindDeltaAngleDegrees(YawDeg, WingYawDeg)) > 0.4f || (YawDeg == 0.0f && WingYawDeg != 0.0f))
    {
        WingYawDeg = YawDeg;
        bManoeuvreMoved = true;
    }
    if (LiftoffTiltDeg != 0.0f)
    {
        LiftoffTiltDeg *= FMath::Exp(-FMath::Max(0.0f, DeltaSeconds) / 0.35f);
        if (FMath::Abs(LiftoffTiltDeg) < 0.1f) LiftoffTiltDeg = 0.0f;
        bManoeuvreMoved = true;
    }
}

FVector UWindSimCanopyComponent::GetLeadingEdgeCm() const
{
    const int32 Middle = (Shape.Columns.Num() / 2) * ChordSamples;
    return CachedVerts.IsValidIndex(Middle) ? CachedVerts[Middle] : FVector::ZeroVector;
}

float UWindSimCanopyComponent::GroundRiseAt(float X, float Y) const
{
    if (GroundRiseCm.Num() != GroundRows * GroundColumns)
    {
        return 0.0f;
    }
    const float Row = FMath::Clamp((150.0f - X) / 225.0f, 0.0f, GroundRows - 1.001f);
    const float Column = FMath::Clamp(Y / 110.0f + 6.0f, 0.0f, GroundColumns - 1.001f);
    const int32 R = FMath::FloorToInt32(Row), C = FMath::FloorToInt32(Column);
    const auto At = [this](int32 I, int32 J) { return GroundRiseCm[I * GroundColumns + J]; };
    return FMath::BiLerp(At(R, C), At(R, C + 1), At(R + 1, C), At(R + 1, C + 1), Column - C, Row - R);
}

void UWindSimCanopyComponent::SetGroundCm(float EyeHeightCm, const TArray<float>& RiseCm)
{
    EyeHeightCm = FMath::Clamp(EyeHeightCm, 20.0f, 250.0f);
    bool bMoved = FMath::Abs(EyeHeightCm - GroundBelowEyeCm) > 1.0f || RiseCm.Num() != GroundRiseCm.Num();
    for (int32 I = 0; I < RiseCm.Num() && !bMoved; ++I)
    {
        bMoved = FMath::Abs(RiseCm[I] - GroundRiseCm[I]) > 2.0f;
    }
    if (bMoved)
    {
        GroundBelowEyeCm = EyeHeightCm;
        GroundRiseCm = RiseCm;
        // In flight the ground does not change the wing.
        bManoeuvreMoved |= LastPhase == EWindSimFlightPhase::LandingRun ||
            LastPhase == EWindSimFlightPhase::Landed || LastPhase == EWindSimFlightPhase::Crashed;
    }
}

void UWindSimCanopyComponent::BuildReserveMesh()
{
    // Round reserve of about 4.8 m inflated diameter, 6 m above the pilot. Dimensions are estimates.
    constexpr int32 Gores = 20;
    constexpr int32 Rings = 6;
    constexpr double RadiusCm = 240.0;
    constexpr double SkirtZCm = 560.0;
    constexpr double DomeCm = 130.0;

    TArray<FVector> V, N;
    TArray<int32> T;
    TArray<FVector2D> UV;
    TArray<FColor> C;
    const FColor White(235, 235, 228, 255);
    const FColor Red(196, 40, 32, 255);
    for (int32 g = 0; g < Gores; ++g)
    {
        const FColor Col = (g % 4 == 0) ? Red : White;
        const int32 Base = V.Num();
        for (int32 r = 0; r <= Rings; ++r)
        {
            const double Elev = HALF_PI * static_cast<double>(r) / Rings;
            for (int32 k = 0; k < 2; ++k)
            {
                const double Az = 2.0 * PI * (g + k) / Gores;
                const FVector Out(FMath::Cos(Az), FMath::Sin(Az), 0.0);
                V.Add(Out * (RadiusCm * FMath::Cos(Elev)) + FVector(0, 0, SkirtZCm + DomeCm * FMath::Sin(Elev)));
                N.Add((Out * FMath::Cos(Elev) + FVector(0, 0, FMath::Sin(Elev))).GetSafeNormal());
                UV.Add(FVector2D::ZeroVector);
                C.Add(Col);
            }
        }
        for (int32 r = 0; r < Rings; ++r)
        {
            // Both windings: the pilot looks up into the dome, the outside camera looks at its top.
            const int32 A = Base + r * 2;
            for (const int32 Idx : {A, A + 1, A + 3, A, A + 3, A + 2, A, A + 3, A + 1, A, A + 2, A + 3}) T.Add(Idx);
        }
        // Suspension line from the skirt to the bridle above the pilot, as a thin crossed ribbon.
        const double Az = 2.0 * PI * g / Gores;
        const FVector Skirt(RadiusCm * FMath::Cos(Az), RadiusCm * FMath::Sin(Az), SkirtZCm);
        const FVector Bridle(0.0, 0.0, 90.0);
        for (const FVector& Wide : {FVector(0, 0, 0.5), FVector(-FMath::Sin(Az), FMath::Cos(Az), 0.0) * 0.5})
        {
            const int32 L = V.Num();
            for (const FVector& P : {Bridle - Wide, Bridle + Wide, Skirt + Wide, Skirt - Wide})
            {
                V.Add(P);
                N.Add(FVector::UpVector);
                UV.Add(FVector2D::ZeroVector);
                C.Add(FColor(210, 210, 200, 255));
            }
            for (const int32 Idx : {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2}) T.Add(L + Idx);
        }
    }
    ReserveMesh->CreateMeshSection(0, V, T, N, UV, C, TArray<FProcMeshTangent>(), false);
}

void UWindSimCanopyComponent::UpdateReserveMesh()
{
    if (ReserveMesh == nullptr)
    {
        return;
    }
    const bool bShow = ReserveShown > 0.01f && CanopyMesh != nullptr && CanopyMesh->IsVisible();
    if (bShow && ReserveMesh->GetNumSections() == 0)
    {
        BuildReserveMesh();
        ReserveMesh->SetMaterial(0, LinesMaterialInst != nullptr
            ? static_cast<UMaterialInterface*>(LinesMaterialInst)
            : (RiggingMesh != nullptr ? RiggingMesh->GetMaterial(0) : nullptr));
    }
    if (ReserveMesh->IsVisible() != bShow)
    {
        ReserveMesh->SetVisibility(bShow);
    }
    if (bShow)
    {
        // The parachute hangs straight above the pilot whatever the attitude of the wing,
        // and opens from a narrow streamer.
        const FVector Up = GetComponentTransform().InverseTransformVectorNoScale(FVector::UpVector);
        const double Open = FMath::Lerp(0.10, 1.0, static_cast<double>(ReserveShown));
        ReserveMesh->SetRelativeTransform(FTransform(
            FQuat::FindBetweenNormals(FVector::UpVector, Up), FVector::ZeroVector, FVector(Open, Open, 1.0)));
    }
}

void UWindSimCanopyComponent::SetHeldToggle(int32 Index, bool bHeld, const FVector& HandCm)
{
    check(Index == 0 || Index == 1);
    if (Held[Index] != bHeld || (bHeld && !HeldHandCm[Index].Equals(HandCm, 0.5)))
    {
        Held[Index] = bHeld;
        HeldHandCm[Index] = HandCm;
        bToggleMoved = true;
    }
}

FVector UWindSimCanopyComponent::GetBrakeTogglePosition(double Side) const
{
    return (Side < 0.0) ? LastLeftTogglePos : LastRightTogglePos;
}

void UWindSimCanopyComponent::UpdateControlVisuals(float LeftBrake, float RightBrake, float SpeedBar)
{
    UpdateVisualState(LeftBrake, RightBrake, SpeedBar, EWindSimFlightPhase::Airborne, 1.0f, 0.0f, 0.0f, 0.0f);
}

void UWindSimCanopyComponent::UpdateVisualState(float LeftBrake, float RightBrake, float SpeedBar,
                                                EWindSimFlightPhase Phase, float InflationProgress,
                                                float CanopyPitchDeg, float CanopyRollDeg, float WeightShift,
                                                float LeftCollapse, float RightCollapse, float CanopySurgeDeg)
{
    LeftBrake = FMath::Clamp(LeftBrake, 0.0f, 1.0f);
    RightBrake = FMath::Clamp(RightBrake, 0.0f, 1.0f);
    SpeedBar = FMath::Clamp(SpeedBar, 0.0f, 1.0f);
    InflationProgress = FMath::Clamp(InflationProgress, 0.0f, 1.0f);
    CanopyPitchDeg = FMath::Clamp(CanopyPitchDeg, -85.0f, 45.0f);
    CanopyRollDeg = FMath::Clamp(CanopyRollDeg, -45.0f, 45.0f);
    WeightShift = FMath::Clamp(WeightShift, -1.0f, 1.0f);
    LeftCollapse = FMath::Clamp(LeftCollapse, 0.0f, 0.85f);
    RightCollapse = FMath::Clamp(RightCollapse, 0.0f, 0.85f);
    CanopySurgeDeg = FMath::Clamp(CanopySurgeDeg, -35.0f, 48.0f);

    if (ReserveShown > 0.0f)
    {
        // Under the reserve the main wing is a loose rag.
        LeftCollapse = FMath::Max(LeftCollapse, 0.80f * ReserveShown);
        RightCollapse = FMath::Max(RightCollapse, 0.80f * ReserveShown);
    }

    if (bGeometryBuilt && !bManoeuvreMoved &&
        Phase == LastPhase &&
        FMath::Abs(LeftBrake - LastLeftBrake) < 0.004f &&
        FMath::Abs(RightBrake - LastRightBrake) < 0.004f &&
        FMath::Abs(SpeedBar - LastSpeedBar) < 0.004f &&
        FMath::Abs(InflationProgress - LastInflationProgress) < 0.006f &&
        FMath::Abs(CanopyPitchDeg - LastCanopyPitchDeg) < 0.4f &&
        FMath::Abs(CanopyRollDeg - LastCanopyRollDeg) < 0.4f &&
        FMath::Abs(WeightShift - LastWeightShift) < 0.01f &&
        FMath::Abs(LeftCollapse - LastLeftCollapse) < 0.005f &&
        FMath::Abs(RightCollapse - LastRightCollapse) < 0.005f &&
        FMath::Abs(CanopySurgeDeg - LastCanopySurgeDeg) < 0.3f)
    {
        // Hand motion alone changes the rigging, not the wing surface.
        if (bToggleMoved)
        {
            BuildRiggingAndLinesGeometry(LastTabs, LastLeftBrake, LastRightBrake, LastSpeedBar,
                                         LastTiltRad, LastSmoothInflation);
            bToggleMoved = false;
        }
        return;
    }

    RebuildCanopyGeometry(LeftBrake, RightBrake, SpeedBar, Phase, InflationProgress,
                          CanopyPitchDeg, CanopyRollDeg, WeightShift,
                          LeftCollapse, RightCollapse, CanopySurgeDeg);
}

void UWindSimCanopyComponent::BuildCanopyTopology()
{
    const int32 NumCols = Shape.Columns.Num();
    const int32 LowerBase = NumCols * ChordSamples;
    const int32 SkinVerts = LowerBase * 2;
    const auto Upper = [](int32 Col, int32 Row) { return Col * ChordSamples + Row; };
    const auto Lower = [LowerBase](int32 Col, int32 Row) { return LowerBase + Col * ChordSamples + Row; };

    CachedTriangles.Reset();
    InnerVerts.Reset();
    TArray<FVector2D> InnerUVs;
    TArray<FColor> InnerColors;
    // Unreal front faces: the normal of (A, B, C) is (C - A) x (B - A).
    const auto AddQuad = [this](int32 A, int32 B, int32 C, int32 D)
    {
        CachedTriangles.Append({A, B, C, A, C, D});
    };
    const auto AddInner = [&](int32 A, int32 B, float Alpha, int32 NormalFrom, int32 NormalTo, const FVector2D& UV, float Shade)
    {
        InnerVerts.Add({A, B, Alpha, NormalFrom, NormalTo});
        InnerUVs.Add(UV);
        const uint8 Grey = static_cast<uint8>(FMath::Clamp(Shade, 0.0f, 1.0f) * 255.0f);
        InnerColors.Add(FColor(Grey, Grey, Grey, 255));
        return SkinVerts + InnerVerts.Num() - 1;
    };

    // Skins. The lower skin of an open cell has a hole at the air intake.
    for (int32 Cell = 0; Cell < Shape.Cells; ++Cell)
    {
        for (int32 K = 0; K < ColumnsPerCell - 1; ++K)
        {
            const int32 I = Cell * ColumnsPerCell + K;
            for (int32 J = 0; J < ChordSamples - 1; ++J)
            {
                AddQuad(Upper(I, J), Upper(I, J + 1), Upper(I + 1, J + 1), Upper(I + 1, J));
                const bool bIntake = Shape.OpenCells[Cell] && J >= FWindSimCanopyShape::IntakeFirstRow &&
                    J < FWindSimCanopyShape::IntakeLastRow;
                if (!bIntake)
                {
                    AddQuad(Lower(I, J), Lower(I + 1, J), Lower(I + 1, J + 1), Lower(I, J + 1));
                }
            }
        }
    }

    // Rib walls: the front third next to an open cell, the whole section at the two tips.
    constexpr int32 DeepRow = FWindSimCanopyShape::RowB;
    for (int32 Rib = 0; Rib <= Shape.Cells; ++Rib)
    {
        const bool bTip = Rib == 0 || Rib == Shape.Cells;
        const bool bSeen = (Rib > 0 && Shape.OpenCells[Rib - 1]) || (Rib < Shape.Cells && Shape.OpenCells[Rib]);
        if (!bTip && !bSeen)
        {
            continue;
        }
        const int32 Col = (Rib == Shape.Cells) ? NumCols - 1 : Rib * ColumnsPerCell;
        const int32 From = (Rib == Shape.Cells) ? Col - 1 : Col;
        const int32 LastRow = bTip ? ChordSamples - 1 : DeepRow;
        const float U = 0.5f * (Shape.Columns[Col].S + 1.0f);
        const int32 First = SkinVerts + InnerVerts.Num();
        for (int32 J = 0; J <= LastRow; ++J)
        {
            const float T = Shape.Rows[0][J].ChordFraction;
            const float Shade = bTip ? 0.90f : FMath::Lerp(0.62f, 0.16f, FMath::SmoothStep(0.03f, 0.25f, T));
            const FVector2D UV(U, 0.002 + T * 0.496);
            const int32 Wide = Upper(From, J);
            AddInner(Upper(Col, J), Upper(Col, J), 0.0f, Wide, Wide + ChordSamples, UV, Shade);
            AddInner(Lower(Col, J), Lower(Col, J), 0.0f, Wide, Wide + ChordSamples, UV, Shade);
        }
        for (int32 J = 0; J < LastRow; ++J)
        {
            const int32 P = First + 2 * J;
            AddQuad(P, P + 2, P + 3, P + 1);
        }
    }

    // Dark lining under the upper skin and across the cell, so that daylight does not shine through the mouth.
    constexpr int32 LiningFirstRow = 3;
    const float MouthV = 0.502f + 0.496f * Shape.Rows[1][FWindSimCanopyShape::IntakeFirstRow + 1].ChordFraction;
    for (int32 Cell = 0; Cell < Shape.Cells; ++Cell)
    {
        if (!Shape.OpenCells[Cell])
        {
            continue;
        }
        const FVector2D UV((Cell + 0.5) / Shape.Cells, MouthV);
        constexpr int32 LiningRows = DeepRow - LiningFirstRow + 1;
        const int32 First = SkinVerts + InnerVerts.Num();
        for (int32 K = 0; K < ColumnsPerCell; ++K)
        {
            const int32 I = Cell * ColumnsPerCell + K;
            for (int32 J = LiningFirstRow; J <= DeepRow; ++J)
            {
                const float T = Shape.Rows[0][J].ChordFraction;
                AddInner(Upper(I, J), Lower(I, J), 0.06f, INDEX_NONE, INDEX_NONE, UV,
                         FMath::Lerp(1.0f, 0.30f, FMath::SmoothStep(0.02f, 0.25f, T)));
            }
        }
        const int32 Curtain = SkinVerts + InnerVerts.Num();
        for (int32 K = 0; K < ColumnsPerCell; ++K)
        {
            const int32 I = Cell * ColumnsPerCell + K;
            for (const int32 Point : {Upper(I, DeepRow), Lower(I, DeepRow)})
            {
                AddInner(Point, Point, 0.0f, Upper(I, DeepRow), Upper(I, DeepRow - 1), UV, 0.30f);
            }
        }
        for (int32 K = 0; K < ColumnsPerCell - 1; ++K)
        {
            for (int32 J = 0; J < LiningRows - 1; ++J)
            {
                const int32 P = First + K * LiningRows + J;
                AddQuad(P, P + LiningRows, P + LiningRows + 1, P + 1);
            }
            const int32 Q = Curtain + 2 * K;
            AddQuad(Q, Q + 2, Q + 3, Q + 1);
        }
    }

    const int32 Total = SkinVerts + InnerVerts.Num();
    CachedVerts.SetNumUninitialized(Total);
    CachedNormals.SetNumUninitialized(Total);
    CachedUVs.SetNumUninitialized(Total);
    CachedColors.SetNumUninitialized(Total);
    for (int32 K = 0; K < InnerVerts.Num(); ++K)
    {
        CachedUVs[SkinVerts + K] = InnerUVs[K];
        CachedColors[SkinVerts + K] = InnerColors[K];
    }
}

void UWindSimCanopyComponent::RebuildCanopyGeometry(float LeftBrake, float RightBrake, float SpeedBar,
                                                    EWindSimFlightPhase Phase, float InflationProgress,
                                                    float CanopyPitchDeg, float CanopyRollDeg, float WeightShift,
                                                    float LeftCollapse, float RightCollapse, float CanopySurgeDeg)
{
    const auto StandsUnderWing = [](EWindSimFlightPhase P)
    {
        return P == EWindSimFlightPhase::PreLaunch || P == EWindSimFlightPhase::Inflating ||
               P == EWindSimFlightPhase::GroundHandling || P == EWindSimFlightPhase::LaunchRun;
    };
    const bool bStanding = StandsUnderWing(Phase);
    if (bStanding || Phase != EWindSimFlightPhase::Airborne) LiftoffTiltDeg = 0.0f;
    else if (bGeometryBuilt && StandsUnderWing(LastPhase)) LiftoffTiltDeg = GroundTiltDeg;

    LastLeftBrake = LeftBrake;
    LastRightBrake = RightBrake;
    LastSpeedBar = SpeedBar;
    LastPhase = Phase;
    LastInflationProgress = InflationProgress;
    LastCanopyPitchDeg = CanopyPitchDeg;
    LastCanopyRollDeg = CanopyRollDeg;
    LastWeightShift = WeightShift;
    LastLeftCollapse = LeftCollapse;
    LastRightCollapse = RightCollapse;
    LastCanopySurgeDeg = CanopySurgeDeg;

    if (CanopyMesh == nullptr)
    {
        return;
    }

    bGeometryBuilt = true;
    bManoeuvreMoved = false;
    const float Ears = (Phase == EWindSimFlightPhase::Airborne) ? BigEarsShown : 0.0f;
    const float Crease = (Phase == EWindSimFlightPhase::Airborne) ? BStallShown : 0.0f;
    const float RagLeft = (Phase == EWindSimFlightPhase::Airborne) ? StallLeftShown : 0.0f;
    const float RagRight = (Phase == EWindSimFlightPhase::Airborne) ? StallRightShown : 0.0f;
    const float Horseshoe = FMath::Min(RagLeft, RagRight);

    if (!bTopologyCreated)
    {
        Shape.Build(ActiveSpec);
    }
    const int32 Cells = Shape.Cells;
    const int32 NumCols = Shape.Columns.Num();
    const int32 SurfaceVertCount = NumCols * ChordSamples;
    const int32 SkinVerts = SurfaceVertCount * 2;

    const float CanopyHeightCm = ActiveSpec.CanopyHeightM * 100.0f;
    const float BalloonCm = ActiveSpec.CellBallooningM * 100.0f;
    float HingeYCm = 0.0f, HingeDropCm = 0.0f, HingeSlope = 0.0f;
    Shape.EvalArc(EarHingeS, HingeYCm, HingeDropCm, HingeSlope);
    const float PitchOffsetRad = FMath::DegreesToRadians(-SpeedBar * 5.2f);

    float EffectiveInflation = InflationProgress;
    float BackTiltDeg = 0.0f;
    // End of the flight: the wing goes down behind the pilot and lies on its back, upper skin on the
    // ground and air intakes away from the pilot, as before a forward launch.
    const bool bCrashed = Phase == EWindSimFlightPhase::Crashed;
    const float Down = (bCrashed || Phase == EWindSimFlightPhase::LandingRun) ? 1.0f - InflationProgress
        : (Phase == EWindSimFlightPhase::Landed) ? 1.0f : 0.0f;
    const float Lay = FMath::SmoothStep(0.45f, 1.0f, Down);
    const float LaidRiseCm = FMath::Clamp(GroundRiseAt(-0.95f * CanopyHeightCm, 0.0f), -300.0f, 300.0f);
    switch (Phase)
    {
        // The simulated swing of the wing: positive ahead of the pilot, -90 on the ground.
        case EWindSimFlightPhase::PreLaunch:
            EffectiveInflation = FMath::Clamp(InflationProgress, 0.0f, 0.25f);
            BackTiltDeg = 80.0f;
            break;
        case EWindSimFlightPhase::Inflating:
            BackTiltDeg = FMath::Clamp(-CanopyPitchDeg, -40.0f, 80.0f);
            break;
        case EWindSimFlightPhase::GroundHandling:
        case EWindSimFlightPhase::LaunchRun:
            EffectiveInflation = FMath::Max(EffectiveInflation, 0.88f);
            BackTiltDeg = FMath::Clamp(-CanopyPitchDeg, -40.0f, 80.0f);
            break;
        case EWindSimFlightPhase::Airborne:
            EffectiveInflation = 1.0f;
            // Positive CanopySurgeDeg pitches the wing forward ahead of the pilot ("abattée")
            BackTiltDeg = FMath::Clamp(CanopyPitchDeg * 0.25f - CanopySurgeDeg * 0.85f + LiftoffTiltDeg, -38.0f, 22.0f);
            // A stalled canopy falls back behind the pilot.
            BackTiltDeg = FMath::Lerp(BackTiltDeg, 20.0f, FMath::Min(StallLeftShown, StallRightShown));
            // Clear of the reserve: the collapsed wing hangs back and low.
            BackTiltDeg = FMath::Lerp(BackTiltDeg, 68.0f, ReserveShown);
            break;
        case EWindSimFlightPhase::LandingRun:
        case EWindSimFlightPhase::Landed:
        case EWindSimFlightPhase::Crashed:
        {
            // Stays filled overhead while the pilot runs out the landing, then empties and slumps onto the ground.
            const float BrakeAvg = 0.5f * (LeftBrake + RightBrake);
            const float OverheadTiltDeg = (Phase == EWindSimFlightPhase::LandingRun && Down < 0.05f)
                ? (4.0f + BrakeAvg * 10.0f)
                : 0.0f;
            EffectiveInflation = 1.0f - 0.95f * FMath::SmoothStep(0.10f, 1.0f, Down);
            const float LineCm = (CanopyHeightCm - 24.0f) * 0.95f;
            const float BelowPivot = GroundBelowEyeCm + 24.0f - LaidRiseCm - 12.0f;
            const float LaidTiltDeg = 90.0f + FMath::RadiansToDegrees(
                FMath::Asin(FMath::Clamp(BelowPivot / LineCm, -0.7f, 0.7f)));
            const float FallCurve = FMath::Lerp(Down * Down, FMath::SmoothStep(0.0f, 1.0f, Down), 0.35f);
            BackTiltDeg = FMath::Lerp(OverheadTiltDeg, LaidTiltDeg, FallCurve);
            break;
        }
    }

    if (bStanding) GroundTiltDeg = BackTiltDeg;

    const float SmoothInfl = FMath::SmoothStep(0.0f, 1.0f, EffectiveInflation);
    const float SpanScale = FMath::Lerp(FMath::Lerp(0.58f, 1.0f, SmoothInfl), bCrashed ? 0.55f : 0.74f, Lay);
    const float LineLengthScale = FMath::Lerp(FMath::Lerp(0.88f, 1.0f, SmoothInfl), 0.95f, Lay);
    // Turns the hanging section the rest of the way onto its back.
    const float LayChordRad = Lay * FMath::DegreesToRadians(180.0f - BackTiltDeg);
    const float CosLay = FMath::Cos(LayChordRad);
    const float SinLay = FMath::Sin(LayChordRad);

    const float TiltRad = FMath::DegreesToRadians(BackTiltDeg);
    const float CosTilt = FMath::Cos(TiltRad);
    const float SinTilt = FMath::Sin(TiltRad);
    const float RollRad = FMath::DegreesToRadians(CanopyRollDeg * 0.45f + WeightShift * 3.0f);
    const float CosRoll = FMath::Cos(RollRad);
    const float SinRoll = FMath::Sin(RollRad);
    constexpr float PivotZCm = 24.0f; // Carabiner pivot plane
    // The pilot can turn under the wing until the feet leave the ground.
    const float YawRad = bStanding ? FMath::DegreesToRadians(WingYawDeg) : 0.0f;
    const float CosYaw = FMath::Cos(YawRad);
    const float SinYaw = FMath::Sin(YawRad);

    const bool bNeedFullCreate = !bTopologyCreated;
    if (bNeedFullCreate)
    {
        BuildCanopyTopology();
    }

    const bool bUseLiveryTex = (CanopyMaterialInst != nullptr && LiveryTexture != nullptr);

    // Choose exact spanwise rib columns for realistic 3-tier line cascade attachment tabs
    // 8 A-tabs, 9 B-tabs, 8 C-tabs, 8 brake TE tabs per side
    auto IsTabColumn = [&](int32 ColIdx, int32 NumTabsPerSide, float MinAbsS, float MaxAbsS, int32& OutSide) -> bool
    {
        if (ColIdx % ColumnsPerCell != 0)
        {
            return false; // Attach only on structural rib walls!
        }
        const float S = Shape.Columns[ColIdx].S;
        const float AbsS = FMath::Abs(S);
        if (AbsS < MinAbsS - 0.01f || AbsS > MaxAbsS + 0.01f)
        {
            return false;
        }
        const int32 HalfCells = Cells / 2;
        const int32 DistFromCenter = FMath::Abs(2 * (ColIdx / ColumnsPerCell) - Cells) / 2; // same on both sides
        const int32 Stride = FMath::Max(2, HalfCells / FMath::Max(1, NumTabsPerSide));
        if (DistFromCenter == 0 || (DistFromCenter % Stride) != 0)
        {
            return false;
        }
        OutSide = (S < 0.0f) ? -1 : 1;
        return true;
    };

    FCanopyTabGrid Tabs;

    for (int32 Surface = 0; Surface < 2; ++Surface)
    {
        const bool bUpper = (Surface == 0);
        const int32 BaseSurfIdx = Surface * SurfaceVertCount;

        for (int32 i = 0; i < NumCols; ++i)
        {
            const FWindSimCanopyShape::FColumn& Col = Shape.Columns[i];
            const float S = Col.S;
            const float U = 0.5f * (S + 1.0f);
            const float AbsS = FMath::Abs(S);

            // Center cells inflate slightly before outer wingtips during inflation
            float LocalInfl = FMath::Clamp(SmoothInfl * 1.18f - AbsS * 0.20f * (1.0f - SmoothInfl), 0.12f, 1.0f);

            // Asymmetric / frontal collapse deformation on the affected wingtip ("fermeture")
            const float SideCollapse = (S < 0.0f) ? LeftCollapse : RightCollapse;
            float CollapseMask = 0.0f;
            if (SideCollapse > 0.01f && Phase == EWindSimFlightPhase::Airborne)
            {
                const float StartAbsS = FMath::Clamp(1.0f - SideCollapse * 1.18f, 0.06f, 1.0f);
                CollapseMask = SmoothEdge(StartAbsS - 0.08f, StartAbsS + 0.10f, AbsS) *
                               FMath::Clamp(FMath::Sqrt(SideCollapse / 0.72f), 0.0f, 1.0f);
                LocalInfl *= (1.0f - 0.86f * CollapseMask);
            }

            const float Chord = Col.ChordCm;
            const float LeX = Col.LeadingEdgeXCm;
            const float LocalBrake = (S < 0.0f) ? LeftBrake : RightBrake;
            const float BrakeWeight = FMath::Lerp(0.18f, 1.0f, SmoothEdge(0.14f, 0.86f, AbsS));
            // Pulling brake subtly pulls the outer tip inward & downward; collapse folds tip strongly inward/down
            const float TipPullIn = (LocalBrake * BrakeWeight * 16.0f * SmoothInfl + CollapseMask * 95.0f) * FMath::Sign(S);

            float ArcY = (Col.YCm - TipPullIn) * SpanScale;
            float ArcZ = PivotZCm +
                (CanopyHeightCm - PivotZCm - Col.DropCm - CollapseMask * 158.0f) *
                LineLengthScale;

            const float TipBalloonTaper = FMath::Lerp(1.0f, 0.45f, FMath::Pow(AbsS, 2.2f));
            const float WashinSin = FMath::Sin(Col.WashinRad);

            // Soft fabric fold wave when deflated on ground
            const float GroundFoldZ = (1.0f - SmoothInfl) * 7.5f * FMath::Sin(U * PI * 9.0f + 0.5f);

            FVector ArcNormal = Col.Normal;

            if (Lay > 0.0f)
            {
                // On the ground the arc spreads out flat.
                ArcY = FMath::Lerp(ArcY, S * Shape.HalfFlatSpanCm * SpanScale, Lay);
                ArcZ = FMath::Lerp(ArcZ, PivotZCm + (CanopyHeightCm - PivotZCm) * LineLengthScale, Lay);
                ArcNormal = FMath::Lerp(ArcNormal, FVector::UpVector, Lay).GetSafeNormal();
            }

            // Big ears: the outer A-lines fold the tip completely under the wing about a rounded hinge.
            const float EarT = FMath::Clamp((AbsS - EarHingeS) / (1.0f - EarHingeS), 0.0f, 1.0f);
            if (Ears > 0.0f && EarT > 0.0f)
            {
                const float SideSign = FMath::Sign(S);
                const float Along = Shape.HalfFlatSpanCm * (AbsS - EarHingeS);
                // Position along the fold: an arc of constant curvature, then straight.
                const float Curvature = FMath::Max(Ears, 0.01f) * EarFoldRad / EarFoldArcCm;
                const float OnArc = FMath::Min(Along, EarFoldArcCm);
                const float Slope = HingeSlope + Curvature * OnArc;
                const float Beyond = Along - OnArc;
                const float FoldOutCm = (FMath::Sin(Slope) - FMath::Sin(HingeSlope)) / Curvature + Beyond * FMath::Cos(Slope);
                const float FoldDownCm = (FMath::Cos(HingeSlope) - FMath::Cos(Slope)) / Curvature + Beyond * FMath::Sin(Slope);
                const float FoldY = SideSign * (HingeYCm + FoldOutCm) * SpanScale;
                const float FoldZ = PivotZCm + (CanopyHeightCm - PivotZCm - HingeDropCm - FoldDownCm) * LineLengthScale;
                const float Blend = FMath::Min(1.0f, Ears * 4.0f);
                ArcY = FMath::Lerp(ArcY, FoldY, Blend);
                ArcZ = FMath::Lerp(ArcZ, FoldZ, Blend);
                // The folded cloth is nearly empty.
                LocalInfl *= 1.0f - 0.72f * Ears * SmoothEdge(0.0f, 0.30f, EarT);
                // Blend the angle, not the vectors: the folded tip points almost the opposite way.
                const float FlatSlope = FMath::Atan2(SideSign * Col.Normal.Y, Col.Normal.Z);
                const float NormalSlope = FMath::Lerp(FlatSlope, Slope, Blend);
                ArcNormal = FVector(0.0f, SideSign * FMath::Sin(NormalSlope), FMath::Cos(NormalSlope));
            }
            // Brake stall: the half empties. Both halves together bend into a horseshoe with the tips forward
            // and close; a single one (spin) hangs back from the flying half.
            const float Rag = FMath::Lerp(RagLeft, RagRight, SmoothEdge(-0.10f, 0.10f, S));
            const float OneSided = Rag * (1.0f - Horseshoe);
            const float StallX = Horseshoe * (150.0f * FMath::Pow(AbsS, 1.8f) - 45.0f) - OneSided * 85.0f * SmoothEdge(0.0f, 0.8f, AbsS);
            ArcY *= 1.0f - 0.24f * Horseshoe * AbsS - 0.08f * OneSided * AbsS;
            ArcZ -= 60.0f * Horseshoe * AbsS * AbsS + 75.0f * OneSided * SmoothEdge(0.05f, 1.0f, AbsS);
            LocalInfl *= 1.0f - 0.62f * Rag;

            for (int32 j = 0; j < ChordSamples; ++j)
            {
                const FWindSimCanopyShape::FSkinRow& Row = Shape.Rows[Surface][j];
                const float Ct = Row.ChordFraction;
                // The skin balloons outwards between the ribs, all around the section and over the nose.
                const float BalloonAmp = BalloonCm * Col.Crown * Row.Balloon * TipBalloonTaper * LocalInfl;
                const float LocalX = LeX + Row.Point.X * Chord + Row.Outward.X * BalloonAmp;

                // Smooth trailing-edge brake cupping (deflects downward and pulls slightly forward/inward)
                const float BrakeCurve = (Ct > 0.52f) ? FMath::Pow((Ct - 0.52f) / 0.48f, 1.35f) : 0.0f;
                const float BrakeDeflectZ = -LocalBrake * BrakeWeight * 54.0f * SmoothInfl * BrakeCurve;
                const float BrakeDeflectX = LocalBrake * BrakeWeight * 12.0f * SmoothInfl * BrakeCurve;

                // Collapsed leading-edge tuck & fabric crinkle wave
                const float TuckEnv = (1.0f - Ct) * (1.0f - Ct);
                const float CollapseTuckX = -CollapseMask * TuckEnv * 118.0f;
                const float CollapseTuckZ = -CollapseMask * TuckEnv * 98.0f +
                    CollapseMask * 12.0f * FMath::Sin(U * PI * 22.0f + Ct * 8.0f);

                // B-stall: the B-lines pull a crease across the whole span; the rear hangs loose behind it.
                const float CreaseZ = -Crease * (52.0f * FMath::Max(0.0f, 1.0f - FMath::Abs(Ct - FWindSimCanopyShape::ChordB) / 0.24f) +
                                                 26.0f * SmoothEdge(0.55f, 1.0f, Ct));

                // Stalled cloth: the trailing edge hangs from the brake lines and the cells flap.
                const float StallZ = Rag * (-70.0f * FMath::Pow(Ct, 1.6f) +
                                            13.0f * FMath::Sin(U * PI * 26.0f + Ct * 7.0f) * (0.3f + 0.7f * Ct));

                // Speed bar pulls the leading edge down slightly and shifts angle of attack
                const float PitchZ = LocalX * FMath::Sin(PitchOffsetRad);
                const float RawX = (LocalX + BrakeDeflectX + CollapseTuckX + StallX) * FMath::Cos(PitchOffsetRad);

                // Across the skin, in the plane of the arc: section, washin, brake and B-line pull.
                float LocalNormalDisp = Row.Point.Y * Chord * Col.ThicknessScale * LocalInfl +
                    Row.Outward.Y * BalloonAmp + (0.35f - Ct) * Chord * WashinSin + BrakeDeflectZ + CreaseZ;
                float SectionX = RawX;
                if (Lay > 0.0f)
                {
                    // Heaps of loose cloth, higher after a crash. The section is upside down: up is negative.
                    const float Heap = 0.5f + 0.5f * FMath::Sin(U * PI * (bCrashed ? 9.0f : 13.0f) + 1.7f * FMath::Sin(Ct * 5.0f + U * 11.0f));
                    LocalNormalDisp -= Lay * (bCrashed ? 52.0f : 24.0f) * Heap;
                    SectionX = RawX * CosLay - LocalNormalDisp * SinLay;
                    LocalNormalDisp = RawX * SinLay + LocalNormalDisp * CosLay;
                }

                const float UnrotY = ArcY + ArcNormal.Y * LocalNormalDisp;
                const float UnrotZRel = (ArcZ + ArcNormal.Z * LocalNormalDisp +
                                         PitchZ + GroundFoldZ + CollapseTuckZ + StallZ) - PivotZCm;

                // Apply inflation / pitch back-tilt around carabiner pivot
                const float TiltedX = SectionX * CosTilt - UnrotZRel * SinTilt;
                const float TiltedZRel = SectionX * SinTilt + UnrotZRel * CosTilt;

                // Apply canopy roll / weight-shift bank in UE left-handed frame (+X forward, +Y right, +Z up):
                // positive roll lowers the right wing (+Y -> -Z) and shifts the canopy top (+Z -> +Y).
                const float FinalY = UnrotY * CosRoll + TiltedZRel * SinRoll;
                float FinalZ = PivotZCm - UnrotY * SinRoll + TiltedZRel * CosRoll;
                if (Down > 0.0f)
                {
                    // Drape over the ground behind the pilot and never sink into it. A small lift hides
                    // the difference between the drawn and the simulated terrain.
                    const float RiseCm = GroundRiseAt(TiltedX, FinalY);
                    FinalZ += Lay * (RiseCm - LaidRiseCm);
                    FinalZ = FMath::Max(FinalZ, RiseCm - GroundBelowEyeCm + (bUpper ? 6.0f : 9.0f));
                }

                const int32 VIdx = BaseSurfIdx + i * ChordSamples + j;
                CachedVerts[VIdx] = FVector(TiltedX * CosYaw - FinalY * SinYaw, TiltedX * SinYaw + FinalY * CosYaw, FinalZ);

                if (bNeedFullCreate)
                {
                    // Pack Upper Surface into V in [0.002, 0.498] and Lower Surface into V in [0.502, 0.998]
                    const float VCoord = bUpper ? (0.002f + Ct * 0.496f) : (0.502f + Ct * 0.496f);
                    CachedUVs[VIdx] = FVector2D(U, VCoord);
                    // Vertex colour carries a subtle crease next to the ribs.
                    const uint8 Ao = static_cast<uint8>(255.0f * (0.92f + 0.08f * Col.Crown));
                    CachedColors[VIdx] = bUseLiveryTex ? FColor(Ao, Ao, Ao, 255)
                                                       : EvalLiveryPixel(ActiveSpec, S, Ct, bUpper);
                }

                // Collect exact lower-surface line attachment tabs
                if (!bUpper)
                {
                    int32 Side = 0;
                    if (j == FWindSimCanopyShape::RowA && IsTabColumn(i, 8, 0.05f, 0.88f, Side)) // Row A (11% chord)
                    {
                        (Side < 0 ? Tabs.LeftRowA : Tabs.RightRowA).Add(CachedVerts[VIdx]);
                    }
                    else if (j == FWindSimCanopyShape::RowB && IsTabColumn(i, 9, 0.05f, 0.90f, Side)) // Row B (34% chord)
                    {
                        (Side < 0 ? Tabs.LeftRowB : Tabs.RightRowB).Add(CachedVerts[VIdx]);
                    }
                    else if (j == FWindSimCanopyShape::RowC && IsTabColumn(i, 8, 0.05f, 0.88f, Side)) // Row C (59% chord)
                    {
                        (Side < 0 ? Tabs.LeftRowC : Tabs.RightRowC).Add(CachedVerts[VIdx]);
                    }
                    else if (j == ChordSamples - 1 && IsTabColumn(i, 8, 0.18f, 0.95f, Side)) // Brake TE tabs
                    {
                        (Side < 0 ? Tabs.LeftBrakeTE : Tabs.RightBrakeTE).Add(CachedVerts[VIdx]);
                    }
                    else if (j == FWindSimCanopyShape::RowStabilo && i == ColumnsPerCell)
                    {
                        Tabs.LeftStabilo = CachedVerts[VIdx];
                    }
                    else if (j == FWindSimCanopyShape::RowStabilo && i == NumCols - ColumnsPerCell)
                    {
                        Tabs.RightStabilo = CachedVerts[VIdx];
                    }
                }
            }
        }
    }

    // Smooth within a cell and over the nose, creased at the ribs.
    for (int32 Surface = 0; Surface < 2; ++Surface)
    {
        const bool bUpper = (Surface == 0);
        const int32 Base = Surface * SurfaceVertCount;
        const int32 OtherBase = (1 - Surface) * SurfaceVertCount;
        for (int32 i = 0; i < NumCols; ++i)
        {
            const int32 InCell = i % ColumnsPerCell;
            const int32 iPrev = (InCell == 0) ? i : i - 1;
            const int32 iNext = (InCell == ColumnsPerCell - 1) ? i : i + 1;
            for (int32 j = 0; j < ChordSamples; ++j)
            {
                const int32 jNext = FMath::Min(ChordSamples - 1, j + 1);
                const FVector& Before = (j == 0) ? CachedVerts[OtherBase + i * ChordSamples + 1]
                                                 : CachedVerts[Base + i * ChordSamples + j - 1];
                const FVector Du = CachedVerts[Base + iNext * ChordSamples + j] - CachedVerts[Base + iPrev * ChordSamples + j];
                const FVector Dv = CachedVerts[Base + i * ChordSamples + jNext] - Before;
                FVector N = bUpper ? FVector::CrossProduct(Du, Dv) : FVector::CrossProduct(Dv, Du);
                if (!N.Normalize())
                {
                    N = bUpper ? FVector::UpVector : FVector::DownVector;
                }
                CachedNormals[Base + i * ChordSamples + j] = N;
            }
        }
    }

    for (int32 k = 0; k < InnerVerts.Num(); ++k)
    {
        const FInnerVertex& In = InnerVerts[k];
        CachedVerts[SkinVerts + k] = FMath::Lerp(CachedVerts[In.A], CachedVerts[In.B], In.Alpha);
        CachedNormals[SkinVerts + k] = (In.NormalFrom == INDEX_NONE)
            ? -CachedNormals[In.A]
            : (CachedVerts[In.NormalTo] - CachedVerts[In.NormalFrom]).GetSafeNormal();
        if (bNeedFullCreate && !bUseLiveryTex)
        {
            const FLinearColor Inside(ActiveSpec.IntakeInteriorColor);
            CachedColors[SkinVerts + k] = (Inside * (CachedColors[SkinVerts + k].R / 255.0f)).ToFColor(true);
        }
    }

    TArray<FProcMeshTangent> EmptyTangents;
    if (bNeedFullCreate)
    {
        CanopyMesh->CreateMeshSection(0, CachedVerts, CachedTriangles, CachedNormals, CachedUVs, CachedColors, EmptyTangents, false);
        bTopologyCreated = true;
    }
    else
    {
        CanopyMesh->UpdateMeshSection(0, CachedVerts, CachedNormals, CachedUVs, CachedColors, EmptyTangents);
    }

    LastTabs = MoveTemp(Tabs);
    // The risers stay on the shoulders when the wing is on the ground.
    // Under a wing that faces the pilot they lean forward, and the lines cross.
    LastTiltRad = FMath::Clamp(TiltRad * CosYaw, -1.40f, 1.40f);
    LastSmoothInflation = SmoothInfl;
    BuildRiggingAndLinesGeometry(LastTabs, LeftBrake, RightBrake, SpeedBar, LastTiltRad, SmoothInfl);
    bToggleMoved = false;
}

void UWindSimCanopyComponent::BuildRiggingAndLinesGeometry(const FCanopyTabGrid& Tabs, float LeftBrake,
                                                           float RightBrake, float SpeedBar,
                                                           float BackTiltRad, float SmoothInfl)
{
    if (RiggingMesh == nullptr)
    {
        return;
    }

    struct FMeshBuf : WindSimGear::FMeshBuf
    {
        void AddSegmentPrism(const FVector& A, const FVector& B, float RadiusCm, const FColor& Col, int32 Sides = 3)
        {
            const FVector Dir = (B - A).GetSafeNormal();
            if (Dir.IsNearlyZero())
            {
                return;
            }
            FVector Ref = (FMath::Abs(Dir.Z) < 0.92f) ? FVector::UpVector : FVector::ForwardVector;
            const FVector Right = FVector::CrossProduct(Dir, Ref).GetSafeNormal();
            const FVector Up = FVector::CrossProduct(Right, Dir).GetSafeNormal();

            const int32 Base = V.Num();
            for (int32 s = 0; s < Sides; ++s)
            {
                const float Ang = (2.0f * PI * static_cast<float>(s)) / static_cast<float>(Sides);
                const FVector Normal = Right * FMath::Cos(Ang) + Up * FMath::Sin(Ang);
                const FVector Off = Normal * RadiusCm;
                V.Add(A + Off);
                N.Add(Normal);
                UV.Add(FVector2D::ZeroVector);
                C.Add(Col);

                V.Add(B + Off);
                N.Add(Normal);
                UV.Add(FVector2D::ZeroVector);
                C.Add(Col);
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
        }
    };

    FMeshBuf FabricBuf;
    FMeshBuf HardwareBuf;

    const float RiserLenCm = ActiveSpec.RiserLengthM * 100.0f;
    const float SpeedBarDropCm = SpeedBar * 12.0f; // A-riser shortens relative to C on speed bar
    const FColor SteelColor = WindSimGear::Linear(FColor(204, 210, 220, 255));
    const FColor PulleyRingColor = WindSimGear::Linear(FColor(150, 156, 168, 255));

    const auto RotateRiserVec = [BackTiltRad](const FVector& LocalOff)
    {
        return RiserPointCm(1.0, LocalOff, BackTiltRad) - RiserAnchor(1.0);
    };

    // Helper: build a realistic 3-tier branching cascade from a maillon to a set of canopy attachment tabs
    auto AddCascadeGroup = [&](const FVector& Maillon, const TArray<FVector>& AllTabs,
                               int32 StartIdx, int32 Count, const FColor& MainCol)
    {
        if (Count <= 0 || StartIdx >= AllTabs.Num())
        {
            return;
        }
        const int32 EndIdx = FMath::Min(AllTabs.Num(), StartIdx + Count);
        const int32 ActualCount = EndIdx - StartIdx;
        if (ActualCount <= 0)
        {
            return;
        }

        // Compute group centroid on the canopy
        FVector Centroid = FVector::ZeroVector;
        for (int32 k = StartIdx; k < EndIdx; ++k)
        {
            Centroid += AllTabs[k];
        }
        Centroid /= static_cast<float>(ActualCount);

        // Tier 1: Lower main line (maillon -> mid cascade fork)
        const FVector MidFork = FMath::Lerp(Maillon, Centroid, ActiveSpec.MidCascadeFraction);
        FabricBuf.AddSegmentPrism(Maillon, MidFork, 0.24f, MainCol, 3);

        if (ActualCount == 1)
        {
            FabricBuf.AddSegmentPrism(MidFork, AllTabs[StartIdx], 0.14f, WindSimGear::Linear(ActiveSpec.UpperGalleryColor), 3);
            return;
        }

        // Tier 2: Split into 2 mid-cascade branches (inner half & outer half)
        const int32 Split = StartIdx + ActualCount / 2;
        const int32 Ranges[2][2] = {{StartIdx, Split}, {Split, EndIdx}};
        for (int32 r = 0; r < 2; ++r)
        {
            const int32 R0 = Ranges[r][0];
            const int32 R1 = Ranges[r][1];
            const int32 RCount = R1 - R0;
            if (RCount <= 0)
            {
                continue;
            }
            FVector SubCenter = FVector::ZeroVector;
            for (int32 k = R0; k < R1; ++k)
            {
                SubCenter += AllTabs[k];
            }
            SubCenter /= static_cast<float>(RCount);
            const FVector UpperFork = FMath::Lerp(Maillon, SubCenter, ActiveSpec.UpperCascadeFraction);
            FabricBuf.AddSegmentPrism(MidFork, UpperFork, 0.16f, WindSimGear::Linear(ActiveSpec.MainBCLineColor), 3);

            // Tier 3: Fine upper gallery lines fanning cleanly to individual cell rib tabs
            for (int32 k = R0; k < R1; ++k)
            {
                FabricBuf.AddSegmentPrism(UpperFork, AllTabs[k], 0.11f, WindSimGear::Linear(ActiveSpec.UpperGalleryColor), 3);
            }
        }
    };

    // Tops of the 4 riser straps per side: A (inner), A' (outer, for big ears), B and C.
    const auto RiserTop = [&](int32 SideIdx, int32 Strap) {
        static const FVector Offsets[] = {{10.5, 3.0, 0.0}, {7.0, 5.2, 0.0}, {0.5, 3.8, 0.0}, {-6.5, 3.5, 0.0}};
        static constexpr float Drop[] = {1.0f, 0.92f, 0.45f, 0.0f}; // share of the speed bar travel
        const double Side = SideIdx == 0 ? -1.0 : 1.0;
        return RiserAnchor(Side) + RotateRiserVec(FVector(Offsets[Strap].X, Side * Offsets[Strap].Y, RiserLenCm - SpeedBarDropCm * Drop[Strap])) +
               (Strap == 1 ? OuterARiserPullCm[SideIdx] : FVector::ZeroVector);
    };

    // The risers move much less often than the brakes and lines. Two millimetres do not show.
    if (!Risers.IsValid() || FMath::Abs(Risers->Tilt - BackTiltRad) > 0.004f || FMath::Abs(Risers->SpeedBar - SpeedBar) > 0.015f ||
        FMath::Abs(Risers->WeightShift - LastWeightShift) > 0.02f || !Risers->Pull[0].Equals(OuterARiserPullCm[0], 0.2) ||
        !Risers->Pull[1].Equals(OuterARiserPullCm[1], 0.2))
    {
        Risers = MakeShared<FWindSimRiserShape>();
        FWindSimRiserShape& Made = *Risers;
        Made.Tilt = BackTiltRad;
        Made.SpeedBar = SpeedBar;
        Made.WeightShift = LastWeightShift;
        for (int32 SideIdx = 0; SideIdx < 2; ++SideIdx)
        {
            Made.Pull[SideIdx] = OuterARiserPullCm[SideIdx];
            const double Side = (SideIdx == 0) ? -1.0 : 1.0;
            const float SideF = static_cast<float>(Side);
            const FVector Carabiner = RiserAnchor(Side);
            const FVector RiserTopA = RiserTop(SideIdx, 0);
            const FVector RiserTopAp = RiserTop(SideIdx, 1);
            const FVector RiserTopB = RiserTop(SideIdx, 2);
            const FVector RiserTopC = RiserTop(SideIdx, 3);

            // Four slim straps run from the carabiner to the maillons. They lie together at the bottom and fan
            // out above the head.
            const FVector Foot = CarabinerCm(Side, LastWeightShift);
            const FVector Rise = (Carabiner - Foot).GetSafeNormal();
            const FColor Red = WindSimGear::Linear(ActiveSpec.ARiserColor);
            const FColor Dark = WindSimGear::Linear(FColor(38, 40, 46));
            const FColor Thread = WindSimGear::Linear(FColor(196, 200, 206));
            struct FStrap { FVector Top; float Fore, Out, Width; FColor Col, Tracer; };
            const FStrap Straps[] = {
                {RiserTopA, 2.5f, -0.4f, 1.5f, Red, Thread},
                {RiserTopAp, 1.3f, 0.9f, 1.2f, Red, Thread},
                {RiserTopB, -0.2f, -0.2f, 1.4f, WindSimGear::Linear(ActiveSpec.BRiserColor), Red},
                {RiserTopC, -2.0f, 0.2f, 1.5f, WindSimGear::Linear(ActiveSpec.CRiserColor), Red}};
            TArray<FVector> Keys[4];
            for (int32 I = 0; I < 4; ++I)
            {
                const FStrap& Strap = Straps[I];
                const FVector Out(0.0f, SideF * Strap.Out, 0.0f);
                const FVector AtFoot = Foot + Rise * 6.0f + FVector(Strap.Fore * 0.25f, SideF * (1.5f - I) * 0.34f, 0.0f);
                const FVector AtHead = Carabiner + RotateRiserVec(FVector(Strap.Fore, 0.0f, 0.0f)) + Out;
                const FVector End = Strap.Top - (Strap.Top - AtHead).GetSafeNormal() * 2.0f;
                Keys[I] = {AtFoot, FMath::Lerp(AtFoot, AtHead, 0.5f) + FVector(Strap.Fore * 0.3f, SideF * 0.6f, 0.0f), AtHead,
                           FMath::Lerp(AtHead, End, 0.5f), End};
                const TArray<FVector> Path = WindSimGear::Spline(Keys[I], 7);
                Made.Fabric.AddWebbing(Path, FVector::ForwardVector, Strap.Width, 0.26f, Strap.Col);
                Made.Fabric.AddSweep(Path, FVector::ForwardVector, 0.13f, 0.16f, 0.55f, 6, Strap.Tracer);

                // Top end folded back and sewn, with three bar tacks.
                const FVector Dir = (End - Keys[I][3]).GetSafeNormal();
                const FQuat Turn = FRotationMatrix::MakeFromZX(Dir, FVector::ForwardVector).ToQuat();
                Made.Fabric.AddWebbing({End - Dir * 6.5f, End - Dir * 3.0f, End}, FVector::ForwardVector, Strap.Width + 0.06f, 0.62f, Strap.Col);
                for (const float Down : {5.8f, 4.0f, 2.2f})
                {
                    Made.Fabric.AddRounded(End - Dir * Down, FVector(Strap.Width * 0.42f, 0.36f, 0.14f), Turn, 0.6f, Thread, 5, 10);
                }
                // Oval steel maillon with a rubber insert that keeps the lines in place.
                const FVector Link = Strap.Top - Dir * 0.9f;
                Made.Hardware.AddCord(WindSimGear::Loop(Link, Turn.GetAxisX() * 0.85f, Dir * 1.55f, 0.7f, 18), 0.2f, SteelColor, 6, true);
                Made.Hardware.AddRounded(Link + Turn.GetAxisX() * 0.85f, FVector(0.34f, 0.34f, 0.6f), Turn, 0.45f, SteelColor, 7, 10);
                Made.Fabric.AddRounded(Link + Dir * 0.75f, FVector(0.72f, 0.42f, 0.5f), Turn, 0.7f, Dark, 7, 12);
            }
            const auto OnStrap = [&Keys](int32 I, float T, const FVector& Offset) { return WindSimGear::SplineAt(Keys[I], T) + Offset; };
            const auto AddPulley = [&](const FVector& Centre, float Radius) {
                for (const float Y : {-0.38f, 0.38f})
                {
                    Made.Hardware.AddRounded(Centre + FVector(0.0f, Y, 0.0f), FVector(Radius, 0.09f, Radius * 1.15f), FQuat::Identity, 0.85f, PulleyRingColor, 7, 16);
                }
                Made.Fabric.AddRounded(Centre, FVector(Radius * 0.8f, 0.28f, Radius * 0.8f), FQuat::Identity, 0.9f, Dark, 7, 14);
                Made.Hardware.AddRounded(Centre, FVector(0.2f, 0.58f, 0.2f), FQuat::Identity, 0.8f, SteelColor, 5, 8);
            };

            // Sewn sleeve that holds the straps on the carabiner.
            const FQuat FootTurn = FRotationMatrix::MakeFromZX(Rise, FVector::ForwardVector).ToQuat();
            Made.Fabric.AddRounded(Foot + Rise * 8.6f, FVector(1.35f, 0.85f, 2.3f), FootTurn, 0.35f, Dark, 9, 18);
            for (const float Up : {7.2f, 10.0f})
            {
                Made.Fabric.AddRounded(Foot + Rise * Up, FVector(1.37f, 0.88f, 0.13f), FootTurn, 0.35f, Thread, 5, 18);
            }

            // Speed system on the front straps: line from the harness, Brummel hooks, two pulleys.
            const FColor SpeedLine = WindSimGear::Linear(FColor(86, 170, 214));
            const FVector Ahead = RotateRiserVec(FVector(1.7f, 0.0f, 0.0f));
            const FVector Lower = OnStrap(0, 2.15f, Ahead);
            const FVector Upper = OnStrap(0, 3.1f, Ahead);
            const FVector Hooks = OnStrap(0, 1.15f, FVector(2.2f, 0.0f, 0.0f));
            AddPulley(Lower, 0.95f);
            AddPulley(Upper, 0.95f);
            for (const FVector& Pulley : {Lower, Upper})
            {
                Made.Fabric.AddWebbing({Pulley, Pulley - Ahead * 0.55f, Pulley - Ahead}, RotateRiserVec(FVector::UpVector), 0.9f, 0.2f, Dark);
            }
            // It runs along the front strap, out of the view.
            Made.Fabric.AddCord(WindSimGear::Spline({Hooks + FVector(0.0f, 0.0f, 1.0f), OnStrap(0, 1.65f, Ahead * 1.3f), OnStrap(0, 2.15f, Ahead * 1.8f),
                                                   OnStrap(0, 2.6f, Ahead * 1.6f), Upper + Ahead * 0.4f}, 5), 0.11f, SpeedLine, 6);
            Made.Fabric.AddCord({Upper - Ahead * 0.35f, Lower - Ahead * 0.35f}, 0.13f, SpeedLine, 6);
            Made.Fabric.AddCord({Lower + Ahead * 0.35f, OnStrap(2, 2.7f, FVector::ZeroVector)}, 0.13f, SpeedLine, 6);
            Made.Fabric.AddCord(WindSimGear::Spline({Hooks - FVector(0.0f, 0.0f, 1.0f), FMath::Lerp(Hooks, Foot, 0.5f) + FVector(1.6f, 0.0f, 0.0f),
                                                   Foot + FVector(1.5f, SideF * 1.6f, -7.0f)}, 8), 0.13f, SpeedLine, 6);
            Made.Hardware.AddCord(WindSimGear::Loop(Hooks + FVector(0.0f, 0.0f, 0.55f), FVector(0.55f, 0.0f, 0.0f), FVector(0.0f, 0.0f, 0.8f), 0.8f, 16), 0.17f, Red, 6, true);
            Made.Hardware.AddCord(WindSimGear::Loop(Hooks - FVector(0.0f, 0.0f, 0.55f), FVector(0.0f, 0.55f, 0.0f), FVector(0.0f, 0.0f, 0.8f), 0.8f, 16), 0.17f, SteelColor, 6, true);

            // Rear riser handle: a slim grip on the C strap, tied to the B strap.
            const FVector GripLow = OnStrap(3, 2.75f, RotateRiserVec(FVector(-1.1f, 0.0f, 0.0f)));
            const FVector GripHigh = OnStrap(3, 3.15f, RotateRiserVec(FVector(-1.1f, 0.0f, 0.0f)));
            Made.Fabric.AddCord({GripLow, FMath::Lerp(GripLow, GripHigh, 0.5f), GripHigh}, 0.62f, Dark, 10);
            Made.Fabric.AddRounded(GripLow, FVector(0.72f), FQuat::Identity, 0.8f, Red, 7, 12);
            Made.Fabric.AddRounded(GripHigh, FVector(0.72f), FQuat::Identity, 0.8f, Red, 7, 12);
            Made.Fabric.AddCord({GripHigh, OnStrap(2, 3.45f, FVector::ZeroVector), OnStrap(3, 3.55f, FVector::ZeroVector)}, 0.12f, Thread, 6);

            // Brake pulley on a short tab behind the C strap, and the magnet that parks the handle.
            const FVector BrakeTab = OnStrap(3, 3.4f, FVector::ZeroVector);
            const FVector BrakePulley = Made.BrakePulley[SideIdx] = BrakeTab + RotateRiserVec(FVector(-2.6f, 0.0f, -1.2f));
            Made.Fabric.AddWebbing({BrakeTab, FMath::Lerp(BrakeTab, BrakePulley, 0.5f), BrakePulley}, RotateRiserVec(FVector::UpVector), 1.0f, 0.22f, Dark);
            AddPulley(BrakePulley, 1.05f);
            const FVector Magnet = OnStrap(3, 2.35f, FVector(0.0f, SideF * 0.25f, 0.0f));
            Made.Fabric.AddRounded(Magnet, FVector(0.75f, 0.4f, 0.75f), FQuat::Identity, 0.9f, Dark, 7, 14);
            Made.Hardware.AddRounded(Magnet + FVector(0.0f, SideF * 0.2f, 0.0f), FVector(0.4f, 0.3f, 0.4f), FQuat::Identity, 0.9f, SteelColor, 7, 12);
        }
    }
    static_cast<WindSimGear::FMeshBuf&>(FabricBuf) = Risers->Fabric;
    static_cast<WindSimGear::FMeshBuf&>(HardwareBuf) = Risers->Hardware;

    for (int32 SideIdx = 0; SideIdx < 2; ++SideIdx)
    {
        const double Side = (SideIdx == 0) ? -1.0 : 1.0;
        const float SideF = static_cast<float>(Side);
        const float Brake = (SideIdx == 0) ? LeftBrake : RightBrake;

        const FVector RiserTopA = RiserTop(SideIdx, 0);
        const FVector RiserTopAp = RiserTop(SideIdx, 1);
        const FVector RiserTopB = RiserTop(SideIdx, 2);
        const FVector RiserTopC = RiserTop(SideIdx, 3);
        const FVector& BrakePulley = Risers->BrakePulley[SideIdx];

        // 3-tier branching suspension cascades (2-1 / 3 / 2 architecture of the light EN-B 24)
        const TArray<FVector>& RowA = (SideIdx == 0) ? Tabs.LeftRowA : Tabs.RightRowA;
        const TArray<FVector>& RowB = (SideIdx == 0) ? Tabs.LeftRowB : Tabs.RightRowB;
        const TArray<FVector>& RowC = (SideIdx == 0) ? Tabs.LeftRowC : Tabs.RightRowC;
        const TArray<FVector>& BrakeTE = (SideIdx == 0) ? Tabs.LeftBrakeTE : Tabs.RightBrakeTE;
        const FVector& StabiloPt = (SideIdx == 0) ? Tabs.LeftStabilo : Tabs.RightStabilo;

        // A-row: 2 inner mains on A-riser + 1 outer main on A'-riser
        if (RowA.Num() >= 3)
        {
            const int32 N = RowA.Num();
            const int32 Cut1 = N / 3;
            const int32 Cut2 = (2 * N) / 3;
            if (SideIdx == 0) // Left side tabs ordered from outer (-1) to inner (0)
            {
                AddCascadeGroup(RiserTopAp, RowA, 0, Cut1, WindSimGear::Linear(ActiveSpec.MainALineColor));
                AddCascadeGroup(RiserTopA,  RowA, Cut1, Cut2 - Cut1, WindSimGear::Linear(ActiveSpec.MainALineColor));
                AddCascadeGroup(RiserTopA,  RowA, Cut2, N - Cut2, WindSimGear::Linear(ActiveSpec.MainALineColor));
            }
            else // Right side tabs ordered from inner (0) to outer (+1)
            {
                AddCascadeGroup(RiserTopA,  RowA, 0, Cut1, WindSimGear::Linear(ActiveSpec.MainALineColor));
                AddCascadeGroup(RiserTopA,  RowA, Cut1, Cut2 - Cut1, WindSimGear::Linear(ActiveSpec.MainALineColor));
                AddCascadeGroup(RiserTopAp, RowA, Cut2, N - Cut2, WindSimGear::Linear(ActiveSpec.MainALineColor));
            }
        }

        // B-row: 3 main lines fanning across span
        if (RowB.Num() >= 3)
        {
            const int32 N = RowB.Num();
            const int32 Cut1 = N / 3;
            const int32 Cut2 = (2 * N) / 3;
            AddCascadeGroup(RiserTopB, RowB, 0, Cut1, WindSimGear::Linear(ActiveSpec.MainBCLineColor));
            AddCascadeGroup(RiserTopB, RowB, Cut1, Cut2 - Cut1, WindSimGear::Linear(ActiveSpec.MainBCLineColor));
            AddCascadeGroup(RiserTopB, RowB, Cut2, N - Cut2, WindSimGear::Linear(ActiveSpec.MainBCLineColor));
        }

        // C-row: 2 main lines + outer stabilo line
        if (RowC.Num() >= 2)
        {
            const int32 N = RowC.Num();
            const int32 Mid = N / 2;
            AddCascadeGroup(RiserTopC, RowC, 0, Mid, WindSimGear::Linear(ActiveSpec.MainBCLineColor));
            AddCascadeGroup(RiserTopC, RowC, Mid, N - Mid, WindSimGear::Linear(ActiveSpec.MainBCLineColor));
        }
        if (!StabiloPt.IsNearlyZero())
        {
            FabricBuf.AddSegmentPrism(RiserTopB, StabiloPt, 0.16f, WindSimGear::Linear(ActiveSpec.MainALineColor), 3);
        }

        // Brake line cascade (bright yellow main line from toggle -> C-riser pulley -> trailing-edge fan!)
        // Brake toggle hangs neatly near shoulder/chest height and pulls smoothly downward as brake increases
        // Harness coordinates are eye-relative. Keep trim below the eyes even with long risers.
        const FVector TogglePos = Held[SideIdx] ? HeldHandCm[SideIdx] :
            FVector(23.0f + Brake * 4.0f, SideF * 32.0f, -12.0f - Brake * 34.0f);
        if (SideIdx == 0)
        {
            LastLeftTogglePos = TogglePos;
        }
        else
        {
            LastRightTogglePos = TogglePos;
        }

        // Brake handle: a padded grip across the palm, held by a webbing loop on a swivel. The loop hangs
        // from its line, so it points to the pulley.
        const FVector Pull = (BrakePulley - TogglePos).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
        const FVector Across = FVector::VectorPlaneProject(FVector::RightVector, Pull).GetSafeNormal();
        const FColor HandleColor = WindSimGear::Linear(ActiveSpec.ToggleColor);
        const FColor GripColor = WindSimGear::Linear(FColor(44, 46, 52, 255));
        const FVector Swivel = TogglePos + Pull * 11.5f;
        for (const float End : {-1.0f, 1.0f})
        {
            FabricBuf.AddWebbing(WindSimGear::Spline({TogglePos + Across * (End * 5.0f) - Pull * 0.4f,
                                                      TogglePos + Across * (End * 5.3f) + Pull * 3.0f,
                                                      TogglePos + Across * (End * 2.6f) + Pull * 8.0f,
                                                      TogglePos + Across * (End * 0.3f) + Pull * 10.4f}, 6),
                                 FVector::CrossProduct(Pull, Across), 1.8f, 0.4f, HandleColor);
            FabricBuf.AddRounded(TogglePos + Across * (End * 5.0f), FVector(1.35f, 0.7f, 1.35f), FRotationMatrix::MakeFromZY(Pull, Across).ToQuat(),
                                 0.6f, HandleColor, 9, 14);
        }
        FabricBuf.AddCord({TogglePos - Across * 4.7f, TogglePos - Across * 2.4f, TogglePos, TogglePos + Across * 2.4f, TogglePos + Across * 4.7f},
                          1.15f, GripColor, 12);
        FabricBuf.AddRounded(TogglePos + Pull * 9.6f, FVector(1.15f, 0.95f, 1.5f), FRotationMatrix::MakeFromZY(Pull, Across).ToQuat(), 0.4f,
                             GripColor, 9, 16);
        HardwareBuf.AddRounded(Swivel, FVector(0.55f, 0.55f, 0.95f), FRotationMatrix::MakeFromZY(Pull, Across).ToQuat(), 0.7f, SteelColor, 9, 12);
        FabricBuf.AddSegmentPrism(Swivel, BrakePulley, 0.16f, WindSimGear::Linear(ActiveSpec.BrakeLineColor), 6);

        // Upper brake fan from pulley -> brake fork -> 2 sub-forks -> trailing edge tabs
        if (BrakeTE.Num() > 0 && SmoothInfl > 0.15f)
        {
            FVector TeCenter = FVector::ZeroVector;
            for (const FVector& Pt : BrakeTE)
            {
                TeCenter += Pt;
            }
            TeCenter /= static_cast<float>(BrakeTE.Num());
            const FVector BrakeFork = FMath::Lerp(BrakePulley, TeCenter, 0.70f);
            FabricBuf.AddSegmentPrism(BrakePulley, BrakeFork, 0.24f, WindSimGear::Linear(ActiveSpec.BrakeLineColor), 3);

            const int32 Half = FMath::Max(1, BrakeTE.Num() / 2);
            const int32 BRanges[2][2] = {{0, Half}, {Half, BrakeTE.Num()}};
            for (int32 r = 0; r < 2; ++r)
            {
                if (BRanges[r][1] <= BRanges[r][0]) continue;
                FVector SubC = FVector::ZeroVector;
                for (int32 k = BRanges[r][0]; k < BRanges[r][1]; ++k) SubC += BrakeTE[k];
                SubC /= static_cast<float>(BRanges[r][1] - BRanges[r][0]);
                const FVector SubFork = FMath::Lerp(BrakePulley, SubC, 0.86f);
                FabricBuf.AddSegmentPrism(BrakeFork, SubFork, 0.16f, WindSimGear::Linear(ActiveSpec.BrakeLineColor), 3);
                for (int32 k = BRanges[r][0]; k < BRanges[r][1]; ++k)
                {
                    FabricBuf.AddSegmentPrism(SubFork, BrakeTE[k], 0.11f, WindSimGear::Linear(ActiveSpec.UpperGalleryColor), 3);
                }
            }
        }
    }

    // The lines move every frame in a turn. Reuse the GPU buffers unless the topology changed.
    const auto Upload = [&](int32 Section, FMeshBuf& Buf)
    {
        if (RiggingVertexCount[Section] == Buf.V.Num() && RiggingMesh->GetNumSections() > Section)
        {
            RiggingMesh->UpdateMeshSection(Section, Buf.V, Buf.N, Buf.UV, Buf.C, Buf.Tangents());
        }
        else
        {
            RiggingMesh->CreateMeshSection(Section, Buf.V, Buf.T, Buf.N, Buf.UV, Buf.C, Buf.Tangents(), false);
            RiggingVertexCount[Section] = Buf.V.Num();
        }
    };
    Upload(0, FabricBuf);
    Upload(1, HardwareBuf);
}
