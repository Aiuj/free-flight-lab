#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WindSimEditorLibrary.generated.h"

class ALandscape;
class UMaterialInterface;

/**
 * Editor-only Blueprint/Python helper functions for reproducible headless generation of
 * P1_Romaniere (Landscape import from 16-bit PNG + ue_terrain_meta.json, 16K IGN BD ORTHO
 * texture stitching, Landscape micro-detail material, and
 * stylized Provence foliage StaticMesh asset generation).
 */
UCLASS()
class WINDSIMUE_API UWindSimEditorLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /**
     * Generates stylized, vertex-coloured, outward-normal Provence foliage static meshes under
     * `/Game/Generated/Romaniere/Foliage/` plus `M_ProvenceVertexColor` (with ISM usage enabled).
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static bool GenerateProvenceFoliageMeshes();

    /**
     * Builds leaf-card pine, oak and shrub meshes with LODs, tinted by the aerial photo at each
     * plant position so the photographic canopy gains relief instead of being covered.
     * The photo is a square of PhotoSpanM around its centre. bAlpine makes spruce and broadleaf
     * forest trees instead of pine and oak.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static bool GeneratePhotoFoliage(const FString& OrthoTextureAssetPath, const FString& AssetDir,
                                     double PhotoCenterEastM = 0.0, double PhotoCenterNorthM = 0.0,
                                     double PhotoSpanM = 5200.0, bool bAlpine = false);

    /** Mountains between the far landscape and the horizon, as tiles in site coordinates (`terrain/far_meta.json`). */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static TArray<class UStaticMesh*> BuildHorizonMeshes(const FString& FarMetaPath, const FString& PhotoAssetPath,
                                                         const FString& AssetDir);

    /** Relief map of the start page from `sites/_region/<id>/region.json`, 100 m wide around its centre (ADR-0025). */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static class UStaticMesh* BuildRegionMap(const FString& RegionJsonPath, const FString& PhotoAssetPath, const FString& MeshAssetPath);

    /** Water surface of `terrain/lake.json` in site coordinates, with its material. */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static class UStaticMesh* BuildLakeMesh(const FString& FarMetaPath, const FString& PhotoAssetPath, const FString& AssetDir);

    /** Bridges and campsites of `terrain/landmarks.json` in site coordinates. Shapes are estimates, and nothing collides. */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static class UStaticMesh* BuildLandmarksMesh(const FString& FarMetaPath, const FString& AssetDir);

    /**
     * Creates `M_DistantGround`: the aerial photo mirrored outward from the site border, for the
     * flat ground that carries the view from the site edge to the horizon. Visual only.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static UMaterialInterface* CreateDistantGroundMaterial(const FString& OrthoTextureAssetPath,
                                                           const FString& MatPath);

    /**
     * Saves a copy of a humanoid body as `/Game/Generated/Pilot/SK_SuitPilot[_Female]`, dressed in a
     * flight suit and independent of the plugin that made the body.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static bool CreateSuitedPilot(class USkeletalMesh* Body, bool bFemale);

    /**
     * Generates PBR equipment materials under `/Game/Generated/Equipment/`:
     * - `M_ParagliderFabric`: Two-sided backlit ripstop nylon (MSM_TwoSidedFoliage) with
     *   dynamic `LiveryTexture`, `SubsurfaceStrength`, `Roughness`, and `Specular` parameters.
     * - `M_HarnessFabric`: Two-sided lit PBR material with `Roughness`, `Metallic`, `Specular`
     *   parameters for Cordura fabric, carbon footplates, and anodized aluminum hardware.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static bool GenerateEquipmentMaterials();

    /**
     * Stitches the 8x8 high-res 20 cm IGN BD ORTHO tiles (`ortho_<tx>_<ty>.png`) into an
     * 16384x16384 UTexture2D at `PkgPath`.
     * Returns the UE asset path on success, or empty string on failure.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static FString BuildSiteOrthoHighResTexture(const FString& OrthoTilesDir, const FString& PkgPath);

    /**
     * Converts `landcover_classes.png` (integer class IDs 0..6) into a smooth, linear 4-channel
     * biome weight splatmap at `PkgPath`:
     *   R = bare rock / cliff / outcrop, G = open grass / meadow,
     *   B = garrigue / scrub / rocky soil, A = forest floor / pine needles.
     * Returns the UE asset path on success, or empty string on failure.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static FString BuildSiteLandcoverSplatTexture(const FString& LandcoverPngPath, const FString& PkgPath);

    /**
     * Generates deterministic, seamlessly tileable 512x512 PBR fallback surface textures
     * (Albedo, Normal, Roughness) for Rock, Grass, Garrigue, and Forest under
     * `/Game/Generated/Romaniere/Surfaces/`. Used automatically by `CreateSiteGroundMaterial`
     * whenever user-imported Fab / Quixel Megascans textures are not present under
     * `/Game/Assets/Terrain/`.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static bool GenerateTerrainFallbackSurfaces();

    /**
     * Imports a 16-bit grayscale PNG heightmap + ue_terrain_meta.json into an Unreal Landscape
     * actor in the current editor world with exact height parity to libwindsim.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static ALandscape* ImportSiteLandscape(
        const FString& HeightmapPngPath,
        const FString& MetaJsonPath,
        UMaterialInterface* LandscapeMaterial,
        const FString& Label = TEXT("P1_SiteLandscape"));

    /**
     * Creates a Hybrid Landscape Material (the site ground material) combining:
     * - 16K IGN BD ORTHO macro aerial imagery mapped 1:1 over the Landscape bounds
     * - Landcover-driven PBR detail textures (Albedo, Normal, Roughness) faded in by camera distance
     * - Slope-based biplanar/triplanar limestone cliff projection so steep ridges stay crisp
     * Automatically loads Fab / Quixel Megascans drop-in textures from `/Game/Assets/Terrain/`
     * when present, falling back to generated tileable PBR textures under
     * `/Game/Generated/Romaniere/Surfaces/`. bStonyGround lays the stones of Provence over all ground.
     */
    UFUNCTION(BlueprintCallable, Category = "WindSim|Editor")
    static UMaterialInterface* CreateSiteGroundMaterial(
        const FString& OrthoTextureAssetPath,
        float LandscapeQuads,
        const FString& LandcoverSplatAssetPath,
        const FString& MatPackagePath,
        bool bStonyGround = true);
};
