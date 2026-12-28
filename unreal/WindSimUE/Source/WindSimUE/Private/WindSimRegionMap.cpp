#include "WindSimRegionMap.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "ProceduralMeshComponent.h"
#include "WindSimPages.h"
#include "WindSimUE.h"

namespace
{
    constexpr double PinHeightCm = 340.0;
    constexpr double PinHeadCm = 80.0;
    const FColor PinColor(20, 150, 235);
    const FColor SelectedColor(255, 92, 20);
    const FColor LaunchColor(245, 245, 245);
    const FColor SelectedLaunchColor(60, 235, 90);

    /** A solid of revolution around z from (radius, height) points, seen from outside. */
    void AddLathe(UProceduralMeshComponent& Mesh, int32 Section, const TArray<FVector2D>& Profile, const FVector& At,
                  const FColor& Color, UMaterialInterface* Material)
    {
        constexpr int32 Sides = 24;
        TArray<FVector> Points, Normals;
        TArray<FVector2D> Uv;
        TArray<FColor> Colors;
        TArray<int32> Triangles;
        for (int32 I = 0; I < Profile.Num(); ++I)
        {
            const FVector2D Along = Profile[FMath::Min(I + 1, Profile.Num() - 1)] - Profile[FMath::Max(I - 1, 0)];
            for (int32 J = 0; J <= Sides; ++J)
            {
                const double A = UE_DOUBLE_TWO_PI * J / Sides;
                const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.0);
                Points.Add(At + Out * Profile[I].X + FVector(0.0, 0.0, Profile[I].Y));
                Normals.Add((Out * Along.Y - FVector(0.0, 0.0, Along.X)).GetSafeNormal());
                Uv.Add(FVector2D::ZeroVector);
                Colors.Add(Color);
            }
        }
        for (int32 I = 0; I + 1 < Profile.Num(); ++I)
        {
            for (int32 J = 0; J < Sides; ++J)
            {
                const int32 A = I * (Sides + 1) + J, B = A + Sides + 1;
                Triangles.Append({A, B, A + 1, A + 1, B, B + 1});
            }
        }
        Mesh.CreateMeshSection(Section, Points, Triangles, Normals, Uv, Colors, {}, false);
        if (Material != nullptr) Mesh.SetMaterial(Section, Material);
    }

    TArray<FVector2D> Ball(double Radius, double CenterZ)
    {
        TArray<FVector2D> Out;
        for (int32 I = 0; I <= 12; ++I)
        {
            const double A = UE_DOUBLE_PI * (I / 12.0 - 0.5);
            Out.Add({Radius * FMath::Cos(A), CenterZ + Radius * FMath::Sin(A)});
        }
        return Out;
    }

    UMaterialInterface* LoadPinMaterial()
    {
        return LoadObject<UMaterialInterface>(
            nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor"));
    }
}

FVector2D AWindSimRegionMap::ToLambert93(double LatitudeDeg, double LongitudeDeg)
{
    // Constants of the projection published by IGN (NTG_71), GRS80 ellipsoid.
    constexpr double N = 0.7256077650532670, C = 11754255.4260960, Xs = 700000.0, Ys = 12655612.0498760,
                     E = 0.0818191910428158;
    const double Lat = FMath::DegreesToRadians(LatitudeDeg);
    const double SinLat = FMath::Sin(Lat);
    const double Iso = 0.5 * FMath::Loge((1.0 + SinLat) / (1.0 - SinLat)) -
                       0.5 * E * FMath::Loge((1.0 + E * SinLat) / (1.0 - E * SinLat));
    const double R = C * FMath::Exp(-N * Iso);
    const double Gamma = N * FMath::DegreesToRadians(LongitudeDeg - 3.0);
    return FVector2D(Xs + R * FMath::Sin(Gamma), Ys - R * FMath::Cos(Gamma));
}

FVector AWindSimRegionMap::ToMapCm(double LatitudeDeg, double LongitudeDeg, double UpM)
{
    const FVector2D P = ToLambert93(LatitudeDeg, LongitudeDeg);
    const double CmPerM = MapSizeCm / SpanM;
    return FVector((P.X - WestM - 0.5 * SpanM) * CmPerM, -(P.Y - SouthM - 0.5 * SpanM) * CmPerM, UpM * CmPerM * ReliefFactor);
}

FVector AWindSimRegionMap::PlaceOnMapCm(const FWindSimSiteOption& Site, const FWindSimPlace& Place)
{
    // The site frame points to true north. The 2 degrees to the Lambert-93 grid do not show at this scale.
    const double CmPerM = MapSizeCm / SpanM;
    const FVector Origin = ToMapCm(Site.LatitudeDeg, Site.LongitudeDeg, 0.0);
    return Origin + FVector(Place.EastM * CmPerM, -Place.NorthM * CmPerM, Place.UpM * CmPerM * ReliefFactor);
}

AWindSimRegionMap::AWindSimRegionMap()
{
    PrimaryActorTick.bCanEverTick = false;
    Relief = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Relief"));
    SetRootComponent(Relief);
    Relief->SetMobility(EComponentMobility::Movable);
    Relief->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Relief->SetCastShadow(false);
    LaunchMarks = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("LaunchMarks"));
    LaunchMarks->SetupAttachment(Relief);
    LaunchMarks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LaunchMarks->SetCastShadow(false);
}

void AWindSimRegionMap::SetSites(const TArray<FWindSimSiteOption>& InSites)
{
    Sites = InSites;
    // The package is missing on a machine that has not generated the map: not an error.
    if (!bHasRelief && FPackageName::DoesPackageExist(MeshPath))
    {
        if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath))
        {
            Relief->SetStaticMesh(Mesh);
            bHasRelief = true;
            TArray<UTexture*> Textures;
            if (const UMaterialInterface* Material = Relief->GetMaterial(0)) Material->GetUsedTextures(Textures);
            for (UTexture* Texture : Textures)
            {
                if (auto* Photo = Cast<UTexture2D>(Texture)) Photo->SetForceMipLevelsToBeResident(3600.0f);
            }
        }
    }
    if (!bHasRelief)
    {
        UE_LOG(LogWindSimUE, Log, TEXT("No relief map (scripts/unreal.ps1 generate-region)"));
    }
    BuildPins();
}

void AWindSimRegionMap::BuildPins()
{
    for (UProceduralMeshComponent* Pin : Pins) Pin->DestroyComponent();
    for (UTextRenderComponent* Label : Labels) Label->DestroyComponent();
    Pins.Reset();
    Labels.Reset();
    for (const FWindSimSiteOption& Site : Sites)
    {
        auto* Pin = NewObject<UProceduralMeshComponent>(this);
        Pin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Pin->SetCastShadow(false);
        Pin->SetupAttachment(Relief);
        Pin->RegisterComponent();
        Pin->SetRelativeLocation(Site.Launches.IsEmpty() ? FVector::ZeroVector : PlaceOnMapCm(Site, Site.Launches[0]));
        Pins.Add(Pin);

        auto* Label = NewObject<UTextRenderComponent>(this);
        Label->SetupAttachment(Relief);
        Label->SetHorizontalAlignment(EHTA_Center);
        Label->SetVerticalAlignment(EVRTA_TextBottom);
        Label->SetWorldSize(150.0f);
        Label->SetCastShadow(false);
        Label->SetText(FText::FromString(Site.MenuName()));
        Label->SetVisibility(false);
        Label->RegisterComponent();
        Labels.Add(Label);
    }
    bLaunchMarksDirty = true;
    Select(SelectedSite, SelectedLaunch);
}

void AWindSimRegionMap::Select(int32 SiteIndex, int32 LaunchIndex)
{
    const bool bSiteChanged = SelectedSite != SiteIndex;
    if (!bSiteChanged && SelectedLaunch == LaunchIndex && !bLaunchMarksDirty)
    {
        return;
    }
    SelectedSite = SiteIndex;
    SelectedLaunch = LaunchIndex;
    bLaunchMarksDirty = false;
    UMaterialInterface* Material = LoadPinMaterial();
    const int32 Head = FWindSimSiteOption::PlaceHead(Sites, SelectedSite);
    for (int32 I = 0; I < Pins.Num(); ++I)
    {
        const bool bListed = FWindSimSiteOption::PlaceHead(Sites, I) == I;
        const FColor Color = I == Head ? SelectedColor : PinColor;
        TArray<FVector2D> Needle = {{0.0, 0.0}, {14.0, PinHeightCm * 0.5}, {20.0, PinHeightCm}};
        AddLathe(*Pins[I], 0, Needle, FVector::ZeroVector, FColor::White, Material);
        AddLathe(*Pins[I], 1, Ball(PinHeadCm, PinHeightCm), FVector::ZeroVector, Color, Material);
        Pins[I]->SetVisibility(bListed);
        Pins[I]->SetRelativeScale3D(FVector(I == Head ? 0.62 : 0.42));
        if (Labels.IsValidIndex(I))
        {
            Labels[I]->SetTextRenderColor(I == Head ? FColor(255, 196, 120) : FColor(225, 240, 255));
        }
    }
    LaunchMarks->ClearAllMeshSections();
    if (Sites.IsValidIndex(SelectedSite))
    {
        const FWindSimSiteOption& Site = Sites[SelectedSite];
        for (int32 I = 0; I < Site.Launches.Num(); ++I)
        {
            AddLathe(*LaunchMarks, I, Ball(I == SelectedLaunch ? 16.0 : 10.0, 8.0), PlaceOnMapCm(Site, Site.Launches[I]),
                     I == SelectedLaunch ? SelectedLaunchColor : LaunchColor, Material);
        }
    }
}

FVector AWindSimRegionMap::GetPinTopCm(int32 SiteIndex) const
{
    return Pins.IsValidIndex(SiteIndex)
        ? Pins[SiteIndex]->GetComponentTransform().TransformPosition(FVector(0.0, 0.0, PinHeightCm + PinHeadCm))
        : GetActorLocation();
}

FVector AWindSimRegionMap::GetLaunchCm(int32 LaunchIndex) const
{
    if (!Sites.IsValidIndex(SelectedSite) || !Sites[SelectedSite].Launches.IsValidIndex(LaunchIndex))
    {
        return GetActorLocation();
    }
    return GetActorTransform().TransformPosition(PlaceOnMapCm(Sites[SelectedSite], Sites[SelectedSite].Launches[LaunchIndex]));
}

void AWindSimRegionMap::ShowOnScreen(const FVector& OriginCm)
{
    bTable = false;
    AgeS = 0.0;
    SetActorLocationAndRotation(OriginCm, FRotator::ZeroRotator);
    SetActorScale3D(FVector::OneVector);
    // Start high above the whole region, then glide down to the selected site.
    FocusCm = FVector(300.0, 500.0, 0.0);
    DistanceCm = 13500.0;
    PitchDeg = 62.0;
    if (Camera == nullptr && GetWorld() != nullptr)
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Camera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform(OriginCm), Params);
        if (Camera != nullptr)
        {
            Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
            Camera->GetCameraComponent()->SetFieldOfView(46.0f);
        }
    }
    for (UTextRenderComponent* Label : Labels) Label->SetVisibility(false);
    Advance(0.0f);
}

void AWindSimRegionMap::ShowAsTable(const FVector& EyeCm, const FVector& Forward)
{
    bTable = true;
    FVector Flat(Forward.X, Forward.Y, 0.0);
    if (!Flat.Normalize()) Flat = FVector::ForwardVector;
    // North away from the pilot: -y of the mesh points along the view.
    SetActorLocationAndRotation(EyeCm + Flat * TableAheadCm - FVector(0.0, 0.0, TableBelowCm), FRotator(0.0, Flat.Rotation().Yaw + 90.0, 0.0));
    SetActorScale3D(FVector(TableScale));
    for (int32 I = 0; I < Labels.Num(); ++I)
    {
        Labels[I]->SetVisibility(FWindSimSiteOption::PlaceHead(Sites, I) == I);
        const FVector Top = GetPinTopCm(I) + FVector(0.0, 0.0, 1.2);
        Labels[I]->SetWorldLocationAndRotation(Top, (EyeCm - Top).Rotation());
    }
    Advance(0.0f);
}

double AWindSimRegionMap::GetTablePinBelowDeg(const FVector& PlaceCm)
{
    constexpr double NameCm = 150.0 + 1.2 / TableScale; // Height of the letters, and their gap to the pin
    const double Up = (PlaceCm.Z + 14.0 * 2.0 + 0.62 * (PinHeightCm + PinHeadCm) + NameCm) * TableScale - TableBelowCm;
    return -FMath::RadiansToDegrees(FMath::Atan2(Up, TableAheadCm - PlaceCm.Y * TableScale));
}

void AWindSimRegionMap::FrameCm(const TArray<FVector>& PlacesCm, double PitchDeg, double TanX, double TanY,
                                const FBox2D& Free, FVector& OutFocusCm, double& OutDistanceCm, double NearestCm)
{
    const FRotator Look(-PitchDeg, -90.0, 0.0);
    const FVector Forward = Look.Vector();
    const FVector Right = FRotationMatrix(Look).GetUnitAxis(EAxis::Y);
    const FVector Up = FRotationMatrix(Look).GetUnitAxis(EAxis::Z);
    OutFocusCm = FBox(PlacesCm).GetCenter();
    OutDistanceCm = 9000.0;
    for (int32 Pass = 0; Pass < 24; ++Pass)
    {
        const FVector Eye = OutFocusCm - Forward * OutDistanceCm;
        FBox2D Seen(ForceInit);
        for (const FVector& Place : PlacesCm)
        {
            const FVector To = Place - Eye;
            const double Depth = FMath::Max(100.0, FVector::DotProduct(To, Forward));
            Seen += FVector2D(FVector::DotProduct(To, Right) / (Depth * TanX), FVector::DotProduct(To, Up) / (Depth * TanY));
        }
        // Slide over the ground, then move back or closer.
        const FVector2D Miss = Seen.GetCenter() - Free.GetCenter();
        OutFocusCm += Right * (Miss.X * TanX * OutDistanceCm);
        OutFocusCm.Y -= Miss.Y * TanY * OutDistanceCm / FMath::Sin(FMath::DegreesToRadians(PitchDeg));
        const double Fill = FMath::Max(Seen.GetSize().X / Free.GetSize().X, Seen.GetSize().Y / Free.GetSize().Y);
        OutDistanceCm = FMath::Clamp(OutDistanceCm * FMath::Clamp(Fill, 0.5, 2.0), NearestCm, 26000.0);
    }
}

void AWindSimRegionMap::Advance(float DeltaSeconds)
{
    AgeS += DeltaSeconds;
    const int32 Head = FWindSimSiteOption::PlaceHead(Sites, SelectedSite);
    if (Pins.IsValidIndex(Head) && Sites.IsValidIndex(Head) && !Sites[Head].Launches.IsEmpty())
    {
        const FVector Base = PlaceOnMapCm(Sites[Head], Sites[Head].Launches[0]);
        Pins[Head]->SetRelativeLocation(Base + FVector(0.0, 0.0, bTable || bWholeMap ? 14.0 * (1.0 + FMath::Sin(2.4 * AgeS)) : 0.0));
        // The pin of the site gives way to the marks of its launches.
        Pins[Head]->SetVisibility(bTable || bWholeMap);
    }
    if (bTable || Camera == nullptr)
    {
        return;
    }
    // Far enough to see every site, or near enough to tell the launches of one site apart.
    TArray<FVector> Places;
    if (bWholeMap)
    {
        for (const FWindSimSiteOption& Site : Sites)
        {
            if (!Site.Launches.IsEmpty()) Places.Add(PlaceOnMapCm(Site, Site.Launches[0]));
        }
    }
    else if (Sites.IsValidIndex(SelectedSite))
    {
        for (const FWindSimPlace& Launch : Sites[SelectedSite].Launches) Places.Add(PlaceOnMapCm(Sites[SelectedSite], Launch));
    }
    FVector Target = FVector::ZeroVector;
    double WantedCm = 1100.0;
    const double WantedPitch = bWholeMap ? 62.0 : 40.0;
    if (!Places.IsEmpty())
    {
        FVector2D View(1920.0, 1080.0);
        if (GEngine != nullptr && GEngine->GameViewport != nullptr) GEngine->GameViewport->GetViewportSize(View);
        const double Aspect = View.Y > 1.0 ? FMath::Clamp(View.X / View.Y, 1.2, 4.0) : 16.0 / 9.0;
        const double TanX = FMath::Tan(FMath::DegreesToRadians(0.5 * Camera->GetCameraComponent()->FieldOfView));
        FrameCm(Places, WantedPitch, TanX, TanX / Aspect, WindSimPages::GetFreeMap(1080.0 * Aspect), Target, WantedCm, bWholeMap ? 3500.0 : 1300.0);
    }
    const double Ease = 1.0 - FMath::Exp(-DeltaSeconds / 1.1);
    const double Away = FVector::Dist2D(Target, FocusCm);
    FocusCm += (Target - FocusCm) * Ease;
    // Climb on the way to a far site, then come down again.
    DistanceCm += (WantedCm + (bWholeMap ? 0.0 : 0.9) * Away - DistanceCm) * Ease;
    PitchDeg += (WantedPitch + (bWholeMap ? 0.0 : FMath::Min(24.0, Away * 0.008)) - PitchDeg) * Ease;
    const FRotator Look(-PitchDeg, -90.0 + (bWholeMap ? 0.0 : 4.0) * FMath::Sin(0.11 * AgeS), 0.0);
    const FVector Focus = GetActorTransform().TransformPosition(FocusCm);
    Camera->SetActorLocationAndRotation(Focus - Look.Vector() * DistanceCm, Look);
}

void AWindSimRegionMap::EndPlay(const EEndPlayReason::Type Reason)
{
    if (IsValid(Camera)) Camera->Destroy();
    Camera = nullptr;
    Super::EndPlay(Reason);
}
