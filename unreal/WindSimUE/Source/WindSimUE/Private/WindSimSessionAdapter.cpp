#include "WindSimSessionAdapter.h"

#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WindSimCoord.h"
#include "WindSimLanguage.h"
#include "WindSimUE.h"

#if WINDSIM_WITH_LIBWINDSIM
#include "windsim/capi/windsim.h"
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 2)
#define WINDSIM_HAS_CAPI_V02 1
#else
#define WINDSIM_HAS_CAPI_V02 0
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 3)
#define WINDSIM_HAS_CAPI_V03 1
#else
#define WINDSIM_HAS_CAPI_V03 0
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 5)
#define WINDSIM_HAS_CAPI_V05 1
#else
#define WINDSIM_HAS_CAPI_V05 0
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 6)
#define WINDSIM_HAS_CAPI_V06 1
#else
#define WINDSIM_HAS_CAPI_V06 0
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 7)
#define WINDSIM_HAS_CAPI_V07 1
#else
#define WINDSIM_HAS_CAPI_V07 0
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 8)
#define WINDSIM_HAS_CAPI_V08 1
#else
#define WINDSIM_HAS_CAPI_V08 0
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 9)
#define WINDSIM_HAS_CAPI_V09 1
#else
#define WINDSIM_HAS_CAPI_V09 0
#endif

#if WINDSIM_WITH_LIBWINDSIM && defined(WINDSIM_API_VERSION_MINOR) && (WINDSIM_API_VERSION_MINOR >= 11)
#define WINDSIM_HAS_CAPI_V011 1
#else
#define WINDSIM_HAS_CAPI_V011 0
#endif

FWindSimSessionAdapter::FWindSimSessionAdapter() = default;

FWindSimSessionAdapter::~FWindSimSessionAdapter()
{
    DestroySession();
}

FString FWindSimSessionAdapter::GetScenarioPath(const TCHAR* Name)
{
    return FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("scenarios"),
                           FString::Printf(TEXT("%s-%s.json"), *FWindSimSiteOption::Active().ScenarioPrefix, Name));
}

FString FWindSimSessionAdapter::GetRidgeScenarioPath()
{
    return GetScenarioPath(TEXT("p1-ridge"));
}

FString FWindSimSessionAdapter::GetUniformScenarioPath()
{
    return GetScenarioPath(TEXT("p1-uniform"));
}

FString FWindSimSessionAdapter::GetGroundLaunchScenarioPath()
{
    return GetScenarioPath(TEXT("p2-launch-to-landing"));
}

FString FWindSimSessionAdapter::GetPracticeScenarioPath()
{
    return GetScenarioPath(TEXT("p2-practice"));
}

FString FWindSimSessionAdapter::GetSoaringScenarioPath()
{
    return GetScenarioPath(TEXT("p2-soaring"));
}

FString FWindSimSessionAdapter::GetPresetScenarioPath(const TCHAR* Name, const FWindSimSiteOption* Site)
{
    return FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("scenarios"),
                           FString::Printf(TEXT("%s-p3-%s.json"), *(Site ? *Site : FWindSimSiteOption::Active()).ScenarioPrefix, Name));
}

FString FWindSimSessionAdapter::GetSiteThermalFilePath()
{
    return FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"), FWindSimSiteOption::Active().Id,
                           TEXT("thermal"), TEXT("thermals.json"));
}

FString FWindSimSessionAdapter::GetSiteRoutesFilePath()
{
    return FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"), FWindSimSiteOption::Active().Id,
                           TEXT("sports"), TEXT("paragliding"), TEXT("routes.json"));
}

FString FWindSimSessionAdapter::GetSiteLakeFilePath(const FWindSimSiteOption* Site)
{
    return FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"), (Site ? *Site : FWindSimSiteOption::Active()).Id,
                           TEXT("terrain"), TEXT("lake.json"));
}

bool FWindSimSessionAdapter::LoadScenarioConditions(const FString& ScenarioPath, FWindSimAerologySettings& Out)
{
    FString Text;
    TSharedPtr<FJsonObject> Root;
    const TSharedPtr<FJsonObject>* Found = nullptr;
    if (!FFileHelper::LoadFileToString(Text, *ScenarioPath) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid() ||
        !Root->TryGetObjectField(TEXT("conditions"), Found) || Found == nullptr || !Found->IsValid())
    {
        return false;
    }
    const FJsonObject& C = **Found;
    double Breeze = 0.0, From = 0.0, Hour = 0.0;
    FWindSimAerologySettings S;
    FString Weather;
    static const TCHAR* WeatherIds[] = {TEXT("clear"), TEXT("scattered_cumulus"), TEXT("partly_cloudy"),
                                        TEXT("overcast"), TEXT("strong_wind")};
    int32 WeatherIndex = INDEX_NONE;
    if (C.TryGetStringField(TEXT("weather"), Weather))
    {
        for (int32 I = 0; I < UE_ARRAY_COUNT(WeatherIds); ++I)
        {
            if (Weather == WeatherIds[I]) WeatherIndex = I;
        }
    }
    if (WeatherIndex == INDEX_NONE || !C.TryGetNumberField(TEXT("breeze_ms"), Breeze) ||
        !C.TryGetNumberField(TEXT("from_deg"), From) || !C.TryGetNumberField(TEXT("hour"), Hour) ||
        !C.TryGetNumberField(TEXT("instability_level"), S.InstabilityLevel) ||
        !C.TryGetNumberField(TEXT("month"), S.Month) ||
        !C.TryGetNumberField(TEXT("turbulence_mode"), S.TurbulenceMode))
    {
        return false;
    }
    S.BreezeSpeedMs = static_cast<float>(Breeze);
    S.BreezeFromDeg = static_cast<float>(From);
    S.TimeOfDayHours = static_cast<float>(Hour);
    S.Weather = static_cast<EWindSimWeatherCondition>(WeatherIndex);
    Out = S;
    return true;
}

bool FWindSimSessionAdapter::LoadScenarioWindJson(const FString& ScenarioPath, FString& OutWindJson)
{
    FString Text;
    TSharedPtr<FJsonObject> Root;
    if (!FFileHelper::LoadFileToString(Text, *ScenarioPath) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
    {
        return false;
    }
    const TSharedPtr<FJsonObject>* Wind = nullptr;
    if (!Root->TryGetObjectField(TEXT("wind"), Wind) || Wind == nullptr || !Wind->IsValid())
    {
        return false;
    }
    OutWindJson.Reset();
    const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutWindJson);
    return FJsonSerializer::Serialize(Wind->ToSharedRef(), Writer);
}

FString FWindSimSessionAdapter::GetRidgeWindJson()
{
    const FWindSimSiteOption& Site = FWindSimSiteOption::Active();
    if (Site.WsgridFile.IsEmpty())
    {
        // The computed library of the site (P4-B1) where it was made, else the synthetic field of the ridge scenario.
        FString Library;
        if (FPaths::FileExists(FPaths::Combine(WindSimCoord::GetRepoRootDir(), TEXT("sites"), Site.Id, TEXT("wind/library.json"))) &&
            LoadScenarioWindJson(GetScenarioPath(TEXT("p4-wind-library")), Library))
        {
            return Library;
        }
        FString Synthetic;
        LoadScenarioWindJson(GetRidgeScenarioPath(), Synthetic);
        return Synthetic;
    }
    FString WsgridPath = FPaths::Combine(
        WindSimCoord::GetRepoRootDir(), TEXT("sites"), Site.Id, TEXT("wind"), Site.WsgridFile);
    WsgridPath.ReplaceInline(TEXT("\\"), TEXT("/"));
    return FString::Printf(
        TEXT("{\"type\":\"gridded\",\"wsgrid\":\"%s\",\"from_deg\":180.0,\"speed_ms\":6.0}"),
        *WsgridPath);
}

FString FWindSimSessionAdapter::GetUniformWindJson()
{
    FString Json;
    if (FWindSimSiteOption::Active().bFar && LoadScenarioWindJson(GetUniformScenarioPath(), Json))
    {
        return Json;
    }
    return TEXT("{\"type\":\"uniform\",\"from_deg\":180.0,\"speed_ms\":6.0}");
}

bool FWindSimSessionAdapter::CreateAirborneSession(EWindSimWindMode InitialWindMode)
{
    // The P1 airborne comparison retains its two equal-speed cases.
    if (InitialWindMode == EWindSimWindMode::Soaring)
    {
        InitialWindMode = EWindSimWindMode::RidgeWindNinja;
    }
    const FString Path = (InitialWindMode == EWindSimWindMode::RidgeWindNinja)
        ? GetRidgeScenarioPath()
        : GetUniformScenarioPath();

    if (FPaths::FileExists(Path))
    {
        return CreateFromScenarioFile(Path, EWindSimSportMode::Paragliding, InitialWindMode);
    }

    if (FWindSimSiteOption::Active().bFar)
    {
        LastError = FString::Printf(TEXT("Scenario not found: %s"), *Path);
        return false;
    }

    // Fallback inline scenario if scenario file is not yet on disk
    FString ManifestPath = FPaths::Combine(
        WindSimCoord::GetRepoRootDir(), TEXT("sites"), TEXT("romaniere-barres-rouges"), TEXT("manifest.json"));
    ManifestPath.ReplaceInline(TEXT("\\"), TEXT("/"));
    FString EquipPath = FPaths::Combine(
        WindSimCoord::GetRepoRootDir(), TEXT("equipment"), TEXT("paragliding"), TEXT("generic-en-b-p0.json"));
    EquipPath.ReplaceInline(TEXT("\\"), TEXT("/"));

    const FString WindJson = (InitialWindMode == EWindSimWindMode::RidgeWindNinja)
        ? GetRidgeWindJson()
        : GetUniformWindJson();

    const FString InlineJson = FString::Printf(
        TEXT("{\"sport_id\":\"paragliding\",\"start_mode\":\"airborne\","
             "\"site\":{\"id\":\"romaniere-barres-rouges\",\"manifest\":\"%s\"},"
             "\"equipment\":{\"id\":\"generic-en-b-p0\",\"file\":\"%s\",\"pilot_harness_mass_kg\":85.0},"
             "\"simulation\":{\"tick_rate_hz\":1000,\"integrator\":\"rk4\",\"stop_on_touchdown\":true,\"seed\":20261220},"
             "\"wind\":%s,"
             "\"initial_state\":{\"position_m\":[0.0,-40.0,275.0],\"heading_deg\":90.0,\"pitch_deg\":0.0,\"roll_deg\":0.0,\"airspeed_ms\":10.5}}"),
        *ManifestPath, *EquipPath, *WindJson);

    return CreateFromScenarioJson(InlineJson, EWindSimSportMode::Paragliding, InitialWindMode);
}

bool FWindSimSessionAdapter::CreateHighSession()
{
    const FString Path = GetScenarioPath(TEXT("p3-high"));
    if (!CreateFromScenarioFile(Path, EWindSimSportMode::Paragliding, EWindSimWindMode::Uniform))
    {
        return false;
    }
    Telemetry.bHighStart = true;
    return true;
}

bool FWindSimSessionAdapter::CreateGroundLaunchSession(EWindSimWindMode InitialWindMode)
{
    const FString Path = InitialWindMode == EWindSimWindMode::Soaring ? GetSoaringScenarioPath()
        : InitialWindMode == EWindSimWindMode::Uniform               ? GetPracticeScenarioPath()
                                                                      : GetGroundLaunchScenarioPath();
    if (!FPaths::FileExists(Path))
    {
        LastError = FString::Printf(TEXT("P2 ground-launch scenario not found: %s"), *Path);
        return false;
    }

    if (!CreateFromScenarioFile(Path, EWindSimSportMode::Paragliding, InitialWindMode))
    {
        return false;
    }

    // Label the practice field from its scenario values, for the HUD.
    PracticeWindLabel = TEXT("Practice (synthetic uniform)");
    FString PracticeJson;
    TSharedPtr<FJsonObject> PracticeWind;
    const TArray<TSharedPtr<FJsonValue>>* Velocity = nullptr;
    if (LoadScenarioWindJson(GetPracticeScenarioPath(), PracticeJson) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PracticeJson), PracticeWind) &&
        PracticeWind.IsValid() && PracticeWind->TryGetArrayField(TEXT("velocity_enu"), Velocity) &&
        Velocity != nullptr && Velocity->Num() == 3)
    {
        const double East = (*Velocity)[0]->AsNumber();
        const double North = (*Velocity)[1]->AsNumber();
        PracticeWindLabel = FString::Printf(TEXT("Practice (%.1f m/s, %+.2f m/s lift)"),
                                            FMath::Sqrt(East * East + North * North), (*Velocity)[2]->AsNumber());
    }

    GroundStartWind = InitialWindMode;
    Telemetry.bGroundLaunchStart = true;
    CaptureSnapshot(true);
    return true;
}

bool FWindSimSessionAdapter::CreateDriftPointSession()
{
    // §3.2 test fixture: zero paragliding assumptions, driven through the exact same host adapter.
    const FString DriftJson = TEXT(
        "{\"sport_id\":\"test.drift_point\","
        "\"start_mode\":\"airborne\","
        "\"tick_rate_hz\":1000,"
        "\"has_terrain\":true,\"terrain_height_m\":0.0,"
        "\"wind\":{\"type\":\"uniform\",\"from_deg\":270.0,\"speed_ms\":6.0},"
        "\"initial_position\":[0.0,-40.0,275.0],"
        "\"initial_velocity\":[0.0,0.0,0.0]}");

    return CreateFromScenarioJson(DriftJson, EWindSimSportMode::DriftPoint, EWindSimWindMode::Uniform);
}

bool FWindSimSessionAdapter::CreateFromScenarioFile(
    const FString& ScenarioFilePath, EWindSimSportMode Mode, EWindSimWindMode WindMode)
{
#if WINDSIM_WITH_LIBWINDSIM
    const bool bEquipment = !EquipmentOverrideFilePath.IsEmpty() && FPaths::FileExists(EquipmentOverrideFilePath);
    const bool bOtherLaunch = FWindSimSiteOption::ActiveLaunchIndex() != 0;
    if (Mode == EWindSimSportMode::Paragliding && (bEquipment || bOtherLaunch))
    {
        FString Text;
        TSharedPtr<FJsonObject> Root;
        if (FFileHelper::LoadFileToString(Text, *ScenarioFilePath) &&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) &&
            Root.IsValid())
        {
            auto ResolveFieldPath = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
            {
                if (!Obj.IsValid()) return;
                FString Val;
                if (Obj->TryGetStringField(Key, Val) && !Val.IsEmpty() && FPaths::IsRelative(Val))
                {
                    FString Full = FPaths::ConvertRelativePathToFull(
                        FPaths::Combine(WindSimCoord::GetRepoRootDir(), Val));
                    Full.ReplaceInline(TEXT("\\"), TEXT("/"));
                    Obj->SetStringField(Key, Full);
                }
            };

            const TSharedPtr<FJsonObject>* SiteObj = nullptr;
            if (Root->TryGetObjectField(TEXT("site"), SiteObj) && SiteObj != nullptr)
            {
                ResolveFieldPath(*SiteObj, TEXT("manifest"));
            }
            const TSharedPtr<FJsonObject>* WindObj = nullptr;
            if (Root->TryGetObjectField(TEXT("wind"), WindObj) && WindObj != nullptr)
            {
                ResolveFieldPath(*WindObj, TEXT("wsgrid"));
            }

            const TSharedPtr<FJsonObject>* Start = nullptr;
            const TArray<TSharedPtr<FJsonValue>>* Pos = nullptr;
            FString StartMode;
            if (bOtherLaunch && Root->TryGetStringField(TEXT("start_mode"), StartMode) &&
                StartMode == TEXT("ground_launch") && Root->TryGetObjectField(TEXT("initial_state"), Start) &&
                Start != nullptr && (*Start)->TryGetArrayField(TEXT("position_m"), Pos))
            {
                const FWindSimPlace& Launch = FWindSimSiteOption::ActiveLaunch();
                (*Start)->SetArrayField(TEXT("position_m"),
                                        {MakeShared<FJsonValueNumber>(Launch.EastM), MakeShared<FJsonValueNumber>(Launch.NorthM),
                                         MakeShared<FJsonValueNumber>(Launch.UpM)});
                (*Start)->SetNumberField(TEXT("heading_deg"), Launch.HeadingDeg);
            }

            TSharedPtr<FJsonObject> EquipObj;
            const TSharedPtr<FJsonObject>* ExistingEquip = nullptr;
            if (Root->TryGetObjectField(TEXT("equipment"), ExistingEquip) && ExistingEquip != nullptr && ExistingEquip->IsValid())
            {
                EquipObj = *ExistingEquip;
            }
            else
            {
                EquipObj = MakeShared<FJsonObject>();
                Root->SetObjectField(TEXT("equipment"), EquipObj);
            }
            if (bEquipment)
            {
                FString NormalizedEquip = EquipmentOverrideFilePath;
                NormalizedEquip.ReplaceInline(TEXT("\\"), TEXT("/"));
                EquipObj->SetStringField(TEXT("id"), EquipmentOverrideId.IsEmpty() ? TEXT("custom-glider") : EquipmentOverrideId);
                EquipObj->SetStringField(TEXT("file"), NormalizedEquip);
            }
            else
            {
                ResolveFieldPath(EquipObj, TEXT("file"));
            }

            FString PatchedJson;
            const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&PatchedJson);
            if (FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
            {
                return CreateFromScenarioJson(PatchedJson, Mode, WindMode);
            }
        }
    }

#if WINDSIM_HAS_CAPI_V02
    FTCHARToUTF8 FileUtf8(*ScenarioFilePath);
    ws_session_t* NewSession = nullptr;
    const ws_status_t Status = ws_session_create_from_file(
        WINDSIM_API_VERSION_MAJOR, FileUtf8.Get(), &NewSession);
    if (Status != WS_OK || NewSession == nullptr)
    {
        // Keep the current session so a failed switch never leaves nothing to fly.
        LastError = UTF8_TO_TCHAR(ws_last_error());
        UE_LOG(LogWindSimUE, Error, TEXT("ws_session_create_from_file(%s) failed: %s"), *ScenarioFilePath, *LastError);
        return false;
    }

    AdoptSession(NewSession, Mode, WindMode);
    FFileHelper::LoadFileToString(SessionScenario, *ScenarioFilePath);
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimSessionAdapter: Created session from %s (hash=0x%016llX)"),
           *ScenarioFilePath, Telemetry.StateHash);
    return true;
#else
    FString JsonStr;
    if (!FFileHelper::LoadFileToString(JsonStr, *ScenarioFilePath))
    {
        LastError = FString::Printf(TEXT("Failed to read scenario file: %s"), *ScenarioFilePath);
        return false;
    }
    return CreateFromScenarioJson(JsonStr, Mode, WindMode);
#endif
#else
    (void)ScenarioFilePath; (void)Mode; (void)WindMode;
    LastError = TEXT("Free Flight Lab built without libwindsim");
    return false;
#endif
}

void FWindSimSessionAdapter::AdoptSession(ws_session* NewSession, EWindSimSportMode Mode, EWindSimWindMode WindMode)
{
    DestroySession();
    Session = NewSession;
    Telemetry = FWindSimTelemetry();
    Telemetry.SportMode = Mode;
    Telemetry.WindMode = WindMode;
    Telemetry.SportId = (Mode == EWindSimSportMode::DriftPoint) ? TEXT("test.drift_point") : TEXT("paragliding");
    AccumulatorS = 0.0;
    CaptureSnapshot(true);

    const FString Wanted = Routes.IsValidIndex(SelectedRoute) ? Routes[SelectedRoute].Id : FString();
    Routes.Reset();
    SelectedRoute = INDEX_NONE;
    const FString RoutesPath = GetSiteRoutesFilePath();
    if (Mode == EWindSimSportMode::Paragliding && FPaths::FileExists(RoutesPath) && LoadRoutes(RoutesPath))
    {
        SelectRoute(Routes.IndexOfByPredicate([&](const FWindSimRoute& R) { return R.Id == Wanted; }));
    }
}

bool FWindSimSessionAdapter::CreateFromScenarioJson(
    const FString& ScenarioJson, EWindSimSportMode Mode, EWindSimWindMode WindMode)
{
#if WINDSIM_WITH_LIBWINDSIM
    FTCHARToUTF8 JsonUtf8(*ScenarioJson);
    ws_session_t* NewSession = nullptr;
    const ws_status_t Status = ws_session_create(WINDSIM_API_VERSION_MAJOR, JsonUtf8.Get(), &NewSession);
    if (Status != WS_OK || NewSession == nullptr)
    {
        LastError = UTF8_TO_TCHAR(ws_last_error());
        UE_LOG(LogWindSimUE, Error, TEXT("ws_session_create failed: %s"), *LastError);
        return false;
    }

    AdoptSession(NewSession, Mode, WindMode);
    SessionScenario = ScenarioJson;
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimSessionAdapter: Created %s session (hash=0x%016llX)"),
           *Telemetry.SportId, Telemetry.StateHash);
    return true;
#else
    (void)ScenarioJson; (void)Mode; (void)WindMode;
    LastError = TEXT("Free Flight Lab built without libwindsim");
    return false;
#endif
}

void FWindSimSessionAdapter::DestroySession()
{
    EndTrace();
    SessionScenario.Reset();
    SessionWind.Reset();
    bReplaying = false;
#if WINDSIM_WITH_LIBWINDSIM
    if (Session != nullptr)
    {
        ws_session_destroy(Session);
        Session = nullptr;
    }
#endif
    Telemetry.bValid = false;
    AccumulatorS = 0.0;
}

void FWindSimSessionAdapter::SetEquipmentOverride(const FString& GliderId, const FString& EquipmentJsonPath)
{
    EquipmentOverrideId = GliderId;
    EquipmentOverrideFilePath = EquipmentJsonPath;
}

bool FWindSimSessionAdapter::ResetSession()
{
#if WINDSIM_WITH_LIBWINDSIM
    if (Session == nullptr)
    {
        return false;
    }
    // A live wind change preserves the current flight path. A restart also
    // restores the selected scenario's launch bearing and replay identity.
    if (Telemetry.bGroundLaunchStart && Telemetry.WindMode != GroundStartWind)
    {
        return CreateGroundLaunchSession(Telemetry.WindMode);
    }
    if (bReplaying)
    {
        LastError = TEXT("A replay cannot be reset: start a flight or the replay again");
        return false;
    }
    EndTrace();
    const ws_status_t Status = ws_session_reset(Session);
    if (Status != WS_OK)
    {
        LastError = UTF8_TO_TCHAR(ws_last_error());
        UE_LOG(LogWindSimUE, Error, TEXT("ws_session_reset failed: %s"), *LastError);
        return false;
    }
    AccumulatorS = 0.0;
    Telemetry.OverrunCount = 0;
    CaptureSnapshot(true);
    return true;
#else
    return false;
#endif
}

bool FWindSimSessionAdapter::SetWindMode(EWindSimWindMode NewWindMode)
{
#if WINDSIM_WITH_LIBWINDSIM && WINDSIM_HAS_CAPI_V02
    if (Session == nullptr)
    {
        return false;
    }
    // Ground starts take the training fields from their scenarios. The WindNinja case and the
    // airborne uniform case keep the P1 equal-speed pair.
    FString WindJson;
    if (NewWindMode == EWindSimWindMode::RidgeWindNinja)
    {
        WindJson = GetRidgeWindJson();
    }
    else if (NewWindMode == EWindSimWindMode::Soaring || Telemetry.bGroundLaunchStart)
    {
        const FString Path = NewWindMode == EWindSimWindMode::Soaring ? GetSoaringScenarioPath() : GetPracticeScenarioPath();
        if (!LoadScenarioWindJson(Path, WindJson))
        {
            LastError = FString::Printf(TEXT("Cannot read the wind block of %s"), *Path);
            UE_LOG(LogWindSimUE, Error, TEXT("SetWindMode: %s"), *LastError);
            return false;
        }
    }
    else
    {
        WindJson = GetUniformWindJson();
    }
    return SetWindJson(WindJson, NewWindMode);
#else
    (void)NewWindMode;
    LastError = TEXT("ws_session_set_wind requires libwindsim C API v0.2.0+");
    return false;
#endif
}

FString FWindSimAerologySettings::GetMonthLabel(int32 Month1To12)
{
    const TCHAR* Months[12] = {
        WsTr(TEXT("Janvier"), TEXT("January")), WsTr(TEXT("Fevrier"), TEXT("February")), WsTr(TEXT("Mars"), TEXT("March")), WsTr(TEXT("Avril"), TEXT("April")),
        WsTr(TEXT("Mai"), TEXT("May")), WsTr(TEXT("Juin"), TEXT("June")), WsTr(TEXT("Juillet"), TEXT("July")), WsTr(TEXT("Aout"), TEXT("August")),
        WsTr(TEXT("Septembre"), TEXT("September")), WsTr(TEXT("Octobre"), TEXT("October")), WsTr(TEXT("Novembre"), TEXT("November")), WsTr(TEXT("Decembre"), TEXT("December"))
    };
    const int32 Idx = FMath::Clamp(Month1To12, 1, 12) - 1;
    return FString(Months[Idx]);
}

FString FWindSimAerologySettings::GetWeatherLabel(EWindSimWeatherCondition Condition)
{
    switch (Condition)
    {
        case EWindSimWeatherCondition::Clear:            return WsTr(TEXT("Grand Soleil (Ciel clair)"), TEXT("Full sun (clear sky)"));
        case EWindSimWeatherCondition::ScatteredCumulus: return WsTr(TEXT("Cumulus (Beau thermique)"), TEXT("Cumulus (good thermals)"));
        case EWindSimWeatherCondition::PartlyCloudy:     return WsTr(TEXT("Voile / Passages nuageux"), TEXT("Hazy / Passing clouds"));
        case EWindSimWeatherCondition::Overcast:         return WsTr(TEXT("Couvert / Nuageux"), TEXT("Overcast / Cloudy"));
        case EWindSimWeatherCondition::MistralStrong:    return WsTr(TEXT("Mistral / Dynamique fort"), TEXT("Mistral / Strong ridge lift"));
        default:                                         return WsTr(TEXT("Cumulus (Beau thermique)"), TEXT("Cumulus (good thermals)"));
    }
}

float FWindSimAerologySettings::GetSeasonThermalFactor(int32 Month1To12)
{
    const int32 Clamped = FMath::Clamp(Month1To12, 1, 12);
    const float Angle = 2.0f * PI * static_cast<float>(Clamped - 1) / 12.0f;
    // Peak insolation in June/July (~0.96..1.00), winter trough in Dec/Jan (~0.45..0.49).
    return 0.725f - 0.275f * FMath::Cos(Angle);
}

float FWindSimAerologySettings::GetWeatherThermalFactor(EWindSimWeatherCondition Condition)
{
    switch (Condition)
    {
        case EWindSimWeatherCondition::Clear:            return 1.00f;
        case EWindSimWeatherCondition::ScatteredCumulus: return 1.05f;
        case EWindSimWeatherCondition::PartlyCloudy:     return 0.72f;
        case EWindSimWeatherCondition::Overcast:         return 0.30f;
        case EWindSimWeatherCondition::MistralStrong:    return 0.90f;
        default:                                         return 1.00f;
    }
}

float FWindSimAerologySettings::GetWeatherTurbulenceFactor(EWindSimWeatherCondition Condition)
{
    switch (Condition)
    {
        case EWindSimWeatherCondition::Clear:            return 1.00f;
        case EWindSimWeatherCondition::ScatteredCumulus: return 1.00f;
        case EWindSimWeatherCondition::PartlyCloudy:     return 0.85f;
        case EWindSimWeatherCondition::Overcast:         return 0.65f;
        case EWindSimWeatherCondition::MistralStrong:    return 1.25f;
        default:                                         return 1.00f;
    }
}

FString FWindSimAerologySettings::GetThermalModeLabel(EWindSimThermalMode Mode)
{
    switch (Mode)
    {
        case EWindSimThermalMode::Stable:  return WsTr(TEXT("Stable (parcours)"), TEXT("Stable (routes)"));
        case EWindSimThermalMode::Living:  return WsTr(TEXT("Vivant"), TEXT("Lively"));
        case EWindSimThermalMode::Engaged: return WsTr(TEXT("Engage"), TEXT("Strong"));
        case EWindSimThermalMode::Random:  return WsTr(TEXT("Aleatoire"), TEXT("Random"));
        default:                           return WsTr(TEXT("Libre"), TEXT("Free"));
    }
}

FString FWindSimAerologySettings::GetIntensityLabel(int32 Level)
{
    return Level <= 0 ? WsTr(TEXT("Legere"), TEXT("Light")) : Level == 1 ? WsTr(TEXT("Normale"), TEXT("Normal")) : WsTr(TEXT("Forte"), TEXT("Strong"));
}

void FWindSimAerologySettings::SelectThermalMode(EWindSimThermalMode Mode)
{
    ThermalMode = Mode;
    if (Mode == EWindSimThermalMode::Free)
    {
        return;
    }
    TurbulenceMode = Mode == EWindSimThermalMode::Stable ? 0 : Mode == EWindSimThermalMode::Engaged ? 2 : 1;
    // Thermals need sun and unstable air, and their cumulus shows where they are.
    InstabilityLevel = FMath::Max(InstabilityLevel, 2);
    TimeOfDayHours = FMath::Clamp(TimeOfDayHours, 12.0f, 17.0f);
    Weather = EWindSimWeatherCondition::ScatteredCumulus;
    if (Mode == EWindSimThermalMode::Stable)
    {
        // The wind the routes are rated for (tools.routes).
        BreezeSpeedMs = 2.5f;
        BreezeFromDeg = FWindSimSiteOption::ActiveLaunch().WindFromDeg;
    }
}

FWindSimAerologySettings FWindSimAerologySettings::ForActiveSite()
{
    return ForSite(FWindSimSiteOption::Active(), FWindSimSiteOption::ActiveLaunch());
}

FWindSimAerologySettings FWindSimAerologySettings::ForSite(const FWindSimSiteOption& Site, const FWindSimPlace& Launch)
{
    FWindSimAerologySettings S;
    if (Site.bFar)
    {
        S.SelectThermalMode(EWindSimThermalMode::Stable);
        S.BreezeFromDeg = Launch.WindFromDeg;
    }
    return S;
}

void FWindSimAerologySettings::ClampRanges()
{
    DaySeed = FMath::Clamp(DaySeed, 1, 999);
    BreezeSpeedMs = FMath::Clamp(BreezeSpeedMs, 0.0f, 12.5f);
    BreezeFromDeg = FMath::Fmod(BreezeFromDeg + 360.0f, 360.0f);
    InstabilityLevel = FMath::Clamp(InstabilityLevel, 0, 4);
    Month = FMath::Clamp(Month, 1, 12);
    TimeOfDayHours = FMath::Clamp(TimeOfDayHours, 7.0f, 20.0f);
    TurbulenceMode = FMath::Clamp(TurbulenceMode, 0, 2);
}

void FWindSimAerologySettings::AdaptToActiveSite()
{
    AdaptToSite(FWindSimSiteOption::Active());
}

void FWindSimAerologySettings::AdaptToSite(const FWindSimSiteOption& Site)
{
    if (Site.bFar && ThermalMode == EWindSimThermalMode::Free)
    {
        ThermalMode = EWindSimThermalMode::Living;
    }
}

FString FWindSimAerologySettings::DescribeDay() const
{
    // Saved with the route results and compared: always in French, whatever the language of the game.
    const FWindSimLanguageScope French(EWindSimLanguage::French);
    // The breeze and the realistic slope lift are named only when on: results saved before they existed still compare.
    return FString::Printf(TEXT("%s, %s, jour %d, mois %d, %.1fh, %.1f m/s %.0f deg, meteo %d, instab %d, effets %d%d%d%d%s%s"),
                           *GetThermalModeLabel(ThermalMode), *GetIntensityLabel(TurbulenceMode), DaySeed, Month,
                           TimeOfDayHours, BreezeSpeedMs, BreezeFromDeg, static_cast<int32>(Weather), InstabilityLevel,
                           bThermals ? 1 : 0, bGusts ? 1 : 0, bTurbulence ? 1 : 0, bRotors ? 1 : 0,
                           bLakeBreeze ? TEXT(", brises") : TEXT(""), bRealisticSlopeLift ? TEXT(", pente realiste") : TEXT(""));
}

FString FWindSimSessionAdapter::BuildCustomAerologyWindJson(const FWindSimAerologySettings& Settings)
{
    FString Breeze;
    if (Settings.bLakeBreeze && FPaths::FileExists(GetSiteLakeFilePath()))
    {
        // Sun drives it: the season and the sky weaken it like the thermals (estimate).
        const float Strength = FMath::Clamp(FWindSimAerologySettings::GetSeasonThermalFactor(Settings.Month) *
                                                FWindSimAerologySettings::GetWeatherThermalFactor(Settings.Weather), 0.0f, 1.0f);
        Breeze = FString::Printf(TEXT("\"breeze\":{\"lake\":\"terrain/lake.json\",\"hour\":%.2f,\"month\":%d,\"latitude_deg\":%.3f,\"strength\":%.3f},"),
                                 FMath::Clamp(Settings.TimeOfDayHours, 6.0f, 21.0f), FMath::Clamp(Settings.Month, 1, 12),
                                 FWindSimSiteOption::Active().LatitudeDeg, Strength);
    }
    // The values of the realistic one belong to the simulation, which checks them against WindNinja.
    const TCHAR* Slope = Settings.bRealisticSlopeLift
        ? TEXT("\"slope_lift\":\"realistic\",")
        : TEXT("\"slope\":{\"upwind_m\":100.0,\"downwind_m\":20.0,\"gain\":2.5,\"min\":-0.35,\"max\":0.72,\"decay_height_m\":165.0},");
    const float SpeedMs = FMath::Clamp(Settings.BreezeSpeedMs, 0.0f, 15.0f);
    const float FromDeg = FMath::Fmod(Settings.BreezeFromDeg + 360.0f, 360.0f);
    const float BaseInstability = Settings.bThermals
        ? FMath::Clamp(static_cast<float>(Settings.InstabilityLevel) * 0.25f, 0.0f, 1.0f) : 0.0f;
    const float SeasonFactor = FWindSimAerologySettings::GetSeasonThermalFactor(Settings.Month);
    const float WeatherThermFactor = FWindSimAerologySettings::GetWeatherThermalFactor(Settings.Weather);
    const float Instability = FMath::Clamp(BaseInstability * SeasonFactor * WeatherThermFactor, 0.0f, 1.0f);
    const float Hour = FMath::Clamp(Settings.TimeOfDayHours, 6.0f, 21.0f);
    // Rollers off removes both the coils and the turbulent zone behind the relief.
    const TCHAR* Rotors = Settings.bRotors ? TEXT("") : TEXT("\"rotors\":false,");
    if (Settings.ThermalMode != EWindSimThermalMode::Free)
    {
        // The simulation sets gusts, turbulence and rollers from the intensity. Only a switch
        // that is off overrides it.
        static const TCHAR* Intensity[] = {TEXT("light"), TEXT("normal"), TEXT("strong")};
        FString Thermals;
        if (Settings.bThermals)
        {
            static const TCHAR* Predictability[] = {TEXT("steady"), TEXT("living"), TEXT("erratic"), TEXT("random")};
            Thermals = FString::Printf(
                TEXT("\"thermals\":{%s\"predictability\":\"%s\",\"month\":%d,\"seed\":%d},"),
                FPaths::FileExists(GetSiteThermalFilePath()) ? TEXT("\"file\":\"thermal/thermals.json\",") : TEXT(""),
                Predictability[FMath::Clamp(static_cast<int32>(Settings.ThermalMode) - 1, 0, 3)],
                FMath::Clamp(Settings.Month, 1, 12), FMath::Max(Settings.DaySeed, 0));
        }
        return FString::Printf(
            TEXT("{%s\"type\":\"synthetic_soaring\",\"from_deg\":%.2f,\"speed_ms\":%.3f,\"intensity\":\"%s\",%s"
                 "\"airmass_instability\":%.3f,\"time_of_day_hours\":%.2f,"
                 "\"diurnal_scaling_enabled\":true,\"wind_coupled_thermal_lean\":true,\"surface_layer\":true,%s%s%s"
                 "%s"
                 "\"thermal\":{\"center_enu_m\":[-180.0,-80.0],\"reference_alt_m\":250.0,\"radius_m\":88.0,"
                 "\"mean_ms\":0.0,\"variation_ms\":0.0}}"),
            *Breeze, FromDeg, SpeedMs, Intensity[FMath::Clamp(Settings.TurbulenceMode, 0, 2)], *Thermals, Instability, Hour,
            Settings.bGusts ? TEXT("") : TEXT("\"gusts_enabled\":false,"),
            Settings.bTurbulence ? TEXT("") : TEXT("\"turbulence_enabled\":false,"), Rotors, Slope);
    }

    const bool bTurbOn = Settings.TurbulenceMode > 0 && Settings.bTurbulence;
    const float BaseTurbScale = (Settings.TurbulenceMode == 1) ? 0.50f : 1.00f;
    const float TurbScale = FMath::Clamp(
        BaseTurbScale * FWindSimAerologySettings::GetWeatherTurbulenceFactor(Settings.Weather), 0.0f, 1.40f);
    const float GustRatio = (Settings.Weather == EWindSimWeatherCondition::MistralStrong) ? 0.14f
        : (Settings.Weather == EWindSimWeatherCondition::Overcast) ? 0.06f : 0.09f;
    const bool bGusts = Settings.TurbulenceMode == 2 && Settings.bGusts;
    const float SpeedVar = bGusts ? FMath::Min(1.5f, SpeedMs * GustRatio) : 0.0f;

    return FString::Printf(
        TEXT("{%s\"type\":\"synthetic_soaring\","
             "\"from_deg\":%.2f,\"speed_ms\":%.3f,\"speed_variation_ms\":%.3f,\"speed_cycle_s\":52.36,"
             "\"airmass_instability\":%.3f,\"time_of_day_hours\":%.2f,"
             "\"diurnal_scaling_enabled\":true,\"wind_coupled_thermal_lean\":true,"
             "\"surface_layer\":true,\"lee_rotor\":true,%s"
             "\"turbulence_enabled\":%s,\"turbulence_scale\":%.2f,"
             "\"gusts_enabled\":%s,\"gust_factor\":0.28,\"wind_direction_shift_deg\":12.0,\"gust_cycle_s\":19.0,"
             "%s"
             "\"thermal\":{\"center_enu_m\":[-180.0,-80.0],\"reference_alt_m\":250.0,\"radius_m\":88.0,"
             "\"mean_ms\":0.0,\"variation_ms\":0.0,\"cycle_s\":69.81,\"drift_ratio\":0.5,\"decay_height_m\":1050.0}}"),
        *Breeze, FromDeg, SpeedMs, SpeedVar, Instability, Hour, Rotors,
        bTurbOn ? TEXT("true") : TEXT("false"), TurbScale,
        bGusts ? TEXT("true") : TEXT("false"), Slope);
}

bool FWindSimSessionAdapter::ApplyCustomAerology(const FWindSimAerologySettings& Settings)
{
#if WINDSIM_WITH_LIBWINDSIM && WINDSIM_HAS_CAPI_V02
    if (Session == nullptr)
    {
        return false;
    }
    const FString WindJson = BuildCustomAerologyWindJson(Settings);
    return SetWindJson(WindJson, EWindSimWindMode::Soaring);
#else
    (void)Settings;
    return false;
#endif
}

bool FWindSimSessionAdapter::SetWindJson(const FString& WindJson, EWindSimWindMode Mode)
{
#if WINDSIM_WITH_LIBWINDSIM && WINDSIM_HAS_CAPI_V02
    if (Session == nullptr || bReplaying)
    {
        return false; // A replay brings its own air
    }
    FTCHARToUTF8 WindUtf8(*WindJson);
    if (ws_session_set_wind(Session, WindUtf8.Get()) != WS_OK)
    {
        LastError = UTF8_TO_TCHAR(ws_last_error());
        UE_LOG(LogWindSimUE, Error, TEXT("ws_session_set_wind failed: %s"), *LastError);
        return false;
    }
    SessionWind = WindJson;
    if (TraceWriter.IsOpen()) TraceWriter.Wind(Telemetry.Tick, static_cast<int32>(Mode), WindJson);
    Telemetry.WindMode = Mode;
    CaptureSnapshot(false);
    return true;
#else
    (void)WindJson; (void)Mode;
    return false;
#endif
}

void FWindSimSessionAdapter::BeginTrace()
{
    if (bTraceStarted || bReplaying || TraceFolder.IsEmpty() || SessionScenario.IsEmpty() ||
        Telemetry.SportMode != EWindSimSportMode::Paragliding || Telemetry.Tick != 0)
    {
        return;
    }
    bTraceStarted = true; // One attempt: a full disk must not cost a try at every frame
    FWindSimTraceHeader H;
    H.SiteId = FWindSimSiteOption::Active().Id;
    H.Scenario = SessionScenario;
    H.SettingsJson = TraceSettings;
    H.Glider = TraceGlider;
    H.bGroundLaunch = Telemetry.bGroundLaunchStart;
    H.bHighStart = Telemetry.bHighStart;
    H.WindMode = static_cast<int32>(Telemetry.WindMode);
#if WINDSIM_WITH_LIBWINDSIM
    uint32_t Major = 0, Minor = 0, Patch = 0;
    ws_api_version(&Major, &Minor, &Patch);
    H.App = FString::Printf(TEXT("libwindsim %u.%u.%u"), Major, Minor, Patch);
#endif
    if (!TraceWriter.Open(TraceFolder, H)) return;
    if (!SessionWind.IsEmpty()) TraceWriter.Wind(0, H.WindMode, SessionWind);
    NextSampleTick = Telemetry.TickRateHz;
}

void FWindSimSessionAdapter::SampleTrace()
{
    if (!TraceWriter.IsOpen() || Telemetry.Tick < NextSampleTick) return;
    NextSampleTick = Telemetry.Tick + Telemetry.TickRateHz;
    TraceWriter.Sample(Telemetry.Tick, Telemetry.StateHash, FVector(Telemetry.EastM, Telemetry.NorthM, Telemetry.UpM),
                       Telemetry.VarioMs, Telemetry.AirspeedMs, static_cast<int32>(Telemetry.FlightPhase));
    // A crash of the program loses a few seconds at most.
    if (Telemetry.Tick / Telemetry.TickRateHz % 5 == 0) TraceWriter.Flush();
}

void FWindSimSessionAdapter::EndTrace()
{
    if (TraceWriter.IsOpen())
    {
        static const TCHAR* Outcomes[] = {TEXT("none"), TEXT("soft"), TEXT("hard"), TEXT("crash")};
        TraceWriter.End(Telemetry.Tick, Telemetry.StateHash, Outcomes[static_cast<int32>(Telemetry.LandingOutcome) & 3]);
    }
    bTraceStarted = false;
}

bool FWindSimSessionAdapter::StartReplay(const FString& TracePath)
{
    FWindSimTrace Trace;
    if (!FWindSimTrace::Load(TracePath, Trace, LastError))
    {
        return false;
    }
    if (Trace.Header.SiteId != FWindSimSiteOption::Active().Id)
    {
        LastError = FString::Printf(TEXT("The trace was flown at %s"), *Trace.Header.SiteId);
        return false;
    }
    // Paths inside a scenario file are relative to the root of the installation.
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FWindSimTrace::FromPortable(Trace.Header.Scenario)), Root) || !Root.IsValid())
    {
        LastError = TEXT("The scenario of the trace is damaged");
        return false;
    }
    Root->SetStringField(TEXT("base_dir"), WindSimCoord::GetRepoRootDir().Replace(TEXT("\\"), TEXT("/")));
    FString Scenario;
    FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Scenario));
    if (!CreateFromScenarioJson(Scenario, EWindSimSportMode::Paragliding, static_cast<EWindSimWindMode>(Trace.Header.WindMode)))
    {
        return false;
    }
    Replay = MoveTemp(Trace);
    bReplaying = true;
    ReplayNext = ReplayChecks = ReplayMismatches = 0;
    ReplayPayload.Reset();
    GroundStartWind = Telemetry.WindMode;
    Telemetry.bGroundLaunchStart = Replay.Header.bGroundLaunch;
    Telemetry.bHighStart = Replay.Header.bHighStart;
    if (!StepReplay(0)) // The wind of the start
    {
        bReplaying = false;
        return false;
    }
    CaptureSnapshot(true);
    return true;
}

bool FWindSimSessionAdapter::StepReplay(uint64 NumTicks)
{
#if WINDSIM_WITH_LIBWINDSIM && WINDSIM_HAS_CAPI_V02
    uint64 Tick = Telemetry.Tick;
    const uint64 Target = FMath::Min(Tick + NumTicks, FMath::Max(Tick, Replay.LastTick()));
    while (true)
    {
        for (; Replay.Events.IsValidIndex(ReplayNext) && Replay.Events[ReplayNext].Tick <= Tick; ++ReplayNext)
        {
            const FWindSimTraceEvent& E = Replay.Events[ReplayNext];
            if (E.Kind == FWindSimTraceEvent::EKind::Command)
            {
                ReplayPayload = E.Payload;
                ReplaySchema = E.Value;
            }
            else if (E.Kind == FWindSimTraceEvent::EKind::Wind)
            {
                if (ws_session_set_wind(Session, FTCHARToUTF8(*FWindSimTrace::FromPortable(E.WindJson)).Get()) != WS_OK)
                {
                    LastError = UTF8_TO_TCHAR(ws_last_error());
                    UE_LOG(LogWindSimUE, Error, TEXT("Replay: %s"), *LastError);
                    return false;
                }
                Telemetry.WindMode = static_cast<EWindSimWindMode>(E.Value);
            }
            else
            {
                uint64_t Hash = 0;
                ws_session_state_hash(Session, &Hash);
                ++ReplayChecks;
                if (Hash != E.Hash && ReplayMismatches++ == 0)
                {
                    UE_LOG(LogWindSimUE, Warning, TEXT("Replay differs from the flight from t=%.1f s"), Tick * FixedDtS);
                }
            }
        }
        if (Tick >= Target) return true;
        const uint64 Next = Replay.Events.IsValidIndex(ReplayNext) ? FMath::Min(Target, Replay.Events[ReplayNext].Tick) : Target;
        ws_command_t Cmd{};
        Cmd.sport_id = "paragliding";
        Cmd.schema_version = static_cast<uint32_t>(ReplaySchema);
        Cmd.data = ReplayPayload.GetData();
        Cmd.size = ReplayPayload.Num();
        if (ws_session_step(Session, Next - Tick, ReplayPayload.IsEmpty() ? nullptr : &Cmd) != WS_OK)
        {
            LastError = UTF8_TO_TCHAR(ws_last_error());
            UE_LOG(LogWindSimUE, Error, TEXT("Replay: %s"), *LastError);
            return false;
        }
        Tick = Next;
    }
#else
    (void)NumTicks;
    return false;
#endif
}

bool FWindSimSessionAdapter::ToggleWindMode()
{
    EWindSimWindMode Next = EWindSimWindMode::Uniform;
    if (Telemetry.WindMode == EWindSimWindMode::Uniform)
    {
        Next = EWindSimWindMode::RidgeWindNinja;
    }
    else if (Telemetry.bGroundLaunchStart && Telemetry.WindMode == EWindSimWindMode::RidgeWindNinja)
    {
        Next = EWindSimWindMode::Soaring;
    }
    if (Telemetry.bGroundLaunchStart && Telemetry.FlightPhase == EWindSimFlightPhase::PreLaunch)
    {
        return CreateGroundLaunchSession(Next);
    }
    return SetWindMode(Next);
}

void FWindSimSessionAdapter::AdvanceFrame(double DeltaSeconds, const FWindSimControlInput& Input)
{
    if (Session == nullptr)
    {
        return;
    }

    const double ClampedDelta = FMath::Clamp(DeltaSeconds, 0.0, 0.1);
    AccumulatorS += ClampedDelta;

    const double MaxBudgetS = static_cast<double>(MaxTicksPerFrame) * FixedDtS;
    if (AccumulatorS > MaxBudgetS)
    {
        // Bounded catch-up: report overrun without changing dt (AGENTS.md §10 / design §4.3)
        AccumulatorS = MaxBudgetS;
        ++Telemetry.OverrunCount;
    }

    const uint64 TicksToStep = static_cast<uint64>(FMath::FloorToDouble(AccumulatorS / FixedDtS));
    if (TicksToStep > 0)
    {
        PrevPosUeCm = CurrPosUeCm;
        PrevAttitudeUe = CurrAttitudeUe;

        StepInternal(TicksToStep, Input);
        LastStepTicks = TicksToStep;
        AccumulatorS -= static_cast<double>(TicksToStep) * FixedDtS;
        CaptureSnapshot(false);
        SampleTrace();
    }

    UpdateInterpolatedTransform(ComputeInterpolationAlpha(AccumulatorS, FixedDtS, LastStepTicks));
}

double FWindSimSessionAdapter::ComputeInterpolationAlpha(double ResidualS, double TickS, uint64 StepTicks)
{
    const double Residual = FMath::Clamp(ResidualS / TickS, 0.0, 1.0);
    return 1.0 - (1.0 - Residual) / static_cast<double>(FMath::Max<uint64>(StepTicks, 1));
}

bool FWindSimSessionAdapter::StepExactTicks(uint64 NumTicks, const FWindSimControlInput& Input)
{
    if (Session == nullptr)
    {
        return false;
    }
    PrevPosUeCm = CurrPosUeCm;
    PrevAttitudeUe = CurrAttitudeUe;
    if (!StepInternal(NumTicks, Input))
    {
        return false;
    }
    AccumulatorS = 0.0;
    LastStepTicks = FMath::Max<uint64>(NumTicks, 1);
    CaptureSnapshot(false);
    SampleTrace();
    UpdateInterpolatedTransform(1.0);
    return true;
}

bool FWindSimSessionAdapter::StepInternal(uint64 NumTicks, const FWindSimControlInput& Input)
{
#if WINDSIM_WITH_LIBWINDSIM
    if (Session == nullptr)
    {
        return false;
    }

    if (bReplaying)
    {
        return StepReplay(NumTicks);
    }
    BeginTrace();

    ws_command_t Cmd{};
    uint8_t PayloadBytes[64]{};

#if WINDSIM_HAS_CAPI_V03
    if (Telemetry.SportMode == EWindSimSportMode::Paragliding)
    {
        ws_paragliding_command_v1_t PgCmd{};
        PgCmd.brake_left = static_cast<double>(Input.LeftBrake);
        PgCmd.brake_right = static_cast<double>(Input.RightBrake);
        PgCmd.weight_shift = static_cast<double>(Input.WeightShift);
        PgCmd.speed_bar = static_cast<double>(Input.SpeedBar);
        PgCmd.riser_a = static_cast<double>(Input.InflationPull);
        PgCmd.run_throttle = static_cast<double>(Input.LaunchThrottle);
        PgCmd.ground_yaw_rate = static_cast<double>(Input.GroundYawRate);
        size_t PackedSize = 0;
#if WINDSIM_HAS_CAPI_V06
        ws_paragliding_command_v2_t PgCmdV2{};
        PgCmdV2.base = PgCmd;
        PgCmdV2.big_ears = static_cast<double>(Input.BigEars);
        PgCmdV2.b_stall = static_cast<double>(Input.BStall);
        PgCmdV2.reserve = Input.bThrowReserve ? 1.0 : 0.0;
        const bool bPacked = ws_paragliding_command_v2_pack(&PgCmdV2, PayloadBytes, &PackedSize) == WS_OK;
        const uint32_t CommandSchema = WS_PARAGLIDING_COMMAND_SCHEMA_V2;
#else
        const bool bPacked = ws_paragliding_command_v1_pack(&PgCmd, PayloadBytes, &PackedSize) == WS_OK;
        const uint32_t CommandSchema = WS_PARAGLIDING_COMMAND_SCHEMA_V1;
#endif
        if (bPacked)
        {
            Cmd.sport_id = "paragliding";
            Cmd.schema_version = CommandSchema;
            Cmd.data = PayloadBytes;
            Cmd.size = PackedSize;
        }
    }
    else
    {
        ws_drift_point_command_t DriftCmd{};
        DriftCmd.gain = 1.0;
        DriftCmd.nudge_east_ms = static_cast<double>(Input.WeightShift) * 2.0;
        DriftCmd.nudge_north_ms = static_cast<double>(Input.SpeedBar) * 2.0;
        size_t PackedSize = 0;
        if (ws_drift_point_command_pack(&DriftCmd, PayloadBytes, &PackedSize) == WS_OK)
        {
            Cmd.sport_id = "test.drift_point";
            Cmd.schema_version = 0;
            Cmd.data = PayloadBytes;
            Cmd.size = PackedSize;
        }
    }
#elif WINDSIM_HAS_CAPI_V02
    if (Telemetry.SportMode == EWindSimSportMode::Paragliding)
    {
        ws_paragliding_command_t PgCmd{};
        PgCmd.brake_left = static_cast<double>(Input.LeftBrake);
        PgCmd.brake_right = static_cast<double>(Input.RightBrake);
        PgCmd.weight_shift = static_cast<double>(Input.WeightShift);
        PgCmd.speed_bar = static_cast<double>(Input.SpeedBar);
        size_t PackedSize = 0;
        if (ws_paragliding_command_pack(&PgCmd, PayloadBytes, &PackedSize) == WS_OK)
        {
            Cmd.sport_id = "paragliding";
            Cmd.schema_version = 0;
            Cmd.data = PayloadBytes;
            Cmd.size = PackedSize;
        }
    }
    else
    {
        ws_drift_point_command_t DriftCmd{};
        DriftCmd.gain = 1.0;
        DriftCmd.nudge_east_ms = static_cast<double>(Input.WeightShift) * 2.0;
        DriftCmd.nudge_north_ms = static_cast<double>(Input.SpeedBar) * 2.0;
        size_t PackedSize = 0;
        if (ws_drift_point_command_pack(&DriftCmd, PayloadBytes, &PackedSize) == WS_OK)
        {
            Cmd.sport_id = "test.drift_point";
            Cmd.schema_version = 0;
            Cmd.data = PayloadBytes;
            Cmd.size = PackedSize;
        }
    }
#else
    (void)Input;
    (void)PayloadBytes;
#endif

    if (Cmd.data != nullptr) TraceWriter.Command(Telemetry.Tick, static_cast<int32>(Cmd.schema_version), PayloadBytes, static_cast<int32>(Cmd.size));
    const ws_command_t* CmdPtr = (Cmd.data != nullptr && Cmd.size > 0) ? &Cmd : nullptr;
    const ws_status_t Status = ws_session_step(Session, NumTicks, CmdPtr);
    if (Status != WS_OK)
    {
        LastError = UTF8_TO_TCHAR(ws_last_error());
        UE_LOG(LogWindSimUE, Error, TEXT("ws_session_step failed: %s"), *LastError);
        return false;
    }
    return true;
#else
    (void)NumTicks; (void)Input;
    return false;
#endif
}

void FWindSimSessionAdapter::CaptureSnapshot(bool bInitializeBoth)
{
#if WINDSIM_WITH_LIBWINDSIM
    if (Session == nullptr)
    {
        return;
    }

#if WINDSIM_HAS_CAPI_V02
    ws_telemetry_t T{};
    T.struct_size = static_cast<uint32_t>(sizeof(ws_telemetry_t));
    if (ws_session_telemetry(Session, &T) == WS_OK)
    {
        Telemetry.bValid = true;
        Telemetry.Tick = T.tick;
        Telemetry.TickRateHz = (T.tick_rate_hz > 0) ? T.tick_rate_hz : 1000U;
        FixedDtS = 1.0 / static_cast<double>(Telemetry.TickRateHz);
        Telemetry.SimTimeS = T.time_s;
        Telemetry.StateHash = T.state_hash;

        Telemetry.EastM = T.position.x;
        Telemetry.NorthM = T.position.y;
        Telemetry.UpM = T.position.z;

        CurrPosUeCm = WindSimCoord::EnuMetersToUeCm(T.position.x, T.position.y, T.position.z);
        CurrAttitudeUe = WindSimCoord::AttitudeFrdEnuToUeQuat(
            T.attitude.w, T.attitude.x, T.attitude.y, T.attitude.z);

        Telemetry.AirspeedMs = T.airspeed_ms;
        Telemetry.GroundspeedMs = T.groundspeed_ms;
        Telemetry.VarioMs = T.vertical_speed_ms;
        Telemetry.SinkRateMs = T.sink_rate_ms;
        Telemetry.AmbientWindEastMs = T.ambient_wind_enu.x;
        Telemetry.AmbientWindNorthMs = T.ambient_wind_enu.y;
        Telemetry.AmbientWindUpMs = T.ambient_wind_enu.z;
        Telemetry.AltitudeMslM = T.altitude_msl_m;
        Telemetry.TerrainElevationM = T.terrain_height_m;
        Telemetry.AltitudeAglM = T.altitude_agl_m;
        Telemetry.AlphaDeg = FMath::RadiansToDegrees(T.alpha_rad);
        Telemetry.BetaDeg = FMath::RadiansToDegrees(T.beta_rad);
        const double OmegaRadS = FMath::Sqrt(
            T.angular_velocity.x * T.angular_velocity.x +
            T.angular_velocity.y * T.angular_velocity.y +
            T.angular_velocity.z * T.angular_velocity.z);
        Telemetry.AngularSpeedDegPerSec = FMath::RadiansToDegrees(OmegaRadS);

        Telemetry.AppliedLeftBrake = static_cast<float>(T.applied_brake_left);
        Telemetry.AppliedRightBrake = static_cast<float>(T.applied_brake_right);
        Telemetry.AppliedWeightShift = static_cast<float>(T.applied_weight_shift);
        Telemetry.AppliedSpeedBar = static_cast<float>(T.applied_speed_bar);
        Telemetry.bTouchdown = (T.flight_state == WS_FLIGHT_TOUCHDOWN);
#if WINDSIM_HAS_CAPI_V03
        Telemetry.HeadwindMs = T.headwind_ms;
        Telemetry.CrosswindMs = T.crosswind_ms;
        Telemetry.InflationProgress = static_cast<float>(T.inflation_progress);
        Telemetry.CanopyPitchDeg = static_cast<float>(FMath::RadiansToDegrees(T.canopy_pitch_rad));
        Telemetry.CanopyRollDeg = static_cast<float>(FMath::RadiansToDegrees(T.canopy_roll_rad));
        Telemetry.AppliedRiserA = static_cast<float>(T.applied_riser_a);
        Telemetry.AppliedRunThrottle = static_cast<float>(T.applied_run_throttle);
        Telemetry.bOnGround = (T.ground_contact != 0);
#if WINDSIM_HAS_CAPI_V05
        Telemetry.TurbulenceIntensity = static_cast<float>(T.turbulence_intensity);
        Telemetry.TurbulenceZone = static_cast<EWindSimTurbulenceZone>(T.turbulence_zone);
        Telemetry.CollapseLeft = static_cast<float>(T.collapse_left);
        Telemetry.CollapseRight = static_cast<float>(T.collapse_right);
        Telemetry.CanopySurgeDeg = static_cast<float>(FMath::RadiansToDegrees(T.canopy_surge_rad));
#endif
#if WINDSIM_HAS_CAPI_V06
        Telemetry.BigEars = static_cast<float>(T.applied_big_ears);
        Telemetry.BStall = static_cast<float>(T.applied_b_stall);
        Telemetry.Reserve = static_cast<float>(T.reserve);
        Telemetry.LoadFactor = static_cast<float>(T.load_factor);
        Telemetry.HarnessRollDeg = static_cast<float>(FMath::RadiansToDegrees(T.harness_roll_rad));
#endif
#if WINDSIM_HAS_CAPI_V07
        Telemetry.StallLeft = static_cast<float>(T.stall_left);
        Telemetry.StallRight = static_cast<float>(T.stall_right);
        Telemetry.Spiral = static_cast<float>(T.spiral);
#endif
#if WINDSIM_HAS_CAPI_V08
        Telemetry.bTouchdown = (T.flight_ended != 0);
        Telemetry.LandingOutcome = static_cast<EWindSimLandingOutcome>(T.landing_outcome);
        Telemetry.CrashCause = static_cast<EWindSimCrashCause>(T.crash_cause);
        Telemetry.ImpactMs = static_cast<float>(T.impact_ms);
#endif
#if WINDSIM_HAS_CAPI_V011
        Telemetry.CanopyYawDeg = static_cast<float>(FMath::RadiansToDegrees(T.canopy_yaw_rad));
#endif
        switch (T.flight_state)
        {
            case WS_FLIGHT_GROUND_READY:
                Telemetry.FlightPhase = EWindSimFlightPhase::PreLaunch;
                break;
            case WS_FLIGHT_INFLATING:
                Telemetry.FlightPhase = EWindSimFlightPhase::Inflating;
                break;
            case WS_FLIGHT_GROUND_HANDLING:
                Telemetry.FlightPhase = (T.applied_run_throttle > 0.35)
                    ? EWindSimFlightPhase::LaunchRun
                    : EWindSimFlightPhase::GroundHandling;
                break;
            case WS_FLIGHT_LANDED:
                Telemetry.FlightPhase = EWindSimFlightPhase::Landed;
                break;
#if WINDSIM_HAS_CAPI_V08
            case WS_FLIGHT_LANDING_RUN:
                Telemetry.FlightPhase = EWindSimFlightPhase::LandingRun;
                break;
            case WS_FLIGHT_CRASHED:
                Telemetry.FlightPhase = EWindSimFlightPhase::Crashed;
                break;
#endif
            case WS_FLIGHT_AIRBORNE:
            default:
                Telemetry.FlightPhase = EWindSimFlightPhase::Airborne;
                break;
        }
#else
        Telemetry.bOnGround = Telemetry.bTouchdown;
        Telemetry.FlightPhase = Telemetry.bTouchdown ? EWindSimFlightPhase::Landed : EWindSimFlightPhase::Airborne;
        Telemetry.InflationProgress = Telemetry.bTouchdown ? 0.15f : 1.0f;
        Telemetry.CanopyPitchDeg = 0.0f;
#endif

        if (T.sport_id[0] != '\0')
        {
            Telemetry.SportId = UTF8_TO_TCHAR(T.sport_id);
        }
        if (T.wind_description[0] != '\0')
        {
            Telemetry.WindDescription = Telemetry.bGroundLaunchStart && Telemetry.WindMode == EWindSimWindMode::Uniform
                ? PracticeWindLabel
                : FString(UTF8_TO_TCHAR(T.wind_description));
        }

        if (bInitializeBoth)
        {
            PrevPosUeCm = CurrPosUeCm;
            PrevAttitudeUe = CurrAttitudeUe;
        }
        UpdateInterpolatedTransform(1.0);
        return;
    }
#endif

    // Fallback to P0 v0.1 snapshot API
    ws_snapshot_t Snap{};
    if (ws_session_snapshot(Session, &Snap, nullptr, 0) == WS_OK)
    {
        Telemetry.bValid = true;
        Telemetry.Tick = Snap.tick;
        Telemetry.SimTimeS = Snap.time_s;
        Telemetry.EastM = Snap.position.x;
        Telemetry.NorthM = Snap.position.y;
        Telemetry.UpM = Snap.position.z;
        Telemetry.VarioMs = Snap.velocity.z;
        Telemetry.GroundspeedMs = FMath::Sqrt(Snap.velocity.x * Snap.velocity.x + Snap.velocity.y * Snap.velocity.y);
        Telemetry.AirspeedMs = Telemetry.GroundspeedMs;
        Telemetry.AltitudeMslM = Snap.position.z;

        uint64_t HashVal = 0;
        if (ws_session_state_hash(Session, &HashVal) == WS_OK)
        {
            Telemetry.StateHash = HashVal;
        }

        CurrPosUeCm = WindSimCoord::EnuMetersToUeCm(Snap.position.x, Snap.position.y, Snap.position.z);
        CurrAttitudeUe = WindSimCoord::AttitudeFrdEnuToUeQuat(
            Snap.attitude.w, Snap.attitude.x, Snap.attitude.y, Snap.attitude.z);

        if (bInitializeBoth)
        {
            PrevPosUeCm = CurrPosUeCm;
            PrevAttitudeUe = CurrAttitudeUe;
        }
        UpdateInterpolatedTransform(1.0);
    }
#else
    (void)bInitializeBoth;
#endif
}

void FWindSimSessionAdapter::UpdateInterpolatedTransform(double Alpha)
{
    Telemetry.PositionUeCm = FMath::Lerp(PrevPosUeCm, CurrPosUeCm, Alpha);
    Telemetry.AttitudeUe = FQuat::Slerp(PrevAttitudeUe, CurrAttitudeUe, Alpha).GetNormalized();
}

uint64 FWindSimSessionAdapter::GetStateHash() const
{
#if WINDSIM_WITH_LIBWINDSIM
    if (Session != nullptr)
    {
        uint64_t HashVal = 0;
        if (ws_session_state_hash(Session, &HashVal) == WS_OK)
        {
            return HashVal;
        }
    }
#endif
    return Telemetry.StateHash;
}

bool FWindSimSessionAdapter::QueryTerrainElevationM(double EastM, double NorthM, double& OutHeightM) const
{
#if WINDSIM_WITH_LIBWINDSIM
    if (Session != nullptr)
    {
        ws_terrain_sample_t Sample{};
        if (ws_session_query_terrain(Session, EastM, NorthM, &Sample) == WS_OK && Sample.in_bounds != 0)
        {
            OutHeightM = Sample.height_m;
            return true;
        }
    }
#else
    (void)EastM;
    (void)NorthM;
#endif
    OutHeightM = 0.0;
    return false;
}

bool FWindSimSessionAdapter::QueryWindEnuMs(double EastM, double NorthM, double UpM, FVector& OutWindEnuMs) const
{
#if WINDSIM_WITH_LIBWINDSIM
    if (Session != nullptr)
    {
        const ws_vec3_t Pos{EastM, NorthM, UpM};
        ws_vec3_t Wind{};
        if (ws_session_query_wind(Session, Pos, &Wind) == WS_OK)
        {
            OutWindEnuMs = FVector(Wind.x, Wind.y, Wind.z);
            return true;
        }
    }
#else
    (void)EastM;
    (void)NorthM;
    (void)UpM;
#endif
    OutWindEnuMs = FVector::ZeroVector;
    return false;
}

int32 FWindSimSessionAdapter::GetThermalCount() const
{
#if WINDSIM_HAS_CAPI_V08
    size_t Count = 0;
    if (Session != nullptr && ws_session_thermal_count(Session, &Count) == WS_OK)
    {
        return static_cast<int32>(Count);
    }
#endif
    return 0;
}

bool FWindSimSessionAdapter::QueryThermal(int32 Index, double AltitudeM, FWindSimThermalSection& Out) const
{
#if WINDSIM_HAS_CAPI_V08
    ws_thermal_section_t S{};
    if (Session != nullptr && Index >= 0 &&
        ws_session_query_thermal(Session, static_cast<size_t>(Index), AltitudeM, &S) == WS_OK)
    {
        Out.CenterEnuM = FVector(S.center.x, S.center.y, S.center.z);
        Out.RadiusM = S.radius_m;
        Out.CoreMs = S.core_ms;
        Out.BaseAltM = S.base_alt_m;
        Out.TopAltM = S.top_alt_m;
        return true;
    }
#endif
    Out = FWindSimThermalSection();
    return false;
}

bool FWindSimSessionAdapter::QueryThermalInfo(int32 Index, FWindSimThermalInfo& Out) const
{
#if WINDSIM_HAS_CAPI_V09
    ws_thermal_info_t I{};
    if (Session != nullptr && Index >= 0 &&
        ws_session_query_thermal_info(Session, static_cast<size_t>(Index), &I) == WS_OK)
    {
        Out.Id = UTF8_TO_TCHAR(I.id);
        Out.GroundEnuM = FVector(I.ground.x, I.ground.y, I.ground.z);
        Out.TopAltM = I.top_alt_m;
        Out.StrengthMs = I.strength_ms;
        Out.Cloud = I.cloud;
        Out.CloudBaseEnuM = FVector(I.cloud_base.x, I.cloud_base.y, I.cloud_base.z);
        Out.bMain = I.is_main != 0;
        Out.bObserved = I.observed != 0;
        return true;
    }
#endif
    Out = FWindSimThermalInfo();
    return false;
}

bool FWindSimSessionAdapter::LoadRoutes(const FString& FilePath)
{
    Routes.Reset();
    SelectedRoute = INDEX_NONE;
#if WINDSIM_HAS_CAPI_V09
    size_t Count = 0;
    if (Session == nullptr || ws_session_load_routes(Session, TCHAR_TO_UTF8(*FilePath), &Count) != WS_OK)
    {
        LastError = UTF8_TO_TCHAR(ws_last_error());
        UE_LOG(LogWindSimUE, Warning, TEXT("Routes not loaded from %s: %s"), *FilePath, *LastError);
        return false;
    }
    for (size_t I = 0; I < Count; ++I)
    {
        ws_route_info_t Info{};
        if (ws_session_route_info(Session, I, &Info) != WS_OK) continue;
        FWindSimRoute& Route = Routes.AddDefaulted_GetRef();
        Route.Id = UTF8_TO_TCHAR(Info.id);
        Route.Name = UTF8_TO_TCHAR(Info.name);
        Route.Level = Info.level;
        Route.DistanceM = Info.distance_m;
        Route.ClimbsNeeded = Info.climbs_needed;
        for (size_t J = 0; J < Info.turnpoint_count; ++J)
        {
            ws_turnpoint_t P{};
            if (ws_session_route_turnpoint(Session, I, J, &P) != WS_OK) continue;
            Route.Turnpoints.Add({UTF8_TO_TCHAR(P.name), FVector(P.center.x, P.center.y, P.center.z), P.radius_m,
                                  P.kind == WS_TURNPOINT_GOAL});
        }
    }
    return true;
#else
    return false;
#endif
}

bool FWindSimSessionAdapter::SelectRoute(int32 Index)
{
#if WINDSIM_HAS_CAPI_V09
    const int32 Wanted = Routes.IsValidIndex(Index) ? Index : INDEX_NONE;
    if (Session != nullptr && ws_session_select_route(Session, Wanted) == WS_OK)
    {
        SelectedRoute = Wanted;
        return true;
    }
#endif
    SelectedRoute = INDEX_NONE;
    return false;
}

FWindSimRouteProgress FWindSimSessionAdapter::GetRouteProgress() const
{
    FWindSimRouteProgress Out;
#if WINDSIM_HAS_CAPI_V09
    ws_route_progress_t P{};
    if (Session != nullptr && Routes.IsValidIndex(SelectedRoute) &&
        ws_session_route_progress(Session, &P) == WS_OK && P.active != 0)
    {
        Out.bActive = true;
        Out.bStarted = P.started != 0;
        Out.bFinished = P.finished != 0;
        Out.Next = static_cast<int32>(P.next);
        Out.ElapsedS = P.elapsed_s;
        Out.DistanceToNextM = P.distance_to_next_m;
        Out.BearingDeg = P.bearing_deg;
        Out.RemainingM = P.remaining_m;
        Out.GlideToNext = P.glide_to_next;
    }
#endif
    return Out;
}

bool FWindSimSessionAdapter::QueryLeeRotor(double EastM, double NorthM, FWindSimLeeRotor& Out) const
{
#if WINDSIM_HAS_CAPI_V08
    ws_lee_rotor_t R{};
    if (Session != nullptr && ws_session_query_lee_rotor(Session, EastM, NorthM, &R) == WS_OK)
    {
        Out.Intensity = R.intensity;
        Out.GroundM = R.ground_m;
        Out.TopM = R.top_m;
        Out.PhaseRad = R.phase_rad;
        Out.WavelengthM = R.wavelength_m;
        Out.DownwindEnu = FVector(R.downwind.x, R.downwind.y, 0.0);
        return true;
    }
#endif
    Out = FWindSimLeeRotor();
    return false;
}

bool FWindSimSessionAdapter::QueryTurbulence(double EastM, double NorthM, double UpM,
                                             float& OutIntensity, EWindSimTurbulenceZone& OutZone) const
{
#if WINDSIM_WITH_LIBWINDSIM && WINDSIM_HAS_CAPI_V05
    if (Session != nullptr)
    {
        const ws_vec3_t Pos{EastM, NorthM, UpM};
        ws_turbulence_sample_t Sample{};
        if (ws_session_query_turbulence(Session, Pos, &Sample) == WS_OK)
        {
            OutIntensity = static_cast<float>(Sample.intensity);
            OutZone = static_cast<EWindSimTurbulenceZone>(Sample.zone);
            return true;
        }
    }
#else
    (void)EastM;
    (void)NorthM;
    (void)UpM;
#endif
    OutIntensity = 0.0f;
    OutZone = EWindSimTurbulenceZone::None;
    return false;
}
