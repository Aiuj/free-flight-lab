#include "WindSimAerologyActor.h"

#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"
#include "WindSimLanguage.h"
#include "WindSimUE.h"

AWindSimAerologyActor::AWindSimAerologyActor()
{
    PrimaryActorTick.bCanEverTick = false;

    AerologyMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("AerologyMesh"));
    SetRootComponent(AerologyMesh);
    AerologyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    AerologyMesh->SetCastShadow(false);
    AerologyMesh->bUseAsyncCooking = false;
    AerologyMesh->SetVisibility(false);
}

void AWindSimAerologyActor::BeginPlay()
{
    Super::BeginPlay();

    UMaterialInterface* VertexColorMat = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor"));
    if (VertexColorMat != nullptr && AerologyMesh != nullptr)
    {
        AerologyMesh->SetMaterial(0, VertexColorMat);
        AerologyMesh->SetMaterial(1, VertexColorMat);
        AerologyMesh->SetMaterial(2, VertexColorMat);
        AerologyMesh->SetMaterial(3, VertexColorMat);
    }

    SetAerologyVisible(bAerologyVisible);
}

void AWindSimAerologyActor::SetAerologyVisible(bool bInVisible)
{
    bAerologyVisible = bInVisible;
    AerologyMesh->SetVisibility(bInVisible);
    if (!bInVisible) for (FWindSimSign& Sign : Signs) Sign.Hide();
}

void AWindSimAerologyActor::RebuildFromSession(const FWindSimSessionAdapter& Session)
{
    LiftPaths.Reset();
    NextSampleS = MaxLiftRiseM = 0;
    ConvectivePathCount = 0;
    Tracers.Reset();
    AerologyMesh->ClearAllMeshSections();
    ColumnRibbons.bCreated = RollerRibbons.bCreated = false;
    ColumnCount = RollerCount = 0;
    ThermalColumnCount = DynamicRibbonCount = RotorMarkerCount = 0;
    ShownThermals.Reset();
    RollerSignS = -1.0;
    FlowDistanceM = 0;
    LastTimeS = -1;
    Frame = 0;
    Random.Initialize(417);
    if (!Session.IsValid()) return;

    // Sample a terrain-following layer and the free air around the pilot.
    const auto& T = Session.GetTelemetry();
    for (int32 I = 0; I < 480; ++I)
    {
        const double Radius = I < 320 ? 480 : 145;
        const double E = T.EastM + Radius * Random.FRandRange(-1, 1);
        const double N = T.NorthM + Radius * Random.FRandRange(-1, 1);
        double Ground;
        if (!Session.QueryTerrainElevationM(E, N, Ground)) continue;
        const double Z = I < 320 ? Ground + Random.FRandRange(18, 105)
            : FMath::Max(Ground + 8, T.AltitudeMslM + Random.FRandRange(-45, 80));
        FVector Wind;
        if (!Session.QueryWindEnuMs(E, N, Z, Wind)) continue;
        Tracers.Add({FVector(E, N, Z), Wind, Wind, Random.FRandRange(1, 35), false, I < 320, false});
    }
    AdvanceFlow(Session);
}

// Trace instantaneous streamlines on a world-fixed grid. The pilot can fly
// through the pattern without dragging the sources along with the camera.
void AWindSimAerologyActor::SampleLiftPaths(const FWindSimSessionAdapter& Session, const FVector& Pilot)
{
    LiftPaths.Reset();
    MaxLiftRiseM = 0;
    ConvectivePathCount = 0;
    // Thermals with a known shape are drawn as columns instead of streamlines.
    const bool bColumns = Session.GetThermalCount() > 0;
    struct FSeed
    {
        FVector Position;
        double Score;
        bool bConvective;
    };
    TArray<FSeed> Seeds;
    constexpr double GridM = 60;
    const double East = FMath::GridSnap(Pilot.X, GridM);
    const double North = FMath::GridSnap(Pilot.Y, GridM);
    const double FlightLevel = FMath::GridSnap(Pilot.Z, GridM);
    for (int32 I = -7; I <= 7; ++I)
    {
        for (int32 J = -7; J <= 7; ++J)
        {
            const double E = East + I * GridM;
            const double N = North + J * GridM;
            double Ground;
            if (!Session.QueryTerrainElevationM(E, N, Ground)) continue;
            for (int32 Layer = 0; Layer < 2; ++Layer)
            {
                if (Layer == 1 && FlightLevel < Ground + 90) continue;
                const double Z = Layer == 0 ? Ground + 30 : FlightLevel;
                FVector Wind;
                if (!Session.QueryWindEnuMs(E, N, Z, Wind) || Wind.Z <= 0.4) continue;
                FVector Aloft;
                const bool bConvective = Wind.Z >= 1.5 && Session.QueryWindEnuMs(E, N, Z + 60, Aloft) &&
                                         Aloft.Z >= FMath::Max(1.35, 0.72 * Wind.Z);
                if (bColumns && bConvective) continue;
                const FVector Source(E, N, Z);
                // Favor nearby lift even when the strongest source is behind a distant ridge.
                const double Score = Wind.Z / (1 + FVector::DistSquared(Source, Pilot) / (200 * 200));
                Seeds.Add({Source, Score, bConvective});
            }
        }
    }
    Seeds.StableSort([](const FSeed& A, const FSeed& B) { return A.Score > B.Score; });
    // Alternate the two classes so a strong ridge cannot monopolize the overlay.
    int32 Next[2] = {};
    for (int32 Attempts = 0; LiftPaths.Num() < 28 && Attempts < 48;)
    {
        int32 ClassIndex = Attempts % 2;
        for (int32 K = 0; K < 2; ++K)
        {
            while (Next[K] < Seeds.Num() && Seeds[Next[K]].bConvective != (K == 1)) ++Next[K];
        }
        if (Next[ClassIndex] == Seeds.Num()) ClassIndex = 1 - ClassIndex;
        if (Next[ClassIndex] == Seeds.Num()) break;
        const FSeed& Seed = Seeds[Next[ClassIndex]++];
        if (LiftPaths.ContainsByPredicate([&](const FLiftPath& Path)
            { return FVector::DistSquared(Path.Points[0], Seed.Position) < 75 * 75; })) continue;
        ++Attempts;
        FLiftPath Path;
        FVector X = Seed.Position;
        Path.Points.Add(X);
        // One second per segment. Keep horizontal drift and vertical speed
        // in the same scale, stopping at terrain, sink or a turbulent wake.
        for (int32 Step = 0; Step < 24; ++Step)
        {
            FVector Wind;
            if (!Session.QueryWindEnuMs(X.X, X.Y, X.Z, Wind) || Wind.Z <= 0.4) break;
            float Intensity = 0;
            EWindSimTurbulenceZone Zone = EWindSimTurbulenceZone::None;
            Session.QueryTurbulence(X.X, X.Y, X.Z, Intensity, Zone);
            if (Intensity > 0.22f && (Zone == EWindSimTurbulenceZone::TerrainRotor ||
                                      Zone == EWindSimTurbulenceZone::ThermalLee)) break;
            X += Wind;
            double Ground;
            if (!Session.QueryTerrainElevationM(X.X, X.Y, Ground) || X.Z < Ground + 5) break;
            Path.Points.Add(X);
        }
        if (Path.Points.Num() < 7) continue;
        Path.bConvective = Seed.bConvective;
        if (Path.bConvective) ++ConvectivePathCount;
        MaxLiftRiseM = FMath::Max(MaxLiftRiseM, Path.Points.Last().Z - Seed.Position.Z);
        LiftPaths.Add(MoveTemp(Path));
    }
}

void AWindSimAerologyActor::FRibbonSection::Reset()
{
    Vertices.Reset();
    Normals.Reset();
    UV.Reset();
    Colors.Reset();
    Indices.Reset();
}

void AWindSimAerologyActor::FRibbonSection::Add(const TArray<FVector>& P, const TArray<double>& HalfWidthsCm,
                                                const TArray<FColor>& PointColors, const FVector& EyeUe)
{
    FVector PreviousSide = FVector::ZeroVector;
    const int32 Last = P.Num() - 1;
    for (int32 J = 0; J <= Last; ++J)
    {
        const FVector View = EyeUe - P[J];
        FVector Side = FVector::CrossProduct(P[FMath::Min(J + 1, Last)] - P[FMath::Max(J - 1, 0)], View).GetSafeNormal();
        if (FVector::DotProduct(Side, PreviousSide) < 0) Side = -Side;
        PreviousSide = Side;
        // Thin out close to the eyes to keep the view clear in stereo.
        const double Near = FMath::Clamp((View.Size() - 1500.0) / 3000.0, 0.0, 1.0);
        Side *= HalfWidthsCm[J] * Near;
        const int32 B = Vertices.Num();
        Vertices.Append({P[J] - Side, P[J] + Side});
        const FVector Normal = View.GetSafeNormal();
        Normals.Append({Normal, Normal});
        UV.Append({FVector2D::ZeroVector, FVector2D::ZeroVector});
        Colors.Append({PointColors[J], PointColors[J]});
        if (J > 0) Indices.Append({B - 2, B - 1, B, B, B - 1, B + 1, B, B - 1, B - 2, B + 1, B - 1, B});
    }
}

void AWindSimAerologyActor::Submit(FRibbonSection& S, int32 SectionIndex, int32 Capacity, const FVector& PadUe)
{
    if (S.Vertices.IsEmpty())
    {
        if (S.bCreated) AerologyMesh->ClearMeshSection(SectionIndex);
        S.bCreated = false;
        return;
    }
    check(S.Vertices.Num() <= Capacity);
    const int32 Extra = Capacity - S.Vertices.Num();
    for (int32 I = 0; I < Extra; ++I)
    {
        S.Vertices.Add(PadUe);
        S.Normals.Add(FVector::UpVector);
        S.UV.Add(FVector2D::ZeroVector);
        S.Colors.Add(FColor::Black);
    }
    const TArray<FProcMeshTangent> Tangents;
    if (S.bCreated)
    {
        AerologyMesh->UpdateMeshSection(SectionIndex, S.Vertices, S.Normals, S.UV, S.Colors, Tangents);
        return;
    }
    AerologyMesh->CreateMeshSection(SectionIndex, S.Vertices, S.Indices, S.Normals, S.UV, S.Colors, Tangents, false);
    S.bCreated = true;
}

namespace
{
    // Every ribbon of a section has the same number of points, so the index buffer never changes.
    constexpr int32 RibbonPoints = 25;
    constexpr int32 MaxColumns = 5;
    constexpr int32 StrandsPerColumn = 10;
    constexpr int32 LengthsPerStrand = 2;
    constexpr int32 RingsPerColumn = 14;
    constexpr int32 ColumnRibbonCount = MaxColumns * (StrandsPerColumn * LengthsPerStrand + RingsPerColumn);
    constexpr double ColumnRangeM = 1300.0;
    /** Speed of the drawn rings (m/s). Constant, so that the pattern never jumps; close to a usual core. */
    constexpr double RingRiseMs = 2.5;

    constexpr int32 MaxRollers = 56;
    constexpr int32 RollerStrands = 2;
    constexpr double RollerLengthM = 60.0;
    constexpr int32 RollerPoints = 49; // Two turns, round even beside the pilot
    constexpr double RollerRadS = 0.32;

    FVector ToUe(const FVector& Enu)
    {
        return WindSimCoord::EnuMetersToUeCm(Enu.X, Enu.Y, Enu.Z);
    }
}

// Each thermal is a column of air that widens upwards and leans with the wind: rings that rise and
// grow, held together by strands along its side.
void AWindSimAerologyActor::UpdateColumns(const FWindSimSessionAdapter& Session, const FVector& Pilot)
{
    ColumnRibbons.Reset();
    ColumnCount = 0;
    ShownThermals.Reset();
    const FVector Eye = ToUe(Pilot);
    const double Now = Session.GetTelemetry().SimTimeS;

    TArray<TPair<double, int32>> Nearest;
    for (int32 I = 0; I < Session.GetThermalCount(); ++I)
    {
        FWindSimThermalSection S;
        if (!Session.QueryThermal(I, Pilot.Z, S)) continue;
        const double Distance = FVector::Dist2D(S.CenterEnuM, Pilot);
        FWindSimThermalSection Low;
        Session.QueryThermal(I, S.BaseAltM + 150.0, Low);
        if (Distance < ColumnRangeM && FMath::Max(Low.CoreMs, S.CoreMs) > 0.2) Nearest.Add({Distance, I});
    }
    Nearest.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });

    TArray<FVector> Points;
    TArray<double> Widths;
    TArray<FColor> Colors;
    const auto Reset = [&]() { Points.Reset(); Widths.Reset(); Colors.Reset(); };
    const auto Width = [&](const FVector& P) { return FMath::Clamp(FVector::Dist(Eye, P) * 0.0040, 25.0, 420.0); };
    // A thermal that starts or ends is drawn only where its air still rises.
    const auto Lifts = [](const FWindSimThermalSection& S) { return FMath::SmoothStep(0.05, 1.0, S.CoreMs); };
    for (int32 K = 0; K < FMath::Min(Nearest.Num(), MaxColumns); ++K)
    {
        const int32 Index = Nearest[K].Value;
        FWindSimThermalSection Base;
        Session.QueryThermal(Index, Pilot.Z, Base);
        const double Bottom = Base.BaseAltM;
        const double Height = FMath::Max(100.0, Base.TopAltM - Bottom);
        const auto Fade = [Height](double H) { return FMath::SmoothStep(0.0, 40.0, H) * (1.0 - FMath::SmoothStep(0.72 * Height, Height, H)); };

        const int32 PointsTotal = LengthsPerStrand * (RibbonPoints - 1);
        for (int32 Strand = 0; Strand < StrandsPerColumn; ++Strand)
        {
            for (int32 Part = 0; Part < LengthsPerStrand; ++Part)
            {
                Reset();
                for (int32 J = 0; J < RibbonPoints; ++J)
                {
                    const double H = Height * (Part * (RibbonPoints - 1) + J) / PointsTotal;
                    FWindSimThermalSection S;
                    Session.QueryThermal(Index, Bottom + H, S);
                    // A slow twist reads as a round body instead of a flat fence.
                    const double Angle = UE_DOUBLE_TWO_PI * Strand / StrandsPerColumn + 0.0022 * H;
                    const FVector P = ToUe(S.CenterEnuM + S.RadiusM * FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0));
                    const double Wave = 0.5 + 0.5 * FMath::Cos(UE_DOUBLE_TWO_PI * ((H - RingRiseMs * Now) / 140.0 + 0.5 * (Strand % 2)));
                    Points.Add(P);
                    Widths.Add(Width(P) * Fade(H) * Lifts(S) * (0.30 + 0.45 * Wave));
                    Colors.Add(Wave > 0.5 ? FColor(255, 140, 0) : FColor(205, 78, 0));
                }
                ColumnRibbons.Add(Points, Widths, Colors, Eye);
            }
        }
        for (int32 Ring = 0; Ring < RingsPerColumn; ++Ring)
        {
            Reset();
            const double H = Height * FMath::Frac(static_cast<double>(Ring) / RingsPerColumn + RingRiseMs * Now / Height);
            FWindSimThermalSection S;
            Session.QueryThermal(Index, Bottom + H, S);
            for (int32 J = 0; J < RibbonPoints; ++J)
            {
                const double Angle = UE_DOUBLE_TWO_PI * J / (RibbonPoints - 1);
                const FVector P = ToUe(S.CenterEnuM + S.RadiusM * FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0));
                Points.Add(P);
                Widths.Add(Width(P) * Fade(H) * Lifts(S));
                Colors.Add(FColor(255, 176, 0));
            }
            ColumnRibbons.Add(Points, Widths, Colors, Eye);
        }
        ShownThermals.Add(Index);
        ++ColumnCount;
    }
    Submit(ColumnRibbons, 2, ColumnRibbonCount * RibbonPoints * 2, Eye);
}

// Weaker rollers do not fold a wing.
static constexpr double MinRollerIntensity = 0.10;

// Behind the relief the air rolls. Red coils lie across the wind on the axes of the simulated rolls,
// drift with them and turn the same way: the top runs downwind.
void AWindSimAerologyActor::UpdateRollers(const FWindSimSessionAdapter& Session, const FVector& Pilot)
{
    RollerRibbons.Reset();
    RollerCount = 0;
    const FVector Eye = ToUe(Pilot);
    FWindSimLeeRotor Here;
    if (Session.QueryLeeRotor(Pilot.X, Pilot.Y, Here) && Here.WavelengthM > 0.0)
    {
        const double Now = Session.GetTelemetry().SimTimeS;
        const FVector Down = Here.DownwindEnu;
        const FVector Across(-Down.Y, Down.X, 0.0);
        const double PilotAlong = FVector::DotProduct(Pilot, Down);
        // World position of one axis: the phase grows by 2 pi per wavelength.
        const double AxisM = PilotAlong - Here.PhaseRad * Here.WavelengthM / UE_DOUBLE_TWO_PI;
        const int64 FirstAxis = FMath::RoundToInt64((PilotAlong - AxisM) / Here.WavelengthM);
        const int64 FirstNode = FMath::RoundToInt64(FVector::DotProduct(Pilot, Across) / RollerLengthM);

        struct FNode
        {
            FVector Center;
            double RadiusUp;
            double Strength;
        };
        struct FLength
        {
            FNode A, B;
            double AcrossM;
            double Distance;
        };
        TArray<FLength> Lengths;
        for (int32 Axis = -6; Axis <= 6; ++Axis)
        {
            FNode Previous{FVector::ZeroVector, 0.0, 0.0};
            for (int32 J = -8; J <= 8; ++J)
            {
                const double AcrossM = (FirstNode + J) * RollerLengthM;
                const FVector Ground = Down * (AxisM + (FirstAxis + Axis) * Here.WavelengthM) + Across * AcrossM;
                FWindSimLeeRotor R;
                FNode Node{Ground, 0.0, 0.0};
                if (Session.QueryLeeRotor(Ground.X, Ground.Y, R) && R.Intensity > MinRollerIntensity)
                {
                    Node.RadiusUp = FMath::Clamp(0.36 * (R.TopM - R.GroundM), 6.0, 38.0);
                    // Behind a mountain the air rolls around the top of the wake, not deep in the valley.
                    Node.Center.Z = FMath::Max(R.GroundM + 4.0 + Node.RadiusUp, R.TopM - 3.0 * Node.RadiusUp);
                    Node.Strength = R.Intensity;
                }
                if (Previous.Strength > 0.0 && Node.Strength > 0.0)
                {
                    Lengths.Add({Previous, Node, AcrossM - RollerLengthM,
                                 FVector::Dist(0.5 * (Previous.Center + Node.Center), Pilot)});
                }
                Previous = Node;
            }
        }
        Lengths.Sort([](const FLength& A, const FLength& B) { return A.Distance < B.Distance; });
        RollerCount = FMath::Min(Lengths.Num(), MaxRollers);
        if (RollerCount > 0) NearestRollerM = 0.5 * (Lengths[0].A.Center + Lengths[0].B.Center) + FVector::UpVector * (Lengths[0].A.RadiusUp + 6.0);
        TArray<FVector> Points;
        TArray<double> Widths;
        TArray<FColor> Colors;
        for (int32 I = 0; I < RollerCount; ++I)
        {
            const FLength& L = Lengths[I];
            for (int32 Strand = 0; Strand < RollerStrands; ++Strand)
            {
                Points.Reset();
                Widths.Reset();
                Colors.Reset();
                for (int32 J = 0; J < RollerPoints; ++J)
                {
                    const double Part = static_cast<double>(J) / (RollerPoints - 1);
                    const double RadiusUp = FMath::Lerp(L.A.RadiusUp, L.B.RadiusUp, Part);
                    const double Strength = FMath::Lerp(L.A.Strength, L.B.Strength, Part);
                    // Angle from downwind towards up. It decreases, so the top moves downwind.
                    const double Angle = UE_DOUBLE_TWO_PI * (L.AcrossM + Part * RollerLengthM) / 30.0 +
                                         UE_DOUBLE_PI * Strand - RollerRadS * Now;
                    const FVector P = ToUe(FMath::Lerp(L.A.Center, L.B.Center, Part) +
                        Down * (FMath::Min(1.35 * RadiusUp, 32.0) * FMath::Cos(Angle)) +
                        FVector::UpVector * (RadiusUp * FMath::Sin(Angle)));
                    Points.Add(P);
                    Widths.Add(FMath::Clamp(FVector::Dist(Eye, P) * 0.0032, 20.0, 190.0) *
                               (0.35 + 0.65 * FMath::SmoothStep(MinRollerIntensity, 0.50, Strength)) * (0.78 + 0.22 * FMath::Sin(Angle)));
                    Colors.Add(FMath::Sin(Angle) > 0.0 ? FColor(255, 38, 22) : FColor(158, 6, 6));
                }
                RollerRibbons.Add(Points, Widths, Colors, Eye);
            }
        }
    }
    Submit(RollerRibbons, 3, MaxRollers * RollerStrands * RollerPoints * 2, Eye);
}

// Says what the columns and the coils are, and how strong.
void AWindSimAerologyActor::UpdateSigns(const FWindSimSessionAdapter& Session, const FVector& Pilot)
{
    if (!bAerologyVisible) return;
    if (Signs.IsEmpty())
    {
        Signs.SetNum(MaxColumns + 1);
        for (int32 I = 0; I <= MaxColumns; ++I) Signs[I].Create(*this, I < MaxColumns ? FColor(48, 14, 0) : FColor(60, 0, 0));
    }
    const FVector Eye = ToUe(Pilot);
    for (int32 I = 0; I < MaxColumns; ++I)
    {
        FWindSimThermalSection S;
        if (!ShownThermals.IsValidIndex(I) || !Session.QueryThermal(ShownThermals[I], Pilot.Z, S))
        {
            Signs[I].Hide();
            continue;
        }
        const double Z = FMath::Clamp(Pilot.Z + 15.0, S.BaseAltM + 80.0, FMath::Max(S.BaseAltM + 80.0, S.BaseAltM + 0.7 * (S.TopAltM - S.BaseAltM)));
        Session.QueryThermal(ShownThermals[I], Z, S);
        // Not in the face of a pilot who climbs in it
        if (S.CoreMs < 0.3 || FVector::Dist2D(S.CenterEnuM, Pilot) < FMath::Max(80.0, 1.2 * S.RadiusM))
        {
            Signs[I].Hide();
            continue;
        }
        const FVector At = ToUe(FVector(S.CenterEnuM.X, S.CenterEnuM.Y, Z));
        Signs[I].Show(WS_PRINTF(TEXT("THERMIQUE<br>+%.1f m/s"), TEXT("THERMAL<br>+%.1f m/s"), S.CoreMs), At, Eye, FWindSimSign::LetterFor(At, Eye));
    }
    FWindSimSign& Roller = Signs[MaxColumns];
    if (RollerCount == 0)
    {
        Roller.Hide();
        RollerSignS = -1.0;
        return;
    }
    // The nearest coil changes all the time: the sign moves only now and then.
    const double Now = Session.GetTelemetry().SimTimeS;
    if (RollerSignS < 0.0 || Now < RollerSignS || Now - RollerSignS > 4.0)
    {
        RollerSignS = Now;
        RollerSignM = NearestRollerM;
    }
    const FVector At = ToUe(RollerSignM);
    if (FVector::Dist(RollerSignM, Pilot) < 40.0) Roller.Hide();
    else Roller.Show(WsTr(TEXT("ROULEAUX<br>a eviter"), TEXT("ROTORS<br>keep away")), At, Eye, FWindSimSign::LetterFor(At, Eye));
}

void AWindSimAerologyActor::AdvanceFlow(const FWindSimSessionAdapter& Session)
{
    if (!Session.IsValid() || Tracers.IsEmpty()) return;
    const auto& T = Session.GetTelemetry();
    const double Dt = LastTimeS < 0 ? 0 : T.SimTimeS - LastTimeS;
    if (Dt < 0 || Dt > 1)
    {
        RebuildFromSession(Session);
        return;
    }
    if (LastTimeS >= 0 && Dt < 1.0 / 30.0) return;
    LastTimeS = T.SimTimeS;
    const FVector Pilot(T.EastM, T.NorthM, T.AltitudeMslM);
    ThermalColumnCount = DynamicRibbonCount = RotorMarkerCount = 0;
    TArray<FVector> Vertices, Normals;
    TArray<FVector2D> UV;
    TArray<FColor> Colors;
    TArray<int32> Indices;
    const bool bFirst = Frame == 0;
    for (int32 I = 0; I < Tracers.Num(); ++I)
    {
        FTracer& P = Tracers[I];
        P.RemainingS -= Dt;
        FVector& X = P.Position;
        double Ground;
        bool bRespawn = P.RemainingS <= 0 || FVector::DistSquared2D(X, Pilot) > 720 * 720 ||
            !Session.QueryTerrainElevationM(X.X, X.Y, Ground) || X.Z < Ground + 3;
        if (bRespawn)
        {
            const double R = P.bGroundLayer ? 420 : 145;
            X = Pilot + FVector(Random.FRandRange(-1, 1) * R, Random.FRandRange(-1, 1) * R, Random.FRandRange(-55, 85));
            if (Session.QueryTerrainElevationM(X.X, X.Y, Ground))
            {
                X.Z = P.bGroundLayer ? Ground + Random.FRandRange(18, 105) : FMath::Max(X.Z, Ground + 8);
            }
            P.RemainingS = Random.FRandRange(15, 35);
        }
        if (!Session.QueryWindEnuMs(X.X, X.Y, X.Z, P.Wind)) P.Wind = FVector::ZeroVector;
        if (bFirst || bRespawn || (Frame + I) % 8 == 0)
        {
            float Intensity = 0;
            EWindSimTurbulenceZone Zone = EWindSimTurbulenceZone::None;
            Session.QueryTurbulence(X.X, X.Y, X.Z, Intensity, Zone);
            P.bRotor = Intensity > 0.12f && (Zone == EWindSimTurbulenceZone::TerrainRotor ||
                                            Zone == EWindSimTurbulenceZone::ThermalLee);
            // Ridge lift usually falls off faster with height than a convective core.
            FVector Aloft;
            P.bThermal = P.Wind.Z >= 1.5 && Session.QueryWindEnuMs(X.X, X.Y, X.Z + 60, Aloft) &&
                         Aloft.Z >= 1.35 && Aloft.Z >= 0.72 * P.Wind.Z;
            if (bRespawn) P.PreviousWind = P.Wind;
        }
        P.PreviousWind = FMath::Lerp(P.PreviousWind, P.Wind, 1.0 - FMath::Exp(-Dt / 0.65));
        const FVector Step = P.Wind * Dt;
        X += Step;
        FlowDistanceM += Step.Size();
        if (P.bRotor) ++RotorMarkerCount;
        else if (P.bThermal) ++ThermalColumnCount;
        else if (P.Wind.Z > 0.4) ++DynamicRibbonCount;

        // A tapered, two-sided streak, aligned with the sampled air velocity.
        // Shrink near the eyes to keep the view clear in stereo.
        const FColor Color = P.bRotor ? FColor(255, 65, 36) :
            P.bThermal ? FColor(255, 184, 48) : P.Wind.Z > 0.4 ? FColor(87, 255, 139) :
            P.Wind.Z < -0.5 ? FColor(88, 125, 255) : FColor(134, 220, 244);
        const FVector Head = WindSimCoord::EnuMetersToUeCm(X.X, X.Y, X.Z);
        const FVector Tail = Head - WindSimCoord::EnuVectorToUe(P.PreviousWind.X, P.PreviousWind.Y, P.PreviousWind.Z) * 145;
        const FVector View = T.PositionUeCm - Head;
        const FVector Side = FVector::CrossProduct(Head - Tail, View).GetSafeNormal() *
            FMath::Clamp((View.Size() - 1500) * (FMath::Abs(P.Wind.Z) <= 0.4 ? 0.0012 : 0.0022), 0.0, 60.0);
        const int32 Base = Vertices.Num();
        Vertices.Append({Tail, Head - Side, Head + Side});
        for (int32 J = 0; J < 3; ++J)
        {
            Normals.Add(View.GetSafeNormal());
            Colors.Add(Color);
            UV.Add(FVector2D::ZeroVector);
        }
        if (bFirst) Indices.Append({Base, Base + 1, Base + 2, Base, Base + 2, Base + 1});
    }
    TArray<FProcMeshTangent> Tangents;
    if (bFirst) AerologyMesh->CreateMeshSection(0, Vertices, Indices, Normals, UV, Colors, Tangents, false);
    else AerologyMesh->UpdateMeshSection(0, Vertices, Normals, UV, Colors, Tangents);

    UpdateColumns(Session, Pilot);
    UpdateRollers(Session, Pilot);
    RotorMarkerCount += RollerCount;
    UpdateSigns(Session, Pilot);

    // A continuous narrow ribbon with brighter, wider pulses travelling
    // downstream in simulation time. Only the half-second refresh changes topology.
    const bool bRefresh = bFirst || T.SimTimeS >= NextSampleS;
    if (bRefresh)
    {
        SampleLiftPaths(Session, Pilot);
        ConvectivePathCount += ColumnCount;
        NextSampleS = T.SimTimeS + 0.5;
    }
    if (!LiftPaths.IsEmpty())
    {
        Vertices.Reset();
        Normals.Reset();
        UV.Reset();
        Colors.Reset();
        Indices.Reset();
        for (const FLiftPath& Path : LiftPaths)
        {
            const FColor Bright = Path.bConvective ? FColor(255, 165, 6) : FColor(16, 255, 64);
            const FColor Dim = Path.bConvective ? FColor(215, 65, 0) : FColor(0, 135, 32);
            FVector PreviousSide = FVector::ZeroVector;
            const int32 Last = Path.Points.Num() - 1;
            for (int32 J = 0; J <= Last; ++J)
            {
                const FVector& X = Path.Points[J];
                const FVector Center = WindSimCoord::EnuMetersToUeCm(X.X, X.Y, X.Z);
                const FVector View = T.PositionUeCm - Center;
                const FVector D = Path.Points[FMath::Min(J + 1, Last)] - Path.Points[FMath::Max(J - 1, 0)];
                FVector Side = FVector::CrossProduct(WindSimCoord::EnuVectorToUe(D.X, D.Y, D.Z), View).GetSafeNormal();
                if (FVector::DotProduct(Side, PreviousSide) < 0) Side = -Side;
                PreviousSide = Side;
                const double Wave = FMath::Max(0.0, FMath::Cos((J - T.SimTimeS) * UE_DOUBLE_PI / 4));
                const double Width = FMath::Clamp((View.Size() - 1500) * 0.0045, 0.0, 165.0);
                Side *= Width * (0.48 + Wave * Wave) * FMath::Min(1.0, 0.5 * FMath::Min(J, Last - J));
                const int32 B = Vertices.Num();
                Vertices.Append({Center - Side, Center + Side});
                const FVector Normal = View.GetSafeNormal();
                Normals.Append({Normal, Normal});
                UV.Append({FVector2D::ZeroVector, FVector2D::ZeroVector});
                const FColor Color = Wave > 0.5 ? Bright : Dim;
                Colors.Append({Color, Color});
                if (bRefresh && J > 0)
                    Indices.Append({B - 2, B - 1, B, B, B - 1, B + 1, B, B - 1, B - 2, B + 1, B - 1, B});
            }
        }
        if (bRefresh) AerologyMesh->CreateMeshSection(1, Vertices, Indices, Normals, UV, Colors, Tangents, false);
        else AerologyMesh->UpdateMeshSection(1, Vertices, Normals, UV, Colors, Tangents);
    }
    else if (bRefresh && AerologyMesh->GetNumSections() > 1)
    {
        AerologyMesh->ClearMeshSection(1);
    }
    ++Frame;
}