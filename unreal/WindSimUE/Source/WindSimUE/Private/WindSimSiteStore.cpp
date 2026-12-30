#include "WindSimSiteStore.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimCoord.h"
#include "WindSimUE.h"

THIRD_PARTY_INCLUDES_START
#include "zlib.h"
THIRD_PARTY_INCLUDES_END

#include "Windows/AllowWindowsPlatformTypes.h"
#include <bcrypt.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
    constexpr int64 BlockBytes = 1 << 20;
    const TCHAR* const PaksFolder = TEXT("WindSimUE/Content/Paks/sites");

    IPlatformFile& Disk() { return FPlatformFileManager::Get().GetPlatformFile(); }

    bool Stopped(const TAtomic<bool>* Stop) { return Stop != nullptr && Stop->Load(); }

    uint32 Read32(const uint8* P) { return P[0] | (P[1] << 8) | (P[2] << 16) | (static_cast<uint32>(P[3]) << 24); }
    uint32 Read16(const uint8* P) { return P[0] | (P[1] << 8); }

    struct FZipEntry
    {
        FString Name;
        uint32 Method = 0, Crc = 0, Packed = 0, Size = 0, Header = 0;
    };

    /** The list at the end of an archive. Empty for a file that is not a plain zip below 4 GB. */
    TArray<FZipEntry> ReadZipList(IFileHandle& File)
    {
        TArray<FZipEntry> Out;
        const int64 Total = File.Size();
        const int64 TailBytes = FMath::Min<int64>(Total, 65557);
        TArray<uint8> Tail;
        Tail.SetNumUninitialized(TailBytes);
        if (TailBytes < 22 || !File.Seek(Total - TailBytes) || !File.Read(Tail.GetData(), TailBytes)) return Out;
        int64 End = TailBytes - 22;
        while (End >= 0 && Read32(&Tail[End]) != 0x06054b50) --End;
        if (End < 0) return Out;
        const uint32 Count = Read16(&Tail[End + 10]), ListBytes = Read32(&Tail[End + 12]), ListAt = Read32(&Tail[End + 16]);
        if (static_cast<int64>(ListAt) + ListBytes > Total) return Out;
        TArray<uint8> List;
        List.SetNumUninitialized(ListBytes);
        if (!File.Seek(ListAt) || !File.Read(List.GetData(), ListBytes)) return Out;
        int64 At = 0;
        for (uint32 I = 0; I < Count; ++I)
        {
            if (At + 46 > ListBytes || Read32(&List[At]) != 0x02014b50) return {};
            const uint32 NameBytes = Read16(&List[At + 28]);
            if (At + 46 + NameBytes > ListBytes) return {};
            FZipEntry E;
            E.Method = Read16(&List[At + 10]);
            E.Crc = Read32(&List[At + 16]);
            E.Packed = Read32(&List[At + 20]);
            E.Size = Read32(&List[At + 24]);
            E.Header = Read32(&List[At + 42]);
            const FUTF8ToTCHAR Name(reinterpret_cast<const ANSICHAR*>(&List[At + 46]), NameBytes);
            E.Name = FString(Name.Length(), Name.Get());
            Out.Add(MoveTemp(E));
            At += 46 + NameBytes + Read16(&List[At + 30]) + Read16(&List[At + 32]);
        }
        return Out;
    }

    bool UnpackEntry(IFileHandle& File, const FZipEntry& Entry, const FString& Target, const TAtomic<bool>* Stop)
    {
        uint8 Header[30];
        if (!File.Seek(Entry.Header) || !File.Read(Header, 30) || Read32(Header) != 0x04034b50 ||
            !File.Seek(static_cast<int64>(Entry.Header) + 30 + Read16(&Header[26]) + Read16(&Header[28])) ||
            (Entry.Method != 0 && Entry.Method != 8) || !Disk().CreateDirectoryTree(*FPaths::GetPath(Target)))
        {
            return false;
        }
        const TUniquePtr<IFileHandle> Out(Disk().OpenWrite(*Target));
        if (!Out.IsValid()) return false;
        TArray<uint8> In, Plain;
        In.SetNumUninitialized(BlockBytes);
        Plain.SetNumUninitialized(BlockBytes);
        z_stream Z;
        FMemory::Memzero(Z);
        if (Entry.Method == 8 && inflateInit2(&Z, -MAX_WBITS) != Z_OK) return false;
        uint32 Crc = crc32(0, nullptr, 0);
        uint64 Written = 0, Left = Entry.Packed;
        bool bGood = true;
        const auto Write = [&](const uint8* Data, uint32 Bytes)
        {
            Crc = crc32(Crc, Data, Bytes);
            Written += Bytes;
            bGood = Written <= Entry.Size && Out->Write(Data, Bytes);
        };
        while (bGood && Left > 0)
        {
            const uint32 Bytes = static_cast<uint32>(FMath::Min<uint64>(Left, BlockBytes));
            bGood = !Stopped(Stop) && File.Read(In.GetData(), Bytes);
            Left -= Bytes;
            if (!bGood) break;
            if (Entry.Method == 0)
            {
                Write(In.GetData(), Bytes);
                continue;
            }
            Z.next_in = In.GetData();
            Z.avail_in = Bytes;
            int Result = Z_OK;
            do
            {
                Z.next_out = Plain.GetData();
                Z.avail_out = BlockBytes;
                Result = inflate(&Z, Z_NO_FLUSH);
                if (Result != Z_OK && Result != Z_STREAM_END && Result != Z_BUF_ERROR) bGood = false;
                if (bGood) Write(Plain.GetData(), BlockBytes - Z.avail_out);
            } while (bGood && Result != Z_STREAM_END && Z.avail_out == 0);
        }
        if (Entry.Method == 8) inflateEnd(&Z);
        return bGood && Written == Entry.Size && Crc == Entry.Crc && Out->Flush();
    }

    /** An antivirus often opens files that were just written, and Windows then refuses to move them. */
    bool Persist(const double Deadline, const TFunctionRef<bool()> Action)
    {
        while (!Action())
        {
            if (FPlatformTime::Seconds() >= Deadline) return false;
            FPlatformProcess::Sleep(0.05f);
        }
        return true;
    }

    TArray<FString> PaksIn(const FString& Folder)
    {
        TArray<FString> Paks;
        Disk().FindFiles(Paks, *Folder, TEXT(".pak"));
        Paks.Sort();
        return Paks;
    }
}

struct FWindSimSiteStore::FJob
{
    FWindSimSitePack Pack;
    FString PartialPath, UnpackFolder;
    TAtomic<bool> bStop{false};
    TAtomic<int64> Received{0};
    TAtomic<bool> bInstalling{false};
    TAtomic<bool> bDiskFull{false};
    // Used by the network thread only, until the request has ended.
    TUniquePtr<IFileHandle> File;
    int32 Status = 0;
    bool bResumed = false;
    FHttpRequestPtr Request;
};

FWindSimSiteStore& FWindSimSiteStore::Get()
{
    static FWindSimSiteStore Store;
    return Store;
}

TArray<FWindSimSitePack> FWindSimSiteStore::ParseCatalog(const FString& Json, const FString& Compat, const FString& UrlOverride)
{
    TArray<FWindSimSitePack> Out;
    TSharedPtr<FJsonObject> Root;
    FString Key;
    const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() ||
        !Root->TryGetStringField(TEXT("compat"), Key) || Key.IsEmpty() || Key != Compat ||
        !Root->TryGetArrayField(TEXT("sites"), Rows) || Rows == nullptr)
    {
        return Out;
    }
    for (const TSharedPtr<FJsonValue>& Value : *Rows)
    {
        const TSharedPtr<FJsonObject>* Row = nullptr;
        const TSharedPtr<FJsonObject>* Meta = nullptr;
        FWindSimSitePack Pack;
        if (!Value.IsValid() || !Value->TryGetObject(Row) || Row == nullptr || !(*Row)->TryGetObjectField(TEXT("meta"), Meta) ||
            Meta == nullptr || !FWindSimSiteOption::LoadFromJson(**Meta, Pack.Site) ||
            !(*Row)->TryGetStringField(TEXT("url"), Pack.Url) || !(*Row)->TryGetStringField(TEXT("sha256"), Pack.Sha256) ||
            !(*Row)->TryGetNumberField(TEXT("size_bytes"), Pack.SizeBytes) ||
            !(*Row)->TryGetNumberField(TEXT("installed_bytes"), Pack.InstalledBytes) || Pack.SizeBytes <= 0)
        {
            continue;
        }
        // The id becomes a folder name.
        bool bPlainId = !Pack.Site.Id.IsEmpty();
        for (const TCHAR C : Pack.Site.Id) bPlainId &= (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '-';
        if (!UrlOverride.IsEmpty()) Pack.Url = UrlOverride / FPaths::GetCleanFilename(Pack.Url);
        if (!bPlainId || (UrlOverride.IsEmpty() && !Pack.Url.StartsWith(TEXT("https://")))) continue;
        Pack.Site.bInstalled = false;
        Out.Add(MoveTemp(Pack));
    }
    return Out;
}

const TArray<FWindSimSitePack>& FWindSimSiteStore::GetCatalog()
{
    if (!bCatalogRead)
    {
        bCatalogRead = true;
        const FString Root = WindSimCoord::GetRepoRootDir();
        FString Text, UrlOverride;
#if !UE_BUILD_SHIPPING
        // -WindSimSitesUrl=http://127.0.0.1:8000 takes the sites from a test server.
        FParse::Value(FCommandLine::Get(), TEXT("WindSimSitesUrl="), UrlOverride);
#endif
        const FString Path = FPaths::Combine(Root, TEXT("sites"), TEXT("catalog.json"));
        if (FPaths::FileExists(Path) && FFileHelper::LoadFileToString(Text, *Path))
        {
            Catalog = ParseCatalog(Text, FWindSimSiteOption::ReadCompat(FPaths::Combine(Root, TEXT("package.json"))), UrlOverride);
            UE_LOG(LogWindSimUE, Log, TEXT("Sites to download: %d"), Catalog.Num());
        }
    }
    return Catalog;
}

const FWindSimSitePack* FWindSimSiteStore::Find(const FString& SiteId)
{
    return GetCatalog().FindByPredicate([&](const FWindSimSitePack& P) { return P.Site.Id == SiteId; });
}

EWindSimSiteLoad FWindSimSiteStore::GetLoad(const FString& SiteId) const
{
    if (Current.IsValid() && Current->Pack.Site.Id == SiteId)
    {
        return Current->bInstalling.Load() ? EWindSimSiteLoad::Installing : EWindSimSiteLoad::Downloading;
    }
    return Queue.Contains(SiteId) ? EWindSimSiteLoad::Waiting
        : Installed.Contains(SiteId) ? EWindSimSiteLoad::Installed
        : Errors.Contains(SiteId) ? EWindSimSiteLoad::Failed : EWindSimSiteLoad::None;
}

EWindSimSiteError FWindSimSiteStore::GetError(const FString& SiteId) const
{
    const EWindSimSiteError* Error = Errors.Find(SiteId);
    return Error != nullptr ? *Error : EWindSimSiteError::None;
}

float FWindSimSiteStore::GetProgress(const FString& SiteId) const
{
    return Current.IsValid() && Current->Pack.Site.Id == SiteId
        ? FMath::Clamp(static_cast<float>(static_cast<double>(Current->Received.Load()) / Current->Pack.SizeBytes), 0.0f, 1.0f) : 0.0f;
}

uint32 FWindSimSiteStore::GetRevision() const
{
    return Changes * 1000u + (Current.IsValid() ? static_cast<uint32>(100.0f * GetProgress(Current->Pack.Site.Id)) +
                                                    (Current->bInstalling.Load() ? 200u : 0u) : 0u);
}

void FWindSimSiteStore::Start(const FString& SiteId)
{
    const EWindSimSiteLoad Load = GetLoad(SiteId);
    if (Find(SiteId) == nullptr || (Load != EWindSimSiteLoad::None && Load != EWindSimSiteLoad::Failed)) return;
    Errors.Remove(SiteId);
    Queue.Add(SiteId);
    ++Changes;
    StartNext();
}

void FWindSimSiteStore::Cancel(const FString& SiteId)
{
    if (Queue.Remove(SiteId) > 0) ++Changes;
    if (Current.IsValid() && Current->Pack.Site.Id == SiteId)
    {
        Current->bStop = true; // The network or the disk thread ends the job soon after
        if (Current->Request.IsValid()) Current->Request->CancelRequest();
    }
}

void FWindSimSiteStore::StartNext()
{
    if (Current.IsValid() || Queue.IsEmpty()) return;
    const FString SiteId = Queue[0];
    Queue.RemoveAt(0);
    const TSharedRef<FJob, ESPMode::ThreadSafe> Job = MakeShared<FJob, ESPMode::ThreadSafe>();
    Job->Pack = *Find(SiteId);
    // Beside the settings of the player: same disk as the game, and never in the installer.
    const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WindSim"), TEXT("sites")));
    // Named after its content, so that a file of an older version is never continued.
    Job->PartialPath = FPaths::Combine(Folder, SiteId + TEXT("-") + Job->Pack.Sha256.Left(8) + TEXT(".partial"));
    Job->UnpackFolder = FPaths::Combine(Folder, SiteId + TEXT(".new"));
    Current = Job;
    ++Changes;

    Disk().CreateDirectoryTree(*Folder);
    int64 Have = FMath::Max<int64>(0, Disk().FileSize(*Job->PartialPath));
    if (Have > Job->Pack.SizeBytes)
    {
        Disk().DeleteFile(*Job->PartialPath);
        Have = 0;
    }
    uint64 Total = 0, Free = 0;
    if (FPlatformMisc::GetDiskTotalAndFreeSpace(Folder, Total, Free) &&
        Free < static_cast<uint64>(Job->Pack.SizeBytes - Have + Job->Pack.InstalledBytes))
    {
        Finish(Job, EWindSimSiteError::Disk);
        return;
    }
    Job->Received = Have;
    Job->bResumed = Have > 0;
    if (Have == Job->Pack.SizeBytes)
    {
        CheckAndUnpack(Job);
        return;
    }
    Job->File.Reset(Disk().OpenWrite(*Job->PartialPath, true));
    if (!Job->File.IsValid())
    {
        Finish(Job, EWindSimSiteError::Disk);
        return;
    }
    UE_LOG(LogWindSimUE, Log, TEXT("Downloading site %s from %s, %lld of %lld bytes already here"), *SiteId, *Job->Pack.Url, Have, Job->Pack.SizeBytes);

    const FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
    Job->Request = Request;
    Request->SetVerb(TEXT("GET"));
    Request->SetURL(Job->Pack.Url);
    Request->SetHeader(TEXT("User-Agent"), TEXT("FreeFlightLab"));
    if (Have > 0) Request->SetHeader(TEXT("Range"), FString::Printf(TEXT("bytes=%lld-"), Have));
    Request->SetTimeout(6.0f * 3600.0f);
    Request->SetActivityTimeout(30.0f);
    Request->SetDelegateThreadPolicy(EHttpRequestDelegateThreadPolicy::CompleteOnHttpThread);
    Request->OnStatusCodeReceived().BindLambda([Job](FHttpRequestPtr, int32 Code) { Job->Status = Code; });
    FHttpRequestStreamDelegateV2 Stream;
    Stream.BindLambda([Job](void* Data, int64& Length)
    {
        // The page of a redirection or of an error is not a part of the file.
        if (Job->Status != 200 && Job->Status != 206) return;
        if (Job->Status == 200 && Job->bResumed)
        {
            // The server ignored the range and sends the file from its start.
            Job->bResumed = false;
            Job->File.Reset(Disk().OpenWrite(*Job->PartialPath));
            Job->Received = 0;
        }
        if (Job->bStop.Load() || !Job->File.IsValid() || Job->Received.Load() + Length > Job->Pack.SizeBytes ||
            !Job->File->Write(static_cast<const uint8*>(Data), Length))
        {
            Job->bDiskFull = !Job->bStop.Load();
            Length = 0; // Ends the request
            return;
        }
        Job->Received += Length;
    });
    Request->SetResponseBodyReceiveStreamDelegateV2(Stream);
    Request->OnProcessRequestComplete().BindLambda([Job](FHttpRequestPtr, FHttpResponsePtr Response, bool bOk)
    {
        Job->File.Reset();
        const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
        const bool bAll = bOk && (Code == 200 || Code == 206) && Job->Received.Load() == Job->Pack.SizeBytes;
        AsyncTask(ENamedThreads::GameThread, [Job, Code, bAll]()
        {
            Job->Request.Reset();
            if (bAll && !Job->bStop.Load())
            {
                CheckAndUnpack(Job);
                return;
            }
            UE_LOG(LogWindSimUE, Warning, TEXT("Download of %s ended with code %d at %lld bytes"), *Job->Pack.Site.Id, Code, Job->Received.Load());
            Get().Finish(Job, Job->bStop.Load() ? EWindSimSiteError::None : Job->bDiskFull.Load() ? EWindSimSiteError::Disk
                : Code >= 400 ? EWindSimSiteError::Missing : EWindSimSiteError::Network);
        });
    });
    Request->ProcessRequest();
}

void FWindSimSiteStore::CheckAndUnpack(const TSharedRef<FJob, ESPMode::ThreadSafe>& Job)
{
    Job->bInstalling = true;
    const FString Root = WindSimCoord::GetRepoRootDir();
    Async(EAsyncExecution::Thread, [Job, Root]()
    {
        const FString& SiteId = Job->Pack.Site.Id;
        EWindSimSiteError Error = EWindSimSiteError::None;
        const FString Hash = HashFile(Job->PartialPath, &Job->bStop);
        if (!Job->bStop.Load() && !Hash.Equals(Job->Pack.Sha256, ESearchCase::IgnoreCase))
        {
            Disk().DeleteFile(*Job->PartialPath); // The next try starts again
            Error = EWindSimSiteError::Damaged;
        }
        else if (!Job->bStop.Load())
        {
            Disk().DeleteDirectoryRecursively(*Job->UnpackFolder);
            if (!Unpack(Job->PartialPath, Job->UnpackFolder, SiteId, &Job->bStop)) Error = EWindSimSiteError::Disk;
        }
        AsyncTask(ENamedThreads::GameThread, [Job, Root, Error]()
        {
            const FString& Id = Job->Pack.Site.Id;
            EWindSimSiteError Result = Error;
            if (Result == EWindSimSiteError::None && !Job->bStop.Load())
            {
                const FString Paks = FPaths::Combine(Root, PaksFolder, Id);
                // A pack of an older version was mounted at the start: let go of its files.
                for (const FString& Pak : PaksIn(Paks))
                {
                    if (FCoreDelegates::OnUnmountPak.IsBound()) FCoreDelegates::OnUnmountPak.Execute(Pak);
                }
                if (MoveIntoGame(Job->UnpackFolder, Root, Id))
                {
                    for (const FString& Pak : PaksIn(Paks))
                    {
                        const bool bMounted = FCoreDelegates::MountPak.IsBound() && FCoreDelegates::MountPak.Execute(Pak, INDEX_NONE) != nullptr;
                        UE_LOG(LogWindSimUE, Log, TEXT("Mounted %s: %s"), *FPaths::GetCleanFilename(Pak), bMounted ? TEXT("yes") : TEXT("no"));
                    }
                    Disk().DeleteFile(*Job->PartialPath);
                }
                else
                {
                    Result = EWindSimSiteError::Locked;
                }
            }
            Disk().DeleteDirectoryRecursively(*Job->UnpackFolder);
            Get().Finish(Job, Result);
        });
    });
}

void FWindSimSiteStore::Finish(const TSharedRef<FJob, ESPMode::ThreadSafe>& Job, EWindSimSiteError Error)
{
    const FString SiteId = Job->Pack.Site.Id;
    if (Error != EWindSimSiteError::None)
    {
        Errors.Add(SiteId, Error);
        UE_LOG(LogWindSimUE, Warning, TEXT("Site %s was not installed: error %d"), *SiteId, static_cast<int32>(Error));
    }
    else if (!Job->bStop.Load())
    {
        Installed.Add(SiteId);
        ++InstalledCount;
        UE_LOG(LogWindSimUE, Log, TEXT("Site %s is installed"), *SiteId);
    }
    Current.Reset();
    ++Changes;
    StartNext();
}

bool FWindSimSiteStore::IsAllowedPath(const FString& Name, const FString& SiteId)
{
    if (Name.Contains(TEXT("..")) || Name.Contains(TEXT("\\")) || Name.Contains(TEXT(":")) || Name.EndsWith(TEXT("/"))) return false;
    const FString Scenario = TEXT("scenarios/") + SiteId + TEXT("-");
    return Name.StartsWith(TEXT("sites/") + SiteId + TEXT("/"), ESearchCase::CaseSensitive) ||
           Name.StartsWith(FString(PaksFolder) + TEXT("/") + SiteId + TEXT("/"), ESearchCase::CaseSensitive) ||
           (Name.StartsWith(Scenario, ESearchCase::CaseSensitive) && Name.EndsWith(TEXT(".json")) && !Name.RightChop(Scenario.Len()).Contains(TEXT("/")));
}

FString FWindSimSiteStore::HashFile(const FString& Path, const TAtomic<bool>* Stop)
{
    const TUniquePtr<IFileHandle> File(Disk().OpenRead(*Path));
    BCRYPT_ALG_HANDLE Algorithm = nullptr;
    BCRYPT_HASH_HANDLE Hash = nullptr;
    uint8 Digest[32];
    bool bGood = File.IsValid() && BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
                 BCryptCreateHash(Algorithm, &Hash, nullptr, 0, nullptr, 0, 0) == 0;
    TArray<uint8> Block;
    Block.SetNumUninitialized(BlockBytes);
    for (int64 Left = File.IsValid() ? File->Size() : 0; bGood && Left > 0;)
    {
        const int64 Bytes = FMath::Min(Left, BlockBytes);
        bGood = !Stopped(Stop) && File->Read(Block.GetData(), Bytes) && BCryptHashData(Hash, Block.GetData(), static_cast<ULONG>(Bytes), 0) == 0;
        Left -= Bytes;
    }
    bGood = bGood && BCryptFinishHash(Hash, Digest, sizeof(Digest), 0) == 0;
    if (Hash != nullptr) BCryptDestroyHash(Hash);
    if (Algorithm != nullptr) BCryptCloseAlgorithmProvider(Algorithm, 0);
    return bGood ? BytesToHex(Digest, sizeof(Digest)).ToLower() : FString();
}

bool FWindSimSiteStore::Unpack(const FString& ZipPath, const FString& Folder, const FString& SiteId, const TAtomic<bool>* Stop)
{
    const TUniquePtr<IFileHandle> File(Disk().OpenRead(*ZipPath));
    if (!File.IsValid()) return false;
    const TArray<FZipEntry> Entries = ReadZipList(*File);
    if (Entries.IsEmpty()) return false;
    for (const FZipEntry& Entry : Entries)
    {
        if (!IsAllowedPath(Entry.Name, SiteId)) return false; // Before anything is written
    }
    for (const FZipEntry& Entry : Entries)
    {
        if (!UnpackEntry(*File, Entry, FPaths::Combine(Folder, Entry.Name), Stop)) return false;
    }
    return true;
}

bool FWindSimSiteStore::MoveIntoGame(const FString& Folder, const FString& RootDir, const FString& SiteId)
{
    const double Deadline = FPlatformTime::Seconds() + 4.0; // For all the moves: the game waits meanwhile
    const auto Remove = [&](const FString& Old)
    {
        return Persist(Deadline, [&]() { return !Disk().DirectoryExists(*Old) || Disk().DeleteDirectoryRecursively(*Old); });
    };
    const auto MoveFolder = [&](const FString& Name)
    {
        const FString From = FPaths::Combine(Folder, Name), To = FPaths::Combine(RootDir, Name);
        return Remove(To) && Disk().CreateDirectoryTree(*FPaths::GetPath(To)) &&
               Persist(Deadline, [&]() { return Disk().MoveFile(*To, *From); });
    };
    const FString Site = FPaths::Combine(TEXT("sites"), SiteId);
    const FString OldSite = FPaths::Combine(RootDir, Site);
    if (!Disk().DirectoryExists(*FPaths::Combine(Folder, Site))) return false;
    if (!Remove(OldSite)) return false;
    if (!MoveFolder(FPaths::Combine(PaksFolder, SiteId))) return false;
    TArray<FString> Scenarios;
    Disk().FindFiles(Scenarios, *FPaths::Combine(Folder, TEXT("scenarios")), TEXT(".json"));
    Disk().CreateDirectoryTree(*FPaths::Combine(RootDir, TEXT("scenarios")));
    for (const FString& From : Scenarios)
    {
        const FString To = FPaths::Combine(RootDir, TEXT("scenarios"), FPaths::GetCleanFilename(From));
        if (!Persist(Deadline, [&]() { Disk().DeleteFile(*To); return Disk().MoveFile(*To, *From); })) return false;
    }
    return MoveFolder(Site);
}
