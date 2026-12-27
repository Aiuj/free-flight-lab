#include "WindSimVarioComponent.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Misc/App.h"
#include "TextureResource.h"
#include "WindSimLanguage.h"
#include "WindSimUE.h"

namespace
{
    // Modern XC instrument palette (high-contrast dark slate cockpit theme)
    const FLinearColor ColBg(0.035f, 0.048f, 0.068f, 1.0f);
    const FLinearColor ColCard(0.065f, 0.088f, 0.120f, 1.0f);
    const FLinearColor ColCardBorder(0.16f, 0.22f, 0.30f, 1.0f);
    const FLinearColor ColHeaderBg(0.022f, 0.032f, 0.048f, 1.0f);
    const FLinearColor ColLabel(0.56f, 0.68f, 0.80f, 1.0f);
    const FLinearColor ColText(0.95f, 0.97f, 1.0f, 1.0f);
    const FLinearColor ColCyan(0.28f, 0.86f, 1.0f, 1.0f);
    const FLinearColor ColGreen(0.22f, 0.95f, 0.44f, 1.0f);
    const FLinearColor ColAmber(1.0f, 0.78f, 0.22f, 1.0f);
    const FLinearColor ColRed(1.0f, 0.32f, 0.26f, 1.0f);

    void DrawFilledRect(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& Col)
    {
        if (W <= 0.0f || H <= 0.0f) return;
        FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Col);
        Tile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Tile);
    }

    void DrawRectOutline(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& Col, float Thickness = 1.5f)
    {
        DrawFilledRect(Canvas, X, Y, W, Thickness, Col);
        DrawFilledRect(Canvas, X, Y + H - Thickness, W, Thickness, Col);
        DrawFilledRect(Canvas, X, Y, Thickness, H, Col);
        DrawFilledRect(Canvas, X + W - Thickness, Y, Thickness, H, Col);
    }

    void DrawSegment(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, const FLinearColor& Col, float Thickness = 2.0f)
    {
        FCanvasLineItem Line(A, B);
        Line.SetColor(Col);
        Line.LineThickness = Thickness;
        Canvas->DrawItem(Line);
    }

    void DrawCircleOutline(UCanvas* Canvas, const FVector2D& Center, float Radius, int32 Segs, const FLinearColor& Col, float Thickness = 1.5f)
    {
        FVector2D Prev = Center + FVector2D(Radius, 0.0f);
        for (int32 i = 1; i <= Segs; ++i)
        {
            const float Ang = (2.0f * PI * static_cast<float>(i)) / static_cast<float>(Segs);
            const FVector2D Curr = Center + FVector2D(FMath::Cos(Ang) * Radius, FMath::Sin(Ang) * Radius);
            DrawSegment(Canvas, Prev, Curr, Col, Thickness);
            Prev = Curr;
        }
    }

    void DrawTextFit(UCanvas* Canvas, UFont* Font, const FString& Text,
                     float X, float Y, float MaxW, float MaxH,
                     const FLinearColor& Col, bool bRightAlign = false, bool bCenterAlign = false)
    {
        if (Font == nullptr || Text.IsEmpty()) return;
        float Tw = 0.0f;
        float Th = 0.0f;
        Canvas->StrLen(Font, Text, Tw, Th);
        if (Tw <= 1e-3f || Th <= 1e-3f) return;

        const float Scale = FMath::Min(MaxW / Tw, MaxH / Th);
        const float DrawW = Tw * Scale;
        const float DrawH = Th * Scale;

        float DrawX = X;
        if (bRightAlign)
        {
            DrawX = X + MaxW - DrawW;
        }
        else if (bCenterAlign)
        {
            DrawX = X + (MaxW - DrawW) * 0.5f;
        }
        const float DrawY = Y + (MaxH - DrawH) * 0.5f;

        FCanvasTextItem Item(FVector2D(DrawX, DrawY), FText::FromString(Text), Font, Col);
        Item.Scale = FVector2D(Scale, Scale);
        Item.bOutlined = true;
        Item.OutlineColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.85f);
        Canvas->DrawItem(Item);
    }

    // Hypsometric Provence relief color ramp from elevation (metres MSL)
    FLinearColor HypsometricColor(float ElevM)
    {
        // Valley (~90-130m) -> Lower slopes (130-185m) -> Limestone mid (185-245m) -> Ridge crest (245-340m)
        const FLinearColor C0(0.14f, 0.24f, 0.16f); // Valley olive-green
        const FLinearColor C1(0.24f, 0.34f, 0.20f); // Lower slope garrigue
        const FLinearColor C2(0.42f, 0.40f, 0.25f); // Mid slope warm ochre
        const FLinearColor C3(0.56f, 0.48f, 0.36f); // Upper limestone/terracotta
        const FLinearColor C4(0.68f, 0.65f, 0.58f); // Barres Rouges crest

        if (ElevM < 130.0f)
        {
            return FMath::Lerp(C0, C1, FMath::Clamp((ElevM - 85.0f) / 45.0f, 0.0f, 1.0f));
        }
        if (ElevM < 190.0f)
        {
            return FMath::Lerp(C1, C2, (ElevM - 130.0f) / 60.0f);
        }
        if (ElevM < 250.0f)
        {
            return FMath::Lerp(C2, C3, (ElevM - 190.0f) / 60.0f);
        }
        return FMath::Lerp(C3, C4, FMath::Clamp((ElevM - 250.0f) / 90.0f, 0.0f, 1.0f));
    }
}

namespace
{
    // Valley meadows -> forest -> high pastures -> limestone
    FLinearColor AlpineColor(float ElevM)
    {
        static const TPair<float, FLinearColor> Stops[] = {
            {450.0f, FLinearColor(0.30f, 0.42f, 0.20f)},  {800.0f, FLinearColor(0.16f, 0.30f, 0.15f)},
            {1300.0f, FLinearColor(0.20f, 0.30f, 0.17f)}, {1700.0f, FLinearColor(0.42f, 0.42f, 0.27f)},
            {2300.0f, FLinearColor(0.70f, 0.69f, 0.66f)}};
        for (int32 I = 1; I < UE_ARRAY_COUNT(Stops); ++I)
        {
            if (ElevM < Stops[I].Key)
            {
                return FMath::Lerp(Stops[I - 1].Value, Stops[I].Value,
                                   FMath::Clamp((ElevM - Stops[I - 1].Key) / (Stops[I].Key - Stops[I - 1].Key), 0.0f, 1.0f));
            }
        }
        return Stops[UE_ARRAY_COUNT(Stops) - 1].Value;
    }
}

UWindSimVarioComponent::UWindSimVarioComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UWindSimVarioComponent::InitializeRenderTarget()
{
    if (!FApp::CanEverRender())
    {
        return;
    }

    if (VarioRenderTarget == nullptr)
    {
        VarioRenderTarget = UCanvasRenderTarget2D::CreateCanvasRenderTarget2D(
            this, UCanvasRenderTarget2D::StaticClass(), ScreenWidth, ScreenHeight);
        if (VarioRenderTarget != nullptr)
        {
            VarioRenderTarget->ClearColor = ColBg;
            VarioRenderTarget->OnCanvasRenderTargetUpdate.AddDynamic(
                this, &UWindSimVarioComponent::HandleCanvasUpdate);
            bDirtyCanvas = true;
            VarioRenderTarget->FastUpdateResource();
        }
    }
}

void UWindSimVarioComponent::CycleMapZoom()
{
    SetMapZoomLevel((MapZoomLevel + 1) % (FWindSimSiteOption::Active().bFar ? 4 : 3));
}

void UWindSimVarioComponent::SetMapZoomLevel(int32 NewLevel)
{
    MapZoomLevel = FMath::Clamp(NewLevel, 0, FWindSimSiteOption::Active().bFar ? 3 : 2);
    bDirtyCanvas = true;
}

float UWindSimVarioComponent::GetMapZoomFactor() const
{
    switch (MapZoomLevel)
    {
        case 1:  return 2.5f;
        case 2:  return 5.0f;
        case 3:  return 1100.0f / 12000.0f;
        default: return 1.0f;
    }
}

FString UWindSimVarioComponent::GetMapZoomLabel() const
{
    switch (MapZoomLevel)
    {
        case 1:  return TEXT("2.5x");
        case 2:  return TEXT("5x");
        case 3:  return TEXT("12 km");
        default: return TEXT("1x");
    }
}

void UWindSimVarioComponent::ResetFlightTrack()
{
    GpsTrack.Reset();
    VarioWindow.Reset();
    IncidentUntilS = FilterTimeS = -1;
    IncidentText.Reset();
    PeakLeft = PeakRight = 0;
    IntegratedVarioMs = 0.0f;
    PeakClimbMs = 0.0f;
    PeakClimbDecayTimer = 0.0f;
    CurrentGlideRatio = 0.0f;
    LastTrackRecordTimeS = -10.0;
    bDirtyCanvas = true;
}

void UWindSimVarioComponent::SetRoute(const FWindSimRoute* InRoute, const FWindSimRouteProgress& P)
{
    RouteLine1.Reset();
    RouteLine2.Reset();
    if (InRoute == nullptr || !P.bActive)
    {
        RouteNext = INDEX_NONE;
        return;
    }
    if (RouteNext == INDEX_NONE || Route.Id != InRoute->Id)
    {
        Route = *InRoute;
    }
    RouteNext = P.Next;
    const FString Time = FString::Printf(TEXT("%d:%02d"), FMath::FloorToInt32(P.ElapsedS) / 60, FMath::FloorToInt32(P.ElapsedS) % 60);
    if (P.bFinished)
    {
        RouteLine1 = WsTr(TEXT("PARCOURS TERMINE"), TEXT("ROUTE FINISHED"));
        RouteLine2 = WS_PRINTF(TEXT("%s  en %s"), TEXT("%s  in %s"), *WsName(Route.Name), *Time);
        return;
    }
    if (Route.Turnpoints.IsValidIndex(P.Next))
    {
        RouteLine1 = FString::Printf(TEXT("%d/%d %s  %03.0f deg"), P.Next + 1, Route.Turnpoints.Num(),
                                     *WsName(Route.Turnpoints[P.Next].Name), P.BearingDeg);
    }
    // The glide is what the wing needs to arrive with a margin above the ground.
    RouteLine2 = !P.bStarted
        ? FString(WsTr(TEXT("Quittez le cylindre de depart"), TEXT("Leave the start cylinder")))
        : WS_PRINTF(TEXT("%.1f km  fin. %s  reste %.1f km  %s"), TEXT("%.1f km  L/D %s  left %.1f km  %s"), P.DistanceToNextM / 1000.0,
                          P.GlideToNext > 0.0 ? *FString::Printf(TEXT("%.1f"), FMath::Min(P.GlideToNext, 99.0)) : WsTr(TEXT("trop bas"), TEXT("too low")),
                          P.RemainingM / 1000.0, *Time);
}

void UWindSimVarioComponent::RebuildTerrainCache(const FWindSimSessionAdapter& SessionAdapter)
{
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    if (Site.bFar && bTerrainCacheValid && CachedSiteId == Site.Id)
    {
        return;
    }
    const double StartS = FPlatformTime::Seconds();
    const int32 TerrainGridSize = Site.MapGridSize;
    if (TerrainGridSize != GridSize)
    {
        TerrainMapTexture = nullptr;
    }
    GridSize = TerrainGridSize;
    MapM = Site.MapBoundsM;
    CachedSiteId = Site.bFar ? Site.Id : FString();
    const double MapMinEastM = MapM.Min.X, MapMaxEastM = MapM.Max.X, MapMinNorthM = MapM.Min.Y, MapMaxNorthM = MapM.Max.Y;
    CachedTerrainHeightsM.SetNum(TerrainGridSize * TerrainGridSize);
    bTerrainCacheValid = false;

    const double SpanE = MapMaxEastM - MapMinEastM;
    const double SpanN = MapMaxNorthM - MapMinNorthM;
    const double CellE = SpanE / static_cast<double>(TerrainGridSize - 1);
    const double CellN = SpanN / static_cast<double>(TerrainGridSize - 1);

    int32 ValidCount = 0;
    for (int32 Row = 0; Row < TerrainGridSize; ++Row)
    {
        // Row 0 = North (MapMaxNorthM), Row N-1 = South (MapMinNorthM) so texture V=0 is North
        const double NorthM = MapMaxNorthM - static_cast<double>(Row) * CellN;
        for (int32 Col = 0; Col < TerrainGridSize; ++Col)
        {
            const double EastM = MapMinEastM + static_cast<double>(Col) * CellE;
            double HeightM = Site.LandingElevationM;
            if (SessionAdapter.QueryTerrainElevationM(EastM, NorthM, HeightM))
            {
                ++ValidCount;
            }
            CachedTerrainHeightsM[Row * TerrainGridSize + Col] = static_cast<float>(HeightM);
        }
    }

    bTerrainCacheValid = (ValidCount > 0);

    // Build shaded topographic relief texture (only when rendering is available)
    if (!FApp::CanEverRender())
    {
        return;
    }

    if (TerrainMapTexture == nullptr)
    {
        TerrainMapTexture = UTexture2D::CreateTransient(TerrainGridSize, TerrainGridSize, PF_B8G8R8A8);
        if (TerrainMapTexture != nullptr)
        {
            TerrainMapTexture->SRGB = true;
            TerrainMapTexture->Filter = TF_Bilinear;
            TerrainMapTexture->AddressX = TA_Clamp;
            TerrainMapTexture->AddressY = TA_Clamp;
        }
    }

    if (TerrainMapTexture == nullptr || TerrainMapTexture->GetPlatformData() == nullptr ||
        TerrainMapTexture->GetPlatformData()->Mips.Num() == 0)
    {
        return;
    }

    const FVector SunDir = FVector(-0.58f, 0.58f, 0.57f).GetSafeNormal(); // NW raking sun for classic cartographic hillshade
    FTexture2DMipMap& Mip = TerrainMapTexture->GetPlatformData()->Mips[0];
    uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
    if (Pixels != nullptr)
    {
        for (int32 Row = 0; Row < TerrainGridSize; ++Row)
        {
            const int32 RowN = FMath::Max(0, Row - 1);
            const int32 RowS = FMath::Min(TerrainGridSize - 1, Row + 1);
            for (int32 Col = 0; Col < TerrainGridSize; ++Col)
            {
                const int32 ColW = FMath::Max(0, Col - 1);
                const int32 ColE = FMath::Min(TerrainGridSize - 1, Col + 1);

                const float H = CachedTerrainHeightsM[Row * TerrainGridSize + Col];
                const float HW = CachedTerrainHeightsM[Row * TerrainGridSize + ColW];
                const float HE = CachedTerrainHeightsM[Row * TerrainGridSize + ColE];
                const float HN = CachedTerrainHeightsM[RowN * TerrainGridSize + Col];
                const float HS = CachedTerrainHeightsM[RowS * TerrainGridSize + Col];

                const float DhDe = (HE - HW) / static_cast<float>(2.0 * CellE);
                const float DhDn = (HN - HS) / static_cast<float>(2.0 * CellN);
                const FVector Normal = FVector(-DhDe * 1.45f, -DhDn * 1.45f, 1.0f).GetSafeNormal();
                const float Shade = FMath::Clamp(0.48f + 0.62f * FVector::DotProduct(Normal, SunDir), 0.30f, 1.18f);

                const bool bWater = Site.LakeLevelM > 0.0 && FMath::Abs(H - Site.LakeLevelM) < 0.02;
                FLinearColor ColLin = bWater ? FLinearColor(0.07f, 0.24f, 0.42f)
                    : (Site.bFar ? AlpineColor(H) : HypsometricColor(H)) * Shade;

                // Crisp 20 m and 100 m topographic contour lines, 100 m and 500 m in the mountains
                const float Minor = Site.bFar ? 100.0f : 20.0f;
                const int32 Band20 = FMath::FloorToInt(H / Minor);
                const int32 Band20E = FMath::FloorToInt(HE / Minor);
                const int32 Band20S = FMath::FloorToInt(HS / Minor);
                if (Band20 != Band20E || Band20 != Band20S)
                {
                    const int32 Band100 = FMath::FloorToInt(H / (Minor * 5.0f));
                    const int32 Band100E = FMath::FloorToInt(HE / (Minor * 5.0f));
                    const int32 Band100S = FMath::FloorToInt(HS / (Minor * 5.0f));
                    const bool bMajor = (Band100 != Band100E || Band100 != Band100S);
                    ColLin *= bMajor ? 0.42f : 0.70f;
                }

                const FColor OutC = ColLin.ToFColor(true);
                const int32 Idx = (Row * TerrainGridSize + Col) * 4;
                Pixels[Idx + 0] = OutC.B;
                Pixels[Idx + 1] = OutC.G;
                Pixels[Idx + 2] = OutC.R;
                Pixels[Idx + 3] = 255;
            }
        }
        Mip.BulkData.Unlock();
        TerrainMapTexture->UpdateResource();
    }

    bDirtyCanvas = true;
}

bool UWindSimVarioComponent::SampleCachedTerrainM(double EastM, double NorthM, float& OutHeightM) const
{
    const int32 TerrainGridSize = GridSize;
    const double MapMinEastM = MapM.Min.X, MapMaxEastM = MapM.Max.X, MapMinNorthM = MapM.Min.Y, MapMaxNorthM = MapM.Max.Y;
    if (!bTerrainCacheValid || CachedTerrainHeightsM.Num() != TerrainGridSize * TerrainGridSize)
    {
        OutHeightM = 0.0f;
        return false;
    }

    const double U = (EastM - MapMinEastM) / (MapMaxEastM - MapMinEastM);
    const double V = (MapMaxNorthM - NorthM) / (MapMaxNorthM - MapMinNorthM);
    if (U < 0.0 || U > 1.0 || V < 0.0 || V > 1.0)
    {
        OutHeightM = 0.0f;
        return false;
    }

    const double Fx = U * static_cast<double>(TerrainGridSize - 1);
    const double Fy = V * static_cast<double>(TerrainGridSize - 1);
    const int32 X0 = FMath::Clamp(FMath::FloorToInt(Fx), 0, TerrainGridSize - 2);
    const int32 Y0 = FMath::Clamp(FMath::FloorToInt(Fy), 0, TerrainGridSize - 2);
    const float Tx = static_cast<float>(Fx - X0);
    const float Ty = static_cast<float>(Fy - Y0);

    const float H00 = CachedTerrainHeightsM[Y0 * TerrainGridSize + X0];
    const float H10 = CachedTerrainHeightsM[Y0 * TerrainGridSize + (X0 + 1)];
    const float H01 = CachedTerrainHeightsM[(Y0 + 1) * TerrainGridSize + X0];
    const float H11 = CachedTerrainHeightsM[(Y0 + 1) * TerrainGridSize + (X0 + 1)];

    OutHeightM = FMath::Lerp(FMath::Lerp(H00, H10, Tx), FMath::Lerp(H01, H11, Tx), Ty);
    return true;
}

void UWindSimVarioComponent::UpdateLeeZones(const FWindSimSessionAdapter& SessionAdapter)
{
    LeeZones.Reset();
    constexpr int32 HalfE = 20, HalfN = 14;
    // The map shows 1100 m by 690 m at zoom 1. Cells stay fixed on the ground.
    LeeCellM = 1100.0 / GetMapZoomFactor() / (2 * HalfE - 2);
    const auto& T = SessionAdapter.GetTelemetry();
    const int64 E0 = FMath::RoundToInt64(T.EastM / LeeCellM), N0 = FMath::RoundToInt64(T.NorthM / LeeCellM);
    for (int32 I = -HalfE; I <= HalfE; ++I)
    {
        for (int32 J = -HalfN; J <= HalfN; ++J)
        {
            const double E = (E0 + I) * LeeCellM, N = (N0 + J) * LeeCellM;
            FWindSimLeeRotor R;
            if (!SessionAdapter.QueryLeeRotor(E, N, R) || R.WavelengthM <= 0.0) continue;
            if (R.Intensity >= 0.10) LeeZones.Add(FVector(E, N, R.Intensity));
        }
    }
}

void UWindSimVarioComponent::UpdateVario(float DeltaSeconds,
                                         const FWindSimTelemetry& Telemetry,
                                         bool bAudioMuted,
                                         const FString& TrackingWarningText,
                                         float Fps)
{
    // Detect session reset (SimTimeS jumped backwards)
    if (Telemetry.bValid && LastTelemetry.bValid && Telemetry.SimTimeS + 0.05 < LastTelemetry.SimTimeS)
    {
        ResetFlightTrack();
    }

    // Two damped stages with a fixed time constant in simulation seconds.
    // The cockpit, GPS trace and tone share this indication. Physics stays raw.
    const double Now = Telemetry.SimTimeS;
    const bool bFlying = Telemetry.bValid && Telemetry.FlightPhase == EWindSimFlightPhase::Airborne;
    const double Previous = LastTelemetry.VarioMs;
    LastTelemetry = Telemetry;
    if (!bFlying || FilterTimeS < 0 || Now < FilterTimeS)
    {
        SmoothedRate = Telemetry.VarioMs;
    }
    else
    {
        const double Step = (Now - FilterTimeS) / 0.65;
        const double Decay = FMath::Exp(-Step);
        LastTelemetry.VarioMs = Telemetry.VarioMs + Decay *
            (Previous - Telemetry.VarioMs + Step * (SmoothedRate - Telemetry.VarioMs));
        SmoothedRate = Telemetry.VarioMs + Decay * (SmoothedRate - Telemetry.VarioMs);
    }
    FilterTimeS = bFlying ? Now : -1;
    if (!bFlying || Now > IncidentUntilS)
    {
        PeakLeft = PeakRight = 0;
        IncidentText.Reset();
    }
    if (bFlying && FMath::Max(Telemetry.CollapseLeft, Telemetry.CollapseRight) >= 0.08f)
    {
        const bool bNew = PeakLeft == 0 && PeakRight == 0;
        if (bNew || FMath::Max(Telemetry.CollapseLeft, Telemetry.CollapseRight) > FMath::Max(PeakLeft, PeakRight))
        {
            PeakLeft = Telemetry.CollapseLeft;
            PeakRight = Telemetry.CollapseRight;
        }
        const TCHAR* Side = FMath::Min(PeakLeft, PeakRight) > 0.65f * FMath::Max(PeakLeft, PeakRight)
            ? WsTr(TEXT("BILATERALE"), TEXT("BOTH SIDES")) : (PeakLeft > PeakRight ? WsTr(TEXT("GAUCHE"), TEXT("LEFT")) : WsTr(TEXT("DROITE"), TEXT("RIGHT")));
        IncidentText = WS_PRINTF(TEXT("FERMETURE %s   G %.0f%%   D %.0f%%"), TEXT("COLLAPSE %s   L %.0f%%   R %.0f%%"), Side, PeakLeft * 100, PeakRight * 100);
        IncidentUntilS = Now + 4;
        if (bNew) UE_LOG(LogWindSimUE, Log, TEXT("Incident t=%.2f %s turbulence=%.2f"), Now, *IncidentText, Telemetry.TurbulenceIntensity);
    }
    else if (bFlying && Telemetry.Reserve <= 0.01f &&
             (FMath::Max(Telemetry.StallLeft, Telemetry.StallRight) > 0.35f || FMath::Abs(Telemetry.Spiral) > 0.3f))
    {
        const float Both = FMath::Min(Telemetry.StallLeft, Telemetry.StallRight);
        const bool bStalled = FMath::Max(Telemetry.StallLeft, Telemetry.StallRight) > 0.35f;
        const bool bRight = bStalled ? Telemetry.StallRight > Telemetry.StallLeft : Telemetry.Spiral > 0.0f;
        const TCHAR* Side = bRight ? WsTr(TEXT("DROITE"), TEXT("RIGHT")) : WsTr(TEXT("GAUCHE"), TEXT("LEFT"));
        IncidentText = !bStalled
            ? WS_PRINTF(TEXT("SPIRALE %s   %+.0f m/s   %.1f G"), TEXT("SPIRAL %s   %+.0f m/s   %.1f G"), Side, Telemetry.VarioMs, Telemetry.LoadFactor)
            : Both > 0.35f
                ? WS_PRINTF(TEXT("DECROCHAGE   %+.0f m/s   Lever les freins"), TEXT("STALL   %+.0f m/s   Release the brakes"), Telemetry.VarioMs)
                : WS_PRINTF(TEXT("VRILLE %s   Lever les freins"), TEXT("SPIN %s   Release the brakes"), Side);
        IncidentUntilS = Now + 0.5;
    }
    else if (bFlying && (Telemetry.Reserve > 0.01f || Telemetry.BStall > 0.3f || Telemetry.BigEars > 0.3f))
    {
        IncidentText = Telemetry.Reserve > 0.01f
            ? WS_PRINTF(TEXT("SECOURS OUVERT %.0f%%   %+.1f m/s"), TEXT("RESERVE OPEN %.0f%%   %+.1f m/s"), Telemetry.Reserve * 100, Telemetry.VarioMs)
            : Telemetry.BStall > 0.3f
                ? WS_PRINTF(TEXT("B-STALL   %+.1f m/s   Relacher = remise en vol"), TEXT("B-STALL   %+.1f m/s   Release = fly again"), Telemetry.VarioMs)
                : WS_PRINTF(TEXT("GRANDES OREILLES   %+.1f m/s"), TEXT("BIG EARS   %+.1f m/s"), Telemetry.VarioMs);
        IncidentUntilS = Now + 0.5;
    }
    else if (bFlying && PeakLeft == 0 && PeakRight == 0 && FMath::Abs(Telemetry.AttitudeUe.Rotator().Roll) > 45)
    {
        if (IncidentText.IsEmpty()) UE_LOG(LogWindSimUE, Log, TEXT("Strong bank t=%.2f roll=%.1f"), Now, Telemetry.AttitudeUe.Rotator().Roll);
        IncidentText = WS_PRINTF(TEXT("FORTE INCLINAISON   %.0f deg   %.1f G"), TEXT("STEEP BANK   %.0f deg   %.1f G"),
                                       FMath::Abs(Telemetry.AttitudeUe.Rotator().Roll), Telemetry.LoadFactor);
        IncidentUntilS = Now + 2;
    }
    bLastAudioMuted = bAudioMuted;
    LastTrackingWarning = TrackingWarningText;
    LastFps = Fps;

    if (Telemetry.bValid)
    {
        const float Vario = static_cast<float>(LastTelemetry.VarioMs);

        // 20-second integrated vario average
        if (VarioWindow.IsEmpty() || Telemetry.SimTimeS > VarioWindow.Last().SimTimeS)
        {
            VarioWindow.Add({Telemetry.SimTimeS, Vario});
        }
        while (VarioWindow.Num() > 1 && (Telemetry.SimTimeS - VarioWindow[0].SimTimeS) > 20.0)
        {
            VarioWindow.RemoveAt(0);
        }
        float Sum = 0.0f;
        for (const FVarioSample& S : VarioWindow)
        {
            Sum += S.VarioMs;
        }
        IntegratedVarioMs = (VarioWindow.Num() > 0) ? (Sum / static_cast<float>(VarioWindow.Num())) : Vario;

        // Peak climb marker with gentle decay
        if (Vario >= PeakClimbMs)
        {
            PeakClimbMs = Vario;
            PeakClimbDecayTimer = 0.0f;
        }
        else
        {
            PeakClimbDecayTimer += DeltaSeconds;
            if (PeakClimbDecayTimer > 1.5f)
            {
                PeakClimbMs = FMath::FInterpTo(PeakClimbMs, FMath::Max(0.0f, Vario), DeltaSeconds, 0.8f);
            }
        }

        // Instant glide ratio (L/D) over ground when sinking
        if (LastTelemetry.VarioMs < -0.15 && Telemetry.GroundspeedMs > 1.0)
        {
            CurrentGlideRatio = FMath::Clamp(
                static_cast<float>(Telemetry.GroundspeedMs / (-LastTelemetry.VarioMs)), 0.0f, 99.0f);
        }
        else
        {
            CurrentGlideRatio = 0.0f; // Climbing or stationary
        }

        // Record GPS track point every 0.6 s or >= 6 m moved
        const double DistSq = FMath::Square(Telemetry.EastM - LastTrackEastM) +
                              FMath::Square(Telemetry.NorthM - LastTrackNorthM);
        if (GpsTrack.Num() == 0 ||
            (Telemetry.SimTimeS - LastTrackRecordTimeS) >= 0.6 ||
            DistSq >= 36.0)
        {
            FWindSimGpsTrackPoint Pt;
            Pt.EastM = Telemetry.EastM;
            Pt.NorthM = Telemetry.NorthM;
            Pt.AltitudeMslM = Telemetry.AltitudeMslM;
            Pt.VarioMs = Vario;
            Pt.SimTimeS = Telemetry.SimTimeS;
            GpsTrack.Add(Pt);
            if (GpsTrack.Num() > MaxTrackPoints)
            {
                GpsTrack.RemoveAt(0);
            }
            LastTrackRecordTimeS = Telemetry.SimTimeS;
            LastTrackEastM = Telemetry.EastM;
            LastTrackNorthM = Telemetry.NorthM;
        }
    }

    // Refresh canvas at 20 Hz
    RedrawAccumS += DeltaSeconds;
    if (VarioRenderTarget != nullptr && (bDirtyCanvas || RedrawAccumS >= 0.05f))
    {
        RedrawAccumS = 0.0f;
        bDirtyCanvas = false;
        VarioRenderTarget->FastUpdateResource();
    }
}

FLinearColor UWindSimVarioComponent::ColorForVario(float VarioMs)
{
    if (VarioMs >= 1.2f) return FLinearColor(0.14f, 1.0f, 0.36f, 1.0f);
    if (VarioMs >= 0.2f) return FLinearColor(0.48f, 0.94f, 0.38f, 1.0f);
    if (VarioMs >= -1.2f) return FLinearColor(0.98f, 0.90f, 0.42f, 1.0f);
    if (VarioMs >= -2.4f) return FLinearColor(1.0f, 0.56f, 0.22f, 1.0f);
    return FLinearColor(1.0f, 0.28f, 0.24f, 1.0f);
}

FString UWindSimVarioComponent::CardinalFromDegrees(float Deg)
{
    const float Norm = FMath::Fmod(FMath::Fmod(Deg, 360.0f) + 360.0f, 360.0f);
    const TCHAR* Dirs[8] = {TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), WsTr(TEXT("SO"), TEXT("SW")), WsTr(TEXT("O"), TEXT("W")), WsTr(TEXT("NO"), TEXT("NW"))};
    const int32 Idx = FMath::RoundToInt(Norm / 45.0f) % 8;
    return Dirs[Idx];
}

void UWindSimVarioComponent::HandleCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height)
{
    if (Canvas == nullptr || GEngine == nullptr)
    {
        return;
    }

    DrawFilledRect(Canvas, 0.0f, 0.0f, static_cast<float>(Width), static_cast<float>(Height), ColBg);

    DrawTopBar(Canvas, Width);
    DrawLeftInstruments(Canvas);
    DrawMovingMap(Canvas);
    DrawTerrainProfile(Canvas);

    // Tracking-loss emergency overlay banner, or pedagogical turbulence/collapse alert strip
    if (!LastTrackingWarning.IsEmpty())
    {
        DrawFilledRect(Canvas, 8.0f, static_cast<float>(Height) - 44.0f, static_cast<float>(Width) - 16.0f, 36.0f,
                       FLinearColor(0.72f, 0.12f, 0.06f, 0.96f));
        UFont* Font = GEngine->GetLargeFont() ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
        DrawTextFit(Canvas, Font, LastTrackingWarning, 16.0f, static_cast<float>(Height) - 42.0f,
                    static_cast<float>(Width) - 32.0f, 32.0f, FLinearColor(1.0f, 0.95f, 0.45f, 1.0f), false, true);
    }
    else if (LastTelemetry.FlightPhase == EWindSimFlightPhase::Airborne)
    {
        FString AlertText;
        FLinearColor AlertBg(0.62f, 0.10f, 0.08f, 0.94f);
        FLinearColor AlertFg(1.0f, 0.95f, 0.55f, 1.0f);

        if (!IncidentText.IsEmpty())
        {
            AlertText = IncidentText;
        }
        else if (LastTelemetry.TurbulenceIntensity >=
                 (LastTelemetry.TurbulenceZone == EWindSimTurbulenceZone::TerrainRotor ? 0.10f : 0.25f))
        {
            const int32 Pct = FMath::RoundToInt(LastTelemetry.TurbulenceIntensity * 100.0f);
            switch (LastTelemetry.TurbulenceZone)
            {
                case EWindSimTurbulenceZone::TerrainRotor:
                    AlertText = WS_PRINTF(TEXT("ROULEAU TURBULENT SOUS LE VENT (%d%%) — Danger !"), TEXT("TURBULENT LEE ROTOR (%d%%) — danger!"), Pct);
                    AlertBg = FLinearColor(0.68f, 0.08f, 0.18f, 0.92f);
                    break;
                case EWindSimTurbulenceZone::ThermalLee:
                    AlertText = WS_PRINTF(TEXT("SOUS LE VENT D'UN THERMIQUE (%d%%) — Turbu !"), TEXT("IN THE LEE OF A THERMAL (%d%%) — rough!"), Pct);
                    AlertBg = FLinearColor(0.68f, 0.28f, 0.06f, 0.92f);
                    break;
                case EWindSimTurbulenceZone::ThermalShear:
                    AlertText = WS_PRINTF(TEXT("CISAILLEMENT BORD DE THERMIQUE (%d%%)"), TEXT("SHEAR AT THE THERMAL EDGE (%d%%)"), Pct);
                    AlertBg = FLinearColor(0.55f, 0.38f, 0.05f, 0.90f);
                    break;
                default:
                    break;
            }
        }

        if (!AlertText.IsEmpty())
        {
            DrawFilledRect(Canvas, 8.0f, static_cast<float>(Height) - 44.0f, static_cast<float>(Width) - 16.0f, 36.0f, AlertBg);
            UFont* Font = GEngine->GetLargeFont() ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
            DrawTextFit(Canvas, Font, AlertText, 16.0f, static_cast<float>(Height) - 42.0f,
                        static_cast<float>(Width) - 32.0f, 32.0f, AlertFg, false, true);
        }
    }
}

void UWindSimVarioComponent::DrawTopBar(UCanvas* Canvas, int32 Width) const
{
    UFont* Font = GEngine->GetLargeFont() ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
    const float BarH = 40.0f;
    DrawFilledRect(Canvas, 0.0f, 0.0f, static_cast<float>(Width), BarH, ColHeaderBg);
    DrawFilledRect(Canvas, 0.0f, BarH - 1.5f, static_cast<float>(Width), 1.5f, ColCardBorder);

    // GPS signal bars
    for (int32 i = 0; i < 4; ++i)
    {
        const float Bh = 7.0f + i * 4.5f;
        DrawFilledRect(Canvas, 12.0f + i * 6.5f, 30.0f - Bh, 4.5f, Bh, ColGreen);
    }
    DrawTextFit(Canvas, Font, TEXT("GPS 3D"), 42.0f, 8.0f, 76.0f, 24.0f, ColGreen);

    // Flight phase badge
    const TCHAR* PhaseStr = WsTr(TEXT("EN VOL"), TEXT("AIRBORNE"));
    FLinearColor PhaseCol = ColGreen;
    switch (LastTelemetry.FlightPhase)
    {
        case EWindSimFlightPhase::PreLaunch:      PhaseStr = WsTr(TEXT("AVANT DECO"), TEXT("PRE-LAUNCH")); PhaseCol = ColAmber; break;
        case EWindSimFlightPhase::Inflating:      PhaseStr = WsTr(TEXT("GONFLAGE"), TEXT("INFLATING")); PhaseCol = ColAmber; break;
        case EWindSimFlightPhase::GroundHandling: PhaseStr = WsTr(TEXT("VOILE LEVEE"), TEXT("OVERHEAD")); PhaseCol = ColCyan; break;
        case EWindSimFlightPhase::LaunchRun:      PhaseStr = WsTr(TEXT("COURSE"), TEXT("LAUNCH RUN")); PhaseCol = ColGreen; break;
        case EWindSimFlightPhase::LandingRun:     PhaseStr = WsTr(TEXT("ATTERRISSAGE"), TEXT("LANDING")); PhaseCol = ColGreen; break;
        case EWindSimFlightPhase::Landed:         PhaseStr = WsTr(TEXT("POSE"), TEXT("LANDED")); PhaseCol = ColCyan; break;
        case EWindSimFlightPhase::Crashed:        PhaseStr = TEXT("CRASH"); PhaseCol = ColRed; break;
        case EWindSimFlightPhase::Airborne:
        default:
            PhaseStr = LastTelemetry.bTouchdown ? WsTr(TEXT("CONTACT SOL"), TEXT("TOUCHDOWN")) : WsTr(TEXT("EN VOL"), TEXT("AIRBORNE"));
            PhaseCol = LastTelemetry.bTouchdown ? ColCyan : ColGreen;
            break;
    }
    DrawFilledRect(Canvas, 130.0f, 6.0f, 146.0f, 28.0f, FLinearColor(PhaseCol.R * 0.22f, PhaseCol.G * 0.22f, PhaseCol.B * 0.22f, 1.0f));
    DrawRectOutline(Canvas, 130.0f, 6.0f, 146.0f, 28.0f, PhaseCol, 1.5f);
    DrawTextFit(Canvas, Font, PhaseStr, 134.0f, 8.0f, 138.0f, 24.0f, PhaseCol, false, true);

    // Site & wind mode
    const TCHAR* WindBadge = (LastTelemetry.WindMode == EWindSimWindMode::Soaring) ? WsTr(TEXT("DYNAMIQUE"), TEXT("SOARING"))
        : (LastTelemetry.WindMode == EWindSimWindMode::RidgeWindNinja) ? WsTr(TEXT("RELIEF WN4"), TEXT("RIDGE WN4"))
        : (LastTelemetry.bGroundLaunchStart ? WsTr(TEXT("ECOLE"), TEXT("PRACTICE")) : WsTr(TEXT("UNIFORME"), TEXT("UNIFORM")));
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%s  |  %s"), *FWindSimSiteOption::Active().ShortName, WindBadge),
                292.0f, 8.0f, 340.0f, 24.0f, ColText);

    // Flight Timer MM:SS
    const int32 TotalSec = FMath::Max(0, FMath::FloorToInt(LastTelemetry.SimTimeS));
    const FString TimeStr = FString::Printf(TEXT("%02d:%02d"), TotalSec / 60, TotalSec % 60);
    DrawTextFit(Canvas, Font, TimeStr, 650.0f, 6.0f, 100.0f, 28.0f, ColCyan, false, true);

    // Audio indicator
    DrawTextFit(Canvas, Font, bLastAudioMuted ? WsTr(TEXT("MUET"), TEXT("MUTE")) : TEXT("VARIO ON"),
                768.0f, 8.0f, 110.0f, 24.0f, bLastAudioMuted ? ColRed : ColLabel, false, true);

    // Battery icon & FPS
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%.0f FPS"), LastFps), 886.0f, 9.0f, 76.0f, 22.0f, ColLabel, true);
    DrawRectOutline(Canvas, 972.0f, 11.0f, 34.0f, 18.0f, ColText, 1.5f);
    DrawFilledRect(Canvas, 1006.0f, 15.0f, 4.0f, 10.0f, ColText);
    DrawFilledRect(Canvas, 975.0f, 14.0f, 26.0f, 12.0f, ColGreen);
}

void UWindSimVarioComponent::DrawLeftInstruments(UCanvas* Canvas) const
{
    UFont* Font = GEngine->GetLargeFont() ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
    const FWindSimTelemetry& T = LastTelemetry;
    const float Vario = static_cast<float>(T.VarioMs);

    // --- 1. Vertical Analog Vario Scale (far left strip X=10..56, Y=48..540) ---
    const float BarX = 10.0f;
    const float BarY = 48.0f;
    const float BarW = 46.0f;
    const float BarH = 492.0f;
    DrawFilledRect(Canvas, BarX, BarY, BarW, BarH, ColCard);
    DrawRectOutline(Canvas, BarX, BarY, BarW, BarH, ColCardBorder, 1.5f);

    const float ZeroY = BarY + BarH * 0.5f;
    const float HalfH = BarH * 0.46f;

    // Horizontal scale ticks (-4 to +4 m/s)
    for (int32 TickVal = -4; TickVal <= 4; ++TickVal)
    {
        const float Ty = ZeroY - (static_cast<float>(TickVal) / 4.0f) * HalfH;
        const bool bZero = (TickVal == 0);
        DrawFilledRect(Canvas, BarX + 2.0f, Ty - (bZero ? 1.5f : 0.75f), BarW - 4.0f, bZero ? 3.0f : 1.5f,
                       bZero ? ColText : FLinearColor(0.28f, 0.34f, 0.42f, 0.85f));
    }

    // Segmented climb/sink bar
    const float ClampedV = FMath::Clamp(Vario, -4.0f, 4.0f);
    const float FillH = (FMath::Abs(ClampedV) / 4.0f) * HalfH;
    const FLinearColor BarCol = ColorForVario(Vario);
    if (ClampedV >= 0.0f)
    {
        DrawFilledRect(Canvas, BarX + 6.0f, ZeroY - FillH, BarW - 12.0f, FillH, BarCol);
    }
    else
    {
        DrawFilledRect(Canvas, BarX + 6.0f, ZeroY, BarW - 12.0f, FillH, BarCol);
    }

    // Peak climb marker
    if (PeakClimbMs > 0.15f)
    {
        const float PeakY = ZeroY - (FMath::Clamp(PeakClimbMs, 0.0f, 4.0f) / 4.0f) * HalfH;
        DrawFilledRect(Canvas, BarX + 4.0f, PeakY - 2.0f, BarW - 8.0f, 4.0f, ColText);
    }

    DrawTextFit(Canvas, Font, TEXT("+4"), BarX + 4.0f, BarY + 2.0f, BarW - 8.0f, 18.0f, ColGreen, false, true);
    DrawTextFit(Canvas, Font, TEXT("-4"), BarX + 4.0f, BarY + BarH - 20.0f, BarW - 8.0f, 18.0f, ColRed, false, true);

    // --- 2. Digital Vario & Average Vario Card (X=64..324, Y=48..178) ---
    const float ColX = 64.0f;
    const float ColW = 260.0f;
    DrawFilledRect(Canvas, ColX, 48.0f, ColW, 130.0f, ColCard);
    DrawRectOutline(Canvas, ColX, 48.0f, ColW, 130.0f, ColCardBorder, 1.5f);

    DrawTextFit(Canvas, Font, TEXT("VARIO"), ColX + 10.0f, 52.0f, 90.0f, 20.0f, ColLabel);
    DrawTextFit(Canvas, Font, TEXT("m/s"), ColX + ColW - 60.0f, 52.0f, 50.0f, 20.0f, ColLabel, true);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%+.1f"), Vario),
                ColX + 10.0f, 70.0f, ColW - 20.0f, 72.0f, BarCol, true);
    DrawFilledRect(Canvas, ColX + 10.0f, 146.0f, ColW - 20.0f, 1.0f, ColCardBorder);
    DrawTextFit(Canvas, Font, WsTr(TEXT("MOY 20s"), TEXT("AVG 20s")), ColX + 10.0f, 150.0f, 96.0f, 22.0f, ColLabel);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%+.1f m/s"), IntegratedVarioMs),
                ColX + 110.0f, 150.0f, 140.0f, 22.0f, ColorForVario(IntegratedVarioMs), true);

    // --- 3. Altitude MSL & AGL Cards (Y=186..298) ---
    const float HalfCardW = (ColW - 8.0f) * 0.5f;
    // ALT MSL
    DrawFilledRect(Canvas, ColX, 186.0f, HalfCardW, 110.0f, ColCard);
    DrawRectOutline(Canvas, ColX, 186.0f, HalfCardW, 110.0f, ColCardBorder, 1.5f);
    DrawTextFit(Canvas, Font, TEXT("ALT MSL"), ColX + 8.0f, 190.0f, HalfCardW - 16.0f, 20.0f, ColLabel);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%.0f"), T.AltitudeMslM),
                ColX + 8.0f, 214.0f, HalfCardW - 16.0f, 54.0f, ColText, true);
    DrawTextFit(Canvas, Font, TEXT("m"), ColX + 8.0f, 270.0f, HalfCardW - 16.0f, 20.0f, ColLabel, true);

    // ALT AGL (highlights amber/red when close to terrain!)
    const float AglX = ColX + HalfCardW + 8.0f;
    const FLinearColor AglCol = (T.AltitudeAglM < 15.0 && T.FlightPhase == EWindSimFlightPhase::Airborne) ? ColRed
        : ((T.AltitudeAglM < 35.0 && T.FlightPhase == EWindSimFlightPhase::Airborne) ? ColAmber : ColCyan);
    DrawFilledRect(Canvas, AglX, 186.0f, HalfCardW, 110.0f, ColCard);
    DrawRectOutline(Canvas, AglX, 186.0f, HalfCardW, 110.0f, ColCardBorder, 1.5f);
    DrawTextFit(Canvas, Font, TEXT("ALT AGL"), AglX + 8.0f, 190.0f, HalfCardW - 16.0f, 20.0f, ColLabel);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%.0f"), T.AltitudeAglM),
                AglX + 8.0f, 214.0f, HalfCardW - 16.0f, 54.0f, AglCol, true);
    DrawTextFit(Canvas, Font, WsTr(TEXT("m SOL"), TEXT("m GND")), AglX + 8.0f, 270.0f, HalfCardW - 16.0f, 20.0f, ColLabel, true);

    // --- 4. Groundspeed, Airspeed & Glide Ratio L/D (Y=304..414) ---
    DrawFilledRect(Canvas, ColX, 304.0f, HalfCardW, 110.0f, ColCard);
    DrawRectOutline(Canvas, ColX, 304.0f, HalfCardW, 110.0f, ColCardBorder, 1.5f);
    DrawTextFit(Canvas, Font, TEXT("GS km/h"), ColX + 8.0f, 308.0f, HalfCardW - 16.0f, 20.0f, ColLabel);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%.0f"), T.GroundspeedMs * 3.6),
                ColX + 8.0f, 330.0f, HalfCardW - 16.0f, 50.0f, ColText, true);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("TAS %.0f"), T.AirspeedMs * 3.6),
                ColX + 8.0f, 386.0f, HalfCardW - 16.0f, 22.0f, ColCyan, true);

    DrawFilledRect(Canvas, AglX, 304.0f, HalfCardW, 110.0f, ColCard);
    DrawRectOutline(Canvas, AglX, 304.0f, HalfCardW, 110.0f, ColCardBorder, 1.5f);
    DrawTextFit(Canvas, Font, WsTr(TEXT("FINESSE"), TEXT("GLIDE L/D")), AglX + 8.0f, 308.0f, HalfCardW - 16.0f, 20.0f, ColLabel);
    const FString GlideStr = (CurrentGlideRatio > 0.1f)
        ? FString::Printf(TEXT("%.1f"), CurrentGlideRatio)
        : ((Vario > 0.1f) ? WsTr(TEXT("MTE"), TEXT("CLB")) : TEXT("---"));
    DrawTextFit(Canvas, Font, GlideStr,
                AglX + 8.0f, 330.0f, HalfCardW - 16.0f, 50.0f, (Vario > 0.1f) ? ColGreen : ColText, true);
    DrawTextFit(Canvas, Font, WS_PRINTF(TEXT("CHUTE %.1f"), TEXT("SINK %.1f"), T.SinkRateMs),
                AglX + 8.0f, 386.0f, HalfCardW - 16.0f, 22.0f, ColLabel, true);

    // --- 5. Wind Compass Dial & Headwind/Crosswind Card (Y=422..540) ---
    DrawFilledRect(Canvas, ColX, 422.0f, ColW, 118.0f, ColCard);
    DrawRectOutline(Canvas, ColX, 422.0f, ColW, 118.0f, ColCardBorder, 1.5f);

    const FVector2D DialC(ColX + 58.0f, 481.0f);
    const float DialR = 44.0f;
    DrawCircleOutline(Canvas, DialC, DialR, 24, ColCardBorder, 1.5f);
    DrawTextFit(Canvas, Font, TEXT("N"), DialC.X - 8.0f, DialC.Y - DialR - 4.0f, 16.0f, 16.0f, ColCyan, false, true);

    // Wind vector (ambient wind ENU -> speed & direction wind is blowing FROM)
    const float WindSpeedMs = FMath::Sqrt(static_cast<float>(
        T.AmbientWindEastMs * T.AmbientWindEastMs + T.AmbientWindNorthMs * T.AmbientWindNorthMs));
    const float WindSpeedKmh = WindSpeedMs * 3.6f;
    float WindFromDeg = 0.0f;
    if (WindSpeedMs > 0.2f)
    {
        // Blowing towards (East, North), so FROM is (-East, -North)
        WindFromDeg = FMath::RadiansToDegrees(FMath::Atan2(
            static_cast<float>(-T.AmbientWindEastMs), static_cast<float>(-T.AmbientWindNorthMs)));
        if (WindFromDeg < 0.0f) WindFromDeg += 360.0f;

        // Draw arrow pointing in the direction the wind blows (from rim through center)
        const FVector2D FlowDir(static_cast<float>(T.AmbientWindEastMs / WindSpeedMs),
                                static_cast<float>(-T.AmbientWindNorthMs / WindSpeedMs));
        const FVector2D Tail = DialC - FlowDir * (DialR * 0.68f);
        const FVector2D Tip = DialC + FlowDir * (DialR * 0.68f);
        DrawSegment(Canvas, Tail, Tip, ColCyan, 3.0f);
        const FVector2D Perp(-FlowDir.Y, FlowDir.X);
        DrawSegment(Canvas, Tip, Tip - FlowDir * 10.0f + Perp * 6.0f, ColCyan, 2.5f);
        DrawSegment(Canvas, Tip, Tip - FlowDir * 10.0f - Perp * 6.0f, ColCyan, 2.5f);
    }

    DrawTextFit(Canvas, Font, WsTr(TEXT("VENT"), TEXT("WIND")), ColX + 114.0f, 428.0f, 136.0f, 20.0f, ColLabel);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("%s %.0f km/h"), *CardinalFromDegrees(WindFromDeg), WindSpeedKmh),
                ColX + 114.0f, 450.0f, 138.0f, 30.0f, ColText);
    DrawTextFit(Canvas, Font, WS_PRINTF(TEXT("FACE %+.1f m/s"), TEXT("HEAD %+.1f m/s"), T.HeadwindMs),
                ColX + 114.0f, 486.0f, 138.0f, 22.0f, ColCyan);
    DrawTextFit(Canvas, Font, WS_PRINTF(TEXT("ASC %+.1f m/s"), TEXT("W-UP %+.1f m/s"), T.AmbientWindUpMs),
                ColX + 114.0f, 510.0f, 138.0f, 22.0f, ColorForVario(static_cast<float>(T.AmbientWindUpMs)));

    // --- 6. Compact Trim & Controls Strip (X=10..324, Y=548..630) ---
    DrawFilledRect(Canvas, 10.0f, 548.0f, 314.0f, 82.0f, ColCard);
    DrawRectOutline(Canvas, 10.0f, 548.0f, 314.0f, 82.0f, ColCardBorder, 1.5f);

    auto MiniBar = [&](const TCHAR* Name, float Val01, float Rx, float Ry, float Rw, const FLinearColor& Fill)
    {
        DrawTextFit(Canvas, Font, Name, Rx, Ry, 58.0f, 18.0f, ColLabel);
        DrawFilledRect(Canvas, Rx + 62.0f, Ry + 3.0f, Rw - 62.0f, 12.0f, FLinearColor(0.12f, 0.16f, 0.22f, 1.0f));
        DrawFilledRect(Canvas, Rx + 62.0f, Ry + 3.0f, (Rw - 62.0f) * FMath::Clamp(Val01, 0.0f, 1.0f), 12.0f, Fill);
    };
    MiniBar(WsTr(TEXT("FR. G"), TEXT("L-BRK")), T.AppliedLeftBrake, 18.0f, 556.0f, 144.0f, ColAmber);
    MiniBar(WsTr(TEXT("FR. D"), TEXT("R-BRK")), T.AppliedRightBrake, 172.0f, 556.0f, 144.0f, ColAmber);
    MiniBar(WsTr(TEXT("ACCEL"), TEXT("S-BAR")), T.AppliedSpeedBar, 18.0f, 584.0f, 144.0f, ColCyan);

    // Weight shift centered bar
    DrawTextFit(Canvas, Font, WsTr(TEXT("SELL."), TEXT("SHIFT")), 172.0f, 584.0f, 58.0f, 18.0f, ColLabel);
    const float WsX = 234.0f;
    const float WsW = 82.0f;
    DrawFilledRect(Canvas, WsX, 587.0f, WsW, 12.0f, FLinearColor(0.12f, 0.16f, 0.22f, 1.0f));
    const float WsMid = WsX + WsW * 0.5f;
    const float Ws = FMath::Clamp(T.AppliedWeightShift, -1.0f, 1.0f);
    if (Ws >= 0.0f)
    {
        DrawFilledRect(Canvas, WsMid, 587.0f, Ws * (WsW * 0.5f), 12.0f, ColGreen);
    }
    else
    {
        DrawFilledRect(Canvas, WsMid + Ws * (WsW * 0.5f), 587.0f, -Ws * (WsW * 0.5f), 12.0f, ColGreen);
    }
    DrawFilledRect(Canvas, WsMid - 1.0f, 585.0f, 2.0f, 16.0f, ColText);

    // Heading readout
    const FVector FwdUe = T.AttitudeUe.GetForwardVector();
    float HeadingDeg = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FwdUe.X), static_cast<float>(-FwdUe.Y)));
    if (HeadingDeg < 0.0f) HeadingDeg += 360.0f;
    DrawTextFit(Canvas, Font, WS_PRINTF(TEXT("CAP %03.0f deg (%s)   GONFL %.0f%%"), TEXT("HDG %03.0f deg (%s)   INFL %.0f%%"),
                                              HeadingDeg, *CardinalFromDegrees(HeadingDeg), T.InflationProgress * 100.0f),
                18.0f, 608.0f, 298.0f, 18.0f, ColLabel);
}

void UWindSimVarioComponent::DrawMovingMap(UCanvas* Canvas) const
{
    UFont* Font = GEngine->GetLargeFont() ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
    const FWindSimTelemetry& T = LastTelemetry;

    const float MapX = 334.0f;
    const float MapY = 48.0f;
    const float MapW = 680.0f;
    const float MapH = 426.0f;

    DrawFilledRect(Canvas, MapX, MapY, MapW, MapH, FLinearColor(0.08f, 0.12f, 0.10f, 1.0f));

    // Map viewport span in metres (1100 m at 1x, 440 m at 2.5x, 220 m at 5x)
    const double ZoomFactor = static_cast<double>(GetMapZoomFactor());
    const double ViewSpanEastM = 1100.0 / ZoomFactor;
    const double ViewSpanNorthM = ViewSpanEastM * (static_cast<double>(MapH) / static_cast<double>(MapW));
    const double CenterE = T.EastM;
    const double CenterN = T.NorthM;

    const double ViewMinE = CenterE - ViewSpanEastM * 0.5;
    const double ViewMaxE = CenterE + ViewSpanEastM * 0.5;
    const double ViewMinN = CenterN - ViewSpanNorthM * 0.5;
    const double ViewMaxN = CenterN + ViewSpanNorthM * 0.5;

    // 1. Draw cached topographic terrain relief texture cropped to the pilot's viewport
    if (TerrainMapTexture != nullptr && TerrainMapTexture->GetResource() != nullptr)
    {
        const double MapMinEastM = MapM.Min.X, MapMaxEastM = MapM.Max.X, MapMinNorthM = MapM.Min.Y, MapMaxNorthM = MapM.Max.Y;
        const double U0 = (ViewMinE - MapMinEastM) / (MapMaxEastM - MapMinEastM);
        const double U1 = (ViewMaxE - MapMinEastM) / (MapMaxEastM - MapMinEastM);
        const double V0 = (MapMaxNorthM - ViewMaxN) / (MapMaxNorthM - MapMinNorthM);
        const double V1 = (MapMaxNorthM - ViewMinN) / (MapMaxNorthM - MapMinNorthM);

        // Clamp draw rect to valid texture domain
        const double CU0 = FMath::Clamp(U0, 0.0, 1.0);
        const double CU1 = FMath::Clamp(U1, 0.0, 1.0);
        const double CV0 = FMath::Clamp(V0, 0.0, 1.0);
        const double CV1 = FMath::Clamp(V1, 0.0, 1.0);
        if (CU1 > CU0 && CV1 > CV0)
        {
            const float DrawX0 = MapX + static_cast<float>((CU0 - U0) / (U1 - U0)) * MapW;
            const float DrawX1 = MapX + static_cast<float>((CU1 - U0) / (U1 - U0)) * MapW;
            const float DrawY0 = MapY + static_cast<float>((CV0 - V0) / (V1 - V0)) * MapH;
            const float DrawY1 = MapY + static_cast<float>((CV1 - V0) / (V1 - V0)) * MapH;

            FCanvasTileItem MapTile(
                FVector2D(DrawX0, DrawY0),
                TerrainMapTexture->GetResource(),
                FVector2D(DrawX1 - DrawX0, DrawY1 - DrawY0),
                FVector2D(CU0, CV0),
                FVector2D(CU1, CV1),
                FLinearColor::White);
            MapTile.BlendMode = SE_BLEND_Opaque;
            Canvas->DrawItem(MapTile);
        }
    }

    auto WorldToMap = [&](double E, double N) -> FVector2D
    {
        const float Px = MapX + static_cast<float>((E - ViewMinE) / ViewSpanEastM) * MapW;
        const float Py = MapY + static_cast<float>((ViewMaxN - N) / ViewSpanNorthM) * MapH;
        return FVector2D(Px, Py);
    };

    auto IsInsideMap = [&](const FVector2D& P) -> bool
    {
        return P.X >= MapX + 2.0f && P.X <= MapX + MapW - 2.0f &&
               P.Y >= MapY + 2.0f && P.Y <= MapY + MapH - 2.0f;
    };

    // Lee zones: the stronger the rollers, the redder
    const double CellPx = LeeCellM / ViewSpanEastM * MapW;
    for (const FVector& Zone : LeeZones)
    {
        const FVector2D P = WorldToMap(Zone.X, Zone.Y);
        const double X0 = FMath::Max<double>(P.X - 0.5 * CellPx, MapX), X1 = FMath::Min<double>(P.X + 0.5 * CellPx, MapX + MapW);
        const double Y0 = FMath::Max<double>(P.Y - 0.5 * CellPx, MapY), Y1 = FMath::Min<double>(P.Y + 0.5 * CellPx, MapY + MapH);
        if (X1 > X0 && Y1 > Y0)
        {
            DrawFilledRect(Canvas, X0, Y0, X1 - X0, Y1 - Y0,
                           FLinearColor(1.0f, 0.06f, 0.02f, 0.18f + 0.42f * FMath::Min(1.0, Zone.Z / 0.6)));
        }
    }

    const FVector2D PilotPt(MapX + MapW * 0.5f, MapY + MapH * 0.5f);
    const float PixelsPerMetre = MapW / static_cast<float>(ViewSpanEastM);

    // 2. Distance rings scaled cleanly to active zoom level (250 m / 100 m / 50 m)
    const float RingMeters = MapZoomLevel == 3 ? 2000.0f : (MapZoomLevel == 2) ? 50.0f : ((MapZoomLevel == 1) ? 100.0f : 250.0f);
    const auto DrawClippedCircle = [&](const FVector2D& Center, double Radius, const FLinearColor& Col, float Width)
    {
        constexpr int32 Segments = 48;
        for (int32 J = 0; J < Segments; ++J)
        {
            const double Angle0 = UE_DOUBLE_TWO_PI * J / Segments;
            const double Angle1 = UE_DOUBLE_TWO_PI * (J + 1) / Segments;
            const FVector2D A = Center + FVector2D(FMath::Cos(Angle0), FMath::Sin(Angle0)) * Radius;
            const FVector2D B = Center + FVector2D(FMath::Cos(Angle1), FMath::Sin(Angle1)) * Radius;
            if (IsInsideMap(A) && IsInsideMap(B)) DrawSegment(Canvas, A, B, Col, Width);
        }
    };
    DrawClippedCircle(PilotPt, RingMeters * PixelsPerMetre, FLinearColor(1.0f, 1.0f, 1.0f, 0.22f), 1.2f);
    DrawClippedCircle(PilotPt, RingMeters * 2.0f * PixelsPerMetre, FLinearColor(1.0f, 1.0f, 1.0f, 0.12f), 1.0f);

    // Compact Zoom & Scale badge in top-left corner of moving map
    DrawFilledRect(Canvas, MapX + 8.0f, MapY + 8.0f, 168.0f, 26.0f, FLinearColor(0.02f, 0.04f, 0.07f, 0.84f));
    DrawRectOutline(Canvas, MapX + 8.0f, MapY + 8.0f, 168.0f, 26.0f, ColCyan, 1.2f);
    DrawTextFit(Canvas, Font, FString::Printf(TEXT("GPS %s  |  R=%.0fm"), *GetMapZoomLabel(), RingMeters),
                MapX + 14.0f, MapY + 10.0f, 156.0f, 22.0f, ColCyan);

    // 3. Waypoints: Takeoff (TO 1875) & Landing (LZ 1876)
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    const auto ShortLabel = [](const TCHAR* Kind, const FString& Name)
    {
        return FString::Printf(TEXT("%s %s"), Kind, *Name.Replace(TEXT("FFVL "), TEXT("")));
    };
    for (const FWindSimPlace& Launch : Site.Launches)
    {
        const FVector2D ToPt = WorldToMap(Launch.EastM, Launch.NorthM);
        if (!IsInsideMap(ToPt)) continue;
        const float S = 7.0f;
        DrawSegment(Canvas, ToPt + FVector2D(0, -S), ToPt + FVector2D(S, 0), ColCyan, 2.2f);
        DrawSegment(Canvas, ToPt + FVector2D(S, 0), ToPt + FVector2D(0, S), ColCyan, 2.2f);
        DrawSegment(Canvas, ToPt + FVector2D(0, S), ToPt + FVector2D(-S, 0), ColCyan, 2.2f);
        DrawSegment(Canvas, ToPt + FVector2D(-S, 0), ToPt + FVector2D(0, -S), ColCyan, 2.2f);
        DrawTextFit(Canvas, Font, ShortLabel(WsTr(TEXT("DECO"), TEXT("TO")), Launch.Name), ToPt.X + 10.0f, ToPt.Y - 10.0f, 76.0f, 18.0f, ColCyan);
    }

    const FWindSimPlace& Nearest = Site.Landings[Site.FindNearestLanding(T.EastM, T.NorthM)];
    const FVector2D LzPt = WorldToMap(Nearest.EastM, Nearest.NorthM);
    // Bearing line from pilot to LZ (clipped to map rect)
    {
        FVector2D Dir = LzPt - PilotPt;
        const float Len = Dir.Size();
        if (Len > 12.0f)
        {
            Dir /= Len;
            const float Step = 16.0f;
            for (float D = 18.0f; D < Len - 12.0f; D += Step * 2.0f)
            {
                const FVector2D A = PilotPt + Dir * D;
                const FVector2D B = PilotPt + Dir * FMath::Min(D + Step, Len - 12.0f);
                if (IsInsideMap(A) && IsInsideMap(B))
                {
                    DrawSegment(Canvas, A, B, FLinearColor(0.25f, 0.95f, 0.55f, 0.55f), 1.6f);
                }
            }
        }
    }
    for (const FWindSimPlace& Landing : Site.Landings)
    {
        const FVector2D Pt = WorldToMap(Landing.EastM, Landing.NorthM);
        if (!IsInsideMap(Pt)) continue;
        DrawCircleOutline(Canvas, Pt, 11.0f, 20, ColGreen, 2.4f);
        DrawCircleOutline(Canvas, Pt, 5.0f, 14, ColGreen, 2.0f);
        DrawTextFit(Canvas, Font, ShortLabel(WsTr(TEXT("ATT"), TEXT("LZ")), Landing.Name), Pt.X + 13.0f, Pt.Y - 10.0f, 76.0f, 18.0f, ColGreen);
    }

    // Route: cylinders to scale, legs between their centres and a line to the next one
    if (RouteNext != INDEX_NONE)
    {
        const auto DrawClipped = [&](const FVector2D& A, const FVector2D& B, const FLinearColor& Col, float Width)
        {
            const int32 Steps = FMath::Clamp(FMath::CeilToInt32((B - A).Size() / 8.0), 1, 600);
            for (int32 I = 0; I < Steps; ++I)
            {
                const FVector2D P = FMath::Lerp(A, B, static_cast<double>(I) / Steps);
                const FVector2D Q = FMath::Lerp(A, B, static_cast<double>(I + 1) / Steps);
                if (IsInsideMap(P) && IsInsideMap(Q)) DrawSegment(Canvas, P, Q, Col, Width);
            }
        };
        for (int32 K = 0; K < Route.Turnpoints.Num(); ++K)
        {
            const FWindSimTurnpoint& P = Route.Turnpoints[K];
            const FVector2D Center = WorldToMap(P.CenterEnuM.X, P.CenterEnuM.Y);
            const FLinearColor Col = K < RouteNext ? FLinearColor(0.55f, 0.60f, 0.66f, 0.7f) : K == RouteNext ? ColAmber : ColCyan;
            DrawClippedCircle(Center, P.RadiusM * PixelsPerMetre, Col, K == RouteNext ? 3.0f : 1.8f);
            if (K > 0)
            {
                const FVector& From = Route.Turnpoints[K - 1].CenterEnuM;
                DrawClipped(WorldToMap(From.X, From.Y), Center, FLinearColor(Col.R, Col.G, Col.B, 0.55f), 1.6f);
            }
            if (K == RouteNext) DrawClipped(PilotPt, Center, ColAmber, 2.4f);
            const FVector2D Label = Center + FVector2D(4.0, 6.0);
            if (K > 0 && IsInsideMap(Label) && IsInsideMap(Label + FVector2D(100.0, 18.0)))
            {
                DrawTextFit(Canvas, Font, P.Name, Label.X, Label.Y, 100.0f, 18.0f, Col);
            }
        }
    }

    // 4. Live Color-Coded GPS Track
    for (int32 i = 1; i < GpsTrack.Num(); ++i)
    {
        const FVector2D P0 = WorldToMap(GpsTrack[i - 1].EastM, GpsTrack[i - 1].NorthM);
        const FVector2D P1 = WorldToMap(GpsTrack[i].EastM, GpsTrack[i].NorthM);
        if (IsInsideMap(P0) && IsInsideMap(P1))
        {
            const FLinearColor SegCol = ColorForVario(GpsTrack[i].VarioMs);
            DrawSegment(Canvas, P0, P1, SegCol, 3.2f);
            // Highlight strong thermal lift points
            if (GpsTrack[i].VarioMs >= 1.2f && (i % 3 == 0))
            {
                DrawCircleOutline(Canvas, P1, 5.5f, 10, FLinearColor(0.18f, 1.0f, 0.42f, 0.85f), 1.5f);
            }
        }
    }

    // 5. Pilot Glider Icon at Center + Heading Projection Line
    const FVector FwdUe = T.AttitudeUe.GetForwardVector();
    const FVector2D HdgDir = FVector2D(static_cast<float>(FwdUe.X), static_cast<float>(FwdUe.Y)).GetSafeNormal();
    const FVector2D HdgRight(-HdgDir.Y, HdgDir.X);

    // Forward heading projection (300 m)
    const FVector2D HdgTip = PilotPt + HdgDir * FMath::Min(150.0f, 300.0f * PixelsPerMetre);
    if (IsInsideMap(HdgTip))
    {
        DrawSegment(Canvas, PilotPt, HdgTip, FLinearColor(0.28f, 0.86f, 1.0f, 0.65f), 1.8f);
    }

    // Crisp glider chevron marker
    const FVector2D Nose = PilotPt + HdgDir * 15.0f;
    const FVector2D WingL = PilotPt - HdgDir * 8.0f - HdgRight * 12.0f;
    const FVector2D WingR = PilotPt - HdgDir * 8.0f + HdgRight * 12.0f;
    const FVector2D TailC = PilotPt - HdgDir * 3.0f;
    DrawSegment(Canvas, Nose, WingL, FLinearColor::Black, 5.0f);
    DrawSegment(Canvas, Nose, WingR, FLinearColor::Black, 5.0f);
    DrawSegment(Canvas, WingL, TailC, FLinearColor::Black, 5.0f);
    DrawSegment(Canvas, WingR, TailC, FLinearColor::Black, 5.0f);
    DrawSegment(Canvas, Nose, WingL, ColText, 2.8f);
    DrawSegment(Canvas, Nose, WingR, ColText, 2.8f);
    DrawSegment(Canvas, WingL, TailC, ColText, 2.8f);
    DrawSegment(Canvas, WingR, TailC, ColText, 2.8f);

    // 6. Map HUD Overlays: LZ Distance & Required Glide, North Badge, Scale Bar
    const double DistLzM = FMath::Sqrt(FMath::Square(Nearest.EastM - T.EastM) + FMath::Square(Nearest.NorthM - T.NorthM));
    const double HeightAboveLzM = T.AltitudeMslM - Nearest.UpM;
    const FString LzInfo = (HeightAboveLzM > 5.0)
        ? WS_PRINTF(TEXT("ATT %.0fm  |  FIN. %.1f:1"), TEXT("LZ %.0fm  |  REQ %.1f:1"), DistLzM, DistLzM / HeightAboveLzM)
        : WS_PRINTF(TEXT("ATT %.0fm  |  TROP BAS"), TEXT("LZ %.0fm  |  BELOW"), DistLzM);

    DrawFilledRect(Canvas, MapX + 8.0f, MapY + 8.0f, 226.0f, 28.0f, FLinearColor(0.02f, 0.04f, 0.06f, 0.82f));
    DrawTextFit(Canvas, Font, LzInfo, MapX + 14.0f, MapY + 10.0f, 214.0f, 24.0f,
                (HeightAboveLzM > 5.0 && (DistLzM / HeightAboveLzM) < 7.5) ? ColGreen : ColAmber);

    if (!RouteLine1.IsEmpty())
    {
        DrawFilledRect(Canvas, MapX + 8.0f, MapY + 40.0f, 330.0f, 50.0f, FLinearColor(0.02f, 0.04f, 0.06f, 0.82f));
        DrawTextFit(Canvas, Font, RouteLine1, MapX + 14.0f, MapY + 42.0f, 318.0f, 22.0f, ColAmber);
        DrawTextFit(Canvas, Font, RouteLine2, MapX + 14.0f, MapY + 66.0f, 318.0f, 22.0f, ColText);
    }

    // North-Up badge (top-right of map)
    DrawFilledRect(Canvas, MapX + MapW - 42.0f, MapY + 8.0f, 34.0f, 34.0f, FLinearColor(0.02f, 0.04f, 0.06f, 0.82f));
    DrawTextFit(Canvas, Font, TEXT("N"), MapX + MapW - 40.0f, MapY + 11.0f, 30.0f, 28.0f, ColCyan, false, true);

    // Scale bar at bottom-left of map
    const float ScaleM = MapZoomLevel == 3 ? 2000.0f : 250.0f;
    const float ScaleW = ScaleM * PixelsPerMetre;
    const float SbX = MapX + 12.0f;
    const float SbY = MapY + MapH - 20.0f;
    DrawFilledRect(Canvas, SbX - 4.0f, SbY - 18.0f, ScaleW + 10.0f, 28.0f, FLinearColor(0.02f, 0.04f, 0.06f, 0.72f));
    DrawFilledRect(Canvas, SbX, SbY, ScaleW, 3.0f, ColText);
    DrawFilledRect(Canvas, SbX, SbY - 5.0f, 2.0f, 8.0f, ColText);
    DrawFilledRect(Canvas, SbX + ScaleW - 2.0f, SbY - 5.0f, 2.0f, 8.0f, ColText);
    DrawTextFit(Canvas, Font, ScaleM > 999.0f ? TEXT("2 km") : TEXT("250 m"), SbX, SbY - 17.0f, ScaleW, 15.0f, ColText, false, true);

    // Map frame border
    DrawRectOutline(Canvas, MapX, MapY, MapW, MapH, ColCardBorder, 2.0f);
}

void UWindSimVarioComponent::DrawTerrainProfile(UCanvas* Canvas) const
{
    UFont* Font = GEngine->GetLargeFont() ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
    const FWindSimTelemetry& T = LastTelemetry;

    const float ProfX = 334.0f;
    const float ProfY = 482.0f;
    const float ProfW = 680.0f;
    const float ProfH = 148.0f;

    DrawFilledRect(Canvas, ProfX, ProfY, ProfW, ProfH, ColCard);
    DrawRectOutline(Canvas, ProfX, ProfY, ProfW, ProfH, ColCardBorder, 1.5f);

    DrawTextFit(Canvas, Font, WsTr(TEXT("PROFIL DU TERRAIN DEVANT (0 - 800 m)"), TEXT("TERRAIN PROFILE AHEAD (0 - 800 m)")),
                ProfX + 10.0f, ProfY + 4.0f, 290.0f, 18.0f, ColLabel);

    const float PlotX = ProfX + 46.0f;
    const float PlotY = ProfY + 26.0f;
    const float PlotW = ProfW - 58.0f;
    const float PlotH = ProfH - 36.0f;

    // Sample 48 terrain elevations along pilot heading from 0 to 800 m
    constexpr int32 NumSamples = 48;
    constexpr double MaxDistM = 800.0;
    const FVector FwdUe = T.AttitudeUe.GetForwardVector();
    const FVector2D DirEnu = FVector2D(static_cast<float>(FwdUe.X), static_cast<float>(-FwdUe.Y)).GetSafeNormal();

    float Samples[NumSamples];
    float MinAlt = static_cast<float>(T.AltitudeMslM) - 40.0f;
    float MaxAlt = static_cast<float>(T.AltitudeMslM) + 50.0f;
    for (int32 i = 0; i < NumSamples; ++i)
    {
        const double Dist = (MaxDistM * static_cast<double>(i)) / static_cast<double>(NumSamples - 1);
        float H = static_cast<float>(T.TerrainElevationM);
        SampleCachedTerrainM(T.EastM + DirEnu.X * Dist, T.NorthM + DirEnu.Y * Dist, H);
        Samples[i] = H;
        MinAlt = FMath::Min(MinAlt, H - 15.0f);
        MaxAlt = FMath::Max(MaxAlt, H + 30.0f);
    }
    MinAlt = FMath::FloorToFloat(MinAlt / 50.0f) * 50.0f;
    MaxAlt = FMath::CeilToFloat(MaxAlt / 50.0f) * 50.0f;
    const float AltSpan = FMath::Max(100.0f, MaxAlt - MinAlt);

    auto AltToY = [&](float AltM) -> float
    {
        return PlotY + PlotH - FMath::Clamp((AltM - MinAlt) / AltSpan, 0.0f, 1.0f) * PlotH;
    };

    // Horizontal altitude grid lines every 100 m
    for (float AltTick = MinAlt; AltTick <= MaxAlt + 1.0f; AltTick += 100.0f)
    {
        const float Gy = AltToY(AltTick);
        DrawFilledRect(Canvas, PlotX, Gy, PlotW, 1.0f, FLinearColor(0.24f, 0.30f, 0.38f, 0.6f));
        DrawTextFit(Canvas, Font, FString::Printf(TEXT("%.0f"), AltTick),
                    ProfX + 4.0f, Gy - 8.0f, 38.0f, 16.0f, ColLabel, true);
    }

    // Filled terrain silhouette columns + crisp ridge line
    const float ColStep = PlotW / static_cast<float>(NumSamples - 1);
    for (int32 i = 0; i < NumSamples - 1; ++i)
    {
        const float X0 = PlotX + static_cast<float>(i) * ColStep;
        const float X1 = PlotX + static_cast<float>(i + 1) * ColStep;
        const float Y0 = AltToY(Samples[i]);
        const float Y1 = AltToY(Samples[i + 1]);
        const float AvgY = 0.5f * (Y0 + Y1);
        DrawFilledRect(Canvas, X0, AvgY, ColStep + 0.5f, (PlotY + PlotH) - AvgY,
                       FLinearColor(0.32f, 0.28f, 0.20f, 0.85f));
        DrawSegment(Canvas, FVector2D(X0, Y0), FVector2D(X1, Y1), FLinearColor(0.76f, 0.68f, 0.50f, 1.0f), 2.2f);
    }

    // Projected glide path from pilot altitude
    const float PilotY = AltToY(static_cast<float>(T.AltitudeMslM));
    const float Gs = FMath::Max(3.0f, static_cast<float>(T.GroundspeedMs));
    const float SlopePerM = static_cast<float>(T.VarioMs) / Gs;
    const float EndAltM = static_cast<float>(T.AltitudeMslM) + SlopePerM * static_cast<float>(MaxDistM);
    const float EndY = AltToY(EndAltM);

    // Check if glide slope clears terrain ahead
    bool bClears = true;
    for (int32 i = 1; i < NumSamples; ++i)
    {
        const float Dist = static_cast<float>((MaxDistM * i) / (NumSamples - 1));
        const float GlideAlt = static_cast<float>(T.AltitudeMslM) + SlopePerM * Dist;
        if (GlideAlt < Samples[i] + 5.0f)
        {
            bClears = false;
            break;
        }
    }
    const FLinearColor GlideCol = (T.VarioMs >= 0.0) ? ColGreen : (bClears ? ColCyan : ColAmber);
    DrawSegment(Canvas, FVector2D(PlotX, PilotY), FVector2D(PlotX + PlotW, EndY), GlideCol, 2.2f);

    // Pilot altitude marker dot
    DrawFilledRect(Canvas, PlotX - 4.0f, PilotY - 4.0f, 8.0f, 8.0f, ColText);
    DrawRectOutline(Canvas, PlotX - 5.0f, PilotY - 5.0f, 10.0f, 10.0f, ColCyan, 1.5f);

    // Distance legend at top-right of profile
    DrawTextFit(Canvas, Font, WS_PRINTF(TEXT("SOL %.0fm  |  MARGE %+.0fm"), TEXT("GND %.0fm  |  CLR %+.0fm"), T.TerrainElevationM, T.AltitudeAglM),
                ProfX + ProfW - 220.0f, ProfY + 4.0f, 210.0f, 18.0f, ColCyan, true);
}
