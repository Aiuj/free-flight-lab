// P4: sites with a far area. The Planfait tests need its built data (tools.site_pipeline.build_site).
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "StaticMeshResources.h"
#include "WindSimAerologyActor.h"
#include "WindSimCanopyComponent.h"
#include "WindSimCoord.h"
#include "WindSimFlightPawn.h"
#include "WindSimForestStreamActor.h"
#include "WindSimHarnessComponent.h"
#include "WindSimRegionMap.h"
#include "WindSimRotorAlert.h"
#include "WindSimSessionAdapter.h"
#include "WindSimSettings.h"
#include "WindSimPlaceMarkersActor.h"
#include "WindSimSite.h"
#include "WindSimVarioComponent.h"

namespace
{
    constexpr auto P4Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

    /** Other tests expect La Romaniere. */
    struct FSiteScope
    {
        ~FSiteScope() { FWindSimSiteOption::SetActive(FWindSimSiteOption::MakeRomaniereDefault()); }
    };

    /** False without the built data, which is not in the repository. */
    bool OpenSite(FAutomationTestBase& Test, const TCHAR* SiteId)
    {
        FWindSimSiteOption Site;
        const FString Meta = FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"), SiteId, TEXT("terrain/far_meta.json"));
        if (!FPaths::FileExists(Meta))
        {
            Test.AddWarning(FString::Printf(TEXT("Skipped: sites/%s is not built on this machine"), SiteId));
            return false;
        }
        if (!Test.TestTrue(TEXT("The site file loads"), FWindSimSiteOption::LoadFromFarMeta(Meta, Site))) return false;
        FWindSimSiteOption::SetActive(Site);
        return true;
    }

    /** A start from each launch in its own wind, and the ground of each landing. */
    bool CheckPlaces(FAutomationTestBase& Test, FWindSimSessionAdapter& Adapter)
    {
        const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
        for (int32 I = 0; I < Site.Launches.Num(); ++I)
        {
            FWindSimSiteOption::SetActiveLaunch(I);
            const FWindSimPlace& Launch = Site.Launches[I];
            if (!Test.TestTrue(*FString::Printf(TEXT("Start from %s"), *Launch.Name), Adapter.CreateGroundLaunchSession())) return false;
            const FWindSimTelemetry& T = Adapter.GetTelemetry();
            Test.TestEqual(TEXT("East"), T.EastM, Launch.EastM, 0.5);
            Test.TestEqual(TEXT("North"), T.NorthM, Launch.NorthM, 0.5);
            double Ground = 0.0;
            Test.TestTrue(TEXT("Ground"), Adapter.QueryTerrainElevationM(Launch.EastM, Launch.NorthM, Ground));
            Test.TestEqual(TEXT("The pilot stands on it"), T.AltitudeMslM, Ground, 1.0);
            FVector Wind;
            Test.TestTrue(TEXT("Its wind applies"), Adapter.ApplyCustomAerology(FWindSimAerologySettings::ForActiveSite()));
            Test.TestTrue(TEXT("Wind"), Adapter.QueryWindEnuMs(Launch.EastM, Launch.NorthM, Launch.UpM + 60.0, Wind));
            const double Heading = FMath::DegreesToRadians(Launch.HeadingDeg);
            const double Ahead = -(Wind.X * FMath::Sin(Heading) + Wind.Y * FMath::Cos(Heading));
            Test.TestTrue(*FString::Printf(TEXT("The wind comes from ahead at %s"), *Launch.Name),
                          Ahead > 0.5 && Ahead > FMath::Cos(FMath::DegreesToRadians(15.0)) * FVector2D(Wind.X, Wind.Y).Size());
            double Below = 0.0;
            Test.TestTrue(TEXT("Ground ahead"), Adapter.QueryTerrainElevationM(
                Launch.EastM + 30.0 * FMath::Sin(Heading), Launch.NorthM + 30.0 * FMath::Cos(Heading), Below));
            Test.TestTrue(*FString::Printf(TEXT("%s runs downhill"), *Launch.Name), Below < Ground - 3.0);
        }
        FWindSimSiteOption::SetActiveLaunch(0);
        for (const FWindSimPlace& Landing : Site.Landings)
        {
            double Ground = 0.0;
            Test.TestTrue(TEXT("Landing ground"), Adapter.QueryTerrainElevationM(Landing.EastM, Landing.NorthM, Ground));
            Test.TestEqual(*Landing.Name, Ground, Landing.UpM, 0.5);
        }
        return true;
    }

    FString TempFile(const TCHAR* Name)
    {
        return FPaths::Combine(FPaths::ProjectIntermediateDir(), Name);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimSiteFileTest, "WindSim.P4.SiteFile", P4Flags)

bool FWindSimSiteFileTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    const FString Path = TempFile(TEXT("p4-site.json"));
    const FString Head = TEXT("{\"site_id\":\"x-hill\",\"name\":\"X Hill\",\"region\":\"R\",\"lat_deg\":45.8,\"lon_deg\":6.2,"
                              "\"bounds_enu_m\":{\"x_min\":-13000,\"x_max\":7800,\"y_min\":-13000,\"y_max\":7800},"
                              "\"lake\":{\"level_m\":447.05,\"name\":\"L\"},"
                              "\"launches\":[{\"name\":\"Top\",\"east_m\":0,\"north_m\":0,\"up_m\":950,\"heading_deg\":270,\"wind_from_deg\":290},"
                              "{\"name\":\"East\",\"east_m\":100,\"north_m\":0,\"up_m\":900,\"heading_deg\":90}],\"landings\":[");
    FWindSimSiteOption Site;
    FFileHelper::SaveStringToFile(Head + TEXT("]}"), *Path);
    TestFalse(TEXT("A site without a landing is refused"), FWindSimSiteOption::LoadFromFarMeta(Path, Site));
    FFileHelper::SaveStringToFile(Head + TEXT("{\"name\":\"A\",\"east_m\":-300,\"north_m\":-400,\"up_m\":550},"
                                              "{\"name\":\"B\",\"east_m\":0,\"north_m\":-8000,\"up_m\":460}]}"), *Path);
    TestTrue(TEXT("A full one loads"), FWindSimSiteOption::LoadFromFarMeta(Path, Site));
    IFileManager::Get().Delete(*Path);
    TestEqual(TEXT("Its scenarios carry its name"), Site.ScenarioPrefix, FString(TEXT("x-hill")));
    TestEqual(TEXT("The second launch faces its own wind"), Site.Launches[1].WindFromDeg, 90.0f);
    TestTrue(TEXT("West launch"), Site.OrientationLabel.StartsWith(TEXT("Ouest")));
    TestEqual(TEXT("The distance is to the main landing"), Site.LandingDistanceM(), 500.0, 1.0e-6);
    TestEqual(TEXT("The south landing is nearer in the south"), Site.FindNearestLanding(0.0, -6000.0), 1);

    FWindSimSiteOption::SetActive(Site);
    TestTrue(TEXT("Scenarios follow the site"), FWindSimSessionAdapter::GetRidgeScenarioPath().EndsWith(TEXT("scenarios/x-hill-p1-ridge.json")));
    FWindSimAerologySettings Free;
    Free.AdaptToActiveSite();
    TestTrue(TEXT("No generic thermals of La Romaniere there"), Free.ThermalMode == EWindSimThermalMode::Living);
    TestEqual(TEXT("The usual day blows onto the launch"), FWindSimAerologySettings::ForActiveSite().BreezeFromDeg, 290.0f);

    FWindSimSiteOption::SetActiveForMap(TEXT("/Game/Maps/SomeOtherMap"));
    TestEqual(TEXT("An unknown map is La Romaniere"), FWindSimSiteOption::Active().Id, FString(TEXT("romaniere-barres-rouges")));
    TestTrue(TEXT("with its scenarios"), FWindSimSessionAdapter::GetRidgeScenarioPath().EndsWith(TEXT("scenarios/romaniere-p1-ridge.json")));
    TestTrue(TEXT("and its default day"), FWindSimAerologySettings::ForActiveSite() == FWindSimAerologySettings());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimPlaceMarkersTest, "WindSim.P4.PlaceMarkers", P4Flags)

bool FWindSimPlaceMarkersTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    FWindSimSiteOption::SetActive(FWindSimSiteOption::MakeRomaniereDefault());
    FWindSimSessionAdapter Adapter;
    if (!TestTrue(TEXT("Session"), Adapter.CreateGroundLaunchSession())) return false;
    const uint64 Hash = Adapter.GetStateHash();
    AWindSimPlaceMarkersActor* Actor = NewObject<AWindSimPlaceMarkersActor>();
    Actor->Build(Adapter);
    Actor->UpdateView(Adapter.GetTelemetry().PositionUeCm, 0.0, 0.0);
    TestEqual(TEXT("One launch and one landing"), Actor->GetMarkerCount(), 2);
    TestEqual(TEXT("The landing to aim for"), Actor->GetNearestLandingMarker(), 1);
    TestEqual(TEXT("Launch"), Actor->GetLabelText(0), FString(TEXT("DECO FFVL 1875<br>0 m")));
    TestEqual(TEXT("Landing and its distance"), Actor->GetLabelText(1), FString(TEXT("ATTERRO FFVL 1876<br>710 m")));
    TestEqual(TEXT("Only a display"), Adapter.GetStateHash(), Hash);

    if (!OpenSite(*this, TEXT("annecy-planfait"))) return true;
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    if (!TestTrue(TEXT("Session at Annecy"), Adapter.CreateGroundLaunchSession())) return false;
    Actor->Build(Adapter);
    Actor->UpdateView(Adapter.GetTelemetry().PositionUeCm, 0.0, -7000.0);
    TestEqual(TEXT("Every place of the other site"), Actor->GetMarkerCount(), Site.Launches.Num() + Site.Landings.Num());
    TestTrue(TEXT("Doussard is the nearest in the south"),
             Actor->GetLabelText(Actor->GetNearestLandingMarker()).StartsWith(TEXT("ATTERRO Doussard")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimPlanfaitTest, "WindSim.P4.Planfait", P4Flags)

bool FWindSimPlanfaitTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    if (!OpenSite(*this, TEXT("annecy-planfait"))) return true;
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();

    FWindSimSessionAdapter Adapter;
    if (!CheckPlaces(*this, Adapter)) return false;
    double Water = 0.0;
    TestTrue(TEXT("Mid-lake is in the terrain"), Adapter.QueryTerrainElevationM(-5000.0, 3000.0, Water));
    TestEqual(TEXT("and level"), Water, Site.LakeLevelM, 0.1);
    TestTrue(TEXT("Airborne start"), Adapter.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja));
    TestTrue(TEXT("High start"), Adapter.CreateHighSession());

    TArray<FString> Ids;
    for (const FWindSimRoute& Route : Adapter.GetRoutes()) Ids.Add(Route.Id);
    TestTrue(TEXT("Both lake tours"), Ids.Contains(TEXT("petit-tour-du-lac")) && Ids.Contains(TEXT("grand-tour-du-lac")));

    UWindSimVarioComponent* Vario = NewObject<UWindSimVarioComponent>();
    const double StartS = FPlatformTime::Seconds();
    Vario->RebuildTerrainCache(Adapter);
    AddInfo(FString::Printf(TEXT("Map of the site in %.2f s"), FPlatformTime::Seconds() - StartS));
    float Height = 0.0f;
    TestTrue(TEXT("The map reaches Doussard"), Vario->SampleCachedTerrainM(Site.Landings[1].EastM, Site.Landings[1].NorthM, Height));
    TestEqual(TEXT("at its height"), Height, static_cast<float>(Site.Landings[1].UpM), 5.0f);
    Vario->SetMapZoomLevel(3);
    TestEqual(TEXT("and shows the whole lake"), Vario->GetMapZoomLabel(), FString(TEXT("12 km")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimVerdonTest, "WindSim.P4.Verdon", P4Flags)

bool FWindSimVerdonTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    for (const TCHAR* SiteId : {TEXT("moustiers-verdon"), TEXT("aiguines-verdon")})
    {
        if (!OpenSite(*this, SiteId)) continue;
        const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
        TestEqual(TEXT("Four launches"), Site.Launches.Num(), 4);
        if (Site.Id == TEXT("aiguines-verdon"))
        {
            TestEqual(TEXT("The crest comes first"), Site.Launches[0].Name, FString(TEXT("Les Vernis")));
        }
        TestEqual(TEXT("The lake"), Site.LakeName, FString(TEXT("Lac de Sainte-Croix")));
        FWindSimSessionAdapter Adapter;
        if (!CheckPlaces(*this, Adapter)) return false;
        // The main launch is not the origin of the site, so every start must name its place.
        for (const bool bHigh : {false, true})
        {
            if (!TestTrue(TEXT("Start in the air"), bHigh ? Adapter.CreateHighSession()
                    : Adapter.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja))) return false;
            const FWindSimTelemetry& T = Adapter.GetTelemetry();
            TestTrue(TEXT("above the main launch"),
                     FVector2D(T.EastM - Site.Launches[0].EastM, T.NorthM - Site.Launches[0].NorthM).Size() < 60.0);
            TestTrue(TEXT("clear of the ground"), T.AltitudeMslM > Site.Launches[0].UpM + 20.0);
        }
        TestTrue(TEXT("Its routes"), Adapter.GetRoutes().Num() >= 4);
    }

    // The menu shows one place with four launches, each opening the level that has it in detail.
    const TArray<FWindSimSiteOption> All = FWindSimSiteOption::FindAll();
    const int32 Moustiers = All.IndexOfByPredicate([](const FWindSimSiteOption& S) { return S.Id == TEXT("moustiers-verdon"); });
    const int32 Aiguines = All.IndexOfByPredicate([](const FWindSimSiteOption& S) { return S.Id == TEXT("aiguines-verdon"); });
    if (!TestTrue(TEXT("Both levels"), Moustiers != INDEX_NONE && Aiguines != INDEX_NONE)) return false;
    TestEqual(TEXT("One place"), FWindSimSiteOption::PlaceHead(All, Aiguines), Moustiers);
    TestEqual(TEXT("Stands for itself"), FWindSimSiteOption::PlaceHead(All, Moustiers), Moustiers);
    TestEqual(TEXT("La Romaniere stays alone"), FWindSimSiteOption::PlaceHead(All, 0), 0);
    TArray<FString> Names[2];
    for (const int32 From : {Moustiers, Aiguines})
    {
        for (const int32 I : All[From].LaunchOrder())
        {
            const FString& Name = All[From].Launches[I].Name;
            Names[From == Aiguines].Add(Name);
            const bool bSouth = Name == TEXT("Les Vernis") || Name == TEXT("Le Puits");
            TestEqual(*FString::Printf(TEXT("Level of %s"), *Name), FWindSimSiteOption::LevelFor(All, From, I), bSouth ? Aiguines : Moustiers);
        }
    }
    TestTrue(TEXT("Same order from both levels"), Names[0] == Names[1]);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimChalvetSerrePonconTest, "WindSim.P4.ChalvetSerrePoncon", P4Flags)

bool FWindSimChalvetSerrePonconTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    if (OpenSite(*this, TEXT("saint-andre-chalvet")))
    {
        const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
        TestEqual(TEXT("Three launches at Chalvet"), Site.Launches.Num(), 3);
        TestEqual(TEXT("Lake of Castillon"), Site.LakeName, FString(TEXT("Lac de Castillon")));
        FWindSimSessionAdapter Adapter;
        if (!CheckPlaces(*this, Adapter)) return false;
        TestTrue(TEXT("Chalvet routes"), Adapter.GetRoutes().Num() >= 4);
    }
    for (const TCHAR* SiteId : {TEXT("saint-vincent-les-forts"), TEXT("dormillouse-montclar")})
    {
        if (!OpenSite(*this, SiteId)) continue;
        const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
        TestEqual(TEXT("Three launches at Serre-Poncon"), Site.Launches.Num(), 3);
        TestTrue(TEXT("Lake of Serre-Poncon"), Site.LakeName.StartsWith(TEXT("Lac de Serre-Pon")));
        FWindSimSessionAdapter Adapter;
        if (!CheckPlaces(*this, Adapter)) return false;
        TestTrue(TEXT("Serre-Poncon routes"), Adapter.GetRoutes().Num() >= 4);
    }
    const TArray<FWindSimSiteOption> All = FWindSimSiteOption::FindAll();
    const int32 StVincent = All.IndexOfByPredicate([](const FWindSimSiteOption& S) { return S.Id == TEXT("saint-vincent-les-forts"); });
    const int32 Dormillouse = All.IndexOfByPredicate([](const FWindSimSiteOption& S) { return S.Id == TEXT("dormillouse-montclar"); });
    if (!TestTrue(TEXT("Both Serre-Poncon levels"), StVincent != INDEX_NONE && Dormillouse != INDEX_NONE)) return false;
    TestEqual(TEXT("One place in menu"), FWindSimSiteOption::PlaceHead(All, Dormillouse), StVincent);
    TestEqual(TEXT("Stands for itself"), FWindSimSiteOption::PlaceHead(All, StVincent), StVincent);
    return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimSceneryFacesTest, "WindSim.P4.SceneryFaces", P4Flags)

/** Water and horizon must be drawn from above. Unreal's own floor plane tells which way that is. */
bool FWindSimSceneryFacesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const auto CountTurns = [](const TCHAR* Path, int32& Positive, int32& Negative)
    {
        Positive = Negative = 0;
        const auto* Mesh = LoadObject<UStaticMesh>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (Mesh == nullptr || Mesh->GetRenderData() == nullptr) return false;
        const FStaticMeshLODResources& Lod = Mesh->GetRenderData()->LODResources[0];
        const FPositionVertexBuffer& P = Lod.VertexBuffers.PositionVertexBuffer;
        const FIndexArrayView Index = Lod.IndexBuffer.GetArrayView();
        for (int32 I = 0; I + 2 < Index.Num(); I += 3)
        {
            const FVector3f A = P.VertexPosition(Index[I]), B = P.VertexPosition(Index[I + 1]), C = P.VertexPosition(Index[I + 2]);
            const float Z = FVector3f::CrossProduct(B - A, C - A).Z;
            Positive += Z > 0.0f;
            Negative += Z < 0.0f;
        }
        return Positive + Negative > 0;
    };
    int32 Up = 0, Down = 0;
    if (!TestTrue(TEXT("Engine plane"), CountTurns(TEXT("/Engine/BasicShapes/Plane.Plane"), Up, Down))) return false;
    TestTrue(TEXT("The plane has one side"), (Up == 0) != (Down == 0));
    const bool bUpIsPositive = Up > 0;
    for (const TCHAR* Site : {TEXT("annecy-planfait"), TEXT("moustiers-verdon"), TEXT("aiguines-verdon"),
                              TEXT("saint-andre-chalvet"), TEXT("saint-vincent-les-forts"), TEXT("dormillouse-montclar")})
    for (const TCHAR* Name : {TEXT("SM_Lake"), TEXT("SM_Horizon_0_0")})
    {
        const FString Path = FString::Printf(TEXT("/Game/Generated/Sites/%s/Far/%s.%s"), Site, Name, Name);
        if (!CountTurns(*Path, Up, Down))
        {
            AddWarning(FString::Printf(TEXT("Skipped: %s is not generated on this machine"), Name));
            continue;
        }
        TestEqual(FString::Printf(TEXT("%s triangles seen from below"), Name), bUpIsPositive ? Down : Up, 0);
    }
    // The bridge and the campsite of Galetas (P4-A15). Its mesh has sides, so only its presence and size are checked.
    for (const TCHAR* Site : {TEXT("moustiers-verdon"), TEXT("aiguines-verdon")})
    {
        const auto* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Generated/Sites/%s/Far/SM_Landmarks.SM_Landmarks"), Site));
        if (Mesh == nullptr)
        {
            AddWarning(FString::Printf(TEXT("Skipped: the landmarks of %s are not generated on this machine"), Site));
            continue;
        }
        const FVector Size = Mesh->GetBoundingBox().GetSize() / 100.0;
        TestTrue(TEXT("From the campsite to the bridge"), Size.X > 500.0 && Size.X < 1000.0 && Size.Y > 500.0 && Size.Y < 1000.0);
    }
    return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimPlanfaitMenuTest, "WindSim.P4.PlanfaitMenu", P4Flags)

bool FWindSimPlanfaitMenuTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    if (!OpenSite(*this, TEXT("annecy-planfait"))) return true;
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;
    Pawn->ActionOpenIntroPage();
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowIntroStart);
    TestTrue(TEXT("Starts at Planfait"), Pawn->GetMenuItemValue(AWindSimFlightPawn::RowIntroStart).Contains(TEXT("Planfait")));
    Pawn->ActionMenuAdjust(1);
    TestTrue(TEXT("Next launch"), Pawn->GetMenuItemValue(AWindSimFlightPawn::RowIntroStart).Contains(FWindSimSiteOption::Active().Launches[1].Name));
    Pawn->ActionMenuAdjust(-1);
    Pawn->ActionMenuAdjust(-1);
    TestTrue(TEXT("Before the first launch: high"), Pawn->GetMenuItemValue(AWindSimFlightPawn::RowIntroStart).Contains(TEXT("hauteur")));
    Pawn->ActionMenuAdjust(-1);
    Pawn->ActionMenuAdjust(-1);
    TestEqual(TEXT("The last launch faces east"), Pawn->GetAerologySettings().BreezeFromDeg, 110.0f);
    Pawn->ActionSelectRoute(3);
    TestEqual(TEXT("A route goes back to the main launch"), FWindSimSiteOption::ActiveLaunchIndex(), 0);
    TestEqual(TEXT("and its wind"), Pawn->GetAerologySettings().BreezeFromDeg, 260.0f);
    Pawn->SetMenuSelectedIndex(AWindSimFlightPawn::RowIntroThermalMode);
    for (int32 I = 0; I < 10; ++I)
    {
        Pawn->ActionMenuAdjust(I < 5 ? 1 : -1);
        TestTrue(TEXT("Mode Free stays away"), Pawn->GetAerologySettings().ThermalMode != EWindSimThermalMode::Free);
    }
    for (const TCHAR* Name : {TEXT("calm-morning"), TEXT("spring-thermal"), TEXT("strong-ridge")})
    {
        // As in WindSim.P3.ScenarioPresets: the menu and the command line fly the same day.
        FWindSimAerologySettings Settings;
        FString Wind;
        const FString Path = FWindSimSessionAdapter::GetPresetScenarioPath(Name);
        TestTrue(TEXT("Conditions"), FWindSimSessionAdapter::LoadScenarioConditions(Path, Settings));
        TestTrue(TEXT("Wind"), FWindSimSessionAdapter::LoadScenarioWindJson(Path, Wind));
        Settings.AdaptToActiveSite();
        FWindSimSessionAdapter Menu, File;
        TestTrue(TEXT("Menu"), Menu.CreateGroundLaunchSession() && Menu.ApplyCustomAerology(Settings));
        TestTrue(TEXT("File"), File.CreateFromScenarioFile(Path, EWindSimSportMode::Paragliding, EWindSimWindMode::Soaring));
        for (const FVector& P : {FVector(0, 0, 1100), FVector(1000, 700, 1900), FVector(-6000, -3000, 1500)})
        {
            FVector A, B;
            TestTrue(TEXT("Both have a wind"), Menu.QueryWindEnuMs(P.X, P.Y, P.Z, A) && File.QueryWindEnuMs(P.X, P.Y, P.Z, B));
            TestTrue(*FString::Printf(TEXT("%s: same wind (%s, %s)"), Name, *A.ToString(), *B.ToString()), A.Equals(B, 0.01));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimForestFileTest, "WindSim.P4.ForestFile", P4Flags)

bool FWindSimForestFileTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    TArray<uint8> Bytes;
    const auto Put = [&Bytes](const auto Value) { Bytes.Append(reinterpret_cast<const uint8*>(&Value), sizeof(Value)); };
    Bytes.Append(reinterpret_cast<const uint8*>("WSFT"), 4);
    for (const uint32 V : {1u, 2u, 1u}) Put(V);
    for (const float V : {-650.0f, 100.0f, 650.0f}) Put(V);
    for (const uint32 V : {0u, 0u, 0u, 1u}) Put(V); // The only plant is in the second cell
    for (const uint16 V : {uint16(65535 / 2), uint16(0), uint16(20000)}) Put(V);
    for (const uint8 V : {uint8(80), uint8(60), uint8(2), uint8(64), uint8(0), uint8(0)}) Put(V);

    const FString Path = TempFile(TEXT("p4-forest.bin"));
    FFileHelper::SaveArrayToFile(Bytes, *Path);
    FWindSimForestFile Forest;
    TestTrue(TEXT("Loads"), Forest.Load(Path));
    TArray<FWindSimForestFile::FPlant> Plants;
    Forest.ReadCell(0, Plants);
    TestEqual(TEXT("The first cell is empty"), Plants.Num(), 0);
    Forest.ReadCell(1, Plants);
    if (TestEqual(TEXT("One plant"), Plants.Num(), 1))
    {
        TestTrue(TEXT("in the middle of the south edge"), Plants[0].EnuM.Equals(FVector(325.0, 100.0, 1000.0), 0.01));
        TestEqual(TEXT("20 m"), Plants[0].HeightM, 20.0f);
        TestEqual(TEXT("3 m crown"), Plants[0].RadiusM, 3.0f, 1.0e-4f);
        TestEqual(TEXT("Conifer"), Plants[0].Species, 2);
        TestEqual(TEXT("Quarter turn"), Plants[0].YawDeg, 90.0f);
    }
    Bytes.SetNum(Bytes.Num() - 1);
    FFileHelper::SaveArrayToFile(Bytes, *Path);
    TestFalse(TEXT("A cut file is refused"), Forest.Load(Path));
    IFileManager::Get().Delete(*Path);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimSettingsFileTest, "WindSim.P4.SavedSettings", P4Flags)

bool FWindSimSettingsFileTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FString Path = TempFile(TEXT("p4-settings.json"));
    FWindSimSavedSettings A;
    A.SiteId = TEXT("annecy-planfait");
    A.LaunchName = TEXT("Forclaz");
    A.Start = EWindSimStartKind::High;
    A.GliderId = TEXT("wing");
    A.bFemalePilot = A.bStartDirect = A.bAudioMuted = true;
    A.bRotorAlert = A.bFullScreen = false;
    A.Aerology.BreezeSpeedMs = 6.5f;
    A.Aerology.BreezeFromDeg = 275.0f;
    A.Aerology.Month = 4;
    A.Aerology.ThermalMode = EWindSimThermalMode::Living;
    A.Aerology.DaySeed = 42;
    A.Aerology.bRotors = false;
    TestTrue(TEXT("Saved"), A.Save(Path));
    TestTrue(TEXT("Saved again over the first"), A.Save(Path));
    FWindSimSavedSettings B;
    TestTrue(TEXT("Loaded"), FWindSimSavedSettings::Load(Path, B));
    TestEqual(TEXT("Every choice comes back"), B.ToJson(), A.ToJson());

    FFileHelper::SaveStringToFile(A.ToJson().Left(60), *Path);
    AddExpectedError(TEXT("is not a settings file"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Half a file is refused"), FWindSimSavedSettings::Load(Path, B));
    TestEqual(TEXT("and changes nothing"), B.ToJson(), A.ToJson());
    IFileManager::Get().Delete(*Path);
    TestFalse(TEXT("No file, first run"), FWindSimSavedSettings::Load(Path, B));

    const FWindSimSavedSettings Defaults;
    TestTrue(TEXT("A strange value"), FWindSimSavedSettings::FromJson(
        TEXT("{\"version\":1,\"start\":9,\"site\":3,\"air\":{\"wind_ms\":900,\"month\":0,\"thermal_mode\":-4,\"wind_from_deg\":90}}"), B));
    TestTrue(TEXT("keeps the default"), B.Start == EWindSimStartKind::Launch);
    TestEqual(TEXT("Wind"), B.Aerology.BreezeSpeedMs, Defaults.Aerology.BreezeSpeedMs);
    TestEqual(TEXT("Month"), B.Aerology.Month, Defaults.Aerology.Month);
    TestEqual(TEXT("The good value stays"), B.Aerology.BreezeFromDeg, 90.0f);
    TestFalse(TEXT("A later version is refused"), FWindSimSavedSettings::FromJson(TEXT("{\"version\":2}"), B));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimPlaceLevelsTest, "WindSim.P4.PlaceLevels", P4Flags)

/** Two levels of one place: the launch that is chosen picks the level that has it in detail. */
bool FWindSimPlaceLevelsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    FWindSimSiteOption::SetActive(FWindSimSiteOption::MakeRomaniereDefault());
    FWindSimSiteOption North;
    North.Id = North.ScenarioPrefix = TEXT("x-north");
    North.DisplayName = TEXT("X North");
    North.PlaceId = TEXT("x");
    North.PlaceName = TEXT("X");
    North.bPlaceMain = true;
    North.bFar = true;
    FWindSimSiteOption South = North;
    South.Id = South.ScenarioPrefix = TEXT("x-south");
    South.DisplayName = TEXT("X South");
    South.bPlaceMain = false;
    // The same two launches, 9 km apart, each in the frame of its level.
    North.Launches = {{TEXT("Up"), 0.0, 0.0, 950.0, 270.0f, 270.0f}, {TEXT("Down"), 0.0, -9000.0, 900.0, 250.0f, 250.0f}};
    South.Launches = {{TEXT("Down"), 0.0, 0.0, 900.0, 250.0f, 250.0f}, {TEXT("Up"), 0.0, 9000.0, 950.0, 270.0f, 270.0f}};
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;
    // South first, as in the folder of the sites.
    Pawn->SetAvailableSites({FWindSimSiteOption::MakeRomaniereDefault(), South, North});
    Pawn->ActionOpenIntroPage();
    Pawn->ActionSelectSite(2);
    FWindSimAerologySettings Air = Pawn->GetAerologySettings();
    Air.BreezeSpeedMs = 4.5f;
    Pawn->ApplyAerologySettings(Air);

    Pawn->ActionSelectLaunch(1);
    TestEqual(TEXT("The level of the southern launch"), Pawn->GetSelectedSite().Id, South.Id);
    TestEqual(TEXT("with that launch"), Pawn->GetSelectedLaunch().Name, FString(TEXT("Down")));
    TestEqual(TEXT("its wind"), Pawn->GetAerologySettings().BreezeFromDeg, 250.0f);
    TestEqual(TEXT("and the chosen speed"), Pawn->GetAerologySettings().BreezeSpeedMs, 4.5f);
    Pawn->ActionSelectLaunch(1);
    TestEqual(TEXT("Back north"), Pawn->GetSelectedSite().Id, North.Id);
    TestEqual(TEXT("to its launch"), Pawn->GetSelectedLaunch().Name, FString(TEXT("Up")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimStartPageSitesTest, "WindSim.P4.StartPageSites", P4Flags)

bool FWindSimStartPageSitesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FSiteScope Scope;
    FWindSimSiteOption::SetActive(FWindSimSiteOption::MakeRomaniereDefault());
    // Made here, so that the test runs without the data of any other site.
    FWindSimSiteOption Hill;
    Hill.Id = Hill.ScenarioPrefix = TEXT("x-hill");
    Hill.DisplayName = TEXT("X Hill");
    Hill.bFar = true;
    Hill.Launches = {{TEXT("Top"), 0.0, 0.0, 950.0, 270.0f, 290.0f}, {TEXT("East"), 100.0, 0.0, 900.0, 90.0f, 90.0f}};
    AWindSimFlightPawn* Pawn = NewObject<AWindSimFlightPawn>();
    if (!TestTrue(TEXT("Session"), Pawn->GetSessionAdapter().CreateGroundLaunchSession())) return false;
    Pawn->SetAvailableSites({FWindSimSiteOption::MakeRomaniereDefault(), Hill});
    Pawn->ActionOpenIntroPage();
    for (int32 Row = 0; Row < AWindSimFlightPawn::IntroMenuItemCount; ++Row)
    {
        TestFalse(TEXT("Every row has a label and a value"), Pawn->GetMenuItemLabel(Row).IsEmpty() || Pawn->GetMenuItemValue(Row).IsEmpty());
    }
    FWindSimAerologySettings Home = Pawn->GetAerologySettings();
    Home.BreezeSpeedMs = 5.5f;
    Home.BreezeFromDeg = 200.0f;
    Pawn->ApplyAerologySettings(Home);

    Pawn->ActionSelectSite(1);
    TestEqual(TEXT("The other site is selected"), Pawn->GetSelectedSite().Id, Hill.Id);
    TestFalse(TEXT("but not loaded"), Pawn->IsSelectedSiteLoaded());
    TestEqual(TEXT("The simulation stays on its own site"), FWindSimSiteOption::Active().Id, FString(TEXT("romaniere-barres-rouges")));
    TestEqual(TEXT("The wind suits the first launch"), Pawn->GetAerologySettings().BreezeFromDeg, 290.0f);
    Pawn->ActionSelectLaunch(1);
    TestEqual(TEXT("The second launch"), Pawn->GetSelectedLaunch().Name, FString(TEXT("East")));
    TestEqual(TEXT("and its wind"), Pawn->GetAerologySettings().BreezeFromDeg, 90.0f);
    TestEqual(TEXT("The loaded site keeps its launch"), FWindSimSiteOption::ActiveLaunchIndex(), 0);
    Pawn->ActionSelectStart(EWindSimStartKind::High);
    const FWindSimSavedSettings Saved = Pawn->CaptureSettings();
    TestEqual(TEXT("Saved by name"), Saved.LaunchName, FString(TEXT("East")));

    Pawn->ActionSelectSite(0);
    TestTrue(TEXT("Back"), Pawn->IsSelectedSiteLoaded());
    TestEqual(TEXT("The loaded site has its wind again"), Pawn->GetAerologySettings().BreezeFromDeg, 200.0f);
    TestEqual(TEXT("and speed"), Pawn->GetAerologySettings().BreezeSpeedMs, 5.5f);

    Pawn->ApplySettings(Saved);
    TestEqual(TEXT("The next run finds the same choices"), Pawn->CaptureSettings().ToJson(), Saved.ToJson());
    FWindSimSavedSettings Before = Saved;
    Before.LaunchWindFromDeg = Before.Aerology.BreezeFromDeg = 60.0f;
    Pawn->ApplySettings(Before);
    TestEqual(TEXT("The usual wind follows a corrected launch"), Pawn->GetAerologySettings().BreezeFromDeg, 90.0f);
    Before.Aerology.BreezeFromDeg = 45.0f;
    Pawn->ApplySettings(Before);
    TestEqual(TEXT("A chosen wind stays"), Pawn->GetAerologySettings().BreezeFromDeg, 45.0f);
    Before.LaunchWindFromDeg = -1.0f;
    Pawn->ApplySettings(Before);
    TestEqual(TEXT("A file from before gets the wind of the launch"), Pawn->GetAerologySettings().BreezeFromDeg, 90.0f);
    FWindSimSavedSettings Gone = Saved;
    Gone.SiteId = TEXT("deleted-site");
    Gone.LaunchName = TEXT("nowhere");
    Pawn->ActionSelectSite(0);
    Pawn->ApplySettings(Gone);
    TestTrue(TEXT("A site that left this machine selects no other"), Pawn->IsSelectedSiteLoaded());
    Gone.SiteId = Hill.Id;
    Pawn->ApplySettings(Gone);
    TestEqual(TEXT("A launch that left gives the main one"), Pawn->GetSelectedLaunchIndex(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimRegionMapTest, "WindSim.P4.RegionMap", P4Flags)

bool FWindSimRegionMapTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    // Reference positions from PROJ (EPSG:4326 to EPSG:2154).
    struct FKnown { const TCHAR* Name; double Lat, Lon, East, North; };
    for (const FKnown& K : {FKnown{TEXT("La Romaniere"), 43.7021, 4.9854, 860056.85, 6291242.14},
                            FKnown{TEXT("Planfait"), 45.86, 6.22, 949770.05, 6534020.18},
                            FKnown{TEXT("Marseille"), 43.2965, 5.3698, 892390.22, 6247035.26},
                            FKnown{TEXT("Nice"), 43.7031, 7.2661, 1043782.80, 6298629.99}})
    {
        const FVector2D P = AWindSimRegionMap::ToLambert93(K.Lat, K.Lon);
        TestEqual(K.Name, P.X, K.East, 1.0);
        TestEqual(K.Name, P.Y, K.North, 1.0);
    }
    const FVector Marseille = AWindSimRegionMap::ToMapCm(43.2965, 5.3698, 0.0);
    const FVector Annecy = AWindSimRegionMap::ToMapCm(45.86, 6.22, 0.0);
    TestTrue(TEXT("East is +X, north is -Y"), Annecy.X > Marseille.X && Annecy.Y < Marseille.Y);
    for (const FWindSimSiteOption& Site : FWindSimSiteOption::FindAll())
    {
        const FVector2D P = AWindSimRegionMap::ToLambert93(Site.LatitudeDeg, Site.LongitudeDeg);
        TestTrue(*FString::Printf(TEXT("%s is on the map"), *Site.Id),
                 P.X > AWindSimRegionMap::WestM && P.X < AWindSimRegionMap::WestM + AWindSimRegionMap::SpanM &&
                 P.Y > AWindSimRegionMap::SouthM && P.Y < AWindSimRegionMap::SouthM + AWindSimRegionMap::SpanM);
    }
    // The whole map keeps every place between the panels of the main menu.
    const TArray<FVector> Places = {Marseille, Annecy, AWindSimRegionMap::ToMapCm(43.76, 6.25, 1500.0)};
    const FBox2D Free(FVector2D(-0.34, -0.84), FVector2D(0.20, 0.60));
    constexpr double TanX = 0.4245, TanY = TanX * 9.0 / 16.0, PitchDeg = 62.0;
    FVector Focus;
    double DistanceCm = 0.0;
    AWindSimRegionMap::FrameCm(Places, PitchDeg, TanX, TanY, Free, Focus, DistanceCm);
    const FRotator Look(-PitchDeg, -90.0, 0.0);
    for (const FVector& Place : Places)
    {
        const FVector At = Look.UnrotateVector(Place - (Focus - Look.Vector() * DistanceCm));
        TestTrue(TEXT("Between the panels"), Free.ExpandBy(0.01).IsInside(FVector2D(At.Y / (At.X * TanX), At.Z / (At.X * TanY))));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimRotorAlertTest, "WindSim.P4.RotorAlert", P4Flags)

bool FWindSimRotorAlertTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using EDanger = EWindSimRotorDanger;
    TestTrue(TEXT("Calm"), FWindSimRotorAlert::Classify(0.05, 0.05, 0.6) == EDanger::None);
    TestTrue(TEXT("Ahead"), FWindSimRotorAlert::Classify(0.0, 0.3, 0.0) == EDanger::Ahead);
    TestTrue(TEXT("Inside"), FWindSimRotorAlert::Classify(0.2, 0.0, 0.0) == EDanger::Inside);
    TestTrue(TEXT("Strong"), FWindSimRotorAlert::Classify(0.45, 0.0, 0.0) == EDanger::Severe);
    TestTrue(TEXT("Folded"), FWindSimRotorAlert::Classify(0.2, 0.0, 0.3) == EDanger::Severe);

    // Behind the crest of La Romaniere, where the relief drops by only some 20 m.
    const FSiteScope Scope;
    FWindSimSiteOption::SetActive(FWindSimSiteOption::MakeRomaniereDefault());
    FWindSimAerologySettings Day;
    Day.BreezeSpeedMs = 5.5f;
    Day.BreezeFromDeg = 180.0f;
    FWindSimSessionAdapter Plain, Watched;
    for (FWindSimSessionAdapter* A : {&Plain, &Watched})
    {
        if (!TestTrue(TEXT("Session"), A->CreateAirborneSession(EWindSimWindMode::RidgeWindNinja) && A->ApplyCustomAerology(Day))) return false;
    }
    FWindSimLeeRotor Lee, Windward;
    TestTrue(TEXT("Rotor model"), Watched.QueryLeeRotor(150.0, 330.0, Lee) && Watched.QueryLeeRotor(0.0, -150.0, Windward));
    TestTrue(*FString::Printf(TEXT("Rollers behind the crest (%.2f)"), Lee.Intensity), Lee.Intensity >= FWindSimRotorAlert::InsideIntensity);
    TestTrue(*FString::Printf(TEXT("none in front of it (%.2f)"), Windward.Intensity), Windward.Intensity < FWindSimRotorAlert::InsideIntensity);

    FWindSimTelemetry T = Watched.GetTelemetry();
    T.FlightPhase = EWindSimFlightPhase::Airborne;
    T.EastM = 150.0;
    T.NorthM = 180.0;
    T.AltitudeMslM = Lee.GroundM + 25.0;
    T.AttitudeUe = FQuat(FRotator(0.0, -90.0, 0.0)); // North, with the wind towards the lee side
    T.AirspeedMs = 10.0;
    T.AmbientWindEastMs = 0.0;
    T.AmbientWindNorthMs = 5.5;
    T.TurbulenceIntensity = 0.0;
    const FWindSimRotorAlert Ahead = FWindSimRotorAlert::Compute(T, Watched);
    TestTrue(TEXT("The pilot is warned before the lee side"), Ahead.Danger == EDanger::Ahead && Ahead.AheadS > 0.0f);
    TestTrue(TEXT("in words"), Ahead.GetText().Contains(TEXT("DEVANT")));
    T.AltitudeMslM = Lee.TopM + 400.0;
    TestTrue(TEXT("Not far above it"), FWindSimRotorAlert::Compute(T, Watched).Danger == EDanger::None);
    T.FlightPhase = EWindSimFlightPhase::PreLaunch;
    TestTrue(TEXT("Not on the ground"), FWindSimRotorAlert::Compute(T, Watched).Danger == EDanger::None);

    // The coils and the alert only read. The coils belong to the air, which has its own button.
    AWindSimAerologyActor* Aero = NewObject<AWindSimAerologyActor>();
    const FWindSimControlInput Hands;
    for (int32 I = 0; I < 20; ++I)
    {
        TestTrue(TEXT("Step"), Plain.StepExactTicks(50, Hands) && Watched.StepExactTicks(50, Hands));
        if (I == 0) Aero->RebuildFromSession(Watched);
        else Aero->AdvanceFlow(Watched);
        FWindSimRotorAlert::Compute(Watched.GetTelemetry(), Watched);
    }
    TestTrue(TEXT("Coils are drawn with the air"), Aero->GetRollerCount() > 0);
    TestEqual(TEXT("Same replay hash"), Watched.GetStateHash(), Plain.GetStateHash());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWindSimLandingAndCrashVisualsTest, "WindSim.P4.LandingAndCrashVisuals", P4Flags)

bool FWindSimLandingAndCrashVisualsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // 1. Seated VR on the ground keeps the pilot's eyes at standing height so boots never sink underground.
    const FRotator Flat(0.0, 25.0, 0.0);
    const FVector SeatedGround = Flat.RotateVector(AWindSimFlightPawn::ComputeHarnessOffsetCm(Flat, 0.0, true));
    const FVector SeatedFlight = Flat.RotateVector(AWindSimFlightPawn::ComputeHarnessOffsetCm(Flat, 40.0, true));
    TestTrue(TEXT("Seated VR ground eye height matches standing height"),
             SeatedGround.Equals(FVector(0.0, 0.0, AWindSimFlightPawn::PilotStandingEyeHeightCm), 0.01));
    TestTrue(TEXT("Seated VR eye height stays constant across takeoff"), SeatedGround.Equals(SeatedFlight, 0.01));

    const FVector StandingAnkle = UWindSimHarnessComponent::ComputeAnkleTargetCm(
        -1.0f, true, false, 0.0f, 0.0f, 0.0f, -72.0f, 0.0f, 0.0f, false);
    // Boot sole extends ~7.9 cm below ankle.
    const double SoleAboveGroundCm = SeatedGround.Z + StandingAnkle.Z - 7.9;
    TestTrue(TEXT("Standing boot sole stays above ground in seated VR"), SoleAboveGroundCm >= 0.0 && SoleAboveGroundCm < 3.0);

    // 2. Running stride has realistic forward/back excursion and monotonic phase even at large SimTimeS.
    const FVector StrideFwd = UWindSimHarnessComponent::ComputeAnkleTargetCm(
        -1.0f, true, false, 0.0f, 0.0f, 0.0f, -72.0f, 5.5f, HALF_PI, false);
    const FVector StrideBack = UWindSimHarnessComponent::ComputeAnkleTargetCm(
        -1.0f, true, false, 0.0f, 0.0f, 0.0f, -72.0f, 5.5f, -HALF_PI, false);
    TestTrue(TEXT("Running stride spans at least 60 cm at 5.5 m/s"), (StrideFwd.X - StrideBack.X) >= 60.0);

    UWindSimHarnessComponent* Harness = NewObject<UWindSimHarnessComponent>();
    float PrevPhase = -1.0f;
    for (int32 Step = 0; Step < 20; ++Step)
    {
        const float SimT = 200.0f + Step * 0.05f;
        const float SpeedMs = FMath::Max(0.5f, 6.0f - Step * 0.25f);
        Harness->UpdateHarnessState(0.0f, 0.0f, 0.0f, EWindSimFlightPhase::LandingRun,
                                    FVector(12, -34, 18), FVector(12, 34, 18), false, SpeedMs, SimT);
        const float Phase = Harness->GetLastStridePhase();
        if (Step > 0)
        {
            TestTrue(TEXT("Decelerating stride phase advances monotonically even after a long flight"),
                     Phase > PrevPhase && (Phase - PrevPhase) < 1.0f);
        }
        PrevPhase = Phase;
    }
    TestTrue(TEXT("Running bob is active during landing run"), Harness->GetLastRunningBobCm() >= 0.0f);

    // 3. Crashed leg pose differs from standing and stays above ground when rolled onto the pilot's side.
    const FVector CrashLeft = UWindSimHarnessComponent::ComputeAnkleTargetCm(
        -1.0f, true, false, 0.0f, 0.0f, 0.0f, -72.0f, 0.0f, 0.0f, true);
    const FVector CrashRight = UWindSimHarnessComponent::ComputeAnkleTargetCm(
        1.0f, true, false, 0.0f, 0.0f, 0.0f, -72.0f, 0.0f, 0.0f, true);
    TestTrue(TEXT("Crashed legs are bent/sprawled rather than standing"),
             FVector::Dist(CrashLeft, StandingAnkle) > 20.0 && FVector::Dist(CrashLeft, CrashRight) > 20.0);
    const FQuat FallenRot = FRotator(-12.0f, 0.0f, 78.0f).Quaternion();
    TestTrue(TEXT("Fallen pilot legs stay above ground"),
             AWindSimFlightPawn::PilotFallenEyeHeightCm + FallenRot.RotateVector(CrashLeft).Z > 0.0 &&
             AWindSimFlightPawn::PilotFallenEyeHeightCm + FallenRot.RotateVector(CrashRight).Z > 0.0);

    // 4. Canopy stays overhead during landing run-out and collapses to the ground when landed or crashed.
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };
    AActor* Actor = World->SpawnActor<AActor>();
    UWindSimCanopyComponent* Canopy = NewObject<UWindSimCanopyComponent>(Actor);
    Actor->SetRootComponent(Canopy);
    Canopy->RegisterComponent();
    TArray<float> FlatGround;
    FlatGround.Init(0.0f, UWindSimCanopyComponent::GroundRows * UWindSimCanopyComponent::GroundColumns);
    Canopy->SetGroundCm(AWindSimFlightPawn::PilotStandingEyeHeightCm, FlatGround);
    Canopy->UpdateVisualState(0.5f, 0.5f, 0.0f, EWindSimFlightPhase::LandingRun, 1.0f, 0.0f, 0.0f);
    const FVector OverheadLe = Canopy->GetLeadingEdgeCm();
    Canopy->UpdateVisualState(0.0f, 0.0f, 0.0f, EWindSimFlightPhase::Landed, 0.0f, -90.0f, 0.0f);
    const FVector LandedLe = Canopy->GetLeadingEdgeCm();
    Canopy->UpdateVisualState(0.0f, 0.0f, 0.0f, EWindSimFlightPhase::Crashed, 0.0f, -90.0f, 0.0f);
    const FVector CrashedLe = Canopy->GetLeadingEdgeCm();
    TestTrue(TEXT("Wing stays high overhead while running out"), OverheadLe.Z > 450.0);
    TestTrue(TEXT("Landed wing collapses down to the ground behind the pilot"),
             LandedLe.Z < -100.0 && LandedLe.X < -300.0);
    TestTrue(TEXT("Crashed wing collapses onto the ground"),
             CrashedLe.Z < -100.0 && CrashedLe.X < -300.0);

    return true;
}

#endif // WITH_AUTOMATION_TESTS
