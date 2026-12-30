#pragma once

#include "CoreMinimal.h"
#include "WindSimSite.h"

/** A site that the game can download, from `sites/catalog.json` of the installer (ADR-0036). */
struct FWindSimSitePack
{
    FWindSimSiteOption Site; // Places and names, so that the map shows it before the download
    FString Url;
    FString Sha256;
    int64 SizeBytes = 0;
    int64 InstalledBytes = 0;
};

enum class EWindSimSiteLoad : uint8 { None, Waiting, Downloading, Installing, Installed, Failed };
enum class EWindSimSiteError : uint8 { None, Network, Missing, Disk, Damaged, Locked };

/**
 * Downloads and installs sites on demand, one at a time. It lives as long as the program, so a
 * download goes on while the player flies somewhere else. Nothing is sent or asked before Start.
 * Call it from the game thread.
 */
class WINDSIMUE_API FWindSimSiteStore
{
public:
    static FWindSimSiteStore& Get();

    /** Sites of the catalog that comes with this version of the game. Empty in the repository. */
    const TArray<FWindSimSitePack>& GetCatalog();
    const FWindSimSitePack* Find(const FString& SiteId);

    /** Asks for a site. Does nothing when it is already on its way. A stopped download goes on from where it was. */
    void Start(const FString& SiteId);
    void Cancel(const FString& SiteId);
    EWindSimSiteLoad GetLoad(const FString& SiteId) const;
    EWindSimSiteError GetError(const FString& SiteId) const;
    /** Share of the file that is on this machine, 0 to 1. */
    float GetProgress(const FString& SiteId) const;
    /** Changes with every new state or percent: the pages are drawn again. */
    uint32 GetRevision() const;
    /** How many sites were added since the start of the program. */
    int32 GetInstalledCount() const { return InstalledCount; }

    /** Reads a catalog. Rows with another key, no name or an address that is not https are left out. */
    static TArray<FWindSimSitePack> ParseCatalog(const FString& Json, const FString& Compat, const FString& UrlOverride = FString());
    /** True when a file of an archive may be written for this site. */
    static bool IsAllowedPath(const FString& Name, const FString& SiteId);
    static FString HashFile(const FString& Path, const TAtomic<bool>* Stop = nullptr);
    static bool Unpack(const FString& ZipPath, const FString& Folder, const FString& SiteId, const TAtomic<bool>* Stop = nullptr);
    /** Moves unpacked files into the game, the site folder last: without it, the site does not exist.
     *  Tries again for a few seconds when another program, such as an antivirus, holds a file. */
    static bool MoveIntoGame(const FString& Folder, const FString& RootDir, const FString& SiteId);

private:
    struct FJob;
    void StartNext();
    void Finish(const TSharedRef<FJob, ESPMode::ThreadSafe>& Job, EWindSimSiteError Error);
    static void CheckAndUnpack(const TSharedRef<FJob, ESPMode::ThreadSafe>& Job);

    TArray<FWindSimSitePack> Catalog;
    bool bCatalogRead = false;
    TArray<FString> Queue;
    TSharedPtr<FJob, ESPMode::ThreadSafe> Current;
    TMap<FString, EWindSimSiteError> Errors;
    TSet<FString> Installed;
    int32 InstalledCount = 0;
    uint32 Changes = 0;
};
