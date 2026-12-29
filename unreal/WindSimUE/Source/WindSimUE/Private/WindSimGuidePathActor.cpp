#include "WindSimGuidePathActor.h"

#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"
#include "WindSimRouteActor.h"

namespace
{
    constexpr double ArrowStepM = 30.0;
    /** Of the turns, only about the one to fly now: drawn whole they stand like a column. */
    constexpr double TurnsShownM = 65.0;
    constexpr double FirstArrowM = 25.0; // None in the face of the pilot
    constexpr double RouteAboveGroundM = 80.0;
    constexpr double ReplanS = 2.0;
    constexpr double ResizeS = 0.5;
    // Far arrows are drawn larger, or the way would vanish after a few hundred metres.
    constexpr double FullSizeM = 120.0;
    constexpr double MaxScale = 3.5;
    constexpr double MaxScaleInTurns = 2.2; // The turns lie close together
    /** An arrow lying flat at eye height is only a bar: it is tilted to be seen under this angle at least. */
    constexpr double SeenUnderDeg = 35.0;

    /** Of the arrows, one in how many is drawn: far ones would run together. They keep their places as the pilot comes closer. */
    int32 OneIn(EWindSimPathLeg Leg, double DistanceM)
    {
        if (Leg == EWindSimPathLeg::Turns) return 1;
        const int32 Far = DistanceM < 200.0 ? 1 : 2;
        return Leg == EWindSimPathLeg::LaterLeg ? FMath::Max(Far, 4) : Far; // The leg after the next one is only a hint
    }

    /** Normal of the plane of an arrow: up, tilted towards the pilot when they see it from too close to its edge. */
    FVector ArrowNormal(const FVector& ToPilot)
    {
        const FVector Level(ToPilot.X, ToPilot.Y, 0.0);
        const double ElevationDeg = FMath::RadiansToDegrees(FMath::Atan2(ToPilot.Z, Level.Size()));
        if (Level.IsNearlyZero() || FMath::Abs(ElevationDeg) >= SeenUnderDeg) return FVector::UpVector;
        const double Tilt = FMath::DegreesToRadians(SeenUnderDeg - ElevationDeg);
        return FVector::UpVector * FMath::Cos(Tilt) + Level.GetSafeNormal() * FMath::Sin(Tilt);
    }

    /** The material reads them as linear, so weak channels stay near 0. Unlike the colours of the aerology. */
    FColor ColorOf(EWindSimPathLeg Leg)
    {
        switch (Leg)
        {
            case EWindSimPathLeg::Turns: return FColor(110, 0, 255);
            case EWindSimPathLeg::Final: return FColor(255, 255, 255);
            case EWindSimPathLeg::LaterLeg: return FColor(70, 0, 110);
            default: return FColor(255, 0, 90);
        }
    }
}

AWindSimGuidePathActor::AWindSimGuidePathActor()
{
    PrimaryActorTick.bCanEverTick = false;
    Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("GuidePathMesh"));
    SetRootComponent(Mesh);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCastShadow(false);
    Mesh->bUseAsyncCooking = false;
}

void AWindSimGuidePathActor::BeginPlay()
{
    Super::BeginPlay();
    if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(
            nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor")))
    {
        Mesh->SetMaterial(0, Material);
    }
}

TArray<FWindSimPathPoint> AWindSimGuidePathActor::PlanRoute(const FWindSimRoute& Route, int32 Next, const FWindSimSessionAdapter& Session)
{
    TArray<FWindSimPathPoint> Out;
    const FWindSimTelemetry& T = Session.GetTelemetry();
    FVector From(T.EastM, T.NorthM, T.UpM);
    // Inside the start cylinder the way is out of it, to the first beacon.
    const int32 First = AWindSimRouteActor::FirstTurnpoint(Route, Next, T);
    for (int32 K = First; K < Route.Turnpoints.Num(); ++K)
    {
        const FWindSimTurnpoint& P = Route.Turnpoints[K];
        const FVector To = P.CenterEnuM + FVector(0.0, 0.0, P.bGoal ? 10.0 : RouteAboveGroundM);
        const double Length = FVector::Dist2D(From, To);
        // The last metres before the goal come down to the ground.
        FWindSimGuide::AddLeg(Out, From, To, K == First ? EWindSimPathLeg::NextLeg : EWindSimPathLeg::LaterLeg, Session,
                              RouteAboveGroundM, P.bGoal ? FMath::Min(400.0, 0.5 * Length) : 0.0);
        From = To;
    }
    return Out;
}

void AWindSimGuidePathActor::ShowPath(const FWindSimGuide& Guide, const FWindSimRoute* Route, int32 Next, const FWindSimSessionAdapter& Session)
{
    const FWindSimTelemetry& T = Session.GetTelemetry();
    const bool bGuide = Guide.IsActive() && !Guide.IsOver();
    const bool bRoute = !bGuide && Route != nullptr && Route->Turnpoints.IsValidIndex(Next);
    if (!T.bValid || (!bGuide && !bRoute))
    {
        Clear();
        return;
    }
    const FString Key = bGuide ? FString::Printf(TEXT("guide %d"), Guide.GetPathStage()) : FString::Printf(TEXT("%s %d"), *Route->Id, Next);
    bool bPlan = Key != ShownKey || T.SimTimeS < PlannedS;
    // Near the ground the way is left alone: the orders on the screen are what counts there.
    if (!bPlan && T.SimTimeS - PlannedS > ReplanS && T.AltitudeAglM > 25.0)
    {
        const FVector Pilot(T.EastM, T.NorthM, T.UpM);
        double Nearest = TNumericLimits<double>::Max();
        for (const FWindSimPathPoint& P : Path)
        {
            // The height between the turnpoints of a route is free.
            Nearest = FMath::Min(Nearest, bGuide ? FVector::Dist(P.EnuM, Pilot) : FVector::Dist2D(P.EnuM, Pilot));
        }
        bPlan = Nearest > OffPathM;
    }
    if (!bPlan)
    {
        if (T.SimTimeS - DrawnS > ResizeS) Rebuild(T);
        return;
    }
    ShownKey = Key;
    PlannedS = T.SimTimeS;
    Path = bGuide ? Guide.PlanPath(Session) : PlanRoute(*Route, Next, Session);
    Mesh->ClearAllMeshSections();
    Rebuild(T);
}

void AWindSimGuidePathActor::Clear()
{
    if (ShownKey.IsEmpty()) return;
    ShownKey.Reset();
    Path.Reset();
    ArrowCount = 0;
    Mesh->ClearAllMeshSections();
}

void AWindSimGuidePathActor::Rebuild(const FWindSimTelemetry& T)
{
    ArrowCount = 0;
    DrawnS = T.SimTimeS;
    const FVector Pilot(T.EastM, T.NorthM, T.UpM);
    TArray<FVector> Vertices, Normals;
    TArray<FVector2D> UV;
    TArray<FColor> Colors;
    TArray<int32> Indices;
    // A bar with a square section, so that an arrow shows from the side as well as from above.
    const auto Bar = [&](const FVector& A, const FVector& B, double Half, const FColor& Color)
    {
        const FVector Along = (B - A).GetSafeNormal();
        const FVector Side = FVector::CrossProduct(Along, FVector::UpVector).GetSafeNormal();
        const FVector Up = FVector::CrossProduct(Side, Along);
        const FVector Around[4] = {Side, Up, -Side, -Up};
        for (int32 K = 0; K < 4; ++K)
        {
            const FVector& U = Around[K];
            const FVector& V = Around[(K + 1) % 4];
            const FVector N = (U + V).GetSafeNormal();
            const int32 I = Vertices.Num();
            for (const FVector& P : {A + U * Half, B + U * Half, B + V * Half, A + V * Half})
            {
                Vertices.Add(WindSimCoord::EnuMetersToUeCm(P.X, P.Y, P.Z));
                Normals.Add(WindSimCoord::EnuVectorToUe(N.X, N.Y, N.Z));
                UV.Add(FVector2D::ZeroVector);
                Colors.Add(Color);
            }
            Indices.Append({I, I + 1, I + 2, I, I + 2, I + 3, I, I + 2, I + 1, I, I + 3, I + 2});
        }
    };
    double TurnsTopM = -TNumericLimits<double>::Max();
    for (const FWindSimPathPoint& P : Path) if (P.Leg == EWindSimPathLeg::Turns) TurnsTopM = FMath::Max(TurnsTopM, P.EnuM.Z);
    TurnsTopM = FMath::Min(TurnsTopM, Pilot.Z + 10.0);
    double Travelled = 0.0, NextArrow = FirstArrowM;
    int32 Place = 0;
    for (int32 I = 1; I < Path.Num(); ++I)
    {
        const FVector A = Path[I - 1].EnuM, D = Path[I].EnuM - A;
        const double Length = D.Size();
        if (Length < 1e-3) continue;
        const FVector Along = D / Length;
        for (; NextArrow <= Travelled + Length; NextArrow += ArrowStepM, ++Place)
        {
            const FVector Tip = A + Along * (NextArrow - Travelled);
            if (Path[I].Leg == EWindSimPathLeg::Turns && (Tip.Z > TurnsTopM || Tip.Z < TurnsTopM - TurnsShownM)) continue;
            if (Place % OneIn(Path[I].Leg, FVector::Dist(Tip, Pilot)) != 0) continue;
            const FColor Color = ColorOf(Path[I].Leg);
            const double Scale = FMath::Clamp(FVector::Dist(Tip, Pilot) / FullSizeM, 1.0, Path[I].Leg == EWindSimPathLeg::Turns ? MaxScaleInTurns : MaxScale);
            const FVector Normal = ArrowNormal(Pilot - Tip);
            const FVector Ahead = FVector::VectorPlaneProject(Along, Normal).GetSafeNormal();
            const FVector Right = FVector::CrossProduct(Ahead, Normal);
            for (const double Side : {-1.0, 1.0}) Bar(Tip - (Ahead * 5.0 + Right * Side * -4.0) * Scale, Tip, 0.45 * Scale, Color);
            ++ArrowCount;
        }
        Travelled += Length;
    }
    if (Vertices.IsEmpty())
    {
        Mesh->ClearAllMeshSections();
        return;
    }
    // The same arrows with another size keep their buffers.
    if (Mesh->GetNumSections() > 0 && DrawnVertices == Vertices.Num()) Mesh->UpdateMeshSection(0, Vertices, Normals, UV, Colors, TArray<FProcMeshTangent>());
    else Mesh->CreateMeshSection(0, Vertices, Indices, Normals, UV, Colors, TArray<FProcMeshTangent>(), false);
    DrawnVertices = Vertices.Num();
}
