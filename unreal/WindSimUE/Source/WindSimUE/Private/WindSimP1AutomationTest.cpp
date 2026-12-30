#include "WindSimUE.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StereoLayerComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "WindSimCoord.h"
#include "WindSimFlightPawn.h"
#include "WindSimPathOverlayActor.h"
#include "WindSimSessionAdapter.h"
#include "WindSimVegetationActor.h"

#if WITH_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP1DriftPointTest,
    "WindSim.P1.DriftPointHostAdapter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP1DriftPointTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimSessionAdapter Adapter;
    if (!Adapter.CreateDriftPointSession())
    {
        AddError(FString::Printf(TEXT("Failed to create test.drift_point session via host adapter: %s"),
                                 *Adapter.GetLastError()));
        return false;
    }

    const FWindSimTelemetry InitTel = Adapter.GetTelemetry();
    const uint64 InitHash = Adapter.GetStateHash();
    TestTrue(TEXT("Initial telemetry must be valid"), InitTel.bValid);
    TestEqual(TEXT("Sport ID must be test.drift_point"), InitTel.SportId, FString(TEXT("test.drift_point")));

    // Step 2000 ticks (2.0 s at 1000 Hz) in 6 m/s West wind (from 270 deg -> moving East +X_UE)
    FWindSimControlInput NeutralInput;
    TestTrue(TEXT("StepExactTicks(2000) must succeed"), Adapter.StepExactTicks(2000, NeutralInput));

    const FWindSimTelemetry AfterTel = Adapter.GetTelemetry();
    TestEqual(TEXT("Tick count after 2000 steps"), AfterTel.Tick, static_cast<uint64>(2000));
    TestTrue(TEXT("Drift point must move East (+X_UE) in West wind"),
             AfterTel.PositionUeCm.X > InitTel.PositionUeCm.X + 500.0);
    TestNotEqual(TEXT("State hash must advance after stepping"), Adapter.GetStateHash(), InitHash);

    // Reset must restore exact initial hash
    TestTrue(TEXT("ResetSession must succeed"), Adapter.ResetSession());
    TestEqual(TEXT("Reset must restore exact initial state hash"), Adapter.GetStateHash(), InitHash);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP1OverlayHashInvarianceTest,
    "WindSim.P1.OverlayReplayHashInvariance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP1OverlayHashInvarianceTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimControlInput ScriptedInput;
    ScriptedInput.LeftBrake = 0.15f;
    ScriptedInput.RightBrake = 0.15f;
    ScriptedInput.WeightShift = 0.0f;
    ScriptedInput.SpeedBar = 0.0f;

    // Pass 1: Overlay OFF
    FWindSimSessionAdapter AdapterOff;
    if (!AdapterOff.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja))
    {
        AddError(FString::Printf(TEXT("Failed to create paragliding session (Overlay OFF): %s"),
                                 *AdapterOff.GetLastError()));
        return false;
    }

    // Pass 2: Overlay ON (visual actor toggled during stepping — must NEVER touch simulation state)
    FWindSimSessionAdapter AdapterOn;
    if (!AdapterOn.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja))
    {
        AddError(FString::Printf(TEXT("Failed to create paragliding session (Overlay ON): %s"),
                                 *AdapterOn.GetLastError()));
        return false;
    }

    AWindSimPathOverlayActor* OverlayActor = NewObject<AWindSimPathOverlayActor>();
    OverlayActor->BuildDefaultSyntheticRidgeTrack();
    TestTrue(TEXT("Overlay synthetic track must have points"), OverlayActor->GetPointCount() > 10);

    OverlayActor->SetOverlayVisible(false);
    TestTrue(TEXT("Step OFF 1000 ticks"), AdapterOff.StepExactTicks(1000, ScriptedInput));
    TestTrue(TEXT("Step OFF 1000 ticks (2)"), AdapterOff.StepExactTicks(1000, ScriptedInput));

    OverlayActor->SetOverlayVisible(true);
    TestTrue(TEXT("Step ON 1000 ticks"), AdapterOn.StepExactTicks(1000, ScriptedInput));
    OverlayActor->ToggleOverlayVisible();
    TestTrue(TEXT("Step ON 1000 ticks (2)"), AdapterOn.StepExactTicks(1000, ScriptedInput));

    TestEqual(TEXT("Replay state hash must be bit-for-bit identical with overlay ON vs OFF"),
              AdapterOn.GetStateHash(), AdapterOff.GetStateHash());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP1RidgeVsUniformTest,
    "WindSim.P1.RidgeVsUniformHeightGain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP1RidgeVsUniformTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    FWindSimSessionAdapter Adapter;
    if (!Adapter.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja))
    {
        AddError(FString::Printf(TEXT("Failed to create La Romaniere ridge session: %s"),
                                 *Adapter.GetLastError()));
        return false;
    }

    FWindSimControlInput TrimInput;
    TrimInput.LeftBrake = 0.15f;
    TrimInput.RightBrake = 0.15f;
    TrimInput.WeightShift = 0.0f;
    TrimInput.SpeedBar = 0.0f;

    // Fly 15 seconds (15,000 ticks at 1000 Hz) along the ridge in Ridge WindNinja mode
    TestTrue(TEXT("Ridge scripted pass must succeed"), Adapter.StepExactTicks(15000, TrimInput));
    const double RidgeFinalAltM = Adapter.GetTelemetry().AltitudeMslM;

    // Switch to Uniform wind at runtime (without reloading terrain) and reset
    TestTrue(TEXT("Runtime switch to Uniform wind must succeed"),
             Adapter.SetWindMode(EWindSimWindMode::Uniform));
    TestTrue(TEXT("Reset after wind switch must succeed"), Adapter.ResetSession());

    // Fly exact same 15 seconds in Uniform wind mode
    TestTrue(TEXT("Uniform scripted pass must succeed"), Adapter.StepExactTicks(15000, TrimInput));
    const double UniformFinalAltM = Adapter.GetTelemetry().AltitudeMslM;

    AddInfo(FString::Printf(TEXT("La Romaniere 15s pass: Ridge=%.2f m MSL vs Uniform=%.2f m MSL (delta=%+.2f m)"),
                            RidgeFinalAltM, UniformFinalAltM, RidgeFinalAltM - UniformFinalAltM));

    TestTrue(TEXT("Ridge WindNinja mode must produce higher altitude than Uniform wind on same scripted pass"),
             RidgeFinalAltM > UniformFinalAltM + 1.0);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP1TerrainAndVegetationTest,
    "WindSim.P1.TerrainAndVegetationLoad",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP1TerrainAndVegetationTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    TInlineComponentArray<UStereoLayerComponent*> Layers;
    GetDefault<AWindSimFlightPawn>()->GetComponents(Layers);
    TestEqual(TEXT("Panels in the headset"), Layers.Num(), 4);
    for (const UStereoLayerComponent* Layer : Layers)
    {
        TestTrue(FString::Printf(TEXT("%s may be drawn more than once"), *Layer->GetName()), Layer->bLiveTexture != 0);
    }

    const auto* Deck = GetDefault<AWindSimFlightPawn>()->FindComponentByClass<UStereoLayerComponent>();
    if (TestNotNull(TEXT("Flight HUD uses a stereo layer"), Deck))
    {
        TestTrue(TEXT("HUD follows tracked eyes"), Deck->GetStereoLayerType() == SLT_FaceLocked);
        const FVector Center = Deck->GetRelativeLocation();
        const double HalfHeight = Deck->GetQuadSize().Y * 0.5;
        TestTrue(TEXT("HUD clears central 16 degrees and stays within 25 degrees below sightline"),
                 Center.X > 0 && FMath::IsNearlyZero(Center.Y) &&
                 -Center.Z - HalfHeight > Center.X * FMath::Tan(FMath::DegreesToRadians(16.0)) &&
                 HalfHeight - Center.Z < Center.X * FMath::Tan(FMath::DegreesToRadians(25.0)));
    }

#if WITH_EDITOR
    for (const TCHAR* Name : {TEXT("SM_ProvencePine"), TEXT("SM_ProvenceOak"),
                              TEXT("SM_GarrigueShrub"), TEXT("SM_LimestoneRock")})
    {
        const FString Path = FString(TEXT("/Game/Generated/Romaniere/Foliage/")) + Name;
        const auto* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
        if (TestNotNull(Path, Mesh))
        {
            const FBoxSphereBounds Bounds = Mesh->GetBounds();
            TestTrue(Path + TEXT(" has finite nonempty bounds"),
                     !Bounds.ContainsNaN() && Bounds.BoxExtent.GetMin() > 0);
        }
    }
    const FString Tiles = FPaths::ProjectDir() / TEXT("../../sites/romaniere-barres-rouges/terrain/ortho_tiles");
    if (FPaths::DirectoryExists(Tiles))
    {
        const auto* Image = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Generated/Romaniere/T_RomaniereOrtho16K"));
        if (TestNotNull(TEXT("Full-resolution P1 mosaic"), Image))
        {
            TestTrue(TEXT("Landscape mosaic width"), Image->Source.GetSizeX() == 16384);
            TestTrue(TEXT("Landscape mosaic height"), Image->Source.GetSizeY() == 16384);
            TestTrue(TEXT("Ortho uses world anisotropic filtering"), Image->Filter == TF_Default);
        }
    }
#endif

    // 1. Verify VR rendering constraints (no Lumen, no RT) remain intact
    if (IConsoleVariable* GiVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod")))
    {
        TestEqual(TEXT("Lumen GI must remain disabled (0) for VR"), GiVar->GetInt(), 0);
    }
    if (IConsoleVariable* ReflVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionMethod")))
    {
        TestEqual(TEXT("Lumen Reflections must remain disabled (0) for VR"), ReflVar->GetInt(), 0);
    }
    if (IConsoleVariable* InstStereoVar = IConsoleManager::Get().FindConsoleVariable(TEXT("vr.InstancedStereo")))
    {
        TestEqual(TEXT("vr.InstancedStereo must be disabled (0) to avoid UE 5.8 Landscape strip culling bug"),
                  InstStereoVar->GetInt(), 0);
    }

    // 2. Verify ue_terrain_meta.json and vegetation_instances.csv exist locally
    const FString RepoRoot = WindSimCoord::GetRepoRootDir();
    const FString MetaPath = FPaths::Combine(
        RepoRoot, TEXT("sites"), TEXT("romaniere-barres-rouges"), TEXT("terrain"), TEXT("ue_terrain_meta.json"));
    const FString VegCsvPath = FPaths::Combine(
        RepoRoot, TEXT("sites"), TEXT("romaniere-barres-rouges"), TEXT("landcover"), TEXT("vegetation_instances.csv"));

    TestTrue(TEXT("ue_terrain_meta.json must exist"), FPaths::FileExists(MetaPath));
    TestTrue(TEXT("vegetation_instances.csv must exist"), FPaths::FileExists(VegCsvPath));

    // 3. Load vegetation CSV into AWindSimVegetationActor and verify clear zones
    AWindSimVegetationActor* VegActor = NewObject<AWindSimVegetationActor>();
    const int32 LoadedCount = VegActor->PopulateFromCsv(VegCsvPath);
    AddInfo(FString::Printf(TEXT("Loaded %d Provence vegetation instances (clear-zone rejected: %d)"),
                            LoadedCount, VegActor->GetInstancesInClearZones()));
    TestTrue(TEXT("Vegetation actor must load > 1000 instances from aerial-derived CSV"), LoadedCount > 1000);
    TestEqual(TEXT("CSV should contain zero instances inside Launch 1875 / Landing 1876 clear zones"),
              VegActor->GetInstancesInClearZones(), 0);

    // The owner rejected the solid placeholder shapes. Only plants coloured by the aerial photo
    // (SM_Photo*) or the owner's own drop-in assets may show.
    int32 FoliageLayers = 0;
    for (const auto* Layer : TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*>(VegActor))
    {
        const FString Name = Layer->GetName();
        const FString MeshPath = GetPathNameSafe(Layer->GetStaticMesh());
        const bool bAllowed = MeshPath.Contains(TEXT("/SM_Photo")) || MeshPath.StartsWith(TEXT("/Game/Assets/"));
        TestTrue(Name + TEXT(" never shows a placeholder shape"), bAllowed || !Layer->IsVisible());
        ++FoliageLayers;
    }
    TestEqual(TEXT("All four 3D vegetation layers were checked"), FoliageLayers, 4);

    // 4. Verify generated P1_Romaniere map exists
    const FString MapPackage = TEXT("/Game/Maps/P1_Romaniere");
    TestTrue(TEXT("Generated /Game/Maps/P1_Romaniere map must exist"),
             FPackageName::DoesPackageExist(MapPackage));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP1VrControllerInputTest,
    "WindSim.P1.VrControllerInputMapping",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP1VrControllerInputTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // 1. Verify Meta Quest 3 Touch trigger / grip / thumbstick inputs map cleanly
    FWindSimRawInputs RawRightTurn;
    RawRightTurn.VrRightTrigger = 0.72f;
    RawRightTurn.VrLeftStickX = 0.60f;
    RawRightTurn.VrLeftStickY = 0.35f;

    const FWindSimControlInput Mapped = AWindSimFlightPawn::ComputeMappedControls(RawRightTurn);
    TestTrue(TEXT("Left brake stays at hands-up trim (0.10)"), FMath::IsNearlyEqual(Mapped.LeftBrake, 0.10f, 1e-4f));
    TestTrue(TEXT("Right VR trigger maps to right brake (0.72)"), FMath::IsNearlyEqual(Mapped.RightBrake, 0.72f, 1e-4f));
    TestTrue(TEXT("VR left thumbstick X maps to weight shift (0.60)"), FMath::IsNearlyEqual(Mapped.WeightShift, 0.60f, 1e-4f));
    TestTrue(TEXT("VR left thumbstick Y maps to speed bar (0.35)"), FMath::IsNearlyEqual(Mapped.SpeedBar, 0.35f, 1e-4f));

    // 2. Verify VR grip fallback also engages brakes
    FWindSimRawInputs RawGrip;
    RawGrip.VrLeftGrip = 0.80f;
    const FWindSimControlInput MappedGrip = AWindSimFlightPawn::ComputeMappedControls(RawGrip);
    TestTrue(TEXT("Left VR grip maps to left brake (0.80)"), FMath::IsNearlyEqual(MappedGrip.LeftBrake, 0.80f, 1e-4f));

    // 3. Verify mapped VR controls drive quantized libwindsim session and produce a right turn
    FWindSimSessionAdapter Adapter;
    if (!Adapter.CreateAirborneSession(EWindSimWindMode::Uniform))
    {
        AddError(FString::Printf(TEXT("Failed to create session for VR input test: %s"), *Adapter.GetLastError()));
        return false;
    }

    TestTrue(TEXT("Stepping 2000 ticks with VR right-brake input must succeed"),
             Adapter.StepExactTicks(2000, Mapped));
    const FWindSimTelemetry& Tel = Adapter.GetTelemetry();
    TestTrue(TEXT("Applied right brake in libwindsim must reflect VR trigger input"),
             Tel.AppliedRightBrake > 0.5f);
    TestTrue(TEXT("Applied weight shift in libwindsim must reflect VR stick input"),
             Tel.AppliedWeightShift > 0.4f);

    return true;
}

#endif
