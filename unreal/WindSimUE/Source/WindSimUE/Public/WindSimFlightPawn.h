#pragma once

#include "CoreMinimal.h"
#include "Components/StereoLayerComponent.h"
#include "GameFramework/Pawn.h"
#include "WindSimEquipmentLibrary.h"
#include "WindSimFeedback.h"
#include "WindSimGuide.h"
#include "WindSimPages.h"
#include "WindSimRotorAlert.h"
#include "WindSimSessionAdapter.h"
#include "WindSimSettings.h"
#include "WindSimVrControls.h"
#include "WindSimFlightPawn.generated.h"

class AWindSimAerologyActor;
class AWindSimPathOverlayActor;
class AWindSimRegionMap;
class AWindSimPlaceMarkersActor;
class AWindSimRouteActor;
class AWindSimGuidePathActor;
class AWindSimStudio;
class AWindSimWindsockActor;
class UCameraComponent;
class UCanvas;
class UCanvasRenderTarget2D;
class UMaterialInstanceDynamic;
class UMotionControllerComponent;
class UStereoLayerComponent;
class UStaticMeshComponent;
class UWindSimAudioComponent;
class UWindSimCanopyComponent;
class UWindSimHarnessComponent;
class UWindSimVarioComponent;

/** Stereo layer locked in world space so VR menus never follow head rotation. */
UCLASS()
class WINDSIMUE_API UWindSimWorldLockedStereoLayerComponent : public UStereoLayerComponent
{
    GENERATED_BODY()

public:
    UWindSimWorldLockedStereoLayerComponent() { StereoLayerType = SLT_WorldLocked; }
};

// Decide once per press so lowering a captured hand never switches to analog braking.
struct FWindSimTriggerGrab
{
    bool bPressed = false;
    bool bCaptured = false;
    bool bWaitForRelease = false;

    bool Update(float& Trigger, bool bEligible, double DistanceCm);
};

/** Raw device input snapshot used by ComputeMappedControls (pure & unit-testable). */
struct FWindSimRawInputs
{
    bool bKeyLeftBrake = false;
    bool bKeyRightBrake = false;
    bool bKeySymBrake = false;
    float KeyWeightShift = 0.0f;
    bool bKeySpeedBar = false;
    bool bKeyLaunchRun = false;
    bool bLaunchGrips = false;
    bool bLaunchRunHeld = false; // Still held from the launch run: not yet the speed bar
    bool bLeftTriggerGrab = false;
    bool bRightTriggerGrab = false;
    bool bKeyInflationPull = false;

    // Descent manoeuvres. The VR values come from FWindSimRiserGrab and FWindSimReserveGrab.
    bool bBigEarsButton = false;
    bool bBStallButton = false;
    bool bThrowReserve = false;
    bool bRisersHeld = false;
    float VrBigEars = 0.0f;
    float VrBStall = 0.0f;

    float GamepadLeftTrigger = 0.0f;
    float GamepadRightTrigger = 0.0f;
    float GamepadLeftStickX = 0.0f;
    float GamepadLeftStickY = 0.0f;

    float VrLeftTrigger = 0.0f;
    float VrRightTrigger = 0.0f;
    float VrLeftGrip = 0.0f;
    float VrRightGrip = 0.0f;
    float VrLeftStickX = 0.0f;
    float VrLeftStickY = 0.0f;
    float VrRightStickX = 0.0f;
    float VrRightStickY = 0.0f;
};

/** The controls that run on the ground push the speed bar in flight. What was held at the lift-off keeps
 *  running, in case the feet touch again, and becomes the speed bar only once released and pushed anew. */
struct WINDSIMUE_API FWindSimLaunchRunLatch
{
    static bool Update(bool bHeld, bool bOnLaunch, const FWindSimRawInputs& Raw);
};

/**
 * Desktop & PCVR flight pawn driven exclusively by libwindsim through FWindSimSessionAdapter.
 *
 * Supports:
 * - `paragliding` mode: pilot camera + procedural canopy/lines + vario & wind audio
 * - `test.drift_point` mode (§3.2): simple visual marker driven by the exact same host adapter
 * - Keyboard + Gamepad + Meta Quest 3 OpenXR Touch controllers (triggers/grips + virtual toggle
 *   travel with haptic feedback, thumbsticks + optional calibrated headset lean for weight shift,
 *   tracking-loss safe hold, seated/standing recentering, and comfort/quality profiles)
 * - Face-locked OpenXR VR Flight Deck HUD (UCanvasRenderTarget2D quad at 1.65 m cockpit depth)
 *   rendered crisply in both eyes when HMD is active; 2D HUD on flat-screen desktop.
 */
UCLASS()
class WINDSIMUE_API AWindSimFlightPawn : public APawn
{
    GENERATED_BODY()

public:
    // Eye height above the simulated contact point (the pilot's feet on the ground).
    // Standing on launch and landing, seated in the harness in flight. Estimates.
    static constexpr float PilotStandingEyeHeightCm = 165.0f;
    static constexpr float PilotSeatedEyeHeightCm = 125.0f;
    static constexpr float PilotFallenEyeHeightCm = 48.0f;

    /** Harness pivot offset in the pawn frame: keeps the eye straight above the contact
     *  point in world up, whatever the bank and pitch. In seated VR mode keeps eye height
     *  constant across takeoff; otherwise blends from standing to seated between 1 m and 8 m AGL. */
    static FVector ComputeHarnessOffsetCm(const FRotator& PawnWorldRotation,
                                          double AltitudeAglM,
                                          bool bSeatedVrMode = false,
                                          float Fallen = 0.0f);

    /** Camera offset in its rig. In the headset the offset is the tracked head, which the engine writes:
     *  clearing it would put everything placed from the camera, like the menus, under the pilot. */
    static void SetPilotCameraOffset(USceneComponent& Camera, bool bDriftPoint, bool bHmdActive);

    /** What happened at the end of the flight, in one line, and whether it was a crash. */
    static FString DescribeLanding(const FWindSimTelemetry& Telemetry);
    /** The same with the duration and the impact, empty before the end of the flight. */
    FString GetFlightEndText() const;
    /** The selected route: not finished, or its time and how it compares. Empty without a started route. */
    FString GetRouteText() const;
    /** True for a while after the goal, to show the result in flight. */
    bool IsRouteJustFinished() const;
    bool HasCrashed() const { return SessionAdapter.GetTelemetry().FlightPhase == EWindSimFlightPhase::Crashed; }

    AWindSimFlightPawn();

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void PossessedBy(AController* NewController) override;
    virtual void Tick(float DeltaSeconds) override;

    /** Legacy P1 input mapper combining keyboard, gamepad, and VR Touch controllers. */
    static FWindSimControlInput ComputeMappedControls(const FWindSimRawInputs& Raw);

    /**
     * P2 input mapper combining keyboard, gamepad, VR Touch triggers/grips, virtual toggle
     * pull travel, stick weight shift, and optional calibrated headset lean.
     * STRICT FREE-LOOK INVARIANT: HMD Yaw and Pitch never influence any control output.
     */
    static FWindSimControlInput ComputeMappedControlsP2(
        const FWindSimRawInputs& Raw,
        const FWindSimVrPoseInput& VrPose,
        const FWindSimVrCalibration& Calibration,
        const FWindSimComfortSettings& Comfort);

    // Runtime actions (bound from WindSimPlayerController for keyboard + Quest 3 buttons)
    void ActionToggleWindMode();
    void ActionRestartSession();
    void ActionToggleStartMode();
    void ActionTogglePathOverlay();
    void ActionToggleSportMode();
    void ActionToggleMuteAudio();
    void ActionRecenterLook();
    void ActionToggleVrFlightDeck();
    void ActionCycleQualityProfile();
    void ActionSetQualityProfile(EWindSimQualityProfile NewProfile);
    void ActionToggleDynamicVignette();
    void ActionToggleStabilizedHorizon();
    void ActionToggleSeatedMode();
    void ActionToggleHeadsetLean();
    void ActionCycleGlider();
    void ActionCycleHarness();
    void ActionTogglePilotGender();
    void ActionSetPilotGender(EWindSimPilotGender NewGender);
    /** Main menu: the map, the pilot and the wing. */
    void ActionOpenIntroPage();
    /** From the main menu to the page of the chosen launch. Loads the level of the site first when needed. */
    void ActionContinueToSite();
    /** Page of the site: air, guide, route, controllers. */
    void ActionOpenSitePage();
    void ActionOpenControlsPage();
    void ActionLaunchFromIntro();
    void ActionResetIntroDefaults();
    void ActionApplyIntroPreset(int32 PresetIndex);
    void ActionToggleCameraView();
    void ActionToggleAerology();
    void ActionCycleVrBrakeMode();
    void ActionCycleVarioZoom();
    void ActionSetVarioZoom(EWindSimVarioZoomMode NewMode);
    void ActionToggleMenu();
    void ActionMenuNavigate(int32 Delta);
    void ActionMenuAdjust(int32 Delta);
    void ActionMenuActivate();
    void ActionMenuSelectAndActivate(int32 Index);
    void ActionCloseMenu();

    /** The sites on this machine, with the one of the loaded map selected. */
    void SetAvailableSites(const TArray<FWindSimSiteOption>& Sites);
    /** Takes the level of the same place that has the launch in detail. Returns the launch there. */
    int32 SwitchToLevelOf(int32 LaunchIndex);
    /** Choose a site on the start page. Its level loads when the flight starts. */
    void ActionSelectSite(int32 SiteIndex);
    /** Choose a launch of the selected site for a ground start. */
    void ActionSelectLaunch(int32 LaunchIndex);
    void ActionSelectStart(EWindSimStartKind Kind);
    void ActionToggleRotorAlert();
    int32 GetSelectedSiteIndex() const { return SelectedSiteIndex; }
    const FWindSimSiteOption& GetSelectedSite() const;
    bool IsSelectedSiteLoaded() const { return SelectedSiteIndex == ActiveSiteIndex; }
    int32 GetSelectedLaunchIndex() const;
    const FWindSimPlace& GetSelectedLaunch() const;
    EWindSimStartKind GetSelectedStart() const;
    /** What the page says about a site that is not on this machine yet: size, progress or problem. */
    FString GetSiteDownloadText(const FWindSimSiteOption& Site) const;
    /** The same for the button that opens the chosen site. A press during the download stops it. */
    FString GetSiteButtonText() const;
    /** The site that opens as soon as it is downloaded. Empty when the player did not ask for it. */
    const FString& GetSiteToOpen() const { return SiteToOpen; }
    bool IsOpeningSite() const { return bOpeningSite; }
    const AWindSimRegionMap* GetRegionMap() const { return RegionMap; }
    /** 3D models for the pages. Null without a screen, as in tests. */
    AWindSimStudio* GetStudio() const { return Studio; }
    /** How far the main menu of the headset stands above the eyes, and its size and distance (cm). */
    static constexpr float VrPageAheadCm = 148.0f;
    static constexpr float VrPageHeightCm = 94.7f;
    static constexpr float VrHomeUpCm = 24.0f;
    const FWindSimRotorAlert& GetRotorAlert() const { return RotorAlert; }
    bool IsRotorAlertEnabled() const { return bRotorAlertEnabled; }

    /** Settings kept between two runs. An empty path keeps nothing, as in tests and review shots. */
    void SetSettingsPath(const FString& Path) { SettingsPath = Path; }
    FWindSimSavedSettings CaptureSettings() const;
    /** Sets every choice, and selects the site without loading its level. */
    void ApplySettings(const FWindSimSavedSettings& Saved);
    void SaveSettings();
    void SetFullScreenPreference(bool bFullScreen);

    /** Watch a flight again from its trace: the last one of the site by default. */
    bool ActionStartReplay(const FString& TracePath = FString());
    /** Back to the launch with the settings of before. False when nothing was being replayed. */
    bool StopReplay();
    void SetTraceFolder(const FString& Folder) { TraceFolder = Folder; SessionAdapter.SetTraceFolder(Folder); }
    /** What to do now in a guided flight, or the state of a replay. Empty most of the time. */
    FString GetGuidanceText(bool bVr) const;
    const FWindSimGuide& GetGuide() const { return Guide; }
    bool IsReplaying() const { return SessionAdapter.IsReplaying(); }
    bool IsGuideEnabled() const { return bGuideEnabled; }
    void SetGuideEnabled(bool bEnabled) { bGuideEnabled = bEnabled; }
    /** Called every frame. */
    void UpdateGuide();
    /** Where to go in a guided flight or on a route: arrows and named places, with the air or without it (P4-B10). */
    void UpdateGuidePath();
    const AWindSimRouteActor* GetTargetActor() const { return RouteActor; }
    const AWindSimAerologyActor* GetAerologyActor() const { return AerologyActor; }
    const AWindSimGuidePathActor* GetGuidePath() const { return GuidePathActor; }
    FString SaveFeedback();
    void SetFeedbackFolder(const FString& Folder) { FeedbackFolder = Folder; }
    const FWindSimFeedback& GetFeedback() const { return Feedback; }

    /** Follow a route of the site, or none with INDEX_NONE. */
    void ActionSelectRoute(int32 Index);
    /** Route progress, cylinders, vario and the saved result. Called every frame. */
    void UpdateRoute();
    void SetRouteResultsPath(const FString& Path) { RouteResultsPath = Path; }

    /** Apply live custom aerological settings (wind field, 3D aerology overlay, sun & weather lighting). */
    void ApplyAerologySettings(const FWindSimAerologySettings& NewSettings);
    const FWindSimAerologySettings& GetAerologySettings() const { return AerologySettings; }

    /** Pure solar geometry helper for Provence/site latitude, month [1..12], and solar hour. */
    static void ComputeSolarAnglesDeg(float LatitudeDeg, int32 Month1To12, float TimeOfDayHours,
                                      float& OutElevationDeg, float& OutAzimuthUeDeg);

    /** Pure stick/trigger menu navigator (works identically for VR Touch & Gamepad, unit-testable). */
    void ProcessStickMenuNavigation(float StickX, float StickY, float TriggerClickValue, float DeltaSeconds);

    // Menu & Intro Page state & helpers for Desktop HUD + VR Menu Layer
    enum EIntroRow : int32
    {
        // Main menu
        RowIntroContinue,
        RowIntroPilot,
        RowIntroGlider,
        RowIntroHarness,
        RowIntroSite,
        RowIntroNextStart,
        RowIntroDefaults,
        RowIntroQuit,
        // Both pages
        RowIntroStart,
        RowIntroControls,
        RowIntroResume,
        RowIntroLanguage, // Main menu
        // Page of the site
        RowIntroTakeOff,
        RowIntroGuide,
        RowIntroRoute,
        RowIntroRotorAlert,
        RowIntroPreset,
        RowIntroWindSpeed,
        RowIntroWindDirection,
        RowIntroHour,
        RowIntroMonth,
        RowIntroWeather,
        RowIntroThermalMode,
        RowIntroAerology,
        RowIntroVrBrakes,
        RowIntroHeadsetLean,
        RowIntroMap,
        IntroRowCount
    };
    static constexpr int32 IntroMenuItemCount = IntroRowCount;
    /** Rows of the page shown before the flight, in display order. */
    TArray<int32> GetIntroRows() const;
    /** True for a row with a value to change with left and right. */
    static bool IsIntroRowSetting(int32 Row);
    /** Row beside the map once a site is chosen on it. */
    static bool IsFlightPanelRow(int32 Row);
    /** Title above the row, or empty. */
    static FString GetIntroRowHeading(int32 Row);
    /** The value is a wind to be careful with: shown in red. */
    bool IsMenuValueDanger(int32 Row) const;
    /** What the row does, in one sentence. */
    static FString GetIntroRowHelp(int32 Row);
    bool IsSitePageOpen() const { return bIntroPageOpen && bSitePage; }
    bool IsWholeMapShown() const { return bWholeMap; }
    EWindSimControlsTab GetControlsTab() const { return ControlsTab; }
    /** The page before the flight or the controllers: pages drawn by WindSimPages. */
    /** Review shots without a headset: the page as the headset shows it (-WindSimPageVr). */
    bool IsVrPageReview() const { return bVrPageReview; }
    bool IsPainterPageOpen() const { return bMenuHelpPage || (bIntroPageOpen && !bMenuAerologyPage); }
    TArray<FWindSimHit>& GetPageHits() { return PageHits; }
    /** Press what is under a point of the page, in [0, 1]. False when nothing is there. */
    bool PressPageAt(const FVector2D& Point);
    void HandlePageHit(const FWindSimHit& Hit);
    /** The row under a pointer that moved becomes the selected one. */
    void HoverPageAt(const FVector2D& Point);
    /** Ears, speed bar and harness held now, in a few words. Empty without ears. */
    FString GetDescentText(bool bVr) const;
    static constexpr int32 IntroPresetCount = 5;
    // Rows of the flight menu, in display order.
    enum EFlightMenuRow : int32
    {
        RowFlightResume,
        RowFlightTakeOff,
        RowFlightSiteMenu,
        RowFlightMainMenu,
        RowFlightHelp,
        RowFlightAerology,
        RowFlightReplay,
        RowFlightFeedback,
        // Settings, also changed with left/right
        RowFlightVarioZoom,
        RowFlightShowAerology,
        RowFlightShowPath,
        RowFlightRotorAlert,
        RowFlightVrBrakes,
        RowFlightCamera,
        RowFlightAudio,
        RowFlightQuit,
        FlightMenuRowCount
    };
    static constexpr int32 MainMenuItemCount = FlightMenuRowCount;
    // Rows of the aerology page, in display order. Up to RowAeroLakeBreeze, left and right change a setting.
    enum EAerologyMenuRow : int32
    {
        RowAeroWeather,
        RowAeroMonth,
        RowAeroHour,
        RowAeroWindSpeed,
        RowAeroWindDirection,
        RowAeroInstability,
        RowAeroSlopeLift,
        RowAeroTurbulence,
        RowAeroThermalMode,
        RowAeroDaySeed,
        RowAeroRoute,
        RowAeroThermals,
        RowAeroGusts,
        RowAeroRoughAir,
        RowAeroRotors,
        RowAeroLakeBreeze,
        RowAeroShow3D,
        RowAeroPresetCalm,
        RowAeroPresetThermal,
        RowAeroPresetStrong,
        RowAeroBack,
        AerologyMenuRowCount
    };
    static constexpr int32 AerologyMenuItemCount = AerologyMenuRowCount;
    // Rows of the feedback form: the questions, then these. Left and right change them up to the trace.
    enum EFeedbackMenuRow : int32
    {
        RowFeedbackProblem = FWindSimFeedback::QuestionCount,
        RowFeedbackTrace,
        RowFeedbackSave,
        RowFeedbackOpenFolder,
        RowFeedbackBack,
        FeedbackMenuRowCount
    };
    static constexpr int32 MenuItemCount = MainMenuItemCount;
    bool IsIntroPageOpen() const { return bIntroPageOpen; }
    bool HasLaunchedOnce() const { return bHasLaunchedOnce; }
    bool IsMenuOpen() const { return bMenuOpen; }
    bool IsSimulationPausedForUi() const { return bIntroPageOpen || bMenuOpen; }
    bool IsSiteSceneHidden() const { return bSiteSceneHidden; }
    bool IsMenuHelpPageOpen() const { return bMenuHelpPage; }
    bool IsMenuAerologyPageOpen() const { return bMenuAerologyPage; }
    bool IsMenuFeedbackPageOpen() const { return bMenuFeedbackPage; }
    int32 GetActiveIntroPresetIndex() const { return ActiveIntroPresetIndex; }
    int32 GetCurrentMenuItemCount() const
    {
        if (bIntroPageOpen && !bMenuAerologyPage) return IntroMenuItemCount;
        return bMenuAerologyPage ? AerologyMenuItemCount : bMenuFeedbackPage ? FeedbackMenuRowCount : MainMenuItemCount;
    }
    int32 GetMenuSelectedIndex() const { return MenuSelectedIndex; }
    void SetMenuSelectedIndex(int32 Index)
    {
        const int32 Next = FMath::Clamp(Index, 0, GetCurrentMenuItemCount() - 1);
        if (Next != MenuSelectedIndex)
        {
            MenuConfirmIndex = INDEX_NONE;
        }
        MenuSelectedIndex = Next;
        bVrMenuDirty = true;
    }
    // Rows that end the current flight or the program need a second press.
    bool DoesFlightMenuRowNeedConfirm(int32 Index) const;
    bool IsMenuConfirmPending(int32 Index) const
    {
        return bMenuOpen && !bIntroPageOpen && !bMenuAerologyPage && !bMenuFeedbackPage && Index == MenuConfirmIndex;
    }
    FString GetMenuItemLabel(int32 Index) const;
    FString GetMenuItemValue(int32 Index) const;
    bool IsAerologyVisible() const;

    // Telemetry & inspection for HUD and automation tests
    const FWindSimTelemetry& GetTelemetry() const { return SessionAdapter.GetTelemetry(); }
    const TArray<FWindSimSiteOption>& GetAvailableSites() const { return AvailableSites; }
    FString GetActiveSiteDisplayName() const;
    FString GetActiveGliderDisplayName() const;
    FString GetIntroGliderDisplayName() const;
    int32 GetIntroSelectableGliderCount() const { return IntroSelectableGliderIndices.Num(); }
    FString GetActiveHarnessDisplayName() const;
    EWindSimPilotGender GetPilotGender() const { return ActivePilotGender; }
    FString GetPilotGenderLabel() const;
    bool IsIntroGroundStartSelected() const { return bIntroGroundStart; }
    bool IsExternalCameraActive() const { return bExternalCamera; }
    bool IsCrashDroneCameraActive() const { return bCrashDroneCamera; }
    const FWindSimControlInput& GetControlInput() const { return CurrentInput; }
    const FWindSimTrackingLossState& GetTrackingLossState() const { return TrackingLossState; }
    const FWindSimComfortSettings& GetComfortSettings() const { return ComfortSettings; }
    const FWindSimVrCalibration& GetVrCalibration() const { return VrCalibration; }
    const FWindSimBrakeHaptics& GetLastBrakeHaptics() const { return LastBrakeHaptics; }
    EWindSimQualityProfile GetQualityProfile() const { return QualityProfile; }
    float GetCurrentVignetteIntensity() const { return CurrentVignetteIntensity; }
    bool IsPathOverlayVisible() const;
    bool IsAudioMuted() const;
    bool IsVrFlightDeckVisible() const { return bVrFlightDeckEnabled; }
    EWindSimVarioZoomMode GetVarioZoomMode() const { return VarioZoomMode; }
    FString GetVarioZoomLabel() const;
    UWindSimVarioComponent* GetVarioComponent() const { return VarioComponent; }
    FWindSimSessionAdapter& GetSessionAdapter() { return SessionAdapter; }
    /** True after the headset link dropped during a VR session, until it comes back. */
    bool IsHeadsetLinkLost() const { return bHeadsetLinkLost; }
    float GetHeadsetExitCountdownS() const { return FMath::Max(0.0f, HeadsetLostExitS - HeadsetLostS); }

private:
    void SamplePlayerControls(float DeltaSeconds);
    void HandleHeadsetLost();
    void HandleHeadsetReconnected();
    void UpdateHeadsetLink(bool bHmdActive, float DeltaSeconds);
    void LogVrHealth(bool bHmdActive, float DeltaSeconds);
    FWindSimVrPoseInput SampleVrPoseInput() const;
    void ApplyTrackingOriginForSeatedMode();
    void UpdateBrakeHaptics(const FWindSimTelemetry& Telemetry, const FWindSimVrPoseInput& VrPose);
    void UpdateComfortVisuals(const FWindSimTelemetry& Telemetry, float DeltaSeconds, bool bHmdActive);
    void UpdateFlightEnd(const FWindSimTelemetry& Telemetry, float DeltaSeconds);
    void UpdateChaseCamera(const FWindSimTelemetry& Telemetry, float DeltaSeconds, bool bHmdActive);
    /** Hand position in the frame of the harness and wing, wherever the camera is. */
    FVector GetHandInCraftCm(const UMotionControllerComponent& Hand) const;
    void SetAerologyShown(bool bShow);
    void UpdateModeVisuals();
    void SetSiteSceneVisible(bool bVisible);
    /** Back to the flight, from any page. */
    void CloseIntroPages();
    void LeaveSitePage();
    /** Puts the pilot on the chosen launch, behind the page of the site. */
    void ShowChosenLaunch();
    void AdjustIntroRow(int32 Delta);
    void UpdateVrPointer(float DeltaSeconds);
    bool PressVrPointer();
    void UpdateEnvironmentForConditions(const FWindSimAerologySettings& Settings);
    void UpdateSunForTimeOfDay(float TimeOfDayHours);
    void SyncDesktopCursorForMenu();
    void InitVrFlightDeck();
    void UpdateVrFlightDeck(float DeltaSeconds);
    AWindSimPathOverlayActor* FindOrSpawnPathOverlay();
    AWindSimAerologyActor* FindOrSpawnAerologyActor();
    void RefreshCumulus();
    void UpdateWindsocks();
    void CycleRoute(int32 Delta);
    /** Loads the map of the selected site and starts the flight there. */
    void OpenSelectedSite(bool bTakeOff);
    void ApplyWindowMode();
    void UpdateRegionMap(float DeltaSeconds);
    void UpdateStudio(float DeltaSeconds);
    void ShowWholeMap();
    void UpdateRotorAlert(float DeltaSeconds);
    /** Ground start from a launch of the site, with the wind that suits it. */
    void SelectLaunch(int32 LaunchIndex);
    void CycleThermalMode(FWindSimAerologySettings& Settings, int32 Delta) const;
    FString GetGroundStartLabel() const;
    FString FormatRoute() const;

    UPROPERTY(Transient)
    TObjectPtr<AWindSimRouteActor> RouteActor = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<AWindSimGuidePathActor> GuidePathActor = nullptr;

    /** Launches and landings in the scene, shown with the wind and the thermals. */
    void UpdatePlaceMarkers();
    UPROPERTY(Transient)
    TObjectPtr<AWindSimPlaceMarkersActor> PlaceMarkers = nullptr;

    // Relief map behind the start page
    UPROPERTY(Transient)
    TObjectPtr<AWindSimRegionMap> RegionMap = nullptr;
    bool bRegionMapShown = false;
    UPROPERTY(Transient)
    TObjectPtr<AWindSimStudio> Studio = nullptr;
    float StudioFilmS = 0.0f;
    bool bTurningModel = false;      // The player holds the 3D model of a page
    FVector2D TurningFrom = FVector2D::ZeroVector;
    bool bRegionMapOnTable = false;

    // Choice of the start page. The loaded site is ActiveSiteIndex, with the launch of FWindSimSiteOption.
    int32 SelectedSiteIndex = 0;
    int32 OtherSiteLaunch = 0;
    FWindSimAerologySettings LoadedSiteAerology; // Kept while another site is selected
    bool bOpeningSite = false;
    void UpdateSiteDownloads();
    FString SiteToOpen;
    bool bTakeOffWhenOpen = false;
    uint32 SeenDownloadRevision = 0;
    int32 SeenInstalledCount = 0;
    FString SettingsPath;
    FString LastSavedSettings;
    bool bStartDirect = false;
    bool bFullScreenPreference = true;

    // Rollers behind the relief, near the pilot or ahead
    bool bRotorAlertEnabled = true;
    FWindSimRotorAlert RotorAlert;
    float RotorAlertTimerS = 0.0f;
    float LeeZonesTimerS = 0.0f;
    float VrAlertTimerS = 0.0f;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AWindSimWindsockActor>> Windsocks;

    // Result of the selected route
    FString RouteResultsPath;
    bool bRouteDayChanged = false; // The air was changed on the way: the time does not count
    bool bRouteFinishHandled = false;
    double RouteFinishedS = -1.0;
    double RoutePreviousBestS = -1.0;

    UPROPERTY(Transient)
    TObjectPtr<class UVolumetricCloudComponent> CloudRenderer;

    UPROPERTY(Transient)
    TObjectPtr<class UWindSimCloudscapeComponent> Cloudscape;

    UFUNCTION()
    void HandleVrHudCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height);

    UFUNCTION()
    void HandleVrAlertCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height);

    UFUNCTION()
    void HandleVrMenuCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height);

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<USceneComponent> FlightRoot = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<USceneComponent> HarnessPivot = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<USceneComponent> CameraGimbal = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<UCameraComponent> PilotCamera = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UMotionControllerComponent> LeftMotionController = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UMotionControllerComponent> RightMotionController = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UStaticMeshComponent> LeftBrakeToggleMesh = nullptr;

    /** Aim of the right controller, to point at a page or at the map. */
    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UMotionControllerComponent> PointerController = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UStaticMeshComponent> PointerBeam = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UStaticMeshComponent> RightBrakeToggleMesh = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UStereoLayerComponent> VrFlightDeckLayer = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UCanvasRenderTarget2D> VrHudRenderTarget = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UStereoLayerComponent> VrMenuLayer = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UCanvasRenderTarget2D> VrMenuRenderTarget = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UFont> VrMenuFont = nullptr;

    /** Danger strip below the line of sight. Hidden without a danger. */
    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UStereoLayerComponent> VrAlertLayer = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UCanvasRenderTarget2D> VrAlertRenderTarget = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|VR")
    TObjectPtr<UStereoLayerComponent> VrVarioZoomLayer = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<UWindSimCanopyComponent> CanopyComponent = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<UWindSimHarnessComponent> HarnessComponent = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<UWindSimVarioComponent> VarioComponent = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<UStaticMeshComponent> DriftMarkerMesh = nullptr;

    UPROPERTY(VisibleAnywhere, Category = "WindSim|Flight")
    TObjectPtr<UWindSimAudioComponent> AudioComponent = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> VrComfortTunnelMatInst = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<AWindSimPathOverlayActor> PathOverlayActor = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<AWindSimAerologyActor> AerologyActor = nullptr;

    FWindSimSessionAdapter SessionAdapter;
    bool bLaunchGripsHeld = false;
    bool bLaunchRunHeld = false;
    FWindSimControlInput CurrentInput;

    // P2 VR controls, tracking-loss guard, haptics, and comfort/quality state
    bool bWaitForTrackingOrigin = false;
    FWindSimVrCalibration VrCalibration;
    FWindSimTrackingLossState TrackingLossState;
    FWindSimComfortSettings ComfortSettings;
    FWindSimBrakeHaptics LastBrakeHaptics;
    EWindSimQualityProfile QualityProfile = EWindSimQualityProfile::FlatScreen;
    float CurrentVignetteIntensity = 0.0f;
    double PrevVarioMs = 0.0;
    float FilteredVerticalAccelMs2 = 0.0f;
    FWindSimFramePacer FramePacer;
    FWindSimRigHeading RigHeading;
    float FilteredHandBrakeTarget[2] = {0.10f, 0.10f};

    // Smooth free-look offset (degrees) relative to glider heading (desktop mode)
    float LookYawDeg = 0.0f;
    float LookPitchDeg = -8.0f;

    // Chase view: follows the glider like a drone, desktop and VR (strictly visual).
    // Mouse or right stick orbits around the glider; in VR the head also looks around.
    static constexpr float ChaseDistanceCm = 1400.0f;
    float ReviewChaseDistanceCm = ChaseDistanceCm; // -WindSimChaseM, for screenshots
    float ReviewFocusUpCm = 290.0f;                // -WindSimFocusUpM
    static constexpr float ChaseDefaultPitchDeg = -8.0f;
    bool bExternalCamera = false;
    float ExternalOrbitYawDeg = 0.0f;
    float ExternalOrbitPitchDeg = ChaseDefaultPitchDeg;
    FWindSimChaseHeading ChaseHeading;
    float ChaseRaiseCm = 0.0f;
    FVector PilotRigOffsetCm = FVector::ZeroVector;
    // Real attitude of the pilot, harness and wing in HarnessPivot, which is levelled in VR.
    FQuat CraftInRig = FQuat::Identity;
    FWindSimVrOrbit VrOrbit;

    // Extensible Site, Glider, Harness & Pilot Library state
    TArray<FWindSimSiteOption> AvailableSites;
    int32 ActiveSiteIndex = 0;
    FWindSimEquipmentLibrary EquipmentLibrary;
    TArray<int32> IntroSelectableGliderIndices;
    int32 ActiveIntroGliderIndex = 0;
    int32 ActiveGliderIndex = 0;
    int32 ActiveHarnessIndex = 0;
    EWindSimPilotGender ActivePilotGender = EWindSimPilotGender::Male;
    bool bIntroGroundStart = true;
    bool bIntroHighStart = false;

    // VR stereo flight deck & Vario Magnifier Zoom state
    bool bVrFlightDeckEnabled = false;
    EWindSimVarioZoomMode VarioZoomMode = EWindSimVarioZoomMode::CockpitOnly;
    float VrHudRedrawTimer = 0.0f;
    float VrVarioZoomRedrawTimer = 0.0f;
    float SmoothedFrameTimeMs = 11.1f;

    // Dynamic VR virtual brake handle grab state (for GrabToggles & Hybrid modes)
    FWindSimTriggerGrab LeftTriggerGrab;
    FWindSimTriggerGrab RightTriggerGrab;
    bool bLeftToggleGrabbed = false;
    bool bRightToggleGrabbed = false;
    float LeftGrabAnchorZCm = 125.0f;
    float RightGrabAnchorZCm = 125.0f;
    float LeftGrabPulseS = 0.0f;
    float RightGrabPulseS = 0.0f;
    FWindSimRiserGrab RiserGrab;
    FVector RiserGrabHandCm[2] = {FVector::ZeroVector, FVector::ZeroVector};
    FWindSimEarsButton EarsButton;
    bool bEarsButtonWaitRelease = false; // the A press that closed the menu is not an order to fold the tips
    FWindSimReserveGrab ReserveGrab;
    FWindSimHoldButton ReserveHold;
    float ThrowReserveS = 0.0f;

    // Review option -WindSimHold=left,right,shift,ears,bstall,reserve: fixed controls for screenshots.
    bool bHoldReviewInput = false;
    FWindSimControlInput ReviewInput;
    // -WindSimThen=seconds,left,right: other brakes from that simulated time, to show a spin or an exit.
    float ReviewThenS = -1.0f;
    FVector2f ReviewThenBrakes = FVector2f::ZeroVector;

    // End of the flight: show the result for a moment, then the menu, once.
    static constexpr float EndMenuDelayS = 4.0f;
    static constexpr float CrashEndMenuDelayS = 6.0f;
    static constexpr float CrashDroneDelayDesktopS = 1.0f;
    static constexpr float CrashDroneDelayVrS = 1.5f;
    static constexpr float CrashDroneDistanceCm = 760.0f;
    static constexpr float CrashDronePitchDeg = -22.0f;
    static constexpr float CrashDroneOrbitRateDegS = 14.0f;
    double LiftoffS = -1.0;
    double ContactS = -1.0;
    double ContactGroundspeedMs = 0.0;
    float FlightEndedS = 0.0f;
    bool bEndMenuShown = false;
    float CrashFall = 0.0f; // [0, 1] pilot falling over after a crash
    float CrashElapsedS = 0.0f;
    bool bCrashDroneCamera = false;
    bool bSavedExternalBeforeCrash = false;

    // Headset link (Quest over Link or Air Link): pause and wait instead of closing the program.
    static constexpr float HeadsetLostExitS = 180.0f;
    bool bHmdWasActive = false;
    bool bHeadsetLinkLost = false;
    float HeadsetLostS = 0.0f;
    float VrHealthLogS = 0.0f;
    float WorstFrameMs = 0.0f;

    // Interactive Intro Page & Flight Menu state (Desktop + VR)
    bool bIntroPageOpen = false;
    bool bHasLaunchedOnce = false;
    bool bSiteSceneHidden = false;
    bool bSavedPathOverlayVisible = false;
    bool bSavedAerologyVisible = false;
    int32 ActiveIntroPresetIndex = 0;
    bool bMenuOpen = false;
    bool bMenuHelpPage = false;
    bool bSitePage = false;
    bool bVrPageReview = false;
    bool bWholeMap = true;
    bool bSiteCamera = false; // The page of the site borrowed the outside view
    EWindSimControlsTab ControlsTab = EWindSimControlsTab::Keyboard;
    TArray<FWindSimHit> PageHits;
    FVector2D LastPointer = FVector2D(-1.0, -1.0);
    // What the right controller points at: a place on the page in [0, 1], or a site on the map
    FVector2D VrPointer = FVector2D(-1.0, -1.0);
    int32 VrPointedSite = INDEX_NONE;
    bool bMenuAerologyPage = false;
    bool bMenuFeedbackPage = false;

    // Guided flight, replay and feedback (P4-B3)
    FWindSimGuide Guide;
    bool bGuideEnabled = false;
    uint64 GuideTick = 0;
    FString TraceFolder;
    FWindSimAerologySettings AerologyBeforeReplay;
    int32 RouteBeforeReplay = INDEX_NONE;
    bool bReplayEndLogged = false;
    FWindSimFeedback Feedback;
    FString FeedbackFolder;
    FString FeedbackSavedIn;
    int32 MenuSelectedIndex = 0;
    int32 MenuConfirmIndex = INDEX_NONE;
    bool bMenuStickWaitForCenter = false;
    float VrMenuStickCooldownS = 0.0f;
    float VrMenuRedrawTimer = 0.0f;
    bool bPrevMenuTriggerDown = false;
    bool bVrMenuDirty = true;
    bool bVrMenuPlacementPending = true;
    bool bLastVrMenuIntro = false;
    FVector LastVrMenuRigPosCm = FVector::ZeroVector;

    // Live configurable aerology & time-of-day settings
    FWindSimAerologySettings AerologySettings;
    bool bCustomAerologyActive = false;
};
