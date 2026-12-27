#include "WindSimSite.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimCoord.h"
#include "WindSimUE.h"

namespace
{
    FWindSimSiteOption GActiveSite;
    int32 GActiveLaunch = 0;
    FString GActiveMap;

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
    FWindSimSiteOption S;
    const TSharedPtr<FJsonObject>* Bounds = nullptr;
    double X0 = 0, X1 = 0, Y0 = 0, Y1 = 0;
    if (!Root->TryGetStringField(TEXT("site_id"), S.Id) || !Root->TryGetStringField(TEXT("name"), S.DisplayName) ||
        !Root->TryGetStringField(TEXT("region"), S.RegionLabel) ||
        !Root->TryGetNumberField(TEXT("lat_deg"), S.LatitudeDeg) || !Root->TryGetNumberField(TEXT("lon_deg"), S.LongitudeDeg) ||
        !Root->TryGetObjectField(TEXT("bounds_enu_m"), Bounds) || Bounds == nullptr ||
        !(*Bounds)->TryGetNumberField(TEXT("x_min"), X0) || !(*Bounds)->TryGetNumberField(TEXT("x_max"), X1) ||
        !(*Bounds)->TryGetNumberField(TEXT("y_min"), Y0) || !(*Bounds)->TryGetNumberField(TEXT("y_max"), Y1))
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("Site file %s is incomplete"), *JsonPath);
        return false;
    }
    S.Launches = ReadPlaces(*Root, TEXT("launches"));
    S.Landings = ReadPlaces(*Root, TEXT("landings"));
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
    const TSharedPtr<FJsonObject>* Lake = nullptr;
    if (Root->TryGetObjectField(TEXT("lake"), Lake) && Lake != nullptr)
    {
        (*Lake)->TryGetNumberField(TEXT("level_m"), S.LakeLevelM);
        (*Lake)->TryGetStringField(TEXT("name"), S.LakeName);
    }
    Out = MoveTemp(S);
    return true;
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
        if (Folder != Out[0].Id && FPaths::FileExists(Meta) && LoadFromFarMeta(Meta, Site) &&
            FPackageName::DoesPackageExist(Site.MapPath))
        {
            Out.Add(MoveTemp(Site));
        }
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
