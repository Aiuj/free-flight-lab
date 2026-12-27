#include "WindSimVegetationActor.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "WindSimCoord.h"
#include "WindSimSite.h"
#include "WindSimUE.h"

namespace
{
    void ConfigureHismComponent(UHierarchicalInstancedStaticMeshComponent* Hism,
                                int32 StartCullCm, int32 EndCullCm, bool bCastShadow)
    {
        if (Hism == nullptr)
        {
            return;
        }
        Hism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Hism->SetGenerateOverlapEvents(false);
        Hism->SetCanEverAffectNavigation(false);
        Hism->SetCastShadow(bCastShadow);
        Hism->SetCullDistances(StartCullCm, EndCullCm);
        Hism->bDisableCollision = true;
    }

    UStaticMesh* LoadMeshOrFallback(const TCHAR* PrimaryPath, const TCHAR* FallbackPath)
    {
        if (UStaticMesh* Primary = LoadObject<UStaticMesh>(nullptr, PrimaryPath))
        {
            return Primary;
        }
        return LoadObject<UStaticMesh>(nullptr, FallbackPath);
    }
}

AWindSimVegetationActor::AWindSimVegetationActor()
{
    PrimaryActorTick.bCanEverTick = false;

    RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("VegetationRoot"));
    SetRootComponent(RootScene);

    PineForestHism = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("PineForestHISM"));
    PineForestHism->SetupAttachment(RootScene);
    ConfigureHismComponent(PineForestHism, 110000, 170000, true);

    ScatteredOakHism = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("ScatteredOakHISM"));
    ScatteredOakHism->SetupAttachment(RootScene);
    ConfigureHismComponent(ScatteredOakHism, 100000, 150000, true);

    GarrigueShrubHism = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("GarrigueShrubHISM"));
    GarrigueShrubHism->SetupAttachment(RootScene);
    ConfigureHismComponent(GarrigueShrubHism, 45000, 70000, false);

    LimestoneRockHism = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("LimestoneRockHISM"));
    LimestoneRockHism->SetupAttachment(RootScene);
    ConfigureHismComponent(LimestoneRockHism, 200000, 320000, false);

    LandmarksMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("LaunchLandingLandmarks"));
    LandmarksMesh->SetupAttachment(RootScene);
    LandmarksMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LandmarksMesh->SetCastShadow(true);
    LandmarksMesh->bUseAsyncCooking = false;
}

void AWindSimVegetationActor::BeginPlay()
{
    Super::BeginPlay();

    ConfigureHismMeshesAndMaterials();

    // If not already pre-populated in editor, load dynamically from disk.
    if (TotalInstances == 0)
    {
        PopulateDefaultSite();
    }

    // Always rebuilt: an older map may hold the former fixed windsocks.
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    BuildLaunchAndLandingMarkers(Site.bFar ? Site.LaunchElevationM : 251.0f, Site.bFar ? Site.LandingElevationM : 109.0f);
}

void AWindSimVegetationActor::ConfigureHismMeshesAndMaterials()
{
    UMaterialInterface* VertexColorMat = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor"));
    // Plant colours come from the site's own aerial photo.
    const auto PhotoPlant = [this](const TCHAR* Name)
    {
        return FString::Printf(TEXT("%s/Foliage/%s.%s"), *SiteAssetDir, Name, Name);
    };

    auto ConfigureLayer = [VertexColorMat](UHierarchicalInstancedStaticMeshComponent* Layer,
                                           const TCHAR* PhotoAssetPath,
                                           const TCHAR* TintedAssetPath,
                                           const TCHAR* ProceduralPath,
                                           const TCHAR* BasicFallbackPath)
    {
        if (Layer == nullptr)
        {
            return;
        }
        // Automatically use photorealistic Fab/Megascans meshes when installed under /Game/Assets/Foliage/
        // and un-hide the layer with its own PBR materials. Otherwise keep placeholder blobs hidden so the
        // 16K IGN aerial ortho remains clean.
        const FString PhotoPkgName = FPackageName::ObjectPathToPackageName(FString(PhotoAssetPath));
        if (FPackageName::DoesPackageExist(PhotoPkgName))
        {
            if (UStaticMesh* PhotoMesh = LoadObject<UStaticMesh>(nullptr, PhotoAssetPath))
            {
                Layer->SetStaticMesh(PhotoMesh);
                Layer->SetVisibility(true);
                Layer->SetHiddenInGame(false);
                return;
            }
        }

        // Leaf-card plants tinted by the aerial photo add relief without hiding the photographic
        // canopy. -WindSimFlatPhoto restores the bare photo for comparison.
        const FString TintedPath(TintedAssetPath);
        if (!TintedPath.IsEmpty() && !FParse::Param(FCommandLine::Get(), TEXT("WindSimFlatPhoto")) &&
            FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(TintedPath)))
        {
            if (UStaticMesh* Tinted = LoadObject<UStaticMesh>(nullptr, *TintedPath))
            {
                Layer->SetStaticMesh(Tinted);
                Layer->EmptyOverrideMaterials();
                Layer->SetVisibility(true);
                Layer->SetHiddenInGame(false);
                return;
            }
        }

        Layer->SetVisibility(false);
        Layer->SetHiddenInGame(true);
        if (Layer->GetStaticMesh() == nullptr)
        {
            if (UStaticMesh* FallbackMesh = LoadMeshOrFallback(ProceduralPath, BasicFallbackPath))
            {
                Layer->SetStaticMesh(FallbackMesh);
                if (VertexColorMat != nullptr)
                {
                    Layer->SetMaterial(0, VertexColorMat);
                }
            }
        }
    };

    ConfigureLayer(PineForestHism,
                   TEXT("/Game/Assets/Foliage/SM_Pine.SM_Pine"),
                   *PhotoPlant(TEXT("SM_PhotoPine")),
                   TEXT("/Game/Generated/Romaniere/Foliage/SM_ProvencePine.SM_ProvencePine"),
                   TEXT("/Engine/BasicShapes/Cone.Cone"));

    ConfigureLayer(ScatteredOakHism,
                   TEXT("/Game/Assets/Foliage/SM_Oak.SM_Oak"),
                   *PhotoPlant(TEXT("SM_PhotoOak")),
                   TEXT("/Game/Generated/Romaniere/Foliage/SM_ProvenceOak.SM_ProvenceOak"),
                   TEXT("/Engine/BasicShapes/Sphere.Sphere"));

    ConfigureLayer(GarrigueShrubHism,
                   TEXT("/Game/Assets/Foliage/SM_Garrigue.SM_Garrigue"),
                   *PhotoPlant(TEXT("SM_PhotoShrub")),
                   TEXT("/Game/Generated/Romaniere/Foliage/SM_GarrigueShrub.SM_GarrigueShrub"),
                   TEXT("/Engine/BasicShapes/Sphere.Sphere"));

    ConfigureLayer(LimestoneRockHism,
                   TEXT("/Game/Assets/Foliage/SM_Rock.SM_Rock"),
                   TEXT(""),
                   TEXT("/Game/Generated/Romaniere/Foliage/SM_LimestoneRock.SM_LimestoneRock"),
                   TEXT("/Engine/BasicShapes/Cube.Cube"));

    if (LandmarksMesh != nullptr && VertexColorMat != nullptr)
    {
        LandmarksMesh->SetMaterial(0, VertexColorMat);
    }
}

void AWindSimVegetationActor::ConfigureSite(const FString& InAssetDir, const FString& InSiteId,
                                            double InLandingEastM, double InLandingNorthM)
{
    SiteAssetDir = InAssetDir;
    SiteId = InSiteId;
    LandingEastM = InLandingEastM;
    LandingNorthM = InLandingNorthM;
}

int32 AWindSimVegetationActor::PopulateDefaultSite()
{
    const FString DefaultCsv = FPaths::Combine(
        WindSimCoord::GetRepoRootDir(),
        TEXT("sites"), *SiteId, TEXT("landcover"), TEXT("vegetation_instances.csv"));
    return PopulateFromCsv(DefaultCsv);
}

int32 AWindSimVegetationActor::PopulateFromCsv(const FString& CsvPath)
{
    ConfigureHismMeshesAndMaterials();

    if (PineForestHism != nullptr) PineForestHism->ClearInstances();
    if (ScatteredOakHism != nullptr) ScatteredOakHism->ClearInstances();
    if (GarrigueShrubHism != nullptr) GarrigueShrubHism->ClearInstances();
    if (LimestoneRockHism != nullptr) LimestoneRockHism->ClearInstances();
    TotalInstances = 0;
    RejectedClearZoneInstances = 0;

    if (!FPaths::FileExists(CsvPath))
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("WindSimVegetation: CSV not found at %s"), *CsvPath);
        return 0;
    }

    TArray<FString> Lines;
    if (!FFileHelper::LoadFileToStringArray(Lines, *CsvPath))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("WindSimVegetation: Failed to read %s"), *CsvPath);
        return 0;
    }

    TArray<FTransform> PineTransforms;
    TArray<FTransform> OakTransforms;
    TArray<FTransform> ShrubTransforms;
    TArray<FTransform> RockTransforms;

    const int32 EstCount = FMath::Max(0, Lines.Num() - 1);
    PineTransforms.Reserve(EstCount / 2);
    OakTransforms.Reserve(EstCount / 4);
    ShrubTransforms.Reserve(EstCount / 2);
    RockTransforms.Reserve(EstCount / 10);

    for (const FString& RawLine : Lines)
    {
        const FString Line = RawLine.TrimStartAndEnd();
        if (Line.IsEmpty() || Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("east_m")))
        {
            continue;
        }

        TArray<FString> Cols;
        Line.ParseIntoArray(Cols, TEXT(","), true);
        if (Cols.Num() < 7)
        {
            continue;
        }

        const double EastM = FCString::Atod(*Cols[0]);
        const double NorthM = FCString::Atod(*Cols[1]);
        const double UpM = FCString::Atod(*Cols[2]);
        const int32 ClassId = FCString::Atoi(*Cols[3]);
        const float HeightM = FMath::Clamp(static_cast<float>(FCString::Atod(*Cols[4])), 0.3f, 60.0f);
        const float CrownRadiusM = FMath::Clamp(static_cast<float>(FCString::Atod(*Cols[5])), 0.25f, 15.0f);
        const float YawDeg = static_cast<float>(FCString::Atod(*Cols[6]));

        // Enforce Launch 1875 (30 m) and Landing 1876 (60 m) clearance zones defensively
        const double DistLaunchSq = FMath::Square(EastM - LaunchEastM) + FMath::Square(NorthM - LaunchNorthM);
        const double DistLandSq = FMath::Square(EastM - LandingEastM) + FMath::Square(NorthM - LandingNorthM);
        if (DistLaunchSq < LaunchClearRadiusM * LaunchClearRadiusM ||
            DistLandSq < LandingClearRadiusM * LandingClearRadiusM)
        {
            ++RejectedClearZoneInstances;
            continue;
        }

        // Our procedural foliage static meshes are authored in unit metres:
        // base at Z=0, height = 100 cm (1 m), crown radius = 50 cm (diameter 100 cm = 1 m).
        // Sink base by 20 cm into sloped ground so trunks never float on steep hillsides.
        const FVector LocationUe = WindSimCoord::EnuMetersToUeCm(EastM, NorthM, UpM - 0.20);
        const FRotator RotationUe(0.0f, YawDeg, 0.0f);
        const FVector ScaleUe(CrownRadiusM * 2.0f, CrownRadiusM * 2.0f, HeightM);
        const FTransform InstanceXf(RotationUe, LocationUe, ScaleUe);
        if (bRocksOnly && ClassId != 6)
        {
            continue;
        }

        switch (ClassId)
        {
            case 3: // garrigue_scrub
                ShrubTransforms.Add(InstanceXf);
                break;
            case 4: // scattered_trees
                OakTransforms.Add(InstanceXf);
                break;
            case 5: // dense_forest
                PineTransforms.Add(InstanceXf);
                break;
            case 6: // rock_outcrop
                RockTransforms.Add(InstanceXf);
                break;
            default:
                break;
        }
    }

    if (PineForestHism != nullptr && PineTransforms.Num() > 0)
    {
        PineForestHism->AddInstances(PineTransforms, false);
    }
    if (ScatteredOakHism != nullptr && OakTransforms.Num() > 0)
    {
        ScatteredOakHism->AddInstances(OakTransforms, false);
    }
    if (GarrigueShrubHism != nullptr && ShrubTransforms.Num() > 0)
    {
        GarrigueShrubHism->AddInstances(ShrubTransforms, false);
    }
    if (LimestoneRockHism != nullptr && RockTransforms.Num() > 0)
    {
        LimestoneRockHism->AddInstances(RockTransforms, false);
    }

    TotalInstances = PineTransforms.Num() + OakTransforms.Num() + ShrubTransforms.Num() + RockTransforms.Num();

    UE_LOG(LogWindSimUE, Log,
           TEXT("WindSimVegetation: Loaded %d instances (Pine=%d, Oak=%d, Shrub=%d, Rock=%d, ClearZoneRejected=%d) from %s"),
           TotalInstances, PineTransforms.Num(), OakTransforms.Num(), ShrubTransforms.Num(),
           RockTransforms.Num(), RejectedClearZoneInstances, *CsvPath);

    return TotalInstances;
}

void AWindSimVegetationActor::BuildLaunchAndLandingMarkers(float LaunchElevationM, float LandingElevationM)
{
    if (LandmarksMesh == nullptr)
    {
        return;
    }

    TArray<FVector> Vertices;
    TArray<int32> Triangles;
    TArray<FVector> Normals;
    TArray<FVector2D> UVs;
    TArray<FColor> Colors;

    auto AddBox = [&](const FVector& Center, const FVector& HalfExtent, const FColor& Color)
    {
        const int32 Base = Vertices.Num();
        const FVector Corners[8] = {
            Center + FVector(-HalfExtent.X, -HalfExtent.Y, -HalfExtent.Z),
            Center + FVector(+HalfExtent.X, -HalfExtent.Y, -HalfExtent.Z),
            Center + FVector(+HalfExtent.X, +HalfExtent.Y, -HalfExtent.Z),
            Center + FVector(-HalfExtent.X, +HalfExtent.Y, -HalfExtent.Z),
            Center + FVector(-HalfExtent.X, -HalfExtent.Y, +HalfExtent.Z),
            Center + FVector(+HalfExtent.X, -HalfExtent.Y, +HalfExtent.Z),
            Center + FVector(+HalfExtent.X, +HalfExtent.Y, +HalfExtent.Z),
            Center + FVector(-HalfExtent.X, +HalfExtent.Y, +HalfExtent.Z)
        };
        for (int32 i = 0; i < 8; ++i)
        {
            Vertices.Add(Corners[i]);
            Normals.Add(FVector::UpVector);
            UVs.Add(FVector2D::ZeroVector);
            Colors.Add(Color);
        }
        const int32 Faces[12][3] = {
            {0, 2, 1}, {0, 3, 2}, // bottom
            {4, 5, 6}, {4, 6, 7}, // top
            {0, 1, 5}, {0, 5, 4}, // front
            {2, 3, 7}, {2, 7, 6}, // back
            {0, 4, 7}, {0, 7, 3}, // left
            {1, 2, 6}, {1, 6, 5}  // right
        };
        for (int32 f = 0; f < 12; ++f)
        {
            Triangles.Add(Base + Faces[f][0]);
            Triangles.Add(Base + Faces[f][1]);
            Triangles.Add(Base + Faces[f][2]);
        }
    };

    // White T on the landing field. The windsocks follow the wind: see AWindSimWindsockActor.
    TArray<FVector> Centers = {WindSimCoord::EnuMetersToUeCm(LandingEastM, LandingNorthM, LandingElevationM + 0.15)};
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    if (Site.Id == SiteId)
    {
        for (int32 I = 1; I < Site.Landings.Num(); ++I)
        {
            Centers.Add(WindSimCoord::EnuMetersToUeCm(Site.Landings[I].EastM, Site.Landings[I].NorthM, Site.Landings[I].UpM + 0.15));
        }
    }
    for (const FVector& LandingCenter : Centers)
    {
        AddBox(LandingCenter, FVector(120.0f, 500.0f, 10.0f), FColor(245, 245, 245, 255));
        AddBox(LandingCenter + FVector(0.0f, -450.0f, 0.0f), FVector(380.0f, 100.0f, 10.0f), FColor(245, 245, 245, 255));
    }

    TArray<FProcMeshTangent> EmptyTangents;
    LandmarksMesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, Colors, EmptyTangents, false);
}
