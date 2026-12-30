#include "WindSimAssetManager.h"

#if WITH_EDITOR

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimCoord.h"
#include "WindSimUE.h"

TMap<FString, int32> UWindSimAssetManager::ReadPacks(const FString& Json)
{
    TMap<FString, int32> Out;
    TSharedPtr<FJsonObject> Root;
    const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() ||
        !Root->TryGetArrayField(TEXT("packs"), List) || List == nullptr)
    {
        return Out;
    }
    for (const TSharedPtr<FJsonValue>& Value : *List)
    {
        const TSharedPtr<FJsonObject>* Pack = nullptr;
        FString Site;
        int32 Chunk = 0;
        if (Value.IsValid() && Value->TryGetObject(Pack) && Pack != nullptr &&
            (*Pack)->TryGetStringField(TEXT("site"), Site) && (*Pack)->TryGetNumberField(TEXT("chunk"), Chunk) && Chunk > 0)
        {
            Out.Add(Site, Chunk);
        }
    }
    return Out;
}

int32 UWindSimAssetManager::ChunkOf(const FString& PackageName, const TMap<FString, int32>& Packs)
{
    for (const TPair<FString, int32>& Pack : Packs)
    {
        if (PackageName == TEXT("/Game/Maps/Site_") + Pack.Key ||
            PackageName.StartsWith(TEXT("/Game/Maps/Site_") + Pack.Key + TEXT("_BuiltData")) ||
            PackageName.StartsWith(TEXT("/Game/Generated/Sites/") + Pack.Key + TEXT("/")))
        {
            return Pack.Value;
        }
    }
    return 0;
}

bool UWindSimAssetManager::GetPackageChunkIds(FName PackageName, const ITargetPlatform* TargetPlatform,
                                              TArrayView<const int32> ExistingChunkList, TArray<int32>& OutChunkList,
                                              TArray<int32>* OutOverrideChunkList) const
{
    // The cook asks for tens of thousands of packages, in one process: read the register once.
    static const TMap<FString, int32> Packs = []
    {
        const FString Path = FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("tools/release/site_packs.json"));
        FString Text;
        TMap<FString, int32> Read;
        if (FFileHelper::LoadFileToString(Text, *Path)) Read = ReadPacks(Text);
        UE_LOG(LogWindSimUE, Display, TEXT("Site packs: %d, from %s"), Read.Num(), *Path);
        return Read;
    }();
    const int32 Chunk = ChunkOf(PackageName.ToString(), Packs);
    // Exactly one chunk. The default rules would copy a shared asset into every site.
    OutChunkList.Reset();
    OutChunkList.Add(Chunk);
    if (OutOverrideChunkList != nullptr)
    {
        OutOverrideChunkList->Reset();
        OutOverrideChunkList->Add(Chunk);
    }
    return true;
}

#endif
