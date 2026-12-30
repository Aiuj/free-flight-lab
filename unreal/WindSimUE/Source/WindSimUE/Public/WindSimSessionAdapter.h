#pragma once

#include "CoreMinimal.h"
#include "WindSimFlightTrace.h"
#include "WindSimSite.h"

struct ws_session;

enum class EWindSimSportMode : uint8
{
    Paragliding = 0,
    DriftPoint = 1
};

enum class EWindSimWindMode : uint8
{
    RidgeWindNinja = 0,
    Uniform = 1,
    Soaring = 2
};

enum class EWindSimFlightPhase : uint8
{
    PreLaunch = 0,
    Inflating = 1,
    GroundHandling = 2,
    LaunchRun = 3,
    Airborne = 4,
    Landed = 5,
    LandingRun = 6, // Feet on the ground, running and lowering the wing
    Crashed = 7
};

/** How the flight ended (C API v0.8.0). */
enum class EWindSimLandingOutcome : uint8
{
    None = 0,
    Soft = 1,
    Hard = 2,
    Crash = 3
};

enum class EWindSimCrashCause : uint8
{
    None = 0,
    Impact = 1,
    Speed = 2,
    Bank = 3,
    Slope = 4,
    WingStrike = 5
};

/** Horizontal section of a thermal column, world ENU metres (C API v0.8.0, estimate). */
struct FWindSimThermalSection
{
    FVector CenterEnuM = FVector::ZeroVector;
    double RadiusM = 0.0;
    double CoreMs = 0.0;
    double BaseAltM = 0.0;
    double TopAltM = 0.0;
};

/** Lee-side rotor above one ground point (C API v0.8.0, estimate). See ws_lee_rotor_t. */
struct FWindSimLeeRotor
{
    double Intensity = 0.0;
    double GroundM = 0.0;
    double TopM = 0.0;
    double PhaseRad = 0.0;
    double WavelengthM = 0.0; // 0 when the active wind has no rotor model
    FVector DownwindEnu = FVector::ZeroVector;
};

enum class EWindSimTurbulenceZone : uint8
{
    None = 0,
    ThermalShear = 1,
    ThermalLee = 2,
    TerrainRotor = 3
};

enum class EWindSimWeatherCondition : uint8
{
    Clear = 0,
    ScatteredCumulus = 1,
    PartlyCloudy = 2,
    Overcast = 3,
    MistralStrong = 4
};

/** How thermals behave (P3T-C2). Free is the generic day set by the instability alone. */
enum class EWindSimThermalMode : uint8
{
    Free = 0,
    Stable = 1,  // Same thermals, always on, to learn the site and its routes
    Living = 2,  // They grow and fade
    Engaged = 3, // Short lives, quiet spells, some without a cloud
    Random = 4   // Drawn for the day
};

/** One thermal right now, for display (C API v0.9.0, estimate). */
struct FWindSimThermalInfo
{
    FString Id;
    FVector GroundEnuM = FVector::ZeroVector;
    double TopAltM = 0.0;
    double StrengthMs = 0.0;
    double Cloud = 0.0; // [0, 1]
    FVector CloudBaseEnuM = FVector::ZeroVector;
    bool bMain = false;
    bool bObserved = false; // From flights, not from the terrain alone
};

struct FWindSimTurnpoint
{
    FString Name;
    FVector CenterEnuM = FVector::ZeroVector; // z = ground
    double RadiusM = 0.0;
    bool bGoal = false;
};

/** A route of the site. A training aid, not advice for real flying. */
struct FWindSimRoute
{
    FString Id;
    FString Name;
    int32 Level = 1;
    double DistanceM = 0.0;
    int32 ClimbsNeeded = 0;
    TArray<FWindSimTurnpoint> Turnpoints;
};

struct FWindSimRouteProgress
{
    bool bActive = false;
    bool bStarted = false;
    bool bFinished = false;
    int32 Next = 0; // Turnpoint to reach, the count when finished
    double ElapsedS = 0.0;
    double DistanceToNextM = 0.0; // To the edge of the cylinder
    double BearingDeg = 0.0;
    double RemainingM = 0.0;
    double GlideToNext = 0.0; // 0 when too low
};

enum class EWindSimPilotGender : uint8
{
    Male = 0,
    Female = 1
};

/** User-configurable flight weather & aerological conditions exposed on the Intro Page & Flight Menu. */
struct WINDSIMUE_API FWindSimAerologySettings
{
    float BreezeSpeedMs = 4.5f;   // [0.0, 12.5] m/s (~0..45 km/h)
    float BreezeFromDeg = 180.0f; // [0, 360) meteorological "from" deg (180 = South / Face)
    int32 InstabilityLevel = 2;   // 0=Stable, 1=Faible, 2=Moderee, 3=Instable, 4=Forte
    int32 Month = 6;              // [1..12] 1=Janvier .. 12=Decembre (default 6=Juin)
    float TimeOfDayHours = 14.0f; // [7.0, 20.0] local solar time (drives diurnal aerology + sun)
    EWindSimWeatherCondition Weather = EWindSimWeatherCondition::ScatteredCumulus;
    // 0=Desactivee, 1=Douce, 2=Realiste. With a thermal mode: how strong the day is, light to strong.
    int32 TurbulenceMode = 0;

    EWindSimThermalMode ThermalMode = EWindSimThermalMode::Free;
    int32 DaySeed = 1; // [1..999] The same number gives the same day
    // One switch per effect (P3-B1)
    bool bThermals = true;
    bool bGusts = true;
    bool bTurbulence = true;
    bool bRotors = true;
    bool bLakeBreeze = false; // Breeze of the lake and the slopes (P4-B1, estimate), where the site has a lake
    bool bRealisticSlopeLift = false; // As WindNinja computes it, instead of the easy one (P4-B11, estimate)

    /** The usual day of the active site: wind onto its launch, and thermals from its own file. */
    static FWindSimAerologySettings ForActiveSite();
    static FWindSimAerologySettings ForSite(const FWindSimSiteOption& Site, const FWindSimPlace& Launch);
    /** The generic day of mode Free has thermals at La Romaniere only. Elsewhere it becomes Living. */
    void AdaptToActiveSite();
    void AdaptToSite(const FWindSimSiteOption& Site);
    /** Keeps every value inside its range. */
    void ClampRanges();

    /** Select a mode with the wind and strength that suit it. The pilot can change them afterwards. */
    void SelectThermalMode(EWindSimThermalMode Mode);
    /** The day in one line, to compare results: two flights with the same text met the same air. */
    FString DescribeDay() const;
    bool operator==(const FWindSimAerologySettings& Other) const { return DescribeDay() == Other.DescribeDay(); }

    static FString GetThermalModeLabel(EWindSimThermalMode Mode);
    static FString GetIntensityLabel(int32 TurbulenceMode);
    static FString GetMonthLabel(int32 Month1To12);
    static FString GetWeatherLabel(EWindSimWeatherCondition Condition);
    static float GetSeasonThermalFactor(int32 Month1To12);
    static float GetWeatherThermalFactor(EWindSimWeatherCondition Condition);
    static float GetWeatherTurbulenceFactor(EWindSimWeatherCondition Condition);
};

struct FWindSimControlInput
{
    float LeftBrake = 0.15f;     // [0, 1]
    float RightBrake = 0.15f;    // [0, 1]
    float WeightShift = 0.0f;    // [-1, +1]
    float SpeedBar = 0.0f;       // [0, 1]
    float LaunchThrottle = 0.0f; // [-1, +1] P2 ground walk/run throttle
    float InflationPull = 0.0f;  // [0, 1] P2 A-riser inflation pull
    float GroundYawRate = 0.0f;  // [-1, +1] P2 ground steering left/right
    float BigEars = 0.0f;        // [0, 1] outer A-lines pulled
    float BStall = 0.0f;         // [0, 1] B-risers pulled
    bool bThrowReserve = false;  // One-way: the session keeps the reserve out until it is reset
};

struct FWindSimTelemetry
{
    bool bValid = false;
    uint64 Tick = 0;
    uint32 TickRateHz = 1000;
    double SimTimeS = 0.0;
    uint64 StateHash = 0;

    // World ENU (metres)
    double EastM = 0.0;
    double NorthM = 0.0;
    double UpM = 0.0;

    // Interpolated Unreal ESU (centimetres) and actor orientation
    FVector PositionUeCm = FVector::ZeroVector;
    FQuat AttitudeUe = FQuat::Identity;

    // Flight instrumentation (SI)
    double AirspeedMs = 0.0;
    double GroundspeedMs = 0.0;
    double VarioMs = 0.0;            // Vertical speed (+climb, -sink)
    double SinkRateMs = 0.0;         // Positive downward air-relative sink rate
    double AmbientWindEastMs = 0.0;
    double AmbientWindNorthMs = 0.0;
    double AmbientWindUpMs = 0.0;    // Ambient vertical wind w (m/s)
    double HeadwindMs = 0.0;         // Wind component opposing horizontal heading (m/s, + headwind)
    double CrosswindMs = 0.0;        // Wind component from right to left (m/s, + from right)
    double AltitudeMslM = 0.0;
    double TerrainElevationM = 0.0;
    double AltitudeAglM = 0.0;
    double AlphaDeg = 0.0;
    double BetaDeg = 0.0;
    double AngularSpeedDegPerSec = 0.0; // Magnitude of body angular velocity (deg/s)

    // Applied controls
    float AppliedLeftBrake = 0.0f;
    float AppliedRightBrake = 0.0f;
    float AppliedWeightShift = 0.0f;
    float AppliedSpeedBar = 0.0f;
    float AppliedRiserA = 0.0f;
    float AppliedRunThrottle = 0.0f;

    // P2 launch / inflation / ground-handling state (C API v0.3.0)
    EWindSimFlightPhase FlightPhase = EWindSimFlightPhase::Airborne;
    float InflationProgress = 1.0f; // [0, 1]
    float CanopyPitchDeg = 0.0f; // On the ground: + ahead of the pilot, -90 lying down
    float CanopyRollDeg = 0.0f;
    float CanopyYawDeg = 0.0f;   // On the ground: the wing faces this much to the right of the pilot (C API v0.11.0)
    bool bOnGround = false;
    bool bGroundLaunchStart = false;
    bool bHighStart = false;  // Started about 1000 m above the hill

    // P3 turbulence & incident telemetry (C API v0.5.0)
    float TurbulenceIntensity = 0.0f;
    EWindSimTurbulenceZone TurbulenceZone = EWindSimTurbulenceZone::None;
    float CollapseLeft = 0.0f;
    float CollapseRight = 0.0f;
    float CanopySurgeDeg = 0.0f;

    // Descent manoeuvres and turn loads (C API v0.6.0)
    float BigEars = 0.0f;        // [0, 1] folded wingtips
    float BStall = 0.0f;         // [0, 1]
    float Reserve = 0.0f;        // [0, 1] reserve parachute inflation
    float LoadFactor = 1.0f;     // g (estimate)
    float HarnessRollDeg = 0.0f; // Pilot swing relative to the wing, + to the right (estimate)

    // Stall, spin and spiral dive (C API v0.7.0, estimates). One stalled side alone is a spin.
    float StallLeft = 0.0f;      // [0, 1]
    float StallRight = 0.0f;     // [0, 1]
    float Spiral = 0.0f;         // [-1, 1], + to the right

    // End of flight (C API v0.8.0, estimates)
    EWindSimLandingOutcome LandingOutcome = EWindSimLandingOutcome::None;
    EWindSimCrashCause CrashCause = EWindSimCrashCause::None;
    float ImpactMs = 0.0f; // Speed into the ground at first contact

    bool bTouchdown = false; // The flight is over: pilot stopped, wing on the ground
    uint32 OverrunCount = 0;

    EWindSimSportMode SportMode = EWindSimSportMode::Paragliding;
    EWindSimWindMode WindMode = EWindSimWindMode::RidgeWindNinja;
    FString SportId = TEXT("paragliding");
    FString WindDescription = TEXT("Ridge (WindNinja)");
};

/**
 * Pure C++ host adapter for libwindsim.
 * Talks to libwindsim strictly through `windsim/capi/windsim.h` (AGENTS.md §3).
 *
 * Implements:
 * - Fixed-step simulation accumulator with bounded catch-up (reports overruns, never changes dt).
 * - Linear/spherical snapshot interpolation for smooth rendering at 60/72/90/120 Hz.
 * - Runtime wind switching (Ridge WindNinja vs Uniform) without reloading terrain.
 * - Both `paragliding` and `test.drift_point` modes through the exact same interface.
 */
class WINDSIMUE_API FWindSimSessionAdapter
{
public:
    FWindSimSessionAdapter();
    ~FWindSimSessionAdapter();

    FWindSimSessionAdapter(const FWindSimSessionAdapter&) = delete;
    FWindSimSessionAdapter& operator=(const FWindSimSessionAdapter&) = delete;

    /** Airborne session of the active site (scenarios/<site>-p1-ridge.json). */
    bool CreateAirborneSession(EWindSimWindMode InitialWindMode = EWindSimWindMode::RidgeWindNinja);

    /** Airborne start about 1000 m above the hill, with room for spirals, stalls and spins. */
    bool CreateHighSession();

    /** Ground launch of the active site, from its active launch (soaring by default). */
    bool CreateGroundLaunchSession(EWindSimWindMode InitialWindMode = EWindSimWindMode::Soaring);

    /** Initialize a `test.drift_point` session through the exact same C API adapter (§3.2). */
    bool CreateDriftPointSession();

    /** Create from an explicit scenario JSON file path. */
    bool CreateFromScenarioFile(const FString& ScenarioFilePath, EWindSimSportMode Mode, EWindSimWindMode WindMode);

    /** Create from an inline UTF-8 JSON string. */
    bool CreateFromScenarioJson(const FString& ScenarioJson, EWindSimSportMode Mode, EWindSimWindMode WindMode);

    void DestroySession();
    bool IsValid() const { return Session != nullptr; }

    /** Reset session to initial state without reloading terrain. */
    bool ResetSession();

    /** Optional override for the paragliding wing JSON loaded from the Glider Library.
     *  Empty string restores the scenario file's default equipment. */
    void SetEquipmentOverride(const FString& GliderId, const FString& EquipmentJsonPath);
    const FString& GetEquipmentOverrideId() const { return EquipmentOverrideId; }

    /** Switch the wind without reloading terrain. Ground starts use the practice and soaring
     *  scenario wind blocks; airborne starts keep the equal-speed WindNinja and uniform pair. */
    bool SetWindMode(EWindSimWindMode NewWindMode);
    bool ToggleWindMode();

    /** Apply live custom aerology (breeze, direction, instability, time of day, rotors/turbulence)
     *  without reloading terrain. */
    bool ApplyCustomAerology(const FWindSimAerologySettings& Settings);
    /** Every wind change goes through here, so that a trace has them all. */
    bool SetWindJson(const FString& WindJson, EWindSimWindMode Mode);
    static FString BuildCustomAerologyWindJson(const FWindSimAerologySettings& Settings);

    /** Menu settings of a scenario preset, from its "conditions" object (P3-C1). */
    static bool LoadScenarioConditions(const FString& ScenarioPath, FWindSimAerologySettings& OutSettings);
    /** Of the loaded site, or of another one. */
    static FString GetPresetScenarioPath(const TCHAR* Name, const FWindSimSiteOption* Site = nullptr);
    /** Site files made by the Python tools. They exist only where the site was built. */
    static FString GetSiteThermalFilePath();
    static FString GetSiteRoutesFilePath();
    static FString GetSiteLakeFilePath(const FWindSimSiteOption* Site = nullptr);

    /** Traces of the next flights go to this folder. Empty, the default, writes none. */
    void SetTraceFolder(const FString& Folder) { TraceFolder = Folder; }
    void SetTraceContext(const FString& SettingsJson, const FString& Glider) { TraceSettings = SettingsJson; TraceGlider = Glider; }
    /** Of the flight under way, or of the last one. */
    const FString& GetTracePath() const { return TraceWriter.GetPath(); }
    void ReleaseTrace() { TraceWriter.Release(); }

    /** Flies a trace again in a new session of the loaded site. Input is ignored until it stops. */
    bool StartReplay(const FString& TracePath);
    bool IsReplaying() const { return bReplaying; }
    bool IsReplayFinished() const { return bReplaying && ReplayNext >= Replay.Events.Num(); }
    /** Compared states, and the ones that differ. None may differ on the computer that made the trace. */
    int32 GetReplayChecks() const { return ReplayChecks; }
    int32 GetReplayMismatches() const { return ReplayMismatches; }
    double GetReplayLengthS() const { return static_cast<double>(Replay.LastTick()) * FixedDtS; }
    const FWindSimTraceHeader& GetReplayHeader() const { return Replay.Header; }

    /** Read-only turbulence & rotor zone query at world ENU (east_m, north_m, up_m). Zero mutation. */
    bool QueryTurbulence(double EastM, double NorthM, double UpM,
                         float& OutIntensity, EWindSimTurbulenceZone& OutZone) const;

    /** Read-only structure of the wind, to draw it. Winds without columns or rotors report none. */
    int32 GetThermalCount() const;
    bool QueryThermal(int32 Index, double AltitudeM, FWindSimThermalSection& Out) const;
    bool QueryLeeRotor(double EastM, double NorthM, FWindSimLeeRotor& Out) const;
    bool QueryThermalInfo(int32 Index, FWindSimThermalInfo& Out) const;

    /** Routes of the site, loaded with every paragliding session. The selection survives a new session. */
    const TArray<FWindSimRoute>& GetRoutes() const { return Routes; }
    bool LoadRoutes(const FString& FilePath);
    /** INDEX_NONE follows no route. Progress starts over. Never changes the flight. */
    bool SelectRoute(int32 Index);
    int32 GetSelectedRoute() const { return SelectedRoute; }
    FWindSimRouteProgress GetRouteProgress() const;

    /**
     * Advance fixed-step simulation by real frame delta seconds with bounded catch-up,
     * updating interpolated telemetry.
     */
    void AdvanceFrame(double DeltaSeconds, const FWindSimControlInput& Input);

    /**
     * Deterministic headless step by exact tick count (used by WindSim.P1.* automation tests).
     */
    bool StepExactTicks(uint64 NumTicks, const FWindSimControlInput& Input);

    const FWindSimTelemetry& GetTelemetry() const { return Telemetry; }
    uint64 GetStateHash() const;
    FString GetLastError() const { return LastError; }

    /** Read-only terrain elevation query at world ENU (east_m, north_m). Zero simulation state mutation. */
    bool QueryTerrainElevationM(double EastM, double NorthM, double& OutHeightM) const;

    /** Read-only ambient wind query at world ENU (east_m, north_m, up_m). Zero simulation state mutation. */
    bool QueryWindEnuMs(double EastM, double NorthM, double UpM, FVector& OutWindEnuMs) const;

    /** `scenarios/<prefix>-<name>.json` of the active site. */
    static FString GetScenarioPath(const TCHAR* Name);
    static FString GetRidgeScenarioPath();
    static FString GetUniformScenarioPath();
    static FString GetGroundLaunchScenarioPath();
    static FString GetPracticeScenarioPath();
    static FString GetSoaringScenarioPath();
    static FString GetRidgeWindJson();
    static FString GetUniformWindJson();

    /** Read the "wind" object of a scenario file as compact JSON, so live wind
     *  toggles use exactly the scenario's training field (no duplicated values). */
    static bool LoadScenarioWindJson(const FString& ScenarioPath, FString& OutWindJson);

private:
    /** Swap in a newly created session; the old one stays alive until creation succeeds. */
    void AdoptSession(ws_session* NewSession, EWindSimSportMode Mode, EWindSimWindMode WindMode);
    void CaptureSnapshot(bool bInitializeBoth);
    void UpdateInterpolatedTransform(double Alpha);
    bool StepInternal(uint64 NumTicks, const FWindSimControlInput& Input);
    bool StepReplay(uint64 NumTicks);
    /** Opens the trace at the first step, so that sessions made while choosing leave none. */
    void BeginTrace();
    void SampleTrace();
    void EndTrace();

public:
    /**
     * Fraction between the previous and current endpoints that shows the pose exactly one
     * tick behind the accumulated time, for any number of ticks stepped in the frame.
     */
    static double ComputeInterpolationAlpha(double ResidualS, double TickS, uint64 StepTicks);

private:

    ws_session* Session = nullptr;

    FString TraceFolder;
    FString TraceSettings;
    FString TraceGlider;
    FString SessionScenario;     // JSON the session was made from
    FString SessionWind;         // Last wind set since, empty with the one of the scenario
    FWindSimTraceWriter TraceWriter;
    bool bTraceStarted = false;
    uint64 NextSampleTick = 0;

    FWindSimTrace Replay;
    bool bReplaying = false;
    int32 ReplayNext = 0;
    int32 ReplayChecks = 0;
    int32 ReplayMismatches = 0;
    TArray<uint8> ReplayPayload;
    int32 ReplaySchema = 0;
    EWindSimWindMode GroundStartWind = EWindSimWindMode::Uniform;
    FString PracticeWindLabel;
    FString EquipmentOverrideId;
    FString EquipmentOverrideFilePath;
    FWindSimTelemetry Telemetry;
    FString LastError;
    TArray<FWindSimRoute> Routes;
    int32 SelectedRoute = INDEX_NONE;

    // Fixed-step scheduling
    double AccumulatorS = 0.0;
    double FixedDtS = 0.001; // 1000 Hz default, updated from telemetry.tick_rate_hz
    static constexpr uint64 MaxTicksPerFrame = 60; // 60 ms catch-up cap

    // Interpolation endpoints. They are LastStepTicks ticks apart, not one tick apart.
    uint64 LastStepTicks = 1;
    FVector PrevPosUeCm = FVector::ZeroVector;
    FQuat PrevAttitudeUe = FQuat::Identity;
    FVector CurrPosUeCm = FVector::ZeroVector;
    FQuat CurrAttitudeUe = FQuat::Identity;
};
