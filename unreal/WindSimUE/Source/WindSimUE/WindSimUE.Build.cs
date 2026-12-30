using System.IO;
using UnrealBuildTool;

public class WindSimUE : ModuleRules
{
    public WindSimUE(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "HeadMountedDisplay",
            "XRBase",
            "RHI",
            "RenderCore",
            "HTTP",
            "Json",
            "JsonUtilities",
            "ProceduralMeshComponent",
            "Landscape"
        });

        // Download of the sites (WindSimSiteStore): zip files and their SHA-256
        AddEngineThirdPartyPrivateStaticDependencies(Target, "zlib");
        PublicSystemLibraries.Add("bcrypt.lib");

        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(new string[]
            {
                "UnrealEd",
                "LandscapeEditor",
                "AssetRegistry",
                "ImageWrapper",
                "MeshDescription",
                "StaticMeshDescription"
            });
        }

        // Strict dependency rule (AGENTS.md §3): Unreal talks to libwindsim ONLY through windsim.h.
        // Shipping builds ALWAYS link win-release (WINDSIM_WITH_TEST_SPORTS=OFF per AGENTS.md §3).
        // Development/Editor builds prefer win-dev (Release CRT /MD + paragliding + test.drift_point)
        // so WindSim.P1.DriftPointHostAdapter and test-marker mode run in Editor/Development.
        string RepoRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", ".."));
        string CApiInclude = Path.Combine(RepoRoot, "libwindsim", "capi", "include");
        string DevLibDir = Path.Combine(RepoRoot, "build", "win-dev", "libwindsim");
        string ReleaseLibDir = Path.Combine(RepoRoot, "build", "win-release", "libwindsim");
        bool bUseDevPreset = (Target.Configuration != UnrealTargetConfiguration.Shipping) &&
                             File.Exists(Path.Combine(DevLibDir, "capi", "windsim_capi.lib"));
        string PrebuiltLibDir = bUseDevPreset ? DevLibDir : ReleaseLibDir;
        string CApiLib = Path.Combine(PrebuiltLibDir, "capi", "windsim_capi.lib");
        string CoreLib = Path.Combine(PrebuiltLibDir, "core", "windsim_core.lib");
        string WorldLib = Path.Combine(PrebuiltLibDir, "world", "windsim_world.lib");
        string PgLib = Path.Combine(PrebuiltLibDir, "sports", "paragliding", "windsim_sport_paragliding.lib");
        string DriftLib = Path.Combine(PrebuiltLibDir, "sports", "testing", "drift_point", "windsim_sport_drift_point.lib");
        // Track lib preset existence so UBT invalidates makefile when win-dev is built
        ExternalDependencies.Add(CApiLib);

        if (Directory.Exists(CApiInclude) && File.Exists(CApiLib) && File.Exists(CoreLib) && File.Exists(WorldLib))
        {
            PublicIncludePaths.Add(CApiInclude);
            PublicAdditionalLibraries.Add(CApiLib);
            PublicAdditionalLibraries.Add(CoreLib);
            PublicAdditionalLibraries.Add(WorldLib);
            if (File.Exists(PgLib))
            {
                PublicAdditionalLibraries.Add(PgLib);
            }
            if (File.Exists(DriftLib))
            {
                PublicAdditionalLibraries.Add(DriftLib);
            }
            PublicDefinitions.Add("WINDSIM_WITH_LIBWINDSIM=1");
        }
        else
        {
            PublicDefinitions.Add("WINDSIM_WITH_LIBWINDSIM=0");
        }
    }
}
