#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetManager.h"
#include "WindSimAssetManager.generated.h"

/**
 * Puts the level and the assets of each site pack in their own Unreal files (ADR-0036).
 * `tools/release/site_packs.json` gives the chunk of a site. Everything else, shared assets
 * included, goes to chunk 0: the base game. It works while cooking only.
 */
UCLASS()
class WINDSIMUE_API UWindSimAssetManager : public UAssetManager
{
    GENERATED_BODY()

public:
#if WITH_EDITOR
    virtual bool GetPackageChunkIds(FName PackageName, const ITargetPlatform* TargetPlatform,
                                    TArrayView<const int32> ExistingChunkList, TArray<int32>& OutChunkList,
                                    TArray<int32>* OutOverrideChunkList = nullptr) const override;

    /** Site id to chunk, from the text of the register. Empty when it cannot be read. */
    static TMap<FString, int32> ReadPacks(const FString& Json);
    /** The chunk of a package: that of its site, else 0. */
    static int32 ChunkOf(const FString& PackageName, const TMap<FString, int32>& Packs);
#endif
};
