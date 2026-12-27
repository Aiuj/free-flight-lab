#include "WindSimPathOverlayActor.h"

#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"
#include "WindSimSite.h"
#include "WindSimUE.h"

AWindSimPathOverlayActor::AWindSimPathOverlayActor()
{
    PrimaryActorTick.bCanEverTick = false;

    RibbonMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PathRibbonMesh"));
    SetRootComponent(RibbonMesh);
    RibbonMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RibbonMesh->SetCastShadow(false);
    RibbonMesh->bUseAsyncCooking = false;
    RibbonMesh->SetVisibility(false);
}

void AWindSimPathOverlayActor::BeginPlay()
{
    Super::BeginPlay();

    UMaterialInterface* VertexColorMat = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor"));
    if (VertexColorMat != nullptr && RibbonMesh != nullptr)
    {
        RibbonMesh->SetMaterial(0, VertexColorMat);
    }

    if (FWindSimSiteOption::Active().bFar)
    {
        SetOverlayVisible(bOverlayVisible); // The reference track is one of La Romaniere
        return;
    }

    // Try loading a synthetic reference track fixture if present; otherwise build default ridge reference.
    const FString DefaultCsv = FPaths::Combine(
        WindSimCoord::GetRepoRootDir(), TEXT("tests"), TEXT("fixtures"), TEXT("tracks"), TEXT("romaniere_ridge_ref.csv"));
    if (!FPaths::FileExists(DefaultCsv) || !LoadTrackFromCsv(DefaultCsv))
    {
        BuildDefaultSyntheticRidgeTrack();
    }

    SetOverlayVisible(bOverlayVisible);
}

bool AWindSimPathOverlayActor::LoadTrackFromCsv(const FString& FilePath)
{
    TArray<FString> Lines;
    if (!FFileHelper::LoadFileToStringArray(Lines, *FilePath))
    {
        return false;
    }

    TArray<FWindSimTrackPoint> Parsed;
    Parsed.Reserve(Lines.Num());

    for (const FString& RawLine : Lines)
    {
        const FString Line = RawLine.TrimStartAndEnd();
        if (Line.IsEmpty() || Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("time")))
        {
            continue;
        }

        TArray<FString> Cols;
        Line.ParseIntoArray(Cols, TEXT(","), true);
        if (Cols.Num() < 4)
        {
            continue;
        }

        FWindSimTrackPoint Pt;
        Pt.TimeS = FCString::Atod(*Cols[0]);
        Pt.EastM = FCString::Atod(*Cols[1]);
        Pt.NorthM = FCString::Atod(*Cols[2]);
        Pt.UpM = FCString::Atod(*Cols[3]);
        Parsed.Add(Pt);
    }

    if (Parsed.Num() < 2)
    {
        return false;
    }

    TrackPoints = MoveTemp(Parsed);
    RebuildRibbonMesh();
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimPathOverlay: Loaded %d track points from %s"), TrackPoints.Num(), *FilePath);
    return true;
}

void AWindSimPathOverlayActor::BuildDefaultSyntheticRidgeTrack()
{
    TrackPoints.Reset();
    // Synthetic figure-8 ridge soaring pass along Barres Rouges (just south of Launch 1875 at (0,0,251m))
    // followed by a glide out toward Landing 1876 at (104.8, -700.0, 109m).
    const int32 NumPts = 90;
    TrackPoints.Reserve(NumPts);

    for (int32 i = 0; i < NumPts; ++i)
    {
        const double T = static_cast<double>(i) * 1.5; // 0..133.5 s
        FWindSimTrackPoint Pt;
        Pt.TimeS = T;

        if (i < 60)
        {
            // Ridge passes between East = -250 m and +320 m at North ~ -50..-90 m
            const double Phase = static_cast<double>(i) / 60.0 * 2.0 * PI;
            Pt.EastM = 35.0 + 285.0 * FMath::Sin(Phase);
            Pt.NorthM = -65.0 - 25.0 * FMath::Cos(2.0 * Phase);
            Pt.UpM = 275.0 + 28.0 * FMath::Sin(Phase * 0.5) + 8.0 * FMath::Sin(2.0 * Phase);
        }
        else
        {
            // Glide to Landing 1876 (104.8, -700.0, 115 m)
            const double U = static_cast<double>(i - 60) / static_cast<double>(NumPts - 61);
            Pt.EastM = FMath::Lerp(35.0, 104.8, U);
            Pt.NorthM = FMath::Lerp(-90.0, -700.0, U);
            Pt.UpM = FMath::Lerp(275.0, 118.0, U);
        }

        TrackPoints.Add(Pt);
    }

    RebuildRibbonMesh();
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimPathOverlay: Built synthetic ridge reference track (%d points)"), TrackPoints.Num());
}

void AWindSimPathOverlayActor::SetOverlayVisible(bool bVisible)
{
    bOverlayVisible = bVisible;
    if (RibbonMesh != nullptr)
    {
        RibbonMesh->SetVisibility(bOverlayVisible);
    }
}

void AWindSimPathOverlayActor::RebuildRibbonMesh()
{
    if (RibbonMesh == nullptr || TrackPoints.Num() < 2)
    {
        return;
    }

    TArray<FVector> Vertices;
    TArray<int32> Triangles;
    TArray<FVector> Normals;
    TArray<FVector2D> UVs;
    TArray<FColor> Colors;

    const float HalfWidthCm = 140.0f; // 2.8 m ribbon width, clearly visible from cockpit
    const int32 N = TrackPoints.Num();
    Vertices.Reserve(N * 2);
    Normals.Reserve(N * 2);
    UVs.Reserve(N * 2);
    Colors.Reserve(N * 2);

    for (int32 i = 0; i < N; ++i)
    {
        const FVector Pos = WindSimCoord::EnuMetersToUeCm(
            TrackPoints[i].EastM, TrackPoints[i].NorthM, TrackPoints[i].UpM);

        const int32 PrevIdx = FMath::Max(0, i - 1);
        const int32 NextIdx = FMath::Min(N - 1, i + 1);
        const FVector PosPrev = WindSimCoord::EnuMetersToUeCm(
            TrackPoints[PrevIdx].EastM, TrackPoints[PrevIdx].NorthM, TrackPoints[PrevIdx].UpM);
        const FVector PosNext = WindSimCoord::EnuMetersToUeCm(
            TrackPoints[NextIdx].EastM, TrackPoints[NextIdx].NorthM, TrackPoints[NextIdx].UpM);

        FVector Tangent = (PosNext - PosPrev).GetSafeNormal();
        if (Tangent.IsNearlyZero())
        {
            Tangent = FVector::ForwardVector;
        }
        FVector Right = FVector::CrossProduct(FVector::UpVector, Tangent).GetSafeNormal();
        if (Right.IsNearlyZero())
        {
            Right = FVector::RightVector;
        }

        // Colour by climb rate: green = lift, cyan = level, orange/red = sink
        const double Dt = FMath::Max(0.1, TrackPoints[NextIdx].TimeS - TrackPoints[PrevIdx].TimeS);
        const double ClimbMs = (TrackPoints[NextIdx].UpM - TrackPoints[PrevIdx].UpM) / Dt;

        FColor PtColor(60, 210, 255, 220);
        if (ClimbMs > 0.3)
        {
            PtColor = FColor(40, 235, 95, 220);
        }
        else if (ClimbMs < -1.2)
        {
            PtColor = FColor(245, 110, 45, 220);
        }

        Vertices.Add(Pos - Right * HalfWidthCm);
        Vertices.Add(Pos + Right * HalfWidthCm);
        Normals.Add(FVector::UpVector);
        Normals.Add(FVector::UpVector);
        UVs.Add(FVector2D(0.0f, static_cast<float>(i)));
        UVs.Add(FVector2D(1.0f, static_cast<float>(i)));
        Colors.Add(PtColor);
        Colors.Add(PtColor);
    }

    for (int32 i = 0; i < N - 1; ++i)
    {
        const int32 I0 = i * 2;
        const int32 I1 = I0 + 1;
        const int32 I2 = I0 + 2;
        const int32 I3 = I0 + 3;

        // Top face
        Triangles.Add(I0);
        Triangles.Add(I2);
        Triangles.Add(I1);
        Triangles.Add(I1);
        Triangles.Add(I2);
        Triangles.Add(I3);

        // Bottom face (visible when flying below the recorded path)
        Triangles.Add(I0);
        Triangles.Add(I1);
        Triangles.Add(I2);
        Triangles.Add(I1);
        Triangles.Add(I3);
        Triangles.Add(I2);
    }

    TArray<FProcMeshTangent> EmptyTangents;
    RibbonMesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, Colors, EmptyTangents, false);
}
