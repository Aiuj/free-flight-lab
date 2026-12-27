#include "WindSimForestStreamActor.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "WindSimCoord.h"
#include "WindSimUE.h"

namespace
{
    constexpr int32 HeaderBytes = 4 + 3 * 4 + 3 * 4;
    constexpr int32 RecordBytes = 12;

    template <typename T>
    T ReadAt(const TArray<uint8>& Bytes, int64 Offset)
    {
        T Value;
        FMemory::Memcpy(&Value, Bytes.GetData() + Offset, sizeof(T));
        return Value;
    }
}

bool FWindSimForestFile::Load(const FString& Path)
{
    *this = FWindSimForestFile();
    TArray<uint8> Data;
    if (!FFileHelper::LoadFileToArray(Data, *Path) || Data.Num() < HeaderBytes ||
        FMemory::Memcmp(Data.GetData(), "WSFT", 4) != 0 || ReadAt<uint32>(Data, 4) != 1)
    {
        return false;
    }
    const uint32 InNx = ReadAt<uint32>(Data, 8), InNy = ReadAt<uint32>(Data, 12);
    if (InNx == 0 || InNy == 0 || InNx > 4096 || InNy > 4096)
    {
        return false;
    }
    const int64 Records = HeaderBytes + static_cast<int64>(InNx) * InNy * 8;
    if (Data.Num() < Records)
    {
        return false;
    }
    const int64 Available = (Data.Num() - Records) / RecordBytes;
    for (int64 Cell = 0; Cell < static_cast<int64>(InNx) * InNy; ++Cell)
    {
        const int64 First = ReadAt<uint32>(Data, HeaderBytes + Cell * 8);
        if (First + ReadAt<uint32>(Data, HeaderBytes + Cell * 8 + 4) > Available)
        {
            return false;
        }
    }
    Nx = static_cast<int32>(InNx);
    Ny = static_cast<int32>(InNy);
    XMinM = ReadAt<float>(Data, 16);
    YMinM = ReadAt<float>(Data, 20);
    CellM = ReadAt<float>(Data, 24);
    PlantCount = static_cast<int32>(Available);
    Bytes = MoveTemp(Data);
    return CellM > 0.0;
}

void FWindSimForestFile::ReadCell(int32 Cell, TArray<FPlant>& Out) const
{
    Out.Reset();
    if (Cell < 0 || Cell >= Nx * Ny)
    {
        return;
    }
    const int64 First = ReadAt<uint32>(Bytes, HeaderBytes + static_cast<int64>(Cell) * 8);
    const int32 Count = static_cast<int32>(ReadAt<uint32>(Bytes, HeaderBytes + static_cast<int64>(Cell) * 8 + 4));
    const int64 Records = HeaderBytes + static_cast<int64>(Nx) * Ny * 8;
    const FVector2D Corner = GetCellCenterM(Cell) - FVector2D(CellM * 0.5);
    Out.Reserve(Count);
    for (int32 I = 0; I < Count; ++I)
    {
        const int64 At = Records + (First + I) * RecordBytes;
        FPlant& P = Out.AddDefaulted_GetRef();
        P.EnuM = FVector(Corner.X + ReadAt<uint16>(Bytes, At) / 65535.0 * CellM,
                         Corner.Y + ReadAt<uint16>(Bytes, At + 2) / 65535.0 * CellM, ReadAt<uint16>(Bytes, At + 4) * 0.05);
        P.HeightM = Bytes[At + 6] * 0.25f;
        P.RadiusM = Bytes[At + 7] * 0.05f;
        P.Species = FMath::Min<int32>(Bytes[At + 8], SpeciesCount - 1);
        P.YawDeg = Bytes[At + 9] * (360.0f / 256.0f);
    }
}

AWindSimForestStreamActor::AWindSimForestStreamActor()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("ForestRoot")));
    Tags.Add(TEXT("WindSimSiteScenery"));
}

void AWindSimForestStreamActor::ConfigureSite(const FString& InAssetDir, const FString& InSiteId)
{
    SiteAssetDir = InAssetDir;
    SiteId = InSiteId;
}

void AWindSimForestStreamActor::BeginPlay()
{
    Super::BeginPlay();
    const FString Path = FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"), SiteId, TEXT("landcover"), TEXT("forest.bin"));
    // The generator makes the trees of the region: beech and spruce in the Alps, oak and pine in Provence.
    const bool bAlpine = FPackageName::DoesPackageExist(SiteAssetDir / TEXT("Foliage/SM_PhotoSpruce"));
    const TCHAR* Names[FWindSimForestFile::SpeciesCount] = {
        TEXT("SM_PhotoShrub"), bAlpine ? TEXT("SM_PhotoBroadleaf") : TEXT("SM_PhotoOak"),
        bAlpine ? TEXT("SM_PhotoSpruce") : TEXT("SM_PhotoPine")};
    for (const TCHAR* Name : Names)
    {
        Meshes.Add(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s/Foliage/%s.%s"), *SiteAssetDir, Name, Name)));
    }
    if (!Forest.Load(Path) || Meshes.Contains(nullptr))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("No forest: %s or the plants of %s are missing"), *Path, *SiteAssetDir);
        SetActorTickEnabled(false);
        return;
    }
    UE_LOG(LogWindSimUE, Log, TEXT("Forest of %s: %d plants in %d cells"), *SiteId, Forest.GetPlantCount(), Forest.Nx * Forest.Ny);
}

void AWindSimForestStreamActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const APlayerController* PC = GetWorld() != nullptr ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (PC == nullptr || PC->PlayerCameraManager == nullptr || Forest.Nx == 0)
    {
        return;
    }
    const FVector Camera = PC->PlayerCameraManager->GetCameraLocation();
    const FVector2D Eye(Camera.X / 100.0, -Camera.Y / 100.0);

    TArray<int32> Far;
    for (const auto& Entry : Loaded)
    {
        if (FVector2D::Distance(Forest.GetCellCenterM(Entry.Key), Eye) > DropRadiusM) Far.Add(Entry.Key);
    }
    for (const int32 Cell : Far)
    {
        DropCell(Cell);
    }

    // The nearest missing cell, one a frame.
    const int32 Reach = FMath::CeilToInt32(ShowRadiusM / Forest.CellM);
    const int32 Col = FMath::FloorToInt32((Eye.X - Forest.XMinM) / Forest.CellM);
    const int32 Row = FMath::FloorToInt32((Eye.Y - Forest.YMinM) / Forest.CellM);
    int32 Best = INDEX_NONE;
    double BestM = ShowRadiusM;
    for (int32 R = FMath::Max(0, Row - Reach); R <= FMath::Min(Forest.Ny - 1, Row + Reach); ++R)
    {
        for (int32 C = FMath::Max(0, Col - Reach); C <= FMath::Min(Forest.Nx - 1, Col + Reach); ++C)
        {
            const int32 Cell = R * Forest.Nx + C;
            const double Distance = FVector2D::Distance(Forest.GetCellCenterM(Cell), Eye);
            if (Distance < BestM && !Loaded.Contains(Cell))
            {
                BestM = Distance;
                Best = Cell;
            }
        }
    }
    if (Best != INDEX_NONE)
    {
        ShowCell(Best);
    }
}

void AWindSimForestStreamActor::ShowCell(int32 Cell)
{
    TArray<FWindSimForestFile::FPlant> Plants;
    Forest.ReadCell(Cell, Plants);
    TArray<FTransform> Transforms[FWindSimForestFile::SpeciesCount];
    for (const FWindSimForestFile::FPlant& P : Plants)
    {
        // The meshes are 1 m high and wide. They stand a little in the slope.
        Transforms[P.Species].Emplace(FRotator(0.0f, P.YawDeg, 0.0f),
                                      WindSimCoord::EnuMetersToUeCm(P.EnuM.X, P.EnuM.Y, P.EnuM.Z - 0.3),
                                      FVector(P.RadiusM * 2.0, P.RadiusM * 2.0, P.HeightM));
    }
    TArray<UHierarchicalInstancedStaticMeshComponent*>& Used = Loaded.Add(Cell);
    for (int32 Species = 0; Species < FWindSimForestFile::SpeciesCount; ++Species)
    {
        if (Transforms[Species].IsEmpty())
        {
            continue;
        }
        UHierarchicalInstancedStaticMeshComponent* Hism = nullptr;
        if (!Free[Species].IsEmpty())
        {
            Hism = Free[Species].Pop();
        }
        else
        {
            Hism = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
            Hism->SetStaticMesh(Meshes[Species]);
            Hism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Hism->SetCanEverAffectNavigation(false);
            Hism->SetCastShadow(Species != 0);
            Hism->SetCullDistances(Species == 0 ? 50000 : 170000, Species == 0 ? 80000 : 235000);
            Hism->SetupAttachment(GetRootComponent());
            Hism->RegisterComponent();
            Components.Add(Hism);
        }
        Hism->AddInstances(Transforms[Species], false, true);
        Used.Add(Hism);
    }
}

void AWindSimForestStreamActor::DropCell(int32 Cell)
{
    TArray<UHierarchicalInstancedStaticMeshComponent*> Used;
    Loaded.RemoveAndCopyValue(Cell, Used);
    for (UHierarchicalInstancedStaticMeshComponent* Hism : Used)
    {
        const int32 Species = Meshes.IndexOfByKey(Hism->GetStaticMesh());
        Hism->ClearInstances();
        if (Species != INDEX_NONE) Free[Species].Add(Hism);
    }
}
