#include "WindSimRouteActor.h"

#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"
#include "WindSimGuide.h"
#include "WindSimLanguage.h"
#include "WindSimSessionAdapter.h"

namespace
{
    // The colours of the arrows (WindSimGuidePathActor.cpp).
    const FColor NextColor(255, 0, 90);
    const FColor LaterColor(70, 0, 110);
    const FColor NextBoard(60, 0, 20);
    const FColor LaterBoard(18, 0, 30);

    struct FQuads
    {
        TArray<FVector> Vertices, Normals;
        TArray<FVector2D> UV;
        TArray<FColor> Colors;
        TArray<int32> Indices;

        /** Seen from both sides. Corners in ENU metres. */
        void Add(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Out, const FColor& Color)
        {
            const int32 I = Vertices.Num();
            for (const FVector& P : {A, B, C, D})
            {
                Vertices.Add(WindSimCoord::EnuMetersToUeCm(P.X, P.Y, P.Z));
                Normals.Add(WindSimCoord::EnuVectorToUe(Out.X, Out.Y, Out.Z));
                UV.Add(FVector2D::ZeroVector);
                Colors.Add(Color);
            }
            Indices.Append({I, I + 1, I + 2, I, I + 2, I + 3, I, I + 2, I + 1, I, I + 3, I + 2});
        }

        void Fill(UProceduralMeshComponent& Mesh) const
        {
            Mesh.ClearAllMeshSections();
            if (Vertices.IsEmpty()) return;
            Mesh.CreateMeshSection(0, Vertices, Indices, Normals, UV, Colors, TArray<FProcMeshTangent>(), false);
            Mesh.SetMaterial(0, LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor")));
        }
    };

    void MakePlain(UProceduralMeshComponent& Mesh)
    {
        Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh.SetCastShadow(false);
        Mesh.bUseAsyncCooking = false;
    }
}

AWindSimRouteActor::AWindSimRouteActor()
{
    PrimaryActorTick.bCanEverTick = false;
    Rings = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TargetRings"));
    SetRootComponent(Rings);
    MakePlain(*Rings);
    Hoop = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TargetHoop"));
    Hoop->SetupAttachment(Rings);
    MakePlain(*Hoop);
}

int32 AWindSimRouteActor::FirstTurnpoint(const FWindSimRoute& Route, int32 Next, const FWindSimTelemetry& T)
{
    const int32 First = FMath::Max(0, Next);
    const bool bInStart = First == 0 && Route.Turnpoints.Num() > 1 &&
        FVector::Dist2D(FVector(T.EastM, T.NorthM, 0.0), Route.Turnpoints[0].CenterEnuM) < Route.Turnpoints[0].RadiusM;
    return bInStart ? 1 : First;
}

TArray<FWindSimTarget> AWindSimRouteActor::FindTargets(const FWindSimGuide& Guide, const FWindSimRoute* Route, int32 Next,
                                                       const FWindSimSessionAdapter& Session)
{
    TArray<FWindSimTarget> Out;
    const FWindSimTelemetry& T = Session.GetTelemetry();
    if (!T.bValid) return Out;
    if (Guide.IsActive() && !Guide.IsOver())
    {
        const FWindSimPlace& L = Guide.GetLanding();
        const bool bTurnsFirst = Guide.GetPathStage() == 0;
        if (bTurnsFirst)
        {
            const FVector2D Hold = Guide.GetHoldM();
            double Ground = L.UpM;
            Session.QueryTerrainElevationM(Hold.X, Hold.Y, Ground);
            Out.Add({WsTr(TEXT("TOURNER ICI pour descendre"), TEXT("TURN HERE to go down")), FVector(Hold, Ground), FWindSimGuide::TurnRadiusM, true, true});
        }
        Out.Add({WS_PRINTF(TEXT("SE POSER : %s"), TEXT("LAND: %s"), *L.Name), FVector(L.EastM, L.NorthM, L.UpM), 30.0, !bTurnsFirst, false});
        return Out;
    }
    if (Route == nullptr || !Route->Turnpoints.IsValidIndex(Next)) return Out;
    const int32 First = FirstTurnpoint(*Route, Next, T);
    for (int32 K = First; K < FMath::Min(First + 2, Route->Turnpoints.Num()); ++K)
    {
        const FWindSimTurnpoint& P = Route->Turnpoints[K];
        const FString Label = P.bGoal ? WS_PRINTF(TEXT("ARRIVEE : %s"), TEXT("GOAL: %s"), *WsName(P.Name))
            : K == 0 ? FString(WsTr(TEXT("DEPART DU PARCOURS"), TEXT("START OF THE ROUTE")))
                     : WS_PRINTF(TEXT("BALISE %d/%d : %s"), TEXT("BEACON %d/%d: %s"), K + 1, Route->Turnpoints.Num(), *WsName(P.Name));
        Out.Add({Label, P.CenterEnuM, P.RadiusM, K == First, true});
    }
    return Out;
}

void AWindSimRouteActor::Build(const FWindSimSessionAdapter& Session)
{
    for (UProceduralMeshComponent* Mast : Masts) if (IsValid(Mast)) Mast->DestroyComponent();
    for (FWindSimSign& Sign : Signs) Sign.Destroy();
    Masts.Reset();
    Signs.Reset();
    FQuads Ground, Edge;
    constexpr int32 Segments = 64;
    for (const FWindSimTarget& P : Targets)
    {
        const FColor Color = P.bNext ? NextColor : LaterColor;
        const double Width = FMath::Clamp(0.03 * P.RadiusM, 2.0, 8.0);
        const auto At = [&](int32 J, double R)
        {
            const double A = UE_DOUBLE_TWO_PI * J / Segments;
            FVector Q = P.GroundEnuM + FVector(R * FMath::Cos(A), R * FMath::Sin(A), 0.0);
            double Up = Q.Z;
            if (Session.QueryTerrainElevationM(Q.X, Q.Y, Up)) Q.Z = Up;
            Q.Z += 1.0; // The drawn ground differs a little from the simulated one
            return Q;
        };
        for (int32 J = 0; J < Segments; ++J)
        {
            Ground.Add(At(J, P.RadiusM - Width), At(J + 1, P.RadiusM - Width), At(J + 1, P.RadiusM), At(J, P.RadiusM), FVector::UpVector, Color);
            if (!P.bNext || !P.bGate || J % 2 != 0) continue; // Dashes: the air shows through
            const double A = UE_DOUBLE_TWO_PI * J / Segments, B = UE_DOUBLE_TWO_PI * (J + 1) / Segments;
            const FVector U(FMath::Cos(A), FMath::Sin(A), 0.0), V(FMath::Cos(B), FMath::Sin(B), 0.0);
            const FVector Half(0.0, 0.0, 0.3 * Width);
            Edge.Add(U * P.RadiusM - Half, V * P.RadiusM - Half, V * P.RadiusM + Half, U * P.RadiusM + Half, U, Color);
        }
        FQuads Pole;
        Pole.Add({-0.5, 0.0, 0.0}, {0.5, 0.0, 0.0}, {0.5, 0.0, 1.0}, {-0.5, 0.0, 1.0}, FVector(0.0, 1.0, 0.0), Color);
        Pole.Add({0.0, -0.5, 0.0}, {0.0, 0.5, 0.0}, {0.0, 0.5, 1.0}, {0.0, -0.5, 1.0}, FVector(1.0, 0.0, 0.0), Color);
        UProceduralMeshComponent* Mast = NewObject<UProceduralMeshComponent>(this);
        MakePlain(*Mast);
        Mast->SetupAttachment(Rings);
        Mast->SetRelativeLocation(WindSimCoord::EnuMetersToUeCm(P.GroundEnuM.X, P.GroundEnuM.Y, P.GroundEnuM.Z));
        Pole.Fill(*Mast);
        if (GetWorld() != nullptr) Mast->RegisterComponent();
        Masts.Add(Mast);
        Signs.AddDefaulted_GetRef().Create(*this, P.bNext ? NextBoard : LaterBoard);
    }
    Ground.Fill(*Rings);
    Edge.Fill(*Hoop);
}

void AWindSimRouteActor::ShowTargets(const TArray<FWindSimTarget>& InTargets, const FWindSimSessionAdapter& Session, const FVector& EyeUeCm)
{
    if (InTargets != Targets)
    {
        Targets = InTargets;
        Build(Session);
    }
    const FWindSimTelemetry& T = Session.GetTelemetry();
    const FVector Pilot(T.EastM, T.NorthM, T.UpM);
    for (int32 I = 0; I < Targets.Num(); ++I)
    {
        const FWindSimTarget& P = Targets[I];
        const FVector Foot = WindSimCoord::EnuMetersToUeCm(P.GroundEnuM.X, P.GroundEnuM.Y, P.GroundEnuM.Z);
        const double EyeM = FVector::Dist(Foot, EyeUeCm) / 100.0;
        // A gate carries its name at the height of the pilot: straight ahead. A field stays low, to aim at the ground.
        const double LowM = FMath::Clamp(0.05 * EyeM, 12.0, 300.0);
        const double HeightM = P.bGate ? FMath::Max(LowM, Pilot.Z - P.GroundEnuM.Z) : LowM;
        const double WidthM = FMath::Max(0.3, 0.0022 * EyeM) * (P.bNext ? 1.3 : 0.8);
        const FVector Top = Foot + FVector(0.0, 0.0, 100.0 * HeightM);
        const double CentreM = FVector::Dist2D(Pilot, P.GroundEnuM);
        const bool bClear = CentreM > 40.0; // Not in the face of the pilot
        Masts[I]->SetRelativeScale3D(FVector(WidthM, WidthM, HeightM));
        Masts[I]->SetVisibility(bClear);
        if (bClear)
        {
            const FString Text = P.Label + TEXT("<br>") + FWindSimSign::Distance(P.bGate ? FMath::Max(0.0, CentreM - P.RadiusM) : CentreM);
            Signs[I].Show(Text, Top, EyeUeCm, FWindSimSign::LetterFor(Top, EyeUeCm) * (P.bNext ? 1.3 : 0.8));
        }
        else
        {
            Signs[I].Hide();
        }
        if (P.bNext && P.bGate) Hoop->SetRelativeLocation(Top);
    }
}
