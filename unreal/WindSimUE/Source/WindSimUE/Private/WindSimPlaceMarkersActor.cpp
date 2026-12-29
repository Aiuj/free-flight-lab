#include "WindSimPlaceMarkersActor.h"

#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"
#include "WindSimLanguage.h"
#include "WindSimSessionAdapter.h"
#include "WindSimSite.h"

namespace
{
    const FColor LaunchColor(40, 170, 255);
    const FColor LandingColor(50, 235, 100);
    const FColor LaunchSign(0, 12, 48);
    const FColor LandingSign(0, 30, 8);
    constexpr double AboveGroundM = 0.6; // The drawn ground differs a little from the simulated one

    struct FStrips
    {
        TArray<FVector> Vertices, Normals;
        TArray<FVector2D> UV;
        TArray<FColor> Colors;
        TArray<int32> Indices;

        /** Seen from both sides. Corners in ENU metres. */
        void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& Out, const FColor& Color)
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

        void Fill(UProceduralMeshComponent& Mesh, UMaterialInterface* Material) const
        {
            Mesh.CreateMeshSection(0, Vertices, Indices, Normals, UV, Colors, TArray<FProcMeshTangent>(), false);
            if (Material != nullptr) Mesh.SetMaterial(0, Material);
        }
    };

    void MakePlain(UProceduralMeshComponent& Mesh)
    {
        Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh.SetCastShadow(false);
        Mesh.bUseAsyncCooking = false;
    }
}

AWindSimPlaceMarkersActor::AWindSimPlaceMarkersActor()
{
    PrimaryActorTick.bCanEverTick = false;
    Ground = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PlaceMarksOnGround"));
    SetRootComponent(Ground);
    MakePlain(*Ground);
}

void AWindSimPlaceMarkersActor::Build(const FWindSimSessionAdapter& Session)
{
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    if (BuiltSite == Site.Id || !Session.IsValid())
    {
        return;
    }
    BuiltSite = Site.Id;
    for (UProceduralMeshComponent* Pole : Poles) if (IsValid(Pole)) Pole->DestroyComponent();
    for (FWindSimSign& Sign : Signs) Sign.Destroy();
    Poles.Reset();
    Signs.Reset();
    Markers.Reset();
    NearestLanding = INDEX_NONE;
    Ground->ClearAllMeshSections();

    UMaterialInterface* Material = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor"));
    FStrips Marks;
    const auto OnGround = [&](const FWindSimPlace& P, double East, double North)
    {
        double Up = P.UpM;
        Session.QueryTerrainElevationM(P.EastM + East, P.NorthM + North, Up);
        return FVector(P.EastM + East, P.NorthM + North, Up + AboveGroundM);
    };
    const auto Ring = [&](const FWindSimPlace& P, double RadiusM, double WidthM, const FColor& Color)
    {
        constexpr int32 Segments = 40;
        for (int32 I = 0; I < Segments; ++I)
        {
            const auto At = [&](int32 J, double R)
            {
                const double A = UE_DOUBLE_TWO_PI * J / Segments;
                return OnGround(P, R * FMath::Cos(A), R * FMath::Sin(A));
            };
            Marks.Quad(At(I, RadiusM), At(I + 1, RadiusM), At(I + 1, RadiusM + WidthM), At(I, RadiusM + WidthM), FVector::UpVector, Color);
        }
    };
    for (const FWindSimPlace& P : Site.Launches)
    {
        Ring(P, 9.0, 0.8, LaunchColor);
        // Three chevrons down the run
        const double Heading = FMath::DegreesToRadians(P.HeadingDeg);
        const auto Along = [&](double Ahead, double Right)
        {
            return OnGround(P, Ahead * FMath::Sin(Heading) + Right * FMath::Cos(Heading),
                            Ahead * FMath::Cos(Heading) - Right * FMath::Sin(Heading));
        };
        for (const double Tip : {16.0, 21.0, 26.0})
        {
            for (const double Side : {-1.0, 1.0})
            {
                Marks.Quad(Along(Tip, 0.0), Along(Tip - 4.0, 4.0 * Side), Along(Tip - 5.4, 4.0 * Side), Along(Tip - 1.4, 0.0),
                           FVector::UpVector, LaunchColor);
            }
        }
        Markers.Add({P.Name, FVector(P.EastM, P.NorthM, P.UpM), false});
    }
    for (const FWindSimPlace& P : Site.Landings)
    {
        Ring(P, 5.0, 2.0, LandingColor);
        Ring(P, 15.0, 2.0, LandingColor);
        Ring(P, 28.0, 2.5, LandingColor);
        Markers.Add({P.Name, FVector(P.EastM, P.NorthM, P.UpM), true});
    }
    Marks.Fill(*Ground, Material);

    for (const FMarker& M : Markers)
    {
        // One metre wide and high. UpdateView gives it its size.
        FStrips Pole;
        const FColor Color = M.bLanding ? LandingColor : LaunchColor;
        Pole.Quad({-0.5, 0.0, 0.0}, {0.5, 0.0, 0.0}, {0.5, 0.0, 1.0}, {-0.5, 0.0, 1.0}, FVector(0.0, 1.0, 0.0), Color);
        Pole.Quad({0.0, -0.5, 0.0}, {0.0, 0.5, 0.0}, {0.0, 0.5, 1.0}, {0.0, -0.5, 1.0}, FVector(1.0, 0.0, 0.0), Color);
        UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this);
        MakePlain(*Mesh);
        Mesh->SetupAttachment(Ground);
        Mesh->SetRelativeLocation(WindSimCoord::EnuMetersToUeCm(M.EnuM.X, M.EnuM.Y, M.EnuM.Z));
        Pole.Fill(*Mesh, Material);

        if (GetWorld() != nullptr) Mesh->RegisterComponent();
        Poles.Add(Mesh);
        Signs.AddDefaulted_GetRef().Create(*this, M.bLanding ? LandingSign : LaunchSign);
    }
}

FString AWindSimPlaceMarkersActor::GetLabelText(int32 Index) const
{
    return Signs.IsValidIndex(Index) ? Signs[Index].GetText() : FString();
}

void AWindSimPlaceMarkersActor::UpdateView(const FVector& EyeUeCm, double PilotEastM, double PilotNorthM, const FString& Guided)
{
    if (Markers.IsEmpty())
    {
        return;
    }
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    NearestLanding = Site.Launches.Num() + Site.FindNearestLanding(PilotEastM, PilotNorthM);
    for (int32 I = 0; I < Markers.Num(); ++I)
    {
        const FMarker& M = Markers[I];
        const FVector Foot = WindSimCoord::EnuMetersToUeCm(M.EnuM.X, M.EnuM.Y, M.EnuM.Z);
        const double EyeM = FVector::Dist(Foot, EyeUeCm) / 100.0;
        // The landing to aim for stands out.
        const double Weight = I == NearestLanding ? 1.4 : 1.0;
        const double WidthM = FMath::Max(0.3, 0.0022 * EyeM) * Weight;
        const double HeightM = FMath::Clamp(0.05 * EyeM, 12.0, 300.0) * Weight;
        Poles[I]->SetRelativeScale3D(FVector(WidthM, WidthM, HeightM));

        const double Km = FMath::Sqrt(FMath::Square(M.EnuM.X - PilotEastM) + FMath::Square(M.EnuM.Y - PilotNorthM)) / 1000.0;
        const FVector Top = Foot + FVector(0.0, 0.0, HeightM * 100.0);
        Signs[I].Show(FString::Printf(TEXT("%s %s<br>%s"), M.bLanding ? WsTr(TEXT("ATTERRO"), TEXT("LANDING")) : WsTr(TEXT("DECO"), TEXT("LAUNCH")), *M.Name,
                                      *FWindSimSign::Distance(1000.0 * Km)),
                      Top, EyeUeCm, FMath::Max(80.0, 100.0 * 0.024 * EyeM) * Weight);
        // Not on the head of a pilot who stands there, nor twice at the end of a guided flight
        const bool bClear = Km > 0.04 && !(M.bLanding && M.Name == Guided);
        Poles[I]->SetVisibility(bClear);
        if (!bClear) Signs[I].Hide();
    }
}
