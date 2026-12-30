#include "WindSimSite.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimCoord.h"
#include "WindSimSiteStore.h"
#include "WindSimUE.h"

namespace
{
    FWindSimSiteOption GActiveSite;
    int32 GActiveLaunch = 0;
    FString GActiveMap;
    // Half side of the square with full detail around the origin of a site (tools.site_pipeline).
    constexpr double DetailedHalfM = 2600.0;

    TArray<FWindSimPlace> ReadPlaces(const FJsonObject& Root, const TCHAR* Key)
    {
        TArray<FWindSimPlace> Out;
        const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
        if (Root.TryGetArrayField(Key, List) && List != nullptr)
        {
            for (const TSharedPtr<FJsonValue>& V : *List)
            {
                const TSharedPtr<FJsonObject>* O = nullptr;
                if (!V.IsValid() || !V->TryGetObject(O) || O == nullptr) continue;
                FWindSimPlace P;
                if (!(*O)->TryGetStringField(TEXT("name"), P.Name) || !(*O)->TryGetNumberField(TEXT("east_m"), P.EastM) ||
                    !(*O)->TryGetNumberField(TEXT("north_m"), P.NorthM) || !(*O)->TryGetNumberField(TEXT("up_m"), P.UpM))
                {
                    continue;
                }
                (*O)->TryGetNumberField(TEXT("heading_deg"), P.HeadingDeg);
                P.WindFromDeg = P.HeadingDeg;
                (*O)->TryGetNumberField(TEXT("wind_from_deg"), P.WindFromDeg);
                Out.Add(P);
            }
        }
        return Out;
    }
}

bool FWindSimSiteOption::SamePlace(const FWindSimSiteOption& Other) const
{
    return Id == Other.Id || (!PlaceId.IsEmpty() && PlaceId == Other.PlaceId);
}

int32 FWindSimSiteOption::PlaceHead(const TArray<FWindSimSiteOption>& Sites, int32 Index)
{
    if (!Sites.IsValidIndex(Index)) return Index;
    int32 Head = INDEX_NONE;
    for (int32 I = 0; I < Sites.Num(); ++I)
    {
        if (!Sites[I].SamePlace(Sites[Index])) continue;
        if (Sites[I].bPlaceMain) return I;
        if (Head == INDEX_NONE) Head = I;
    }
    return Head;
}

int32 FWindSimSiteOption::LevelFor(const TArray<FWindSimSiteOption>& Sites, int32 Current, int32 LaunchIndex)
{
    if (!Sites.IsValidIndex(Current) || !Sites[Current].Launches.IsValidIndex(LaunchIndex)) return Current;
    const FString& Name = Sites[Current].Launches[LaunchIndex].Name;
    const auto Detailed = [&](const FWindSimSiteOption& S)
    {
        const FWindSimPlace* Launch = S.Launches.FindByPredicate([&](const FWindSimPlace& P) { return P.Name == Name; });
        return Launch != nullptr && FMath::Abs(Launch->EastM) < DetailedHalfM && FMath::Abs(Launch->NorthM) < DetailedHalfM;
    };
    if (Detailed(Sites[Current])) return Current;
    for (int32 I = 0; I < Sites.Num(); ++I)
    {
        if (Sites[I].SamePlace(Sites[Current]) && Detailed(Sites[I])) return I;
    }
    return Current;
}

TArray<int32> FWindSimSiteOption::LaunchOrder() const
{
    TArray<int32> Order;
    for (int32 I = 0; I < Launches.Num(); ++I) Order.Add(I);
    if (!PlaceId.IsEmpty())
    {
        Order.Sort([this](int32 A, int32 B) { return Launches[A].NorthM > Launches[B].NorthM; });
    }
    return Order;
}

float FWindSimSiteOption::GetFaceWindDeg() const
{
    return Id == GActiveSite.Id && GActiveLaunch != 0 ? ActiveLaunch().WindFromDeg : FaceWindDeg;
}

int32 FWindSimSiteOption::FindNearestLanding(double EastM, double NorthM) const
{
    int32 Best = 0;
    for (int32 I = 1; I < Landings.Num(); ++I)
    {
        const auto DistSq = [&](const FWindSimPlace& P) { return FMath::Square(P.EastM - EastM) + FMath::Square(P.NorthM - NorthM); };
        if (DistSq(Landings[I]) < DistSq(Landings[Best])) Best = I;
    }
    return Best;
}

double FWindSimSiteOption::LandingDistanceM() const
{
    return Launches.IsEmpty() || Landings.IsEmpty() ? 0.0
        : FMath::Sqrt(FMath::Square(Launches[0].EastM - Landings[0].EastM) + FMath::Square(Launches[0].NorthM - Landings[0].NorthM));
}

bool FWindSimSiteOption::LoadFromFarMeta(const FString& JsonPath, FWindSimSiteOption& Out)
{
    FString Text;
    TSharedPtr<FJsonObject> Root;
    if (!FFileHelper::LoadFileToString(Text, *JsonPath) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
    {
        return false;
    }
    if (LoadFromJson(*Root, Out)) return true;
    UE_LOG(LogWindSimUE, Warning, TEXT("Site file %s is incomplete"), *JsonPath);
    return false;
}

bool FWindSimSiteOption::LoadFromJson(const FJsonObject& Root, FWindSimSiteOption& Out)
{
    FWindSimSiteOption S;
    const TSharedPtr<FJsonObject>* Bounds = nullptr;
    double X0 = 0, X1 = 0, Y0 = 0, Y1 = 0;
    if (!Root.TryGetStringField(TEXT("site_id"), S.Id) || !Root.TryGetStringField(TEXT("name"), S.DisplayName) ||
        !Root.TryGetStringField(TEXT("region"), S.RegionLabel) ||
        !Root.TryGetNumberField(TEXT("lat_deg"), S.LatitudeDeg) || !Root.TryGetNumberField(TEXT("lon_deg"), S.LongitudeDeg) ||
        !Root.TryGetObjectField(TEXT("bounds_enu_m"), Bounds) || Bounds == nullptr ||
        !(*Bounds)->TryGetNumberField(TEXT("x_min"), X0) || !(*Bounds)->TryGetNumberField(TEXT("x_max"), X1) ||
        !(*Bounds)->TryGetNumberField(TEXT("y_min"), Y0) || !(*Bounds)->TryGetNumberField(TEXT("y_max"), Y1))
    {
        return false;
    }
    S.Launches = ReadPlaces(Root, TEXT("launches"));
    S.Landings = ReadPlaces(Root, TEXT("landings"));
    if (S.Launches.IsEmpty() || S.Landings.IsEmpty())
    {
        return false;
    }
    S.LaunchElevationM = static_cast<float>(S.Launches[0].UpM);
    S.LandingElevationM = static_cast<float>(S.Landings[0].UpM);
    S.FaceWindDeg = S.Launches[0].WindFromDeg;
    S.ShortName = S.DisplayName.ToUpper();
    S.MapPath = TEXT("/Game/Maps/Site_") + S.Id;
    S.ScenarioPrefix = S.Id;
    S.WsgridFile.Reset();
    static const TCHAR* Names[] = {TEXT("Nord"), TEXT("Nord-Est"), TEXT("Est"), TEXT("Sud-Est"),
                                   TEXT("Sud"), TEXT("Sud-Ouest"), TEXT("Ouest"), TEXT("Nord-Ouest")};
    S.OrientationLabel = FString::Printf(TEXT("%s (%.0f-%.0f deg)"), Names[FMath::RoundToInt(S.FaceWindDeg / 45.0f) % 8],
                                         S.FaceWindDeg - 30.0f, S.FaceWindDeg + 30.0f);
    S.MapBoundsM = FBox2D(FVector2D(X0, Y0), FVector2D(X1, Y1));
    S.MapGridSize = FMath::Clamp(FMath::RoundToInt((X1 - X0) / 10.0), 640, 2560);
    S.bFar = true;
    const TSharedPtr<FJsonObject>* Place = nullptr;
    if (Root.TryGetObjectField(TEXT("place"), Place) && Place != nullptr)
    {
        (*Place)->TryGetStringField(TEXT("id"), S.PlaceId);
        (*Place)->TryGetStringField(TEXT("name"), S.PlaceName);
        (*Place)->TryGetBoolField(TEXT("main"), S.bPlaceMain);
    }
    const TSharedPtr<FJsonObject>* Lake = nullptr;
    if (Root.TryGetObjectField(TEXT("lake"), Lake) && Lake != nullptr)
    {
        (*Lake)->TryGetNumberField(TEXT("level_m"), S.LakeLevelM);
        (*Lake)->TryGetStringField(TEXT("name"), S.LakeName);
    }
    Out = MoveTemp(S);
    return true;
}

FString FWindSimSiteOption::ReadCompat(const FString& JsonPath)
{
    FString Text, Key;
    TSharedPtr<FJsonObject> Root;
    if (FFileHelper::LoadFileToString(Text, *JsonPath) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid())
    {
        Root->TryGetStringField(TEXT("compat"), Key);
    }
    return Key;
}

bool FWindSimSiteOption::PackFits(const FString& RootDir, const FString& SiteId)
{
    const FString Pack = FPaths::Combine(RootDir, TEXT("sites"), SiteId, TEXT("pack.json"));
    if (!FPaths::FileExists(Pack)) return true;
    const FString Key = ReadCompat(Pack);
    return !Key.IsEmpty() && Key == ReadCompat(FPaths::Combine(RootDir, TEXT("package.json")));
}

TArray<FWindSimSiteOption> FWindSimSiteOption::FindAll()
{
    TArray<FWindSimSiteOption> Out = {MakeRomaniereDefault()};
    const FString Sites = FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"));
    TArray<FString> Folders;
    IFileManager::Get().FindFiles(Folders, *FPaths::Combine(Sites, TEXT("*")), false, true);
    Folders.Sort();
    for (const FString& Folder : Folders)
    {
        const FString Meta = FPaths::Combine(Sites, Folder, TEXT("terrain"), TEXT("far_meta.json"));
        FWindSimSiteOption Site;
        if (!PackFits(WindSimCoord::GetRepoRootDir(), Folder))
        {
            UE_LOG(LogWindSimUE, Warning, TEXT("Site %s is left out: its pack is for another version of the game"), *Folder);
            continue;
        }
        if (Folder != Out[0].Id && FPaths::FileExists(Meta) && LoadFromFarMeta(Meta, Site) &&
            FPackageName::DoesPackageExist(Site.MapPath))
        {
            Out.Add(MoveTemp(Site));
        }
    }
    for (const FWindSimSitePack& Pack : FWindSimSiteStore::Get().GetCatalog())
    {
        if (!Out.ContainsByPredicate([&](const FWindSimSiteOption& S) { return S.Id == Pack.Site.Id; })) Out.Add(Pack.Site);
    }
    return Out;
}

const FWindSimSiteOption& FWindSimSiteOption::Active()
{
    return GActiveSite;
}

void FWindSimSiteOption::SetActive(const FWindSimSiteOption& Site)
{
    GActiveSite = Site;
    GActiveLaunch = 0;
    GActiveMap.Reset();
}

void FWindSimSiteOption::SetActiveForMap(const FString& MapName)
{
    const FString Wanted = FPackageName::GetShortName(MapName);
    if (Wanted == GActiveMap)
    {
        return;
    }
    const TArray<FWindSimSiteOption> All = FindAll();
    const FWindSimSiteOption* Found = All.FindByPredicate(
        [&](const FWindSimSiteOption& S) { return FPackageName::GetShortName(S.MapPath) == Wanted; });
    SetActive(Found != nullptr ? *Found : All[0]);
    GActiveMap = Wanted;
    UE_LOG(LogWindSimUE, Log, TEXT("Site of map %s: %s"), *MapName, *GActiveSite.Id);
}

int32 FWindSimSiteOption::ActiveLaunchIndex()
{
    return GActiveLaunch;
}

void FWindSimSiteOption::SetActiveLaunch(int32 Index)
{
    GActiveLaunch = GActiveSite.Launches.IsValidIndex(Index) ? Index : 0;
}

const FWindSimPlace& FWindSimSiteOption::ActiveLaunch()
{
    return GActiveSite.Launches[GActiveLaunch];
}
