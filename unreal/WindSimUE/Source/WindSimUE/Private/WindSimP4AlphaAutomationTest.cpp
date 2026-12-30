// P4-B: breeze switch, flight trace and replay, guided flight, feedback form.
#include "Async/Async.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimCanopyComponent.h"
#include "WindSimCoord.h"
#include "WindSimFeedback.h"
#include "WindSimFlightPawn.h"
#include "WindSimFlightTrace.h"
#include "WindSimGuide.h"
#include "WindSimGuidePathActor.h"
#include "WindSimRouteActor.h"
#include "WindSimSessionAdapter.h"
#include "WindSimSettings.h"
#include "WindSimAssetManager.h"
#include "WindSimSite.h"
#include "WindSimSiteStore.h"
#include "WindSimVrControls.h"

namespace
{
    constexpr auto AlphaFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

    struct FAlphaSiteScope
    {
        ~FAlphaSiteScope() { FWindSimSiteOption::SetActive(FWindSimSiteOption::MakeRomaniereDefault()); }
    };

    /** A folder of this test, removed at the end. */
    struct FAlphaFolder
    {
        FString Path;
        explicit FAlphaFolder(const TCHAR* Name) : Path(FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("WindSimTests"), Name))
        {
            IFileManager::Get().DeleteDirectory(*Path, false, true);
        }
        ~FAlphaFolder() { IFileManager::Get().DeleteDirectory(*Path, false, true); }
    };

    bool OpenAnnecy(FAutomationTestBase& Test)
    {
        FWindSimSiteOption Site;
        const FString Meta = FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites/annecy-planfait/terrain/far_meta.json"));
        if (!FPaths::FileExists(Meta))
        {
            Test.AddWarning(TEXT("Skipped: sites/annecy-planfait is not built on this machine"));
            return false;
        }
        if (!Test.TestTrue(TEXT("The site file loads"), FWindSimSiteOption::LoadFromFarMeta(Meta, Site))) return false;
        FWindSimSiteOption::SetActive(Site);
        return true;
    }

    /** Controls that change with time, launch included. */
    FWindSimControlInput Fly(double TimeS)
    {
        FWindSimControlInput In;
        In.InflationPull = TimeS < 6.0 ? 1.0f : 0.0f;
        In.LaunchThrottle = TimeS > 3.0 && TimeS < 20.0 ? 1.0f : 0.0f;
        In.LeftBrake = 0.15f + (TimeS > 20.0 ? 0.2f * FMath::Max(0.0f, FMath::Sin(static_cast<float>(TimeS))) : 0.0f);
        In.RightBrake = 0.15f;
        In.WeightShift = TimeS > 20.0 ? 0.3f * FMath::Cos(static_cast<float>(TimeS) * 0.7f) : 0.0f;
        return In;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimSitePacksTest, "WindSim.P4.SitePacks", AlphaFlags)

bool FWindSimSitePacksTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
#if WITH_EDITOR
    FString Register;
    TestTrue(TEXT("The register of the packs is read"), FFileHelper::LoadFileToString(
        Register, *FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("tools/release/site_packs.json"))));
    const TMap<FString, int32> Packs = UWindSimAssetManager::ReadPacks(Register);
    TestTrue(TEXT("Annecy has a pack"), Packs.Contains(TEXT("annecy-planfait")));
    TestFalse(TEXT("La Romaniere is in the base"), Packs.Contains(TEXT("romaniere-barres-rouges")));
    const TMap<FString, int32> Two = {{TEXT("lake"), 101}, {TEXT("lake-north"), 102}};
    TestEqual(TEXT("Level"), UWindSimAssetManager::ChunkOf(TEXT("/Game/Maps/Site_lake"), Two), 101);
    TestEqual(TEXT("Level of a longer name"), UWindSimAssetManager::ChunkOf(TEXT("/Game/Maps/Site_lake-north"), Two), 102);
    TestEqual(TEXT("Assets"), UWindSimAssetManager::ChunkOf(TEXT("/Game/Generated/Sites/lake-north/Far/SM_A"), Two), 102);
    TestEqual(TEXT("Shared assets"), UWindSimAssetManager::ChunkOf(TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor"), Two), 0);
    TestTrue(TEXT("The project uses the rule"), UAssetManager::Get().IsA<UWindSimAssetManager>());
#endif

    const FAlphaFolder Folder(TEXT("SitePacks"));
    const auto Put = [&](const TCHAR* Name, const TCHAR* Text)
    {
        FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Folder.Path, Name));
    };
    Put(TEXT("package.json"), TEXT("{\"compat\": \"a1\"}"));
    Put(TEXT("sites/same/pack.json"), TEXT("{\"compat\": \"a1\"}"));
    Put(TEXT("sites/old/pack.json"), TEXT("{\"compat\": \"b2\"}"));
    Put(TEXT("sites/broken/pack.json"), TEXT("{"));
    TestTrue(TEXT("Same version"), FWindSimSiteOption::PackFits(Folder.Path, TEXT("same")));
    TestFalse(TEXT("Another version"), FWindSimSiteOption::PackFits(Folder.Path, TEXT("old")));
    TestFalse(TEXT("Unreadable"), FWindSimSiteOption::PackFits(Folder.Path, TEXT("broken")));
    TestTrue(TEXT("Not a pack"), FWindSimSiteOption::PackFits(Folder.Path, TEXT("repository")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimSiteDownloadTest, "WindSim.P4.SiteDownload", AlphaFlags)

bool FWindSimSiteDownloadTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using FStore = FWindSimSiteStore;
    // The catalog
    const FString Meta = TEXT("{\"site_id\":\"lake\",\"name\":\"Lake\",\"region\":\"Alps\",\"lat_deg\":45,\"lon_deg\":6,")
        TEXT("\"launches\":[{\"name\":\"Top\",\"east_m\":0,\"north_m\":0,\"up_m\":900}],\"landings\":[{\"name\":\"Low\",\"east_m\":9,\"north_m\":0,\"up_m\":500}],")
        TEXT("\"bounds_enu_m\":{\"x_min\":-9,\"x_max\":9,\"y_min\":-9,\"y_max\":9}}");
    const auto Catalog = [&](const FString& Url, const FString& SiteMeta)
    {
        return FString::Printf(TEXT("{\"compat\":\"a1\",\"sites\":[{\"url\":\"%s\",\"sha256\":\"00\",\"size_bytes\":5000000000,\"installed_bytes\":2,\"meta\":%s}]}"), *Url, *SiteMeta);
    };
    const FString Good = Catalog(TEXT("https://x.org/lake-00.zip"), Meta);
    const TArray<FWindSimSitePack> Packs = FStore::ParseCatalog(Good, TEXT("a1"));
    if (!TestEqual(TEXT("One site"), Packs.Num(), 1)) return false;
    TestFalse(TEXT("It is not on this machine"), Packs[0].Site.bInstalled);
    TestEqual(TEXT("Its name"), Packs[0].Site.DisplayName, FString(TEXT("Lake")));
    TestEqual(TEXT("A size above 4 GB"), Packs[0].SizeBytes, static_cast<int64>(5000000000));
    TestEqual(TEXT("Another version of the game"), FStore::ParseCatalog(Good, TEXT("b2")).Num(), 0);
    TestEqual(TEXT("An address without https"), FStore::ParseCatalog(Catalog(TEXT("http://x.org/a.zip"), Meta), TEXT("a1")).Num(), 0);
    TestEqual(TEXT("An id that leaves its folder"), FStore::ParseCatalog(Catalog(TEXT("https://x.org/a.zip"), Meta.Replace(TEXT("\"lake\""), TEXT("\"../lake\""))), TEXT("a1")).Num(), 0);
    TestEqual(TEXT("A test server"), FStore::ParseCatalog(Good, TEXT("a1"), TEXT("http://127.0.0.1:1"))[0].Url, FString(TEXT("http://127.0.0.1:1/lake-00.zip")));

    // What an archive may write
    for (const TCHAR* Name : {TEXT("sites/lake/a/b.json"), TEXT("scenarios/lake-p1.json"), TEXT("WindSimUE/Content/Paks/sites/lake/p.pak")})
        TestTrue(Name, FStore::IsAllowedPath(Name, TEXT("lake")));
    for (const TCHAR* Name : {TEXT("sites/lake/../other/a"), TEXT("sites/other/a"), TEXT("FreeFlightLab.exe"), TEXT("scenarios/lake-/../a.json"),
                              TEXT("scenarios/other-p1.json"), TEXT("C:/a"), TEXT("sites/lake/a\\b"), TEXT("WindSimUE/Content/Paks/pakchunk0.pak")})
        TestFalse(Name, FStore::IsAllowedPath(Name, TEXT("lake")));

    // A real archive, made with Python
    const FString Archive =
        TEXT("UEsDBBQAAAAAAAAAIQDgiRdvEAAAABAAAAAUAAAAc2l0ZXMvbGFrZS9wYWNrLmpzb257ImNvbXBhdCI6ICJhMSJ9UEsDBBQAAAAIAAAAIQCCLr")
        TEXT("I9FwAAAEAGAAAYAAAAc2l0ZXMvbGFrZS90ZXJyYWluL2EudHh0K0ktKkrMzFMoGaVH6VF6lB6lR2kSaABQSwMEFAAAAAgAAAAhAEO/pqMEAAAA")
        TEXT("AgAAABYAAABzY2VuYXJpb3MvbGFrZS1wMS5qc29uq64FAFBLAwQUAAAAAAAAACEAE8zqmgUAAAAFAAAAOAAAAFdpbmRTaW1VRS9Db250ZW50L1")
        TEXT("Bha3Mvc2l0ZXMvbGFrZS9wYWtjaHVuazktV2luZG93cy51Y2FzbGV2ZWxQSwECFAAUAAAAAAAAACEA4IkXbxAAAAAQAAAAFAAAAAAAAAAAAAAA")
        TEXT("gAEAAAAAc2l0ZXMvbGFrZS9wYWNrLmpzb25QSwECFAAUAAAACAAAACEAgi6yPRcAAABABgAAGAAAAAAAAAAAAAAAgAFCAAAAc2l0ZXMvbGFrZS")
        TEXT("90ZXJyYWluL2EudHh0UEsBAhQAFAAAAAgAAAAhAEO/pqMEAAAAAgAAABYAAAAAAAAAAAAAAIABjwAAAHNjZW5hcmlvcy9sYWtlLXAxLmpzb25Q")
        TEXT("SwECFAAUAAAAAAAAACEAE8zqmgUAAAAFAAAAOAAAAAAAAAAAAAAAgAHHAAAAV2luZFNpbVVFL0NvbnRlbnQvUGFrcy9zaXRlcy9sYWtlL3Bha2")
        TEXT("NodW5rOS1XaW5kb3dzLnVjYXNQSwUGAAAAAAQABAAyAQAAIgEAAAAA");
    TArray<uint8> Bytes;
    FBase64::Decode(Archive, Bytes);
    const FAlphaFolder Folder(TEXT("SiteDownload"));
    const FString Zip = FPaths::Combine(Folder.Path, TEXT("lake.zip")), New = FPaths::Combine(Folder.Path, TEXT("new")), Root = FPaths::Combine(Folder.Path, TEXT("game"));
    FFileHelper::SaveArrayToFile(Bytes, *Zip);
    TestEqual(TEXT("SHA-256"), FStore::HashFile(Zip), FString(TEXT("7c989cd0705a6c24af55c67364df3a89211a43ae45fbfffe986580f65df398de")));
    TestFalse(TEXT("The archive of another site"), FStore::Unpack(Zip, New, TEXT("other")));
    TestFalse(TEXT("writes nothing"), IFileManager::Get().DirectoryExists(*New));
    TestTrue(TEXT("Unpacked"), FStore::Unpack(Zip, New, TEXT("lake")));
    FString Text;
    TestTrue(TEXT("Packed file"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(New, TEXT("sites/lake/terrain/a.txt"))));
    TestEqual(TEXT("with its content"), Text.Len(), 1600);

    FFileHelper::SaveStringToFile(TEXT("old"), *FPaths::Combine(Root, TEXT("sites/lake/old.txt")));
    FFileHelper::SaveStringToFile(TEXT("kept"), *FPaths::Combine(Root, TEXT("scenarios/other-p1.json")));
    // Another program reads a new file for a moment, as an antivirus does: the folder cannot move yet.
    IFileHandle* Reader = FPlatformFileManager::Get().GetPlatformFile().OpenRead(*FPaths::Combine(New, TEXT("sites/lake/pack.json")));
    TestNotNull(TEXT("File in use"), Reader);
    const TFuture<void> Release = Async(EAsyncExecution::Thread, [Reader]() { FPlatformProcess::Sleep(0.5f); delete Reader; });
    const double Before = FPlatformTime::Seconds();
    TestTrue(TEXT("Installed"), FStore::MoveIntoGame(New, Root, TEXT("lake")));
    TestTrue(TEXT("once the file was free"), FPlatformTime::Seconds() - Before > 0.2);
    Release.Wait();
    for (const TCHAR* Name : {TEXT("sites/lake/pack.json"), TEXT("scenarios/lake-p1.json"), TEXT("scenarios/other-p1.json"), TEXT("WindSimUE/Content/Paks/sites/lake/pakchunk9-Windows.ucas")})
        TestTrue(Name, FPaths::FileExists(FPaths::Combine(Root, Name)));
    TestFalse(TEXT("Nothing left of the older one"), FPaths::FileExists(FPaths::Combine(Root, TEXT("sites/lake/old.txt"))));

    Bytes[60] ^= 1; // In the content of the first file
    FFileHelper::SaveArrayToFile(Bytes, *Zip);
    TestFalse(TEXT("A damaged archive"), FStore::Unpack(Zip, New, TEXT("lake")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLakeBreezeSettingTest, "WindSim.P4.LakeBreeze", AlphaFlags)

bool FWindSimLakeBreezeSettingTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FAlphaSiteScope Scope;
    FWindSimAerologySettings Air;
    const FString Day = Air.DescribeDay();
    TestFalse(TEXT("Off by default"), Air.bLakeBreeze);
    TestFalse(TEXT("Results saved before it existed keep their name"), Day.Contains(TEXT("brises")));
    FWindSimSavedSettings Saved, Read;
    Saved.Aerology.bLakeBreeze = true;
    TestTrue(TEXT("Saved with the settings"), FWindSimSavedSettings::FromJson(Saved.ToJson(), Read) && Read.Aerology.bLakeBreeze);

    const FString Without = FWindSimSessionAdapter::BuildCustomAerologyWindJson(Air);
    TestFalse(TEXT("The air is as before when off"), Without.Contains(TEXT("breeze")));
    Air.bLakeBreeze = true;
    TestEqual(TEXT("La Romaniere has no lake"), FWindSimSessionAdapter::BuildCustomAerologyWindJson(Air), Without);

    if (!OpenAnnecy(*this)) return true;
    FWindSimSessionAdapter Adapter;
    TestTrue(TEXT("Session"), Adapter.CreateGroundLaunchSession());
    Air = FWindSimAerologySettings::ForActiveSite();
    Air.BreezeSpeedMs = 0.0f;
    const FWindSimPlace& Launch = FWindSimSiteOption::ActiveLaunch();
    FVector Still, Breeze;
    TestTrue(TEXT("Calm"), Adapter.ApplyCustomAerology(Air) && Adapter.QueryWindEnuMs(Launch.EastM, Launch.NorthM, Launch.UpM + 20.0, Still));
    Air.bLakeBreeze = true;
    TestTrue(TEXT("The breeze loads"), Adapter.ApplyCustomAerology(Air));
    TestTrue(TEXT("Wind"), Adapter.QueryWindEnuMs(Launch.EastM, Launch.NorthM, Launch.UpM + 20.0, Breeze));
    const FVector Added = Breeze - Still;
    TestTrue(FString::Printf(TEXT("In the afternoon it climbs from the lake to Planfait (%.2f m/s east)"), Added.X), Added.X > 0.4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimSlopeLiftSettingTest, "WindSim.P4.SlopeLift", AlphaFlags)

bool FWindSimSlopeLiftSettingTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FAlphaSiteScope Scope;
    FWindSimAerologySettings Easy;
    TestFalse(TEXT("Easy by default"), Easy.bRealisticSlopeLift);
    TestFalse(TEXT("Results saved before it existed keep their name"), Easy.DescribeDay().Contains(TEXT("pente")));
    FWindSimAerologySettings Real = Easy;
    Real.bRealisticSlopeLift = true;
    TestFalse(TEXT("Results of the two do not mix"), Real == Easy);
    FWindSimSavedSettings Saved, Read;
    Saved.Aerology = Real;
    TestTrue(TEXT("Saved with the settings"), FWindSimSavedSettings::FromJson(Saved.ToJson(), Read) && Read.Aerology.bRealisticSlopeLift);

    FWindSimSessionAdapter Adapter;
    if (!TestTrue(TEXT("Session"), Adapter.CreateGroundLaunchSession())) return true;
    const FWindSimPlace& Launch = FWindSimSiteOption::ActiveLaunch();
    for (const EWindSimThermalMode Mode : {EWindSimThermalMode::Free, EWindSimThermalMode::Stable})
    {
        double Up[2] = {0.0, 0.0};
        for (int32 K = 0; K < 2; ++K)
        {
            FWindSimAerologySettings Air = K == 0 ? Easy : Real;
            Air.ThermalMode = Mode;
            Air.BreezeSpeedMs = 6.0f;
            Air.BreezeFromDeg = Launch.WindFromDeg;
            Air.bThermals = Air.bGusts = Air.bTurbulence = false;
            FVector Wind = FVector::ZeroVector;
            TestTrue(TEXT("The air loads"), Adapter.ApplyCustomAerology(Air) && Adapter.QueryWindEnuMs(Launch.EastM, Launch.NorthM, Launch.UpM + 40.0, Wind));
            Up[K] = Wind.Z;
        }
        TestTrue(FString::Printf(TEXT("Above the launch the air rises %.2f m/s, %.2f when realistic"), Up[0], Up[1]), Up[1] > 0.1 && Up[1] < 0.75 * Up[0]);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimFlightTraceTest, "WindSim.P4.FlightTrace", AlphaFlags)

bool FWindSimFlightTraceTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FAlphaSiteScope Scope;
    const FAlphaFolder Folder(TEXT("trace"));
    FWindSimAerologySettings Air;
    Air.TurbulenceMode = 2;
    FWindSimAerologySettings Later = Air;
    Later.BreezeFromDeg = 160.0f;

    // The same flight with a trace and without: uneven frames, and the wind changed on the way.
    uint64 Hash[2] = {0, 0};
    uint64 Ticks[2] = {0, 0};
    for (int32 Run = 0; Run < 2; ++Run)
    {
        FWindSimSessionAdapter Adapter;
        if (Run == 0) Adapter.SetTraceFolder(Folder.Path);
        Adapter.SetTraceContext(FWindSimSavedSettings().ToJson(), TEXT("Test"));
        if (!TestTrue(TEXT("Session"), Adapter.CreateGroundLaunchSession() && Adapter.ApplyCustomAerology(Air))) return false;
        for (int32 Frame = 0; Frame < 3000; ++Frame)
        {
            if (Frame == 1500) TestTrue(TEXT("New wind"), Adapter.ApplyCustomAerology(Later));
            Adapter.AdvanceFrame(Frame % 3 == 0 ? 0.0111 : 0.0163, Fly(Adapter.GetTelemetry().SimTimeS));
        }
        Hash[Run] = Adapter.GetStateHash();
        Ticks[Run] = Adapter.GetTelemetry().Tick;
        TestTrue(TEXT("It flew"), Adapter.GetTelemetry().FlightPhase == EWindSimFlightPhase::Airborne);
        if (Run == 1) TestTrue(TEXT("No folder, no trace"), Adapter.GetTracePath().IsEmpty());
    }
    TestTrue(TEXT("Writing a trace does not change the flight"), Hash[0] == Hash[1] && Ticks[0] == Ticks[1]);

    const FString Path = FWindSimTrace::FindLatest(Folder.Path, TEXT("romaniere-barres-rouges"));
    FString Text, Error;
    if (!TestTrue(TEXT("One trace"), !Path.IsEmpty() && FFileHelper::LoadFileToString(Text, *Path))) return false;
    TestFalse(TEXT("No path of this computer"), Text.Contains(WindSimCoord::GetRepoRootDir()) || Text.Contains(FPlatformProcess::UserName(false)));
    AddInfo(FString::Printf(TEXT("%.0f s of flight in %.0f KB"), Ticks[0] * 0.001, Text.Len() / 1024.0));

    FWindSimSessionAdapter Again;
    if (!TestTrue(*(TEXT("The replay starts: ") + Again.GetLastError()), Again.StartReplay(Path))) return false;
    TestTrue(TEXT("From the ground"), Again.GetTelemetry().bGroundLaunchStart);
    TestFalse(TEXT("The air cannot be changed"), Again.ApplyCustomAerology(Air));
    FWindSimControlInput Ignored;
    Ignored.LeftBrake = 1.0f;
    for (int32 Frame = 0; Frame < 6000 && !Again.IsReplayFinished(); ++Frame) Again.AdvanceFrame(0.0139, Ignored);
    TestTrue(TEXT("To the end"), Again.IsReplayFinished() && Again.GetTelemetry().Tick == Ticks[0]);
    TestTrue(TEXT("The same flight, tick for tick"), Again.GetStateHash() == Hash[0]);
    TestTrue(TEXT("Compared once per second"), Again.GetReplayChecks() > 35);
    TestEqual(TEXT("No difference"), Again.GetReplayMismatches(), 0);
    const uint64 End = Again.GetStateHash();
    Again.AdvanceFrame(0.1, Ignored);
    TestTrue(TEXT("It stays at the end"), Again.GetStateHash() == End);

    // A changed command is noticed.
    TArray<FString> Lines;
    Text.ParseIntoArrayLines(Lines);
    const int32 Command = Lines.IndexOfByPredicate([](const FString& L) { return L.Contains(TEXT("\"command\"")); });
    TArray<FString> Changed = Lines;
    Changed.RemoveAt(Command);
    const FString Other = FPaths::Combine(Folder.Path, TEXT("changed.jsonl"));
    FFileHelper::SaveStringArrayToFile(Changed, *Other);
    TestTrue(TEXT("Changed trace"), Again.StartReplay(Other));
    AddExpectedMessage(TEXT("Replay differs"), ELogVerbosity::Warning);
    while (!Again.IsReplayFinished()) Again.AdvanceFrame(0.05, Ignored);
    TestTrue(TEXT("The difference is counted"), Again.GetReplayMismatches() > 0);

    // Cut by a crash of the program, damaged, or from somewhere else.
    FWindSimTrace Trace;
    FFileHelper::SaveStringToFile(Text.Left(Text.Len() * 2 / 3), *Other);
    TestTrue(TEXT("A cut trace loads"), FWindSimTrace::Load(Other, Trace, Error) && Trace.Events.Num() > 100);
    Changed = Lines;
    Changed[5] = TEXT("{\"kind\":");
    FFileHelper::SaveStringArrayToFile(Changed, *Other);
    TestFalse(TEXT("A damaged one does not"), FWindSimTrace::Load(Other, Trace, Error));
    FFileHelper::SaveStringToFile(Text.Replace(TEXT("\"site\":\"romaniere-barres-rouges\""), TEXT("\"site\":\"elsewhere\"")), *Other);
    const uint64 Before = Again.GetStateHash();
    TestFalse(TEXT("Not at another site"), Again.StartReplay(Other));
    TestTrue(TEXT("and the session stays"), Again.IsValid() && Again.GetStateHash() == Before);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimGuidedFlightTest, "WindSim.P4.GuidedFlight", AlphaFlags)

bool FWindSimGuidedFlightTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FAlphaSiteScope Scope;
    // Someone who does exactly what the guide says, and nothing else, must land at the field.
    int32 Guided = 0;
    const auto Follow = [this, &Guided]()
    {
        const FWindSimPlace& Launch = FWindSimSiteOption::ActiveLaunch();
        const FString From = Launch.Name;
        FWindSimSessionAdapter Adapter;
        if (!TestTrue(*(TEXT("Start from ") + From), Adapter.CreateGroundLaunchSession() &&
                          Adapter.ApplyCustomAerology(FWindSimAerologySettings::ForActiveSite()))) return;
        const uint64 Start = Adapter.GetStateHash();
        FWindSimGuide Guide;
        Guide.Start(FWindSimSiteOption::Active(), Launch, Adapter);
        if (Guide.GetStep() == EWindSimGuideStep::OutOfReach)
        {
            TestTrue(*FString::Printf(TEXT("%s: %s"), *From, *Guide.GetText(true)), FWindSimSiteOption::ActiveLaunchIndex() != 0);
            Guide.Update(Adapter.GetTelemetry());
            TestTrue(TEXT("It stays so"), Guide.GetStep() == EWindSimGuideStep::OutOfReach);
            return;
        }
        ++Guided;
        // The arrows go from the pilot to the ground of the field, never through the relief.
        const FWindSimPlace& Field = Guide.GetLanding();
        AWindSimGuidePathActor* Arrows = NewObject<AWindSimGuidePathActor>();
        Arrows->ShowPath(Guide, nullptr, 0, Adapter);
        const TArray<FWindSimPathPoint> Way = Arrows->GetPath();
        // At least 12 arrows, 20 before P4-B10: beyond 200 m one in two is drawn, or they run together.
        if (!TestTrue(*FString::Printf(TEXT("There is a way to show from %s: %d points, %d arrows"), *From, Way.Num(), Arrows->GetArrowCount()), Way.Num() > 20 && Arrows->GetArrowCount() >= 12)) return;
        const TArray<FWindSimTarget> Goals = AWindSimRouteActor::FindTargets(Guide, nullptr, 0, Adapter);
        TestTrue(TEXT("First the turning place, then the field"), Goals.Num() == 2 && Goals[0].bNext && !Goals[1].bNext &&
                 Goals[1].Label.Contains(Field.Name));
        TestTrue(TEXT("It starts at the launch"), FVector::Dist2D(Way[0].EnuM, FVector(Launch.EastM, Launch.NorthM, 0.0)) < 30.0);
        TestTrue(TEXT("It ends at the field"), FVector::Dist2D(Way.Last().EnuM, FVector(Field.EastM, Field.NorthM, 0.0)) < FWindSimGuide::FieldRadiusM);
        int32 Under = 0;
        double LongestM = 0.0;
        for (int32 I = 0; I < Way.Num(); ++I)
        {
            double Ground = 0.0;
            Under += Adapter.QueryTerrainElevationM(Way[I].EnuM.X, Way[I].EnuM.Y, Ground) && Way[I].EnuM.Z < Ground;
            if (I > 0) LongestM = FMath::Max(LongestM, FVector::Dist2D(Way[I].EnuM, Way[I - 1].EnuM));
        }
        TestEqual(TEXT("Never under the ground"), Under, 0);
        TestTrue(TEXT("Without a gap"), LongestM < 30.0);
        TestTrue(TEXT("The guide only reads"), Adapter.GetStateHash() == Start);
        double FarthestM = 0.0;
        int32 MostArrows = 0;
        uint32 Seen = 0;
        FString Said;
        int32 Orders = 0;
        while (!Guide.IsOver() && Adapter.GetTelemetry().SimTimeS < 1500.0)
        {
            const FWindSimTelemetry& T = Adapter.GetTelemetry();
            Guide.Update(T);
            Seen |= 1u << static_cast<uint32>(Guide.GetStep());
            Arrows->ShowPath(Guide, nullptr, 0, Adapter);
            if (Guide.GetStep() == EWindSimGuideStep::LoseHeight) MostArrows = FMath::Max(MostArrows, Arrows->GetArrowCount());
            if (T.AltitudeAglM > 25.0 && !Guide.IsOver())
            {
                double Off = TNumericLimits<double>::Max();
                for (const FWindSimPathPoint& P : Arrows->GetPath()) Off = FMath::Min(Off, FVector::Dist(P.EnuM, FVector(T.EastM, T.NorthM, T.UpM)));
                FarthestM = FMath::Max(FarthestM, Off);
            }
            const FString Text = Guide.GetText(false);
            TestTrue(TEXT("There is always an order, short enough for the headset"), !Text.IsEmpty() && Guide.GetText(true).Len() < 70);
            Orders += Text != Said ? 1 : 0;
            Said = Text;
            FWindSimControlInput In;
            In.LeftBrake = In.RightBrake = static_cast<float>(Guide.GetBrake());
            const float Turn = static_cast<float>(FMath::Clamp(Guide.GetTurnDeg() / 45.0, -1.0, 1.0));
            (Turn > 0.0f ? In.RightBrake : In.LeftBrake) += 0.35f * FMath::Abs(Turn);
            In.WeightShift = 0.6f * Turn;
            In.InflationPull = Guide.GetStep() <= EWindSimGuideStep::Run ? 1.0f : 0.0f;
            In.LaunchThrottle = Guide.ShouldRun() ? 1.0f : 0.0f;
            const FWindSimTelemetry Was = T;
            if (!Adapter.StepExactTicks(50, In)) break;
            if (Was.LandingOutcome == EWindSimLandingOutcome::None && T.LandingOutcome != EWindSimLandingOutcome::None)
            {
                AddInfo(FString::Printf(TEXT("Contact: air %.1f, ground %.1f, vario %.1f m/s, step %d, brake %.2f, bank %.0f deg"), Was.AirspeedMs,
                                        Was.GroundspeedMs, Was.VarioMs, static_cast<int32>(Guide.GetStep()), Guide.GetBrake(), Was.AttitudeUe.Rotator().Roll));
            }
        }
        const FWindSimTelemetry& T = Adapter.GetTelemetry();
        Guide.Update(T);
        const FWindSimPlace& L = Guide.GetLanding();
        AddInfo(FString::Printf(TEXT("%s -> %s: %.0f s, %.0f m from the centre, impact %.1f m/s, step %d. %s"), *From, *L.Name, T.SimTimeS,
                                FVector2D::Distance(FVector2D(T.EastM, T.NorthM), FVector2D(L.EastM, L.NorthM)), T.ImpactMs,
                                static_cast<int32>(Guide.GetStep()), *Guide.GetText(false)));
        TestTrue(FString::Printf(TEXT("The orders follow the arrows (%.0f m away at most)"), FarthestM), FarthestM < AWindSimGuidePathActor::OffPathM + 30.0);
        Arrows->ShowPath(Guide, nullptr, 0, Adapter);
        TestTrue(FString::Printf(TEXT("The turns never stand as a column (%d arrows at most)"), MostArrows), MostArrows < 60);
        TestEqual(TEXT("No arrows after the landing"), Arrows->GetArrowCount(), 0);
        TestTrue(*(TEXT("Landed at the field from ") + From), Guide.GetStep() == EWindSimGuideStep::Done);
        TestTrue(*(TEXT("Softly from ") + From), T.LandingOutcome == EWindSimLandingOutcome::Soft);
        const uint32 Wanted = (1u << static_cast<uint32>(EWindSimGuideStep::Run)) | (1u << static_cast<uint32>(EWindSimGuideStep::FlyToField)) |
            (1u << static_cast<uint32>(EWindSimGuideStep::Final)) | (1u << static_cast<uint32>(EWindSimGuideStep::Flare));
        TestTrue(TEXT("Through the steps"), (Seen & Wanted) == Wanted);
    };
    Follow(); // La Romaniere
    if (!OpenAnnecy(*this)) return true;
    TestEqual(TEXT("The first flight goes to Perroix"), FWindSimSiteOption::Active().Landings[0].Name.Contains(TEXT("Perroix")), true);
    for (int32 I = 0; I < FWindSimSiteOption::Active().Launches.Num(); ++I)
    {
        FWindSimSiteOption::SetActiveLaunch(I);
        Follow();
    }
    FWindSimSiteOption::SetActiveLaunch(0);
    TestTrue(TEXT("From several launches"), Guided >= 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimFeedbackTest, "WindSim.P4.Feedback", AlphaFlags)

bool FWindSimFeedbackTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FAlphaSiteScope Scope;
    const FAlphaFolder Folder(TEXT("feedback"));
    using P = AWindSimFlightPawn;
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    FWindSimSessionAdapter& Adapter = Pawn->GetSessionAdapter();
    Pawn->SetTraceFolder(FPaths::Combine(Folder.Path, TEXT("traces")));
    Pawn->SetFeedbackFolder(FPaths::Combine(Folder.Path, TEXT("feedback")));
    TestTrue(TEXT("Session"), Adapter.CreateGroundLaunchSession());
    TestFalse(TEXT("No flight to watch yet"), Pawn->ActionStartReplay());
    for (int32 I = 0; I < 1500; ++I) Adapter.AdvanceFrame(0.0167, Fly(Adapter.GetTelemetry().SimTimeS));
    const uint64 Flown = Adapter.GetStateHash();

    Pawn->ActionToggleMenu();
    Pawn->ActionMenuSelectAndActivate(P::RowFlightFeedback);
    TestTrue(TEXT("The form opens"), Pawn->IsMenuFeedbackPageOpen() && Pawn->GetCurrentMenuItemCount() == P::FeedbackMenuRowCount);
    for (int32 I = 0; I < P::FeedbackMenuRowCount; ++I) TestFalse(TEXT("Each row has a label"), Pawn->GetMenuItemLabel(I).IsEmpty());
    Pawn->ActionMenuSelectAndActivate(P::RowFeedbackSave);
    TestFalse(TEXT("An empty form is not saved"), IFileManager::Get().DirectoryExists(*FPaths::Combine(Folder.Path, TEXT("feedback"))));
    Pawn->SetMenuSelectedIndex(2);
    Pawn->ActionMenuAdjust(-1);
    TestEqual(TEXT("Left goes to the best mark"), Pawn->GetFeedback().Ratings[2], 5);
    Pawn->SetMenuSelectedIndex(P::RowFeedbackProblem);
    Pawn->ActionMenuAdjust(1);
    const FString Saved = Pawn->SaveFeedback();
    FString Text;
    TSharedPtr<FJsonObject> Root;
    if (!TestTrue(TEXT("Saved"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(Saved, TEXT("feedback.json"))) &&
                      FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid())) return false;
    TestEqual(TEXT("The mark"), Root->GetObjectField(TEXT("ratings_1_to_5"))->GetIntegerField(TEXT("handling")), 5);
    TestEqual(TEXT("Only what was answered"), Root->GetObjectField(TEXT("ratings_1_to_5"))->Values.Num(), 1);
    TestEqual(TEXT("The problem"), Root->GetStringField(TEXT("problem")), FString(TEXT("start")));
    TestFalse(TEXT("No name of the user or the computer"), Text.Contains(FPlatformProcess::UserName(false)) || Text.Contains(FPlatformProcess::ComputerName()));
    FWindSimTrace Trace;
    FString Error;
    TestTrue(TEXT("With the trace of the flight under way"), FWindSimTrace::Load(FPaths::Combine(Saved, TEXT("trace.jsonl")), Trace, Error) &&
             Trace.LastTick() > 20000);
    TestTrue(TEXT("The flight is untouched"), Adapter.GetStateHash() == Flown);
    Pawn->ActionCloseMenu();
    TestTrue(TEXT("Back to the menu"), Pawn->IsMenuOpen() && !Pawn->IsMenuFeedbackPageOpen());

    // The last flight again, from the menu, which asks first because it ends this one.
    const FWindSimAerologySettings Before = Pawn->GetAerologySettings();
    Pawn->ActionMenuSelectAndActivate(P::RowFlightReplay);
    TestTrue(TEXT("It asks"), Pawn->IsMenuConfirmPending(P::RowFlightReplay) && !Adapter.IsReplaying());
    Pawn->ActionMenuActivate();
    if (!TestTrue(TEXT("The replay runs"), Adapter.IsReplaying() && !Pawn->IsMenuOpen())) return false;
    TestTrue(TEXT("It says so"), Pawn->GetGuidanceText(false).Contains(TEXT("REVOIR")));
    for (int32 I = 0; I < 3000 && !Adapter.IsReplayFinished(); ++I) Adapter.AdvanceFrame(0.0167, FWindSimControlInput());
    TestEqual(TEXT("Same flight"), Adapter.GetReplayMismatches(), 0);
    TestTrue(TEXT("Same end"), Adapter.GetStateHash() == Flown);
    TestTrue(TEXT("The end says that both are equal"), Pawn->GetGuidanceText(false).Contains(TEXT(": IDENTIQUE")) &&
             Pawn->GetMenuItemValue(P::RowFlightReplay).Contains(TEXT("IDENTIQUE")));
    Pawn->ActionRestartSession();
    TestTrue(TEXT("Restart goes back to the launch"), !Adapter.IsReplaying() && Adapter.GetTelemetry().Tick == 0 &&
             Adapter.GetTelemetry().FlightPhase == EWindSimFlightPhase::PreLaunch);
    TestTrue(TEXT("with the settings of before"), Pawn->GetAerologySettings() == Before);

    // Guide switch
    Pawn->SetGuideEnabled(true);
    Pawn->UpdateGuide();
    TestTrue(TEXT("The guide speaks at the launch"), Pawn->GetGuidanceText(true).StartsWith(TEXT("1.")));
    TestTrue(TEXT("Its choice is saved"), Pawn->CaptureSettings().bGuide);
    Pawn->SetGuideEnabled(false);
    Pawn->UpdateGuide();
    TestTrue(TEXT("Silent when off"), Pawn->GetGuidanceText(true).IsEmpty());
    FWindSimSavedSettings Old;
    TestTrue(TEXT("Not forced on someone with older settings"), FWindSimSavedSettings::FromJson(TEXT("{\"version\":1}"), Old) && !Old.bGuide);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLaunchFeelTest, "WindSim.P4.LaunchFeel", AlphaFlags)

bool FWindSimLaunchFeelTest::RunTest(const FString& Parameters)
{
    using EPhase = EWindSimFlightPhase;

    // The run held across the lift-off is not the speed bar until it is released and pushed again.
    FWindSimRawInputs Raw;
    Raw.bKeyLaunchRun = Raw.bKeySpeedBar = true;
    bool bHeld = FWindSimLaunchRunLatch::Update(false, true, Raw);
    TestTrue(TEXT("Held on the ground"), bHeld);
    bHeld = Raw.bLaunchRunHeld = FWindSimLaunchRunLatch::Update(bHeld, false, Raw);
    FWindSimControlInput Out = AWindSimFlightPawn::ComputeMappedControls(Raw);
    TestTrue(TEXT("Still running after the lift-off, without speed bar"), bHeld && Out.SpeedBar == 0.0f && Out.LaunchThrottle == 1.0f);
    bHeld = FWindSimLaunchRunLatch::Update(bHeld, false, FWindSimRawInputs());
    Raw.bLaunchRunHeld = bHeld = FWindSimLaunchRunLatch::Update(bHeld, false, Raw);
    TestTrue(TEXT("Pushed anew in flight: speed bar"), !bHeld && AWindSimFlightPawn::ComputeMappedControls(Raw).SpeedBar == 1.0f);
    FWindSimRawInputs Stick;
    Stick.VrLeftStickY = 0.8f;
    TestTrue(TEXT("The stick of the headset counts too"), FWindSimLaunchRunLatch::Update(false, true, Stick));

    // The head shifts the weight, but does not turn a standing pilot.
    FWindSimVrPoseInput Pose;
    Pose.bHmdActive = true;
    Pose.HmdLocalPosCm = FVector(0.0, 0.0, 115.0);
    FWindSimVrCalibration Calibration;
    FWindSimVrControls::CalibrateFromPose(Pose, Calibration);
    Pose.HmdLocalPosCm.Y = 25.0;
    Pose.HmdLocalRot.Roll = 20.0;
    FWindSimComfortSettings Comfort;
    Comfort.bHeadsetLeanEnabled = true;
    Out = AWindSimFlightPawn::ComputeMappedControlsP2(FWindSimRawInputs(), Pose, Calibration, Comfort);
    TestTrue(TEXT("Leaning shifts the weight"), FMath::Abs(Out.WeightShift) > 0.2f);
    TestEqual(TEXT("Leaning does not turn on the ground"), Out.GroundYawRate, 0.0f);
    FWindSimRawInputs Side;
    Side.VrRightStickX = 1.0f;
    TestTrue(TEXT("The stick does"), AWindSimFlightPawn::ComputeMappedControlsP2(Side, Pose, Calibration, Comfort).GroundYawRate > 0.9f);

    // The drawn wing follows the simulated one: behind, ahead, and in front of a pilot who turned round.
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };
    AActor* Actor = World->SpawnActor<AActor>();
    UWindSimCanopyComponent* Wing = NewObject<UWindSimCanopyComponent>(Actor);
    Actor->SetRootComponent(Wing);
    Wing->RegisterComponent();
    const auto Edge = [Wing](EPhase Phase, float PitchDeg, float YawDeg, float DeltaS = 0.0f)
    {
        Wing->SetWingHeading(YawDeg, DeltaS);
        Wing->UpdateVisualState(0.1f, 0.1f, 0.0f, Phase, 1.0f + FMath::Min(0.0f, PitchDeg / 90.0f), PitchDeg);
        return Wing->GetLeadingEdgeCm();
    };
    const FVector Above = Edge(EPhase::GroundHandling, 0.0f, 0.0f);
    if (!TestTrue(TEXT("The wing is drawn"), Above.Z > 400.0)) return false;
    TestTrue(TEXT("Lying behind the pilot"), Edge(EPhase::PreLaunch, -90.0f, 0.0f).X < -400.0);
    const FVector Behind = Edge(EPhase::Inflating, -45.0f, 0.0f);
    TestTrue(TEXT("Half up, still behind"), Behind.X < Above.X - 200.0 && Behind.Z < Above.Z - 100.0);
    TestTrue(TEXT("Shot ahead"), Edge(EPhase::GroundHandling, 25.0f, 0.0f).X > Above.X + 150.0);
    TestTrue(TEXT("Facing the wing"), Edge(EPhase::PreLaunch, -90.0f, 180.0f).X > 400.0);
    TestTrue(TEXT("Beside a pilot who turned halfway"), FMath::Abs(Edge(EPhase::PreLaunch, -90.0f, 90.0f).Y) > 400.0);

    // No jump of the wing at the lift-off.
    const FVector Last = Edge(EPhase::GroundHandling, -12.0f, 0.0f);
    const FVector First = Edge(EPhase::Airborne, 0.0f, 0.0f, 0.011f);
    TestTrue(TEXT("The wing goes on from where it was"), FVector::Dist(Last, First) < 30.0);
    FVector Later = First;
    for (int32 I = 0; I < 180; ++I) Later = Edge(EPhase::Airborne, 0.0f, 0.0f, 0.011f);
    TestTrue(TEXT("and settles overhead"), Later.X > Last.X + 80.0);

    // Raised facing the wing, then turned round, in the simulation itself.
    FAlphaSiteScope Scope;
    FWindSimSessionAdapter Adapter;
    if (!TestTrue(TEXT("Ground start"), Adapter.CreateGroundLaunchSession(EWindSimWindMode::RidgeWindNinja))) return false;
    FWindSimControlInput Turn;
    Turn.GroundYawRate = 1.0f;
    float Widest = 0.0f;
    for (int32 I = 0; I < 40 && Widest < 150.0f; ++I)
    {
        Adapter.StepExactTicks(100, Turn);
        Widest = FMath::Max(Widest, FMath::Abs(Adapter.GetTelemetry().CanopyYawDeg));
    }
    TestTrue(TEXT("The pilot turns round, the wing stays"), Widest >= 150.0f);

    // Whoever does what the guide says takes off without wind too.
    FWindSimAerologySettings Calm = FWindSimAerologySettings::ForActiveSite();
    Calm.BreezeSpeedMs = 0.0f;
    Calm.InstabilityLevel = 0;
    Calm.TurbulenceMode = 0;
    if (!TestTrue(TEXT("Calm air"), Adapter.CreateGroundLaunchSession() && Adapter.ApplyCustomAerology(Calm))) return false;
    FWindSimGuide Guide;
    Guide.Start(FWindSimSiteOption::Active(), FWindSimSiteOption::ActiveLaunch(), Adapter);
    Guide.Update(Adapter.GetTelemetry());
    TestTrue(TEXT("Run to raise the wing"), Guide.ShouldRun());
    while (Adapter.GetTelemetry().SimTimeS < 25.0 && Adapter.GetTelemetry().AltitudeAglM < 3.0)
    {
        Guide.Update(Adapter.GetTelemetry());
        FWindSimControlInput In;
        In.InflationPull = Guide.GetStep() <= EWindSimGuideStep::Run ? 1.0f : 0.0f;
        In.LaunchThrottle = Guide.ShouldRun() ? 1.0f : 0.0f;
        if (!Adapter.StepExactTicks(50, In)) break;
    }
    TestTrue(FString::Printf(TEXT("Flying without wind after %.0f s"), Adapter.GetTelemetry().SimTimeS), Adapter.GetTelemetry().AltitudeAglM >= 3.0);
    return true;
}

#endif
