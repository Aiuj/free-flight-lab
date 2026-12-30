#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/** A launch or landing, in the site frame. */
struct FWindSimPlace
{
    FString Name;      // Short, for labels
    double EastM = 0.0;
    double NorthM = 0.0;
    double UpM = 0.0;
    float HeadingDeg = 180.0f; // Launches: direction of the run
    float WindFromDeg = 180.0f; // Launches: wind that suits it
};

/**
 * A flight site: its map, scenarios, places and what the menu shows. The defaults are La Romaniere.
 * Other sites come from `sites/<id>/terrain/far_meta.json` (tools.site_pipeline.far).
 */
struct WINDSIMUE_API FWindSimSiteOption
{
    FString Id = TEXT("romaniere-barres-rouges");
    FString DisplayName = TEXT("La Romaniere - Barres Rouges");
    FString RegionLabel = TEXT("Eyguieres, Provence (FFVL 1875)");
    float LatitudeDeg = 43.7021f;
    float LongitudeDeg = 4.9854f;
    float LaunchElevationM = 251.0f;
    float LandingElevationM = 109.0f;

    FString ShortName = TEXT("BARRES ROUGES");
    FString MapPath = TEXT("/Game/Maps/P1_Romaniere");
    FString ScenarioPrefix = TEXT("romaniere"); // scenarios/<prefix>-<name>.json
    FString WsgridFile = TEXT("romaniere-wn4-180deg-6ms.wsgrid"); // Empty without a computed wind field
    FString OrientationLabel = TEXT("Sud / SSO (160-210 deg)");
    float FaceWindDeg = 185.0f; // Into the wind at the main launch, for the menu hints
    TArray<FWindSimPlace> Launches = {{TEXT("FFVL 1875"), 0.0, 0.0, 251.16, 171.5f, 180.0f}};
    TArray<FWindSimPlace> Landings = {{TEXT("FFVL 1876"), 104.8, -700.0, 109.8}};

    // Square of the moving map, and its pixels.
    FBox2D MapBoundsM = FBox2D(FVector2D(-2400.0, -2400.0), FVector2D(2400.0, 2400.0));
    int32 MapGridSize = 640;
    /** False for a site that the game can download (FWindSimSiteStore). */
    bool bInstalled = true;
    /** Country around the detailed square: far landscape, lake, horizon and streamed forest. */
    bool bFar = false;
    double LakeLevelM = -1.0;
    FString LakeName;

    /**
     * Levels that the menu shows as one place with several launches, such as the two of the Verdon.
     * Empty for a site that is its own place.
     */
    FString PlaceId;
    FString PlaceName;
    bool bPlaceMain = false; // The level that stands for the place on the map

    /** Name of the place in the menu and on the map. */
    const FString& MenuName() const { return PlaceName.IsEmpty() ? DisplayName : PlaceName; }
    bool SamePlace(const FWindSimSiteOption& Other) const;
    /** The entry that stands for the place of `Index`: the one that the menu and the map list. */
    static int32 PlaceHead(const TArray<FWindSimSiteOption>& Sites, int32 Index);
    /** The level of the same place with the launch in its detailed square, preferably `Current`. */
    static int32 LevelFor(const TArray<FWindSimSiteOption>& Sites, int32 Current, int32 LaunchIndex);
    /** Launches in the order of the menu: the same in every level of a place (north first). */
    TArray<int32> LaunchOrder() const;

    static FWindSimSiteOption MakeRomaniereDefault() { return FWindSimSiteOption{}; }

    /** Wind that suits the launch in use. La Romaniere keeps its 185 deg reference. */
    float GetFaceWindDeg() const;

    /** Horizontal distance from the main launch to the main landing. */
    double LandingDistanceM() const;
    int32 FindNearestLanding(double EastM, double NorthM) const;

    /** La Romaniere, then every other site whose data and map exist on this machine, then those to download. */
    static TArray<FWindSimSiteOption> FindAll();
    /**
     * False for a site pack made for another version of the game (ADR-0036). Its level could crash.
     * Always true without `sites/<id>/pack.json`, as in the repository.
     */
    static bool PackFits(const FString& RootDir, const FString& SiteId);
    /** Key of the packs that a game or a pack belongs to. Empty without one. */
    static FString ReadCompat(const FString& JsonPath);
    static bool LoadFromJson(const FJsonObject& Root, FWindSimSiteOption& Out);
    static bool LoadFromFarMeta(const FString& JsonPath, FWindSimSiteOption& Out);

    /** The site of the loaded map. Scenarios, thermals, routes and places come from it. */
    static const FWindSimSiteOption& Active();
    static void SetActive(const FWindSimSiteOption& Site);
    /** Selects the site of a map. Unknown maps keep La Romaniere. */
    static void SetActiveForMap(const FString& MapName);

    /** Launch of the next ground start, an index of Active().Launches. */
    static int32 ActiveLaunchIndex();
    static void SetActiveLaunch(int32 Index);
    static const FWindSimPlace& ActiveLaunch();
};
