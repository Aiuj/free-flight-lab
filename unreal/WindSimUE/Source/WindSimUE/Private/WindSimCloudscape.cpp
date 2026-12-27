#include "WindSimCloudscape.h"

#include "Async/ParallelFor.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TextureResource.h"
#include "WindSimCoord.h"
#include "WindSimSite.h"
#include "WindSimUE.h"

namespace
{
    constexpr double CellM = UWindSimCloudscapeComponent::MapSpanM / UWindSimCloudscapeComponent::MapSize;
    constexpr double HalfSpanM = 0.5 * UWindSimCloudscapeComponent::MapSpanM;
    constexpr double NoGroundM = -1.0e6;
    /** Longest reach of a lobe from the centre of a cloud, in radii. */
    constexpr double LobeReach = 1.3;

    // Texel centres. Rows run south, as Unreal's y.
    double EastOf(int32 X) { return (X + 0.5) * CellM - HalfSpanM; }
    double NorthOf(int32 Y) { return HalfSpanM - (Y + 0.5) * CellM; }
    double GrownRadiusM(const FWindSimCloud& C) { return C.RadiusM * (0.45 + 0.55 * C.Amount); }

    /** Size of a cumulus. The height follows the width, as for real fair-weather cumulus. */
    void Shape(FWindSimCloud& Cloud, FRandomStream& Random, double MinRadiusM, double MaxRadiusM)
    {
        Cloud.Seed = Random.RandRange(1, MAX_int32 - 1);
        Cloud.RadiusM = FMath::Lerp(MinRadiusM, MaxRadiusM, FMath::Square(Random.FRand()));
        Cloud.HeightM = Cloud.RadiusM * Random.FRandRange(0.5f, 1.1f);
    }

    /** One point per cell of a repeating grid. */
    FVector3f CellPoint(int32 X, int32 Y, int32 Z, int32 Cells)
    {
        const auto Wrap = [Cells](int32 V) { return static_cast<uint32>((V % Cells + Cells) % Cells); };
        uint32 H = Wrap(X) * 73856093u ^ Wrap(Y) * 19349663u ^ Wrap(Z) * 83492791u ^ static_cast<uint32>(Cells) * 2654435761u;
        const auto Next = [&H]()
        {
            H ^= H >> 16; H *= 0x7feb352du; H ^= H >> 15; H *= 0x846ca68bu; H ^= H >> 16;
            return static_cast<float>(H & 0xffffffu) / 16777216.0f;
        };
        const float Px = Next(), Py = Next(), Pz = Next();
        return FVector3f(X + Px, Y + Py, Z + Pz);
    }

    /** 1 at the points of the grid and 0 far from them: round heads with sharp valleys, like a cauliflower. */
    float Heads(const FVector3f& At, int32 Cells)
    {
        const FVector3f P = At * Cells;
        const int32 X = FMath::FloorToInt32(P.X), Y = FMath::FloorToInt32(P.Y), Z = FMath::FloorToInt32(P.Z);
        float Best = 4.0f;
        for (int32 K = -1; K <= 1; ++K)
            for (int32 J = -1; J <= 1; ++J)
                for (int32 I = -1; I <= 1; ++I)
                    Best = FMath::Min(Best, FVector3f::DistSquared(P, CellPoint(X + I, Y + J, Z + K, Cells)));
        return FMath::Clamp(1.0f - Best / 0.9f, 0.0f, 1.0f);
    }

    /** Repeating volume with heads of three sizes in red, green and blue. */
    UVolumeTexture* MakeBillows()
    {
        constexpr int32 N = 128;
        TArray<FColor> Voxels;
        Voxels.SetNumUninitialized(N * N * N);
        ParallelFor(N, [&Voxels](int32 Z)
        {
            for (int32 Y = 0; Y < N; ++Y)
                for (int32 X = 0; X < N; ++X)
                {
                    const FVector3f At((X + 0.5f) / N, (Y + 0.5f) / N, (Z + 0.5f) / N);
                    Voxels[(Z * N + Y) * N + X] = FColor(FMath::RoundToInt32(255.0f * Heads(At, 4)), FMath::RoundToInt32(255.0f * Heads(At, 9)),
                                                        FMath::RoundToInt32(255.0f * Heads(At, 20)), 255);
                }
        });
        UVolumeTexture* Out = UVolumeTexture::CreateTransient(N, N, N, PF_B8G8R8A8);
        Out->SRGB = false;
        Out->Filter = TF_Bilinear;
        Out->NeverStream = true;
        FByteBulkData& Bulk = Out->GetPlatformData()->Mips[0].BulkData;
        FMemory::Memcpy(Bulk.Lock(LOCK_READ_WRITE), Voxels.GetData(), Voxels.Num() * sizeof(FColor));
        Bulk.Unlock();
        Out->UpdateResource();
        return Out;
    }
}

bool FWindSimHorizonHeights::Load(const FString& SiteId)
{
    Heights.Reset();
    const FString Dir = FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"), SiteId, TEXT("terrain"));
    FString Text;
    TSharedPtr<FJsonObject> Root;
    if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Dir, TEXT("far_meta.json"))) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
    {
        return false;
    }
    const TSharedPtr<FJsonObject>* H = nullptr;
    TArray<uint8> Raw;
    if (!Root->TryGetObjectField(TEXT("horizon"), H) || !(*H)->TryGetNumberField(TEXT("nx"), Nx) ||
        !(*H)->TryGetNumberField(TEXT("ny"), Ny) || !(*H)->TryGetNumberField(TEXT("cell_m"), CellM) ||
        !(*H)->TryGetNumberField(TEXT("x_min"), WestM) || !(*H)->TryGetNumberField(TEXT("y_max"), NorthM) ||
        !(*H)->TryGetNumberField(TEXT("height_scale_m"), ScaleM) || Nx < 2 || Ny < 2 || CellM <= 0.0 ||
        !FFileHelper::LoadFileToArray(Raw, *FPaths::Combine(Dir, TEXT("horizon.r16"))) ||
        Raw.Num() != static_cast<int64>(Nx) * Ny * 2)
    {
        return false;
    }
    Heights.SetNumUninitialized(Nx * Ny);
    FMemory::Memcpy(Heights.GetData(), Raw.GetData(), Raw.Num());
    return true;
}

bool FWindSimHorizonHeights::Sample(double EastM, double North, double& OutHeightM) const
{
    const int32 C = FMath::RoundToInt32((EastM - WestM) / CellM);
    const int32 R = FMath::RoundToInt32((NorthM - North) / CellM);
    if (Heights.IsEmpty() || C < 0 || R < 0 || C >= Nx || R >= Ny)
    {
        return false;
    }
    OutHeightM = Heights[R * Nx + C] * ScaleM;
    return true;
}

double UWindSimCloudscapeComponent::HighestGroundM(const FWindSimSessionAdapter& Session, const FVector2D& CentreM,
                                                    double RadiusM) const
{
    double Highest = NoGroundM;
    const int32 Steps = FMath::Clamp(FMath::CeilToInt32(RadiusM / 120.0), 2, 12);
    for (int32 Y = -Steps; Y <= Steps; ++Y)
    {
        for (int32 X = -Steps; X <= Steps; ++X)
        {
            if (X * X + Y * Y > Steps * Steps) continue;
            const double E = CentreM.X + X * RadiusM / Steps, N = CentreM.Y + Y * RadiusM / Steps;
            double Ground = 0.0;
            if (Session.QueryTerrainElevationM(E, N, Ground) || Horizon.Sample(E, N, Ground))
            {
                Highest = FMath::Max(Highest, Ground);
            }
        }
    }
    return Highest;
}

void UWindSimCloudscapeComponent::Clear()
{
    Clouds.Reset();
    Drawn.Reset();
    ThermalClouds = 0;
    ApplyToRenderer();
}

void UWindSimCloudscapeComponent::Rebuild(const FWindSimSessionAdapter& Session, EWindSimWeatherCondition Weather,
                                          bool bThermalClouds)
{
    Clear();
    const bool bMany = Weather == EWindSimWeatherCondition::PartlyCloudy;
    if (Weather != EWindSimWeatherCondition::ScatteredCumulus && !bMany)
    {
        return;
    }
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    if (HorizonSite != Site.Id)
    {
        HorizonSite = Site.Id;
        Horizon.Load(Site.Id);
    }

    // The sizes come from a fixed seed, so a day always looks the same.
    FRandomStream Random(731);
    TArray<double> Bases;
    TArray<FVector2D> Sources;
    ThermalClouds = bThermalClouds ? Session.GetThermalCount() : 0;
    for (int32 I = 0; I < ThermalClouds; ++I)
    {
        FWindSimThermalInfo Info;
        Session.QueryThermalInfo(I, Info);
        FWindSimCloud& Cloud = Clouds.AddDefaulted_GetRef();
        Shape(Cloud, Random, Info.bMain ? 520.0 : 380.0, bMany ? 950.0 : 780.0);
        Bases.Add(Info.CloudBaseEnuM.Z);
        Sources.Emplace(Info.CloudBaseEnuM.X, Info.CloudBaseEnuM.Y);
    }
    // All cumulus of a day share about one condensation level. Without thermals it is an estimate.
    LevelM = Site.LaunchElevationM + 1300.0;
    if (!Bases.IsEmpty())
    {
        Bases.Sort();
        LevelM = Bases[Bases.Num() / 2];
    }

    // Fair-weather cumulus out to the skyline, one try per cell of a jittered grid.
    const double GridM = bMany ? 2100.0 : 3000.0;
    const double Reach = HalfSpanM - 2000.0;
    const int32 Half = FMath::FloorToInt32(Reach / GridM);
    for (int32 Y = -Half; Y <= Half; ++Y)
    {
        for (int32 X = -Half; X <= Half; ++X)
        {
            FWindSimCloud Cloud;
            Cloud.CentreM = FVector2D(X + Random.FRandRange(-0.48f, 0.48f), Y + Random.FRandRange(-0.48f, 0.48f)) * GridM;
            Shape(Cloud, Random, 420.0, bMany ? 1500.0 : 1200.0);
            Cloud.BaseM = LevelM + Random.FRandRange(-40.0f, 40.0f);
            Cloud.Amount = Random.FRandRange(0.55f, 1.0f);
            const bool bKeep = Random.FRand() < 0.72f;
            const double Radius = Cloud.CentreM.Size();
            const bool bNear = Sources.IsEmpty() ? Radius < 2.0 * DecorDistanceM
                : Sources.ContainsByPredicate([&](const FVector2D& S) { return FVector2D::Distance(S, Cloud.CentreM) < DecorDistanceM + Cloud.RadiusM; });
            if (!bKeep || bNear || Radius > Reach ||
                HighestGroundM(Session, Cloud.CentreM, LobeReach * Cloud.RadiusM) > Cloud.BaseM - GroundClearanceM)
            {
                continue;
            }
            Clouds.Add(Cloud);
        }
    }

    // One mean wind for the day: a gusting speed times a growing time would make the clouds jump.
    FVector Wind = FVector::ZeroVector;
    Session.QueryWindEnuMs(0.0, 0.0, LevelM, Wind);
    DriftMs = FVector(Wind.X, Wind.Y, 0.8);

    FFloat16Color Empty;
    Empty.R = Empty.B = 0.0f;
    Empty.A = 0.05f;
    Empty.G = static_cast<float>(LevelM);
    DistantMap.Init(Empty, MapSize * MapSize);
    for (int32 I = ThermalClouds; I < Clouds.Num(); ++I)
    {
        Draw(Clouds[I], Footprint(Clouds[I]), DistantMap);
    }
    Map = DistantMap;
    Drawn.SetNum(ThermalClouds);
    for (FWindSimCloud& D : Drawn) D.Amount = 0.0;
    UpdateFromSession(Session, true);
    Upload(FIntRect(0, 0, MapSize, MapSize));
    ApplyToRenderer();
    UE_LOG(LogWindSimUE, Log, TEXT("Cumulus: %d over thermals and %d distant, base about %.0f m"), ThermalClouds,
           Clouds.Num() - ThermalClouds, LevelM);
}

void UWindSimCloudscapeComponent::UpdateFromSession(const FWindSimSessionAdapter& Session, bool bForce)
{
    if (Clouds.IsEmpty())
    {
        return;
    }
    const double Now = Session.GetTelemetry().SimTimeS;
    if (Material != nullptr)
    {
        // The air blows through a cloud that stands on its thermal. Unreal's y runs south.
        Material->SetVectorParameterValue(TEXT("DriftM"), FLinearColor(DriftMs.X * Now, -DriftMs.Y * Now, DriftMs.Z * Now));
    }
    if (!bForce && Now >= UpdatedS && Now - UpdatedS < 1.0)
    {
        return;
    }
    UpdatedS = Now;
    for (int32 I = 0; I < ThermalClouds; ++I)
    {
        FWindSimThermalInfo Info;
        Session.QueryThermalInfo(I, Info);
        FWindSimCloud& Cloud = Clouds[I];
        const FVector2D Centre(Info.CloudBaseEnuM.X, Info.CloudBaseEnuM.Y);
        if (Cloud.BaseM == 0.0 || !Centre.Equals(Cloud.CentreM, 1.0))
        {
            Cloud.CentreM = Centre;
            Cloud.BaseM = FMath::Max(Info.CloudBaseEnuM.Z,
                                     HighestGroundM(Session, Centre, LobeReach * Cloud.RadiusM) + GroundClearanceM);
        }
        Cloud.Amount = Info.Cloud;
        FWindSimCloud& Old = Drawn[I];
        const bool bGone = Cloud.Amount <= 0.0 && Old.Amount > 0.0;
        if (!bGone && FMath::Abs(Cloud.Amount - Old.Amount) < 0.004 &&
            (Cloud.Amount <= 0.0 || (Cloud.CentreM.Equals(Old.CentreM, 1.0) && FMath::Abs(Cloud.BaseM - Old.BaseM) < 1.0)))
        {
            continue;
        }
        FIntRect Rect = Footprint(Cloud);
        if (Old.Amount > 0.0)
        {
            const FIntRect Before = Footprint(Old);
            if (Rect.Intersect(Before) || Rect.Area() == 0) Rect.Union(Before);
            else
            {
                // The cloud moved to another place: clear the old one on its own.
                for (int32 Y = Before.Min.Y; Y < Before.Max.Y; ++Y)
                    for (int32 X = Before.Min.X; X < Before.Max.X; ++X) Map[Y * MapSize + X] = DistantMap[Y * MapSize + X];
                for (int32 J = 0; J < ThermalClouds; ++J)
                    if (J != I) Draw(Clouds[J], Before, Map);
                if (!bForce) Upload(Before);
            }
        }
        Old = Cloud;
        for (int32 Y = Rect.Min.Y; Y < Rect.Max.Y; ++Y)
            for (int32 X = Rect.Min.X; X < Rect.Max.X; ++X) Map[Y * MapSize + X] = DistantMap[Y * MapSize + X];
        for (int32 J = 0; J < ThermalClouds; ++J) Draw(Clouds[J], Rect, Map);
        if (!bForce) Upload(Rect);
    }
}

FIntRect UWindSimCloudscapeComponent::Footprint(const FWindSimCloud& Cloud) const
{
    const double R = LobeReach * GrownRadiusM(Cloud) + 2.0 * CellM;
    FIntRect Rect(FMath::FloorToInt32((Cloud.CentreM.X - R + HalfSpanM) / CellM), FMath::FloorToInt32((HalfSpanM - Cloud.CentreM.Y - R) / CellM),
                  FMath::CeilToInt32((Cloud.CentreM.X + R + HalfSpanM) / CellM), FMath::CeilToInt32((HalfSpanM - Cloud.CentreM.Y + R) / CellM));
    Rect.Clip(FIntRect(0, 0, MapSize, MapSize));
    return Rect;
}

void UWindSimCloudscapeComponent::Draw(const FWindSimCloud& Cloud, const FIntRect& Clip, TArray<FFloat16Color>& Into)
{
    if (Cloud.Amount <= 0.0 || Cloud.RadiusM <= 0.0)
    {
        return;
    }
    const double Radius = GrownRadiusM(Cloud);
    const double Height = Cloud.HeightM * FMath::Pow(Cloud.Amount, 0.8);
    const double Reach = LobeReach * Radius + 2.0 * CellM;

    // A main tower and smaller ones around it, stretched along one axis.
    struct FLobe { FVector2D At; double Radius; double Height; };
    TArray<FLobe, TInlineAllocator<10>> Lobes;
    FRandomStream Random(Cloud.Seed);
    const double Axis = Random.FRandRange(0.0f, UE_PI);
    const FVector2D Long(FMath::Cos(Axis), FMath::Sin(Axis)), Across(-Long.Y, Long.X);
    Lobes.Add({Cloud.CentreM, 0.52 * Radius, Height});
    for (int32 I = 0; I < 9; ++I)
    {
        const double Angle = (I + Random.FRandRange(-0.4f, 0.4f)) * UE_TWO_PI / 9.0;
        const double Out = Random.FRandRange(0.35f, 0.88f);
        const double Size = Random.FRandRange(0.24f, 0.42f) * Radius;
        // The middle is taller than the edge.
        Lobes.Add({Cloud.CentreM + (Long * FMath::Cos(Angle) + Across * (0.68 * FMath::Sin(Angle))) * (Out * Radius), Size,
                   Height * Random.FRandRange(0.5f, 0.85f) * (1.4 - Out)});
    }
    for (int32 Y = Clip.Min.Y; Y < Clip.Max.Y; ++Y)
    {
        const double N = NorthOf(Y);
        if (FMath::Abs(N - Cloud.CentreM.Y) > Reach) continue;
        for (int32 X = Clip.Min.X; X < Clip.Max.X; ++X)
        {
            const FVector2D At(EastOf(X), N);
            if (FVector2D::DistSquared(At, Cloud.CentreM) > Reach * Reach) continue;
            double Top = 0.0, Flat = 1.0;
            for (const FLobe& L : Lobes)
            {
                const double Inside = 1.0 - FVector2D::DistSquared(At, L.At) / (L.Radius * L.Radius);
                const double LobeTop = Inside > 0.0 ? L.Height * FMath::Sqrt(Inside) : 0.0;
                if (LobeTop > Top)
                {
                    Top = LobeTop;
                    // Turns a height below the surface into a distance from it.
                    const double Slope = L.Height * FMath::Sqrt(1.0 - Inside) / (L.Radius * FMath::Sqrt(Inside));
                    Flat = 1.0 / FMath::Sqrt(1.0 + Slope * Slope);
                }
            }
            FFloat16Color& Texel = Into[Y * MapSize + X];
            const float Before = Texel.R.GetFloat();
            if (Top > Before || Before <= 0.0f)
            {
                // The base reaches past the edge, or it would bend where the map is interpolated.
                Texel.R = static_cast<float>(Top);
                Texel.G = static_cast<float>(Cloud.BaseM);
                Texel.B = static_cast<float>(Cloud.Amount);
                Texel.A = static_cast<float>(FMath::Max(Flat, 0.05));
            }
        }
    }
}

double UWindSimCloudscapeComponent::GetDrawnHeightM(double EastM, double NorthM) const
{
    const int32 X = FMath::FloorToInt32((EastM + HalfSpanM) / CellM), Y = FMath::FloorToInt32((HalfSpanM - NorthM) / CellM);
    return Clouds.IsEmpty() || X < 0 || Y < 0 || X >= MapSize || Y >= MapSize ? 0.0 : Map[Y * MapSize + X].R.GetFloat();
}

void UWindSimCloudscapeComponent::Upload(const FIntRect& Rect)
{
    if (!FApp::CanEverRender() || Rect.Area() <= 0)
    {
        return;
    }
    if (MapTexture == nullptr)
    {
        MapTexture = UTexture2D::CreateTransient(MapSize, MapSize, PF_FloatRGBA);
        MapTexture->SRGB = false;
        MapTexture->Filter = TF_Bilinear;
        MapTexture->AddressX = MapTexture->AddressY = TA_Clamp;
        MapTexture->NeverStream = true;
        MapTexture->UpdateResource();
    }
    const int32 Width = Rect.Width(), Rows = Rect.Height();
    auto* Data = new TArray<FFloat16Color>();
    Data->SetNumUninitialized(Width * Rows);
    for (int32 Y = 0; Y < Rows; ++Y)
    {
        FMemory::Memcpy(Data->GetData() + Y * Width, Map.GetData() + (Rect.Min.Y + Y) * MapSize + Rect.Min.X, Width * sizeof(FFloat16Color));
    }
    auto* Region = new FUpdateTextureRegion2D(Rect.Min.X, Rect.Min.Y, 0, 0, Width, Rows);
    MapTexture->UpdateTextureRegions(0, 1, Region, Width * sizeof(FFloat16Color), sizeof(FFloat16Color),
        reinterpret_cast<uint8*>(Data->GetData()), [Data](uint8*, const FUpdateTextureRegion2D* Used)
        {
            delete Data;
            delete Used;
        });
}

void UWindSimCloudscapeComponent::SetShown(bool bInShown)
{
    bShown = bInShown;
    if (Renderer != nullptr) Renderer->SetVisibility(bShown && !Clouds.IsEmpty() && Material != nullptr);
}

void UWindSimCloudscapeComponent::ApplyToRenderer()
{
    if (Renderer == nullptr)
    {
        return;
    }
    if (Material == nullptr && MapTexture != nullptr)
    {
        if (auto* Parent = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Generated/Equipment/M_CumulusVolume.M_CumulusVolume")))
        {
            Material = UMaterialInstanceDynamic::Create(Parent, this);
            Material->SetTextureParameterValue(TEXT("CloudMap"), MapTexture);
            Billows = MakeBillows();
            Material->SetTextureParameterValue(TEXT("Billows"), Billows);
            Renderer->SetMaterial(Material);
        }
        else
        {
            UE_LOG(LogWindSimUE, Warning, TEXT("No cloud material. Run ./scripts/unreal.ps1 generate-clouds"));
        }
    }
    if (!Clouds.IsEmpty())
    {
        double Low = TNumericLimits<double>::Max(), High = 0.0;
        for (const FWindSimCloud& C : Clouds)
        {
            Low = FMath::Min(Low, C.BaseM);
            High = FMath::Max(High, C.BaseM + C.HeightM);
        }
        // The layer follows the curved Earth and the terrain does not: 80 m at the edge of the map.
        // Thermals that move to other ground may lift their base a little later.
        Renderer->SetLayerBottomAltitude(static_cast<float>((Low - 60.0) / 1000.0));
        Renderer->SetLayerHeight(static_cast<float>((High - Low + 350.0) / 1000.0));
    }
    SetShown(bShown);
}
