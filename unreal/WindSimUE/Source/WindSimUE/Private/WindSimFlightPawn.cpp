#include "WindSimFlightPawn.h"
#include "WindSimSiteStore.h"
#include "HAL/PlatformProcess.h"
#include "GameFramework/HUD.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Camera/CameraActor.h"
#include "WindSimCoord.h"

#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "InputCoreTypes.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "HAL/PlatformMemory.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MotionControllerComponent.h"
#include "RHI.h"
#include "RHIStats.h"
#include "Components/StereoLayerComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "WindSimAerologyActor.h"
#include "WindSimAudioComponent.h"
#include "WindSimCanopyComponent.h"
#include "WindSimCloudscape.h"
#include "WindSimHarnessComponent.h"
#include "WindSimLanguage.h"
#include "WindSimGuidePathActor.h"
#include "WindSimPathOverlayActor.h"
#include "WindSimRegionMap.h"
#include "WindSimStudio.h"
#include "WindSimPlaceMarkersActor.h"
#include "WindSimRouteActor.h"
#include "WindSimRouteResults.h"
#include "WindSimUE.h"
#include "WindSimVarioComponent.h"
#include "WindSimVegetationActor.h"
#include "WindSimWindsockActor.h"

namespace
{
    // The flight to start once the map of another site has loaded.
    TOptional<FWindSimSavedSettings> GPendingStart;
    // True: take off at once. False: show the page of the site.
    bool GPendingTakeOff = false;
    // The saved settings choose the first site and window of the program, not those after a change of map.
    bool GStartedOnce = false;
}

AWindSimFlightPawn::AWindSimFlightPawn()
{
    PrimaryActorTick.bCanEverTick = true;
    RouteResultsPath = FWindSimRouteResult::GetDefaultPath();
    AutoPossessPlayer = EAutoReceiveInput::Disabled;

    FlightRoot = CreateDefaultSubobject<USceneComponent>(TEXT("FlightRoot"));
    SetRootComponent(FlightRoot);

    HarnessPivot = CreateDefaultSubobject<USceneComponent>(TEXT("HarnessPivot"));
    HarnessPivot->SetupAttachment(FlightRoot);
    // Keep the pilot eye and canopy rig at standing eye height above ground contact (AGL = 0).
    HarnessPivot->SetRelativeLocation(FVector(0.0f, 0.0f, PilotStandingEyeHeightCm));

    CameraGimbal = CreateDefaultSubobject<USceneComponent>(TEXT("CameraGimbal"));
    CameraGimbal->SetupAttachment(HarnessPivot);

    PilotCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("PilotCamera"));
    PilotCamera->SetupAttachment(CameraGimbal);
    PilotCamera->SetFieldOfView(88.0f);
    PilotCamera->bUsePawnControlRotation = false;

    // OpenXR / Meta Quest 3 Motion Controllers (Left & Right)
    LeftMotionController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftMotionController"));
    LeftMotionController->SetupAttachment(CameraGimbal);
    LeftMotionController->SetTrackingMotionSource(FName("Left"));

    RightMotionController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightMotionController"));
    RightMotionController->SetupAttachment(CameraGimbal);
    RightMotionController->SetTrackingMotionSource(FName("Right"));

    PointerController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("PointerController"));
    PointerController->SetupAttachment(CameraGimbal);
    PointerController->SetTrackingMotionSource(FName("RightAim"));
    PointerBeam = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PointerBeam"));
    PointerBeam->SetupAttachment(PointerController);
    PointerBeam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PointerBeam->SetCastShadow(false);
    PointerBeam->SetVisibility(false);

    CloudRenderer = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("CloudRenderer"));
    CloudRenderer->SetupAttachment(FlightRoot);
    CloudRenderer->SetAbsolute(true, true, true);
    CloudRenderer->SetVisibility(false);
    CloudRenderer->TracingMaxDistanceMode = EVolumetricCloudTracingMaxDistanceMode::DistanceFromPointOfView;
    CloudRenderer->TracingStartMaxDistance = 45.0f;
    CloudRenderer->TracingMaxDistance = 45.0f;
    // Clouds are a few hundred metres thick. The default of 15 km wastes the shadow samples.
    CloudRenderer->ShadowTracingDistance = 1.0f;
    // One sample every 26 m. The default of 156 m turns the billows into grain.
    CloudRenderer->ViewSampleCountScale = 6.0f;
    CloudRenderer->bVisibleInRealTimeSkyCaptures = false;
    CloudRenderer->GroundAlbedo = FColor(95, 100, 90); // Forest and meadows, for the light under the clouds
    Cloudscape = CreateDefaultSubobject<UWindSimCloudscapeComponent>(TEXT("Cloudscape"));
    Cloudscape->SetRenderer(CloudRenderer);

    LeftBrakeToggleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftBrakeToggleMesh"));
    LeftBrakeToggleMesh->SetupAttachment(LeftMotionController);
    LeftBrakeToggleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LeftBrakeToggleMesh->SetRelativeScale3D(FVector(0.05f, 0.05f, 0.14f));
    LeftBrakeToggleMesh->SetVisibility(false);

    RightBrakeToggleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightBrakeToggleMesh"));
    RightBrakeToggleMesh->SetupAttachment(RightMotionController);
    RightBrakeToggleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RightBrakeToggleMesh->SetRelativeScale3D(FVector(0.05f, 0.05f, 0.14f));
    RightBrakeToggleMesh->SetVisibility(false);

    // Face-locked by default in UE. The compact strip spans 16.7 to 24.6 degrees below the sightline.
    VrFlightDeckLayer = CreateDefaultSubobject<UStereoLayerComponent>(TEXT("VrFlightDeckLayer"));
    VrFlightDeckLayer->SetupAttachment(PilotCamera);
    VrFlightDeckLayer->SetRelativeLocation(FVector(165.0, 0.0, -62.5));
    VrFlightDeckLayer->SetQuadSize(FVector2D(118.0, 118.0 * 224.0 / 1024.0));
    VrFlightDeckLayer->bNoAlphaChannel = true;
    VrFlightDeckLayer->SetVisibility(false);

    VrAlertLayer = CreateDefaultSubobject<UStereoLayerComponent>(TEXT("VrAlertLayer"));
    VrAlertLayer->SetupAttachment(PilotCamera);
    VrAlertLayer->SetRelativeLocation(FVector(165.0, 0.0, -44.0));
    VrAlertLayer->SetQuadSize(FVector2D(120.0, 9.0));
    VrAlertLayer->bNoAlphaChannel = true;
    VrAlertLayer->SetVisibility(false);

    // Interactive VR Start Screen & Pilot Menu overlay (world-locked so it does not chase the head)
    VrMenuLayer = CreateDefaultSubobject<UWindSimWorldLockedStereoLayerComponent>(TEXT("VrMenuLayer"));
    VrMenuLayer->SetupAttachment(HarnessPivot);
    VrMenuLayer->SetRelativeLocation(FVector(148.0, 0.0, 12.0));
    VrMenuLayer->SetQuadSize(FVector2D(142.0, 94.7));
    VrMenuLayer->SetPriority(100);
    VrMenuLayer->bSupportsDepth = false;
    VrMenuLayer->bNoAlphaChannel = true;
    VrMenuLayer->SetVisibility(false);

    // Enlarged VR Vario Tablet Magnifier overlay (toggled via Left Thumbstick Click or Pilot Menu)
    VrVarioZoomLayer = CreateDefaultSubobject<UStereoLayerComponent>(TEXT("VrVarioZoomLayer"));
    VrVarioZoomLayer->SetupAttachment(PilotCamera);
    VrVarioZoomLayer->SetRelativeLocation(FVector(126.0, 0.0, -6.0));
    VrVarioZoomLayer->SetQuadSize(FVector2D(96.0, 60.0));
    VrVarioZoomLayer->bNoAlphaChannel = true;
    VrVarioZoomLayer->SetVisibility(false);

    // The game draws these panels again and again. Without this flag Unreal makes OpenXR images that may be
    // sent once only: the second time is an error, which SteamVR answers by ending the game.
    for (UStereoLayerComponent* Layer : {VrFlightDeckLayer.Get(), VrAlertLayer.Get(), VrMenuLayer.Get(), VrVarioZoomLayer.Get()})
    {
        Layer->bLiveTexture = true;
    }

    CanopyComponent = CreateDefaultSubobject<UWindSimCanopyComponent>(TEXT("CanopyComponent"));
    CanopyComponent->SetupAttachment(HarnessPivot);

    HarnessComponent = CreateDefaultSubobject<UWindSimHarnessComponent>(TEXT("HarnessComponent"));
    HarnessComponent->SetupAttachment(HarnessPivot);

    VarioComponent = CreateDefaultSubobject<UWindSimVarioComponent>(TEXT("VarioComponent"));

    // Simple visual marker for §3.2 `test.drift_point` mode
    DriftMarkerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DriftPointMarker"));
    DriftMarkerMesh->SetupAttachment(FlightRoot);
    DriftMarkerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    DriftMarkerMesh->SetRelativeScale3D(FVector(1.5f, 1.5f, 1.5f));
    DriftMarkerMesh->SetVisibility(false);

    AudioComponent = CreateDefaultSubobject<UWindSimAudioComponent>(TEXT("FlightAudio"));
}

bool FWindSimLaunchRunLatch::Update(bool bHeld, bool bOnLaunch, const FWindSimRawInputs& Raw)
{
    const bool bPushed = Raw.bKeySpeedBar || Raw.bKeyLaunchRun ||
        FMath::Max3(Raw.GamepadLeftStickY, Raw.VrLeftStickY, Raw.VrRightStickY) > 0.1f;
    return bPushed && (bOnLaunch || bHeld);
}

FWindSimControlInput AWindSimFlightPawn::ComputeMappedControls(const FWindSimRawInputs& Raw)
{
    FWindSimVrPoseInput EmptyPose;
    FWindSimVrCalibration DefaultCalib;
    FWindSimComfortSettings DefaultComfort;
    return ComputeMappedControlsP2(Raw, EmptyPose, DefaultCalib, DefaultComfort);
}

FWindSimControlInput AWindSimFlightPawn::ComputeMappedControlsP2(
    const FWindSimRawInputs& Raw,
    const FWindSimVrPoseInput& VrPose,
    const FWindSimVrCalibration& Calibration,
    const FWindSimComfortSettings& Comfort)
{
    FWindSimControlInput Out;

    // Speed bar and weight shift together on one stick.
    const FVector2f PadStick = FWindSimVrControls::StretchDiagonal(Raw.GamepadLeftStickX, Raw.GamepadLeftStickY);
    const FVector2f LeftStick = FWindSimVrControls::StretchDiagonal(Raw.VrLeftStickX, Raw.VrLeftStickY);
    const FVector2f RightStick = FWindSimVrControls::StretchDiagonal(Raw.VrRightStickX, Raw.VrRightStickY);

    // Virtual toggle travel (pulling tracked Touch controller down below calibrated/grabbed top Z).
    // - ButtonsOnly: triggers control brakes; arm movement never triggers brakes.
    // - GrabToggles: trigger near the loop or side Grip grabs the handle.
    // - DirectHands: triggers are IGNORED; pulling arms/hands downward directly pulls brakes (no grip needed).
    // - Both (Hybrid): triggers work for quick braking AND gripping a tracked controller pulls brake by arm height
    //   (no longer slamming 100% brake just for squeezing Grip!).
    const bool bAllowHands = (Comfort.VrBrakeMode != EWindSimVrBrakeMode::ButtonsOnly);
    const bool bAllowTriggers = (Comfort.VrBrakeMode == EWindSimVrBrakeMode::ButtonsOnly ||
                                 Comfort.VrBrakeMode == EWindSimVrBrakeMode::Both);
    const bool bRequireGripForHands = (Comfort.VrBrakeMode == EWindSimVrBrakeMode::Both ||
                                       Comfort.VrBrakeMode == EWindSimVrBrakeMode::GrabToggles);

    const float ToggleLeft = bAllowHands
        ? FWindSimVrControls::ComputeVirtualToggleBrake(
              VrPose.LeftControllerLocalPosCm.Z,
              Calibration.LeftToggleTopZCm,
              Calibration.ToggleFullTravelCm,
              Raw.bLeftTriggerGrab ? 1.0f : FMath::Max(Raw.VrLeftGrip, VrPose.LeftGrip),
              VrPose.bLeftControllerTracked,
              bRequireGripForHands)
        : 0.0f;
    const float ToggleRight = bAllowHands
        ? FWindSimVrControls::ComputeVirtualToggleBrake(
              VrPose.RightControllerLocalPosCm.Z,
              Calibration.RightToggleTopZCm,
              Calibration.ToggleFullTravelCm,
              Raw.bRightTriggerGrab ? 1.0f : FMath::Max(Raw.VrRightGrip, VrPose.RightGrip),
              VrPose.bRightControllerTracked,
              bRequireGripForHands)
        : 0.0f;

    // When a controller is tracked in Hybrid mode, Grip grabs the virtual toggle (arm height controls brake)
    // instead of slamming 100% brake. Keep Grip button fallback only when untracked or in ButtonsOnly mode.
    const bool bAllowGripAsButtonL = bAllowTriggers &&
        (Comfort.VrBrakeMode == EWindSimVrBrakeMode::ButtonsOnly || !VrPose.bLeftControllerTracked);
    const bool bAllowGripAsButtonR = bAllowTriggers &&
        (Comfort.VrBrakeMode == EWindSimVrBrakeMode::ButtonsOnly || !VrPose.bRightControllerTracked);

    const float VrBtnLeft = bAllowTriggers
        ? FMath::Max(FMath::Clamp(Raw.VrLeftTrigger, 0.0f, 1.0f),
                     bAllowGripAsButtonL ? FMath::Clamp(Raw.VrLeftGrip, 0.0f, 1.0f) : 0.0f)
        : 0.0f;
    const float VrBtnRight = bAllowTriggers
        ? FMath::Max(FMath::Clamp(Raw.VrRightTrigger, 0.0f, 1.0f),
                     bAllowGripAsButtonR ? FMath::Clamp(Raw.VrRightGrip, 0.0f, 1.0f) : 0.0f)
        : 0.0f;

    const float VrLeft = FMath::Max(VrBtnLeft, ToggleLeft);
    const float VrRight = FMath::Max(VrBtnRight, ToggleRight);

    const float KeyLeft = Raw.bKeyLeftBrake ? 1.0f : (Raw.bKeySymBrake ? 0.65f : 0.10f);
    const float KeyRight = Raw.bKeyRightBrake ? 1.0f : (Raw.bKeySymBrake ? 0.65f : 0.10f);

    const float VrLaunchLeft = bAllowTriggers ? Raw.VrLeftTrigger : 0.0f;
    const float VrLaunchRight = bAllowTriggers ? Raw.VrRightTrigger : 0.0f;
    Out.LeftBrake = FMath::Clamp(FMath::Max3(KeyLeft, Raw.GamepadLeftTrigger, Raw.bLaunchGrips ? VrLaunchLeft : VrLeft), 0.0f, 1.0f);
    Out.RightBrake = FMath::Clamp(FMath::Max3(KeyRight, Raw.GamepadRightTrigger, Raw.bLaunchGrips ? VrLaunchRight : VrRight), 0.0f, 1.0f);

    // Weight shift [-1 left, +1 right]: pick strongest active analog stick, keyboard, or calibrated lean
    // STRICT FREE-LOOK INVARIANT: ComputeHeadsetLeanWeightShift never reads HMD Yaw or Pitch.
    float BestWeight = FMath::Clamp(Raw.KeyWeightShift, -1.0f, 1.0f);
    auto PickStronger = [&](float Candidate)
    {
        if (FMath::Abs(Candidate) > 0.08f && FMath::Abs(Candidate) > FMath::Abs(BestWeight))
        {
            BestWeight = FMath::Clamp(Candidate, -1.0f, 1.0f);
        }
    };
    PickStronger(PadStick.X);
    PickStronger(LeftStick.X);
    PickStronger(RightStick.X);
    // On the ground the head may look around and lean: only the sticks and keys turn the pilot.
    Out.GroundYawRate = BestWeight;
    PickStronger(FWindSimVrControls::ComputeHeadsetLeanWeightShift(
        VrPose, Calibration, Comfort.bHeadsetLeanEnabled));
    Out.WeightShift = BestWeight;

    // Speed bar [0, 1]: keyboard or forward push on gamepad/VR thumbsticks
    const float VrBar = FMath::Max(FMath::Clamp(LeftStick.Y, 0.0f, 1.0f),
                                   FMath::Clamp(RightStick.Y, 0.0f, 1.0f));
    const float PadBar = FMath::Clamp(PadStick.Y, 0.0f, 1.0f);
    Out.SpeedBar = Raw.bLaunchRunHeld ? 0.0f
        : FMath::Clamp(FMath::Max3(Raw.bKeySpeedBar ? 1.0f : 0.0f, PadBar, VrBar), 0.0f, 1.0f);

    // P2 launch run, A-riser inflation pull, and ground steering hooks
    Out.LaunchThrottle = FMath::Clamp(
        FMath::Max3(Raw.bKeyLaunchRun ? 1.0f : 0.0f, PadBar, VrBar), -1.0f, 1.0f);
    const float DualGrip = FMath::Min(FMath::Clamp(Raw.VrLeftGrip, 0.0f, 1.0f),
                                      FMath::Clamp(Raw.VrRightGrip, 0.0f, 1.0f));
    Out.InflationPull = FMath::Clamp(
        FMath::Max(Raw.bKeyInflationPull ? 1.0f : 0.0f, DualGrip), 0.0f, 1.0f);

    // Descent manoeuvres. The hands hold the risers in a B-stall, so the brakes stay up.
    // Buttons are allowed to brake in big ears: that is how the pilot helps them reopen.
    Out.BigEars = FMath::Clamp(FMath::Max(Raw.bBigEarsButton ? 1.0f : 0.0f, Raw.VrBigEars), 0.0f, 1.0f);
    Out.BStall = FMath::Clamp(FMath::Max(Raw.bBStallButton ? 1.0f : 0.0f, Raw.VrBStall), 0.0f, 1.0f);
    Out.bThrowReserve = Raw.bThrowReserve;
    if (Out.BStall > 0.0f || Raw.bRisersHeld)
    {
        Out.LeftBrake = Out.RightBrake = 0.0f;
        Out.InflationPull = 0.0f;
    }
    if (Out.BStall > 0.0f)
    {
        Out.BigEars = 0.0f;
        Out.SpeedBar = 0.0f;
    }

    return Out;
}

void AWindSimFlightPawn::BeginPlay()
{
    Super::BeginPlay();

    FCoreDelegates::VRHeadsetLost.AddUObject(this, &AWindSimFlightPawn::HandleHeadsetLost);
    FCoreDelegates::VRHeadsetReconnected.AddUObject(this, &AWindSimFlightPawn::HandleHeadsetReconnected);

    // Warm up the shared P1 elevation tiles before showing the first frame.
    // Request them together, then let normal distance streaming resume after launch.
    if (FApp::CanEverRender())
    {
        TSet<UTexture2D*> Heights;
        for (TActorIterator<ALandscape> It(GetWorld()); It; ++It)
        {
            for (ULandscapeComponent* Component : It->LandscapeComponents)
            {
                if (UTexture2D* Tile = Component->GetHeightmap())
                {
                    Heights.Add(Tile);
                }
            }
        }
        for (UTexture2D* Tile : Heights)
        {
            Tile->SetForceMipLevelsToBeResident(5.f);
            Tile->StreamIn(Tile->GetNumMips(), true);
        }
        for (UTexture2D* Tile : Heights)
        {
            Tile->WaitForStreaming();
        }
    }

    if (DriftMarkerMesh != nullptr && DriftMarkerMesh->GetStaticMesh() == nullptr)
    {
        if (UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
        {
            DriftMarkerMesh->SetStaticMesh(SphereMesh);
        }
    }

    if (UStaticMesh* CylMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
    {
        if (PointerBeam != nullptr) PointerBeam->SetStaticMesh(CylMesh);
        if (LeftBrakeToggleMesh != nullptr) LeftBrakeToggleMesh->SetStaticMesh(CylMesh);
        if (RightBrakeToggleMesh != nullptr) RightBrakeToggleMesh->SetStaticMesh(CylMesh);
    }

    InitVrFlightDeck();

    // Select quality profile: explicit CLI override, else VR Comfort 72 Hz in HMD or Flat Screen on desktop
    const bool bHmdActive = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
    EWindSimQualityProfile InitialProfile =
        bHmdActive ? EWindSimQualityProfile::VrComfort72Hz : EWindSimQualityProfile::FlatScreen;
    FWindSimVrControls::ParseQualityProfileFromCommandLine(InitialProfile);
    ActionSetQualityProfile(InitialProfile);
    ApplyTrackingOriginForSeatedMode();

    // The loaded map decides the site. The start page can open the map of another one.
    FWindSimSiteOption::SetActiveForMap(UWorld::RemovePIEPrefix(GetWorld()->GetMapName()));
    FWindSimSiteOption::SetActiveLaunch(0);
    SetAvailableSites(FWindSimSiteOption::FindAll());

    // Load the extensible Glider & Harness Library
    EquipmentLibrary.LoadFromDisk();
    ActiveGliderIndex = EquipmentLibrary.GetDefaultGliderIndex();
    ActiveHarnessIndex = EquipmentLibrary.GetDefaultHarnessIndex();
    ActivePilotGender = EWindSimPilotGender::Male;
    bIntroGroundStart = true;
    bIntroHighStart = false;

    // The default wing of the catalog first, then the others
    IntroSelectableGliderIndices.Reset();
    if (EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex))
    {
        IntroSelectableGliderIndices.Add(ActiveGliderIndex);
        for (int32 I = 0; I < EquipmentLibrary.GetGliders().Num(); ++I) IntroSelectableGliderIndices.AddUnique(I);
    }
    ActiveIntroGliderIndex = 0;
    if (IntroSelectableGliderIndices.IsValidIndex(0))
    {
        ActiveGliderIndex = IntroSelectableGliderIndices[0];
    }

    if (EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex))
    {
        const FWindSimGliderVisualSpec& DefaultGlider = EquipmentLibrary.GetGliders()[ActiveGliderIndex];
        SessionAdapter.SetEquipmentOverride(DefaultGlider.Id, DefaultGlider.EquipmentFilePath);
        if (CanopyComponent != nullptr)
        {
            CanopyComponent->ApplyGliderSpec(DefaultGlider);
        }
    }
    if (EquipmentLibrary.GetHarnesses().IsValidIndex(ActiveHarnessIndex) && HarnessComponent != nullptr)
    {
        HarnessComponent->ApplyHarnessSpec(EquipmentLibrary.GetHarnesses()[ActiveHarnessIndex]);
        HarnessComponent->SetPilotGender(ActivePilotGender);
    }

    // Start on the ground at the main launch, with airborne/uniform fallbacks
    if (!SessionAdapter.CreateGroundLaunchSession())
    {
        UE_LOG(LogWindSimUE, Warning,
               TEXT("WindSimFlightPawn: P2 ground-launch session failed (%s); trying P1 airborne ridge"),
               *SessionAdapter.GetLastError());
        if (!SessionAdapter.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja))
        {
            UE_LOG(LogWindSimUE, Warning,
                   TEXT("WindSimFlightPawn: Ridge session failed (%s); trying Uniform fallback"),
                   *SessionAdapter.GetLastError());
            SessionAdapter.CreateAirborneSession(EWindSimWindMode::Uniform);
        }
    }

    // Apply default weather, month, hour, and aerology immediately so the live 3D backdrop matches defaults
    AerologySettings = FWindSimAerologySettings::ForActiveSite();
    ApplyAerologySettings(AerologySettings);

    FindOrSpawnPathOverlay();
    if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor())
    {
        Aero->SetAerologyVisible(FParse::Param(FCommandLine::Get(), TEXT("WindSimFlow")));
    }
    UpdateModeVisuals();

    if (VarioComponent != nullptr)
    {
        VarioComponent->InitializeRenderTarget();
        VarioComponent->RebuildTerrainCache(SessionAdapter);
        if (HarnessComponent != nullptr)
        {
            HarnessComponent->SetVarioScreenTexture(VarioComponent->GetRenderTarget());
        }
        if (VrVarioZoomLayer != nullptr && VarioComponent->GetRenderTarget() != nullptr)
        {
            VrVarioZoomLayer->SetTexture(VarioComponent->GetRenderTarget());
        }
    }

    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    if (T.bValid)
    {
        SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
    }

    // Repeatable review shots: -WindSimView=EastM,NorthM,UpM,YawDeg,PitchDeg (desktop, visual only)
    // or -WindSimExternal for the pilot and wing. -WindSimAirborne starts in flight and
    // -WindSimFemale selects the female pilot.
    // -WindSimHarness=Id picks a harness of the catalog.
    FString HarnessId;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimHarness="), HarnessId) && HarnessComponent != nullptr)
    {
        if (const FWindSimHarnessSpec* Chosen = EquipmentLibrary.FindHarnessById(HarnessId))
        {
            ActiveHarnessIndex = static_cast<int32>(Chosen - EquipmentLibrary.GetHarnesses().GetData());
            HarnessComponent->ApplyHarnessSpec(*Chosen);
        }
    }
    // -WindSimWing=Id picks a wing, before the start options below make their session. -WindSimGuide turns the
    // guided flight on.
    FString WingId;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimWing="), WingId) && CanopyComponent != nullptr)
    {
        if (const FWindSimGliderVisualSpec* Chosen = EquipmentLibrary.FindGliderById(WingId))
        {
            ActiveGliderIndex = static_cast<int32>(Chosen - EquipmentLibrary.GetGliders().GetData());
            ActiveIntroGliderIndex = FMath::Max(0, IntroSelectableGliderIndices.IndexOfByKey(ActiveGliderIndex));
            SessionAdapter.SetEquipmentOverride(Chosen->Id, Chosen->EquipmentFilePath);
            CanopyComponent->ApplyGliderSpec(*Chosen);
        }
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("WindSimGuide"))) bGuideEnabled = true;
    if (FParse::Param(FCommandLine::Get(), TEXT("WindSimFemale")) && HarnessComponent != nullptr)
    {
        ActivePilotGender = EWindSimPilotGender::Female;
        HarnessComponent->SetPilotGender(ActivePilotGender);
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("WindSimAirborne")) &&
        (FParse::Param(FCommandLine::Get(), TEXT("WindSimHigh"))
             ? SessionAdapter.CreateHighSession()
             : SessionAdapter.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja)))
    {
        SetActorLocationAndRotation(SessionAdapter.GetTelemetry().PositionUeCm, SessionAdapter.GetTelemetry().AttitudeUe);
    }
    // -WindSimScenario=FilePath starts from any scenario, for example just above the landing field.
    FString ScenarioArg;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimScenario="), ScenarioArg) &&
        SessionAdapter.CreateFromScenarioFile(ScenarioArg, EWindSimSportMode::Paragliding, EWindSimWindMode::Soaring))
    {
        bCustomAerologyActive = false;
        SetActorLocationAndRotation(SessionAdapter.GetTelemetry().PositionUeCm, SessionAdapter.GetTelemetry().AttitudeUe);
        if (IsValid(AerologyActor)) AerologyActor->RebuildFromSession(SessionAdapter);
    }
    // -WindSimLaunch=1.. starts from a launch of the site.
    int32 ReviewLaunch = 0;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimLaunch="), ReviewLaunch))
    {
        SelectLaunch(ReviewLaunch - 1);
        if (SessionAdapter.CreateGroundLaunchSession())
        {
            ApplyAerologySettings(AerologySettings);
            SetActorLocationAndRotation(SessionAdapter.GetTelemetry().PositionUeCm, SessionAdapter.GetTelemetry().AttitudeUe);
        }
    }
    // -WindSimMode=1..4 selects a thermal mode, -WindSimDay=N its day and -WindSimRoute=1.. a route.
    int32 ReviewMode = 0, ReviewRoute = 0;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimMode="), ReviewMode))
    {
        FWindSimAerologySettings Day = AerologySettings;
        Day.SelectThermalMode(static_cast<EWindSimThermalMode>(FMath::Clamp(ReviewMode, 0, 4)));
        FParse::Value(FCommandLine::Get(), TEXT("WindSimDay="), Day.DaySeed);
        ApplyAerologySettings(Day);
    }
    // -WindSimWeather=0.. picks the sky: clear, cumulus, partly cloudy, overcast, mistral.
    int32 ReviewWeather = 0;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimWeather="), ReviewWeather))
    {
        FWindSimAerologySettings Day = AerologySettings;
        Day.Weather = static_cast<EWindSimWeatherCondition>(FMath::Clamp(ReviewWeather, 0, 4));
        ApplyAerologySettings(Day);
    }
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimRoute="), ReviewRoute))
    {
        ActionSelectRoute(ReviewRoute - 1);
    }
    FString HoldArg;
    TArray<FString> HoldValues;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimHold="), HoldArg, false) &&
        HoldArg.ParseIntoArray(HoldValues, TEXT(",")) == 6)
    {
        ReviewInput.LeftBrake = FCString::Atof(*HoldValues[0]);
        ReviewInput.RightBrake = FCString::Atof(*HoldValues[1]);
        ReviewInput.WeightShift = FCString::Atof(*HoldValues[2]);
        ReviewInput.BigEars = FCString::Atof(*HoldValues[3]);
        ReviewInput.BStall = FCString::Atof(*HoldValues[4]);
        ReviewInput.bThrowReserve = FCString::Atof(*HoldValues[5]) > 0.5f;
        bHoldReviewInput = true;
    }
    TArray<FString> ThenValues;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimThen="), HoldArg, false) &&
        HoldArg.ParseIntoArray(ThenValues, TEXT(",")) == 3)
    {
        ReviewThenS = FCString::Atof(*ThenValues[0]);
        ReviewThenBrakes = FVector2f(FCString::Atof(*ThenValues[1]), FCString::Atof(*ThenValues[2]));
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("WindSimLevelRig")))
    {
        // Shows on the desktop what the levelled VR rig shows in the headset.
        ComfortSettings.bStabilizedHorizonEnabled = true;
        ComfortSettings.HorizonStabilizeFactor = 1.0f;
    }
    FString LookArg, LookYaw, LookPitch;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimLook="), LookArg, false) &&
        LookArg.Split(TEXT(","), &LookYaw, &LookPitch))
    {
        LookYawDeg = ExternalOrbitYawDeg = FCString::Atof(*LookYaw);
        LookPitchDeg = ExternalOrbitPitchDeg = FCString::Atof(*LookPitch);
    }
    FString ViewArg;
    TArray<FString> View;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimView="), ViewArg, false) &&
        ViewArg.ParseIntoArray(View, TEXT(",")) == 5)
    {
        double V[5];
        for (int32 I = 0; I < 5; ++I) V[I] = FCString::Atod(*View[I]);
        if (auto* ReviewCamera = GetWorld()->SpawnActor<ACameraActor>(
                WindSimCoord::EnuMetersToUeCm(V[0], V[1], V[2]), FRotator(V[4], V[3], 0.0)))
        {
            ReviewCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
            FTimerHandle Unused;
            GetWorldTimerManager().SetTimer(Unused, FTimerDelegate::CreateWeakLambda(this, [this, ReviewCamera]()
            {
                if (auto* PC = Cast<APlayerController>(GetController()))
                {
                    PC->SetViewTarget(ReviewCamera);
                    if (PC->GetHUD() != nullptr) PC->GetHUD()->bShowHUD = false;
                }
            }), 0.2f, false);
        }
    }
    bExternalCamera = FParse::Param(FCommandLine::Get(), TEXT("WindSimExternal"));
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimChaseM="), ReviewChaseDistanceCm))
    {
        ReviewChaseDistanceCm = FMath::Clamp(ReviewChaseDistanceCm, 2.0f, 60.0f) * 100.0f;
    }
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimFocusUpM="), ReviewFocusUpCm))
    {
        ReviewFocusUpCm *= 100.0f;
    }
    // -WindSimShot=FilePath saves one frame without the display after -WindSimShotAt seconds (6), then quits.
    FString ShotPath;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimShot="), ShotPath))
    {
        float ShotAtS = 6.0f;
        FParse::Value(FCommandLine::Get(), TEXT("WindSimShotAt="), ShotAtS);
        FTimerHandle Shot, Quit;
        GetWorldTimerManager().SetTimer(Shot, FTimerDelegate::CreateWeakLambda(this, [this, ShotPath]()
        {
            const auto* PC = Cast<APlayerController>(GetController());
            const bool bHud = FParse::Param(FCommandLine::Get(), TEXT("WindSimShotHud"));
            if (PC != nullptr && PC->GetHUD() != nullptr) PC->GetHUD()->bShowHUD = bHud;
            FScreenshotRequest::RequestScreenshot(ShotPath, bHud, false);
        }), FMath::Max(ShotAtS, 0.5f), false);
        // Timers outlive a level: the one of the start map must not close the site that opens after it.
        GetWorldTimerManager().SetTimer(Quit, FTimerDelegate::CreateWeakLambda(this, []()
        {
            FPlatformMisc::RequestExit(false);
        }), FMath::Max(ShotAtS, 0.5f) + 1.5f, false);
    }

    // -WindSimTrace=Folder writes the traces of the flights there, also without the start page.
    FString TraceArg, ReplayArg;
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimTrace="), TraceArg)) SetTraceFolder(TraceArg);

    // -WindSimLang=fr|en wins over the saved language, once: the menu can still change it.
    FString LanguageArg;
    EWindSimLanguage ArgLanguage = EWindSimLanguage::French;
    const bool bLanguageArg = FParse::Value(FCommandLine::Get(), TEXT("WindSimLang="), LanguageArg) &&
        FWindSimLanguage::FromCode(LanguageArg, ArgLanguage);
    if (bLanguageArg && !GStartedOnce) FWindSimLanguage::Set(ArgLanguage);

    // Show VR-compatible Intro Page on normal interactive startup; skip during unattended profiling/tests
    const bool bSkipIntro = FApp::IsUnattended() ||
        FParse::Param(FCommandLine::Get(), TEXT("WindSimSkipIntro"));
    if (!bSkipIntro)
    {
        bHasLaunchedOnce = false;
        // -WindSimSettings=FilePath uses another settings file. Review shots keep none without it.
        if (!FParse::Value(FCommandLine::Get(), TEXT("WindSimSettings="), SettingsPath) && ShotPath.IsEmpty() &&
            GetWorld()->IsGameWorld())
        {
            SettingsPath = FWindSimSavedSettings::GetDefaultPath();
            SetTraceFolder(FWindSimTrace::GetDefaultFolder());
            FeedbackFolder = FWindSimFeedback::GetDefaultFolder();
            bGuideEnabled = !FPaths::FileExists(SettingsPath); // First start on this machine
        }
        const bool bFirstStart = !GStartedOnce;
        GStartedOnce = true;
        TOptional<FWindSimSavedSettings> Start = MoveTemp(GPendingStart);
        GPendingStart.Reset();
        const bool bLaunchNow = Start.IsSet() && GPendingTakeOff;
        const bool bSiteNow = Start.IsSet() && !GPendingTakeOff;
        FWindSimSavedSettings Saved;
        const bool bHasSaved = !Start.IsSet() && !SettingsPath.IsEmpty() && FWindSimSavedSettings::Load(SettingsPath, Saved);
        if (bFirstStart && !bLanguageArg && !SettingsPath.IsEmpty())
        {
            // The first start on this machine follows Windows.
            FWindSimLanguage::Set(bHasSaved ? Saved.Language : FWindSimLanguage::OfSystem());
        }
        if (bHasSaved) Start = Saved;

        ActionOpenIntroPage();
        if (Start.IsSet()) ApplySettings(*Start);
        if (bFirstStart) ApplyWindowMode();
        if (bLaunchNow || (bHasSaved && bFirstStart && Start->bStartDirect && GetSelectedSite().bInstalled))
        {
            UE_LOG(LogWindSimUE, Log, TEXT("Starting at the chosen launch"));
            ActionLaunchFromIntro();
        }
        else if (bSiteNow)
        {
            ActionOpenSitePage();
        }
        // -WindSimPage=map|launches|site|air|controls opens a page for a review shot, -WindSimTab=0..2 a device,
        // -WindSimPageVr as in the headset (use a 3:2 window), -WindSimPageSite=0.. a site, -WindSimPageRow=0.. a row.
        bVrPageReview = FParse::Param(FCommandLine::Get(), TEXT("WindSimPageVr"));
        FString PageArg;
        if (FParse::Value(FCommandLine::Get(), TEXT("WindSimPage="), PageArg))
        {
            int32 Item = 0;
            if (FParse::Value(FCommandLine::Get(), TEXT("WindSimPageSite="), Item)) ActionSelectSite(Item);
            if (PageArg == TEXT("launches")) bWholeMap = false;
            if (FParse::Value(FCommandLine::Get(), TEXT("WindSimPageRow="), Item) && GetIntroRows().Contains(Item)) MenuSelectedIndex = Item;
            if (PageArg == TEXT("site") || PageArg == TEXT("air")) ActionContinueToSite();
            if (PageArg == TEXT("air")) ActionMenuSelectAndActivate(RowIntroAerology);
            if (PageArg == TEXT("controls"))
            {
                ActionOpenControlsPage();
                int32 Tab = 0;
                if (FParse::Value(FCommandLine::Get(), TEXT("WindSimTab="), Tab)) ControlsTab = static_cast<EWindSimControlsTab>(FMath::Clamp(Tab, 0, 2));
            }
        }
    }
    else
    {
        bHasLaunchedOnce = true;
        bIntroPageOpen = false;
        bMenuOpen = false;
    }
    // -WindSimReplay=FilePath flies a trace again, for example one from a tester.
    if (FParse::Value(FCommandLine::Get(), TEXT("WindSimReplay="), ReplayArg)) ActionStartReplay(ReplayArg);
}

void AWindSimFlightPawn::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);
    SyncDesktopCursorForMenu();
}

void AWindSimFlightPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    SaveSettings(); // With what changed in flight
    FCoreDelegates::VRHeadsetLost.RemoveAll(this);
    FCoreDelegates::VRHeadsetReconnected.RemoveAll(this);
    SessionAdapter.DestroySession();
    Super::EndPlay(EndPlayReason);
}

void AWindSimFlightPawn::HandleHeadsetLost()
{
    if (bHeadsetLinkLost)
    {
        return;
    }
    bHeadsetLinkLost = true;
    HeadsetLostS = 0.0f;
    if (GEngine != nullptr && !GIsEditor)
    {
        // The engine removes the frame limit here; do not run the GPU flat out while waiting.
        GEngine->SetMaxFPS(60.0f);
    }
    if (!IsSimulationPausedForUi())
    {
        ActionToggleMenu();
    }
    bVrMenuDirty = true;
    UE_LOG(LogWindSimUE, Warning,
           TEXT("Headset link lost at t=%.1f s: flight paused, waiting for the headset"),
           SessionAdapter.GetTelemetry().SimTimeS);
}

void AWindSimFlightPawn::HandleHeadsetReconnected()
{
    // The engine also reports the first connection. Only act after a loss.
    if (!bHeadsetLinkLost)
    {
        return;
    }
    const bool bEnabled = UHeadMountedDisplayFunctionLibrary::EnableHMD(true);
    UE_LOG(LogWindSimUE, Warning, TEXT("Headset is back after %.0f s: VR %s"),
           HeadsetLostS, bEnabled ? TEXT("restarting") : TEXT("could not restart"));
}

void AWindSimFlightPawn::UpdateHeadsetLink(bool bHmdActive, float DeltaSeconds)
{
    if (bHmdActive)
    {
        if (bHeadsetLinkLost)
        {
            // Stay (or become) paused: the pilot resumes from the menu once settled.
            bHeadsetLinkLost = false;
            if (!IsSimulationPausedForUi())
            {
                ActionToggleMenu();
            }
            ApplyTrackingOriginForSeatedMode();
            bVrMenuPlacementPending = true;
            bVrMenuDirty = true;
            UE_LOG(LogWindSimUE, Log, TEXT("VR restored, flight stays paused in the menu"));
        }
    }
    else if (bHmdWasActive)
    {
        HandleHeadsetLost();
    }
    bHmdWasActive = bHmdActive;

    if (bHeadsetLinkLost)
    {
        // Someone who resumes on the desktop screen keeps flying: only an unattended pause times out.
        HeadsetLostS = IsSimulationPausedForUi() ? HeadsetLostS + DeltaSeconds : 0.0f;
        if (HeadsetLostS >= HeadsetLostExitS)
        {
            UE_LOG(LogWindSimUE, Warning, TEXT("No headset for %.0f s: closing"), HeadsetLostS);
            HeadsetLostS = 0.0f;
            FPlatformMisc::RequestExit(false);
        }
    }
}

void AWindSimFlightPawn::LogVrHealth(bool bHmdActive, float DeltaSeconds)
{
    // One line every 30 s, so that a future link loss can be compared with memory and frame times.
    WorstFrameMs = FMath::Max(WorstFrameMs, DeltaSeconds * 1000.0f);
    VrHealthLogS += DeltaSeconds;
    if (!bHmdActive || VrHealthLogS < 30.0f)
    {
        return;
    }
    const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
    FTextureMemoryStats Textures;
    RHIGetTextureMemoryStats(Textures);
    UE_LOG(LogWindSimUE, Log,
           TEXT("VR health: frame %.1f ms (worst %.0f), process %.0f MB, textures %.0f MB streamed + %.0f MB fixed, GPU %.0f MB, focus=%d"),
           SmoothedFrameTimeMs, WorstFrameMs, Memory.UsedPhysical / 1048576.0,
           Textures.StreamingMemorySize / 1048576.0, Textures.NonStreamingMemorySize / 1048576.0,
           Textures.DedicatedVideoMemory / 1048576.0, FApp::HasVRFocus() ? 1 : 0);
    VrHealthLogS = 0.0f;
    WorstFrameMs = 0.0f;
}

void AWindSimFlightPawn::InitVrFlightDeck()
{
    if (VrFlightDeckLayer == nullptr)
    {
        return;
    }

    VrHudRenderTarget = UCanvasRenderTarget2D::CreateCanvasRenderTarget2D(
        this, UCanvasRenderTarget2D::StaticClass(), 1024, 224);
    if (VrHudRenderTarget != nullptr)
    {
        VrHudRenderTarget->ClearColor = FLinearColor(0.02f, 0.04f, 0.08f, 0.82f);
        VrHudRenderTarget->OnCanvasRenderTargetUpdate.AddDynamic(
            this, &AWindSimFlightPawn::HandleVrHudCanvasUpdate);
    }

    VrFlightDeckLayer->SetTexture(VrHudRenderTarget);

    if (VrAlertLayer != nullptr)
    {
        VrAlertRenderTarget = UCanvasRenderTarget2D::CreateCanvasRenderTarget2D(this, UCanvasRenderTarget2D::StaticClass(), 1280, 96);
        if (VrAlertRenderTarget != nullptr)
        {
            VrAlertRenderTarget->OnCanvasRenderTargetUpdate.AddDynamic(this, &AWindSimFlightPawn::HandleVrAlertCanvasUpdate);
        }
        VrAlertLayer->SetTexture(VrAlertRenderTarget);
    }

    if (VrMenuLayer != nullptr)
    {
        if (VrMenuFont == nullptr)
        {
            VrMenuFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
        }
        VrMenuRenderTarget = UCanvasRenderTarget2D::CreateCanvasRenderTarget2D(
            this, UCanvasRenderTarget2D::StaticClass(), 1920, 1280);
        if (VrMenuRenderTarget != nullptr)
        {
            VrMenuRenderTarget->ClearColor = FLinearColor(0.015f, 0.024f, 0.042f, 1.0f);
            VrMenuRenderTarget->OnCanvasRenderTargetUpdate.AddDynamic(
                this, &AWindSimFlightPawn::HandleVrMenuCanvasUpdate);
        }
        VrMenuLayer->SetPriority(100);
        VrMenuLayer->bSupportsDepth = false;
        VrMenuLayer->SetTexture(VrMenuRenderTarget);
    }
}

void AWindSimFlightPawn::UpdateVrFlightDeck(float DeltaSeconds)
{
    const bool bHmdActive = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();

    // Hide placeholder cylinder toggles when on Start Screen or when realistic pilot hands are active
    const bool bShowFallbackCylinders = bHmdActive && !bIntroPageOpen &&
        (HarnessComponent == nullptr || !HarnessComponent->IsVisible());
    if (LeftBrakeToggleMesh != nullptr)
    {
        LeftBrakeToggleMesh->SetVisibility(bShowFallbackCylinders);
    }
    if (RightBrakeToggleMesh != nullptr)
    {
        RightBrakeToggleMesh->SetVisibility(bShowFallbackCylinders);
    }

    if (VrFlightDeckLayer == nullptr)
    {
        return;
    }

    const bool bShowVarioZoom = bHmdActive && !IsSimulationPausedForUi() &&
                                (VarioZoomMode != EWindSimVarioZoomMode::CockpitOnly) &&
                                (VarioComponent != nullptr && VarioComponent->GetRenderTarget() != nullptr);
    if (VrVarioZoomLayer != nullptr)
    {
        VrVarioZoomLayer->SetVisibility(bShowVarioZoom);
        if (bShowVarioZoom)
        {
            VrVarioZoomRedrawTimer += DeltaSeconds;
            if (VrVarioZoomRedrawTimer >= 0.05f)
            {
                VrVarioZoomRedrawTimer = 0.0f;
                VrVarioZoomLayer->SetTexture(VarioComponent->GetRenderTarget());
                VrVarioZoomLayer->MarkTextureForUpdate();
            }
        }
    }

    const bool bShowDeck = bHmdActive && bVrFlightDeckEnabled && !bMenuOpen && !bIntroPageOpen && !bShowVarioZoom;
    VrFlightDeckLayer->SetVisibility(bShowDeck);
    if (bShowDeck && VrHudRenderTarget != nullptr)
    {
        VrHudRedrawTimer += DeltaSeconds;
        if (VrHudRedrawTimer >= 0.05f)
        {
            VrHudRedrawTimer = 0.0f;
            VrHudRenderTarget->FastUpdateResource();
            VrFlightDeckLayer->MarkTextureForUpdate();
        }
    }

    if (VrMenuLayer != nullptr)
    {
        const bool bShowVrMenu = bHmdActive && (bMenuOpen || bIntroPageOpen);
        VrMenuLayer->SetVisibility(bShowVrMenu);
        if (bShowVrMenu)
        {
            const FVector2D QuadSize = IsPainterPageOpen() ? FVector2D(142.0, VrPageHeightCm) : FVector2D(124.0, 82.7);
            VrMenuLayer->SetQuadSize(QuadSize);

            if (CameraGimbal != nullptr && PilotCamera != nullptr)
            {
                const FVector CamWorldPos = PilotCamera->GetComponentLocation();
                const bool bHeadJumped = !bVrMenuPlacementPending &&
                    FVector::Dist(CameraGimbal->GetComponentLocation(), LastVrMenuRigPosCm) > 25.0;
                const bool bModeSwitched = (IsPainterPageOpen() != bLastVrMenuIntro);
                if (bVrMenuPlacementPending || bHeadJumped || bModeSwitched)
                {
                    // Place cleanly at comfortable eye height in front of the pilot (never down in the cockpit or ground).
                    const FTransform RigXform = CameraGimbal->GetComponentTransform();
                    const FVector LocalCamPos = RigXform.InverseTransformPosition(CamWorldPos);
                    const FVector LocalCamFwd = RigXform.InverseTransformVectorNoScale(PilotCamera->GetForwardVector());
                    FVector ForwardFlat(LocalCamFwd.X, LocalCamFwd.Y, 0.0);
                    if (!ForwardFlat.Normalize())
                    {
                        ForwardFlat = FVector::ForwardVector;
                    }

                    const float DistCm = IsPainterPageOpen() ? VrPageAheadCm : 136.0f;
                    // The main menu stands higher, so that the far sites of the map show below it.
                    const float ZOffsetCm = !IsPainterPageOpen() ? 10.0f : bIntroPageOpen && !bSitePage ? VrHomeUpCm : 12.0f;
                    // Keep the quad fixed in space facing back toward the pilot (UStereoLayerComponent faces -X).
                    const FVector LocalMenuPos = LocalCamPos + ForwardFlat * DistCm + FVector(0.0, 0.0, ZOffsetCm);
                    const FRotator LocalMenuRot = ForwardFlat.Rotation();
                    FVector WorldMenuPos = RigXform.TransformPosition(LocalMenuPos);
                    const FQuat WorldMenuRot = RigXform.TransformRotation(LocalMenuRot.Quaternion());

                    // Keep the bottom edge of the menu well above the terrain even on uphill slopes or after a crash.
                    const FVector RightAxis = WorldMenuRot.GetRightVector();
                    const double HalfW = QuadSize.X * 0.5;
                    const double HalfH = QuadSize.Y * 0.5;
                    double MaxGroundCm = -1e9;
                    bool bFoundGround = false;
                    for (const double SideOffset : {-HalfW, 0.0, HalfW})
                    {
                        const FVector SamplePt = WorldMenuPos + RightAxis * SideOffset;
                        double EastM = 0.0, NorthM = 0.0, UpM = 0.0, GroundM = 0.0;
                        WindSimCoord::UeCmToEnuMeters(SamplePt, EastM, NorthM, UpM);
                        if (SessionAdapter.QueryTerrainElevationM(EastM, NorthM, GroundM))
                        {
                            MaxGroundCm = FMath::Max(MaxGroundCm, GroundM * 100.0);
                            bFoundGround = true;
                        }
                    }
                    if (bFoundGround)
                    {
                        const double MinMenuZCm = MaxGroundCm + HalfH + 45.0;
                        if (WorldMenuPos.Z < MinMenuZCm)
                        {
                            WorldMenuPos.Z = MinMenuZCm;
                        }
                    }

                    VrMenuLayer->SetWorldLocationAndRotation(WorldMenuPos, WorldMenuRot);
                    LastVrMenuRigPosCm = CameraGimbal->GetComponentLocation();
                    bLastVrMenuIntro = IsPainterPageOpen();
                    bVrMenuPlacementPending = false;
                    if (bIntroPageOpen && !bSitePage && IsValid(RegionMap) && RegionMap->HasRelief())
                    {
                        RegionMap->ShowAsTable(CamWorldPos, WorldMenuRot.GetForwardVector());
                        RegionMap->SetActorHiddenInGame(false);
                        bRegionMapShown = true;
                    }
                }
            }

            VrMenuRedrawTimer += DeltaSeconds;
            if (VrMenuRenderTarget != nullptr && (bVrMenuDirty || VrMenuRedrawTimer >= 0.25f))
            {
                bVrMenuDirty = false;
                VrMenuRedrawTimer = 0.0f;
                VrMenuRenderTarget->FastUpdateResource();
                VrMenuLayer->MarkTextureForUpdate();
            }
        }
        else
        {
            bVrMenuPlacementPending = true;
        }
    }
}

void AWindSimFlightPawn::HandleVrMenuCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height)
{
    if (Canvas == nullptr || GEngine == nullptr)
    {
        return;
    }

    PageHits.Reset();
    if (IsPainterPageOpen())
    {
        FWindSimPainter P;
        P.Canvas = Canvas;
        P.Font = VrMenuFont != nullptr ? static_cast<UFont*>(VrMenuFont) : GEngine->GetLargeFont();
        P.Size = FVector2D(1620.0, 1080.0);
        P.Scale = Height / 1080.0f;
        P.bVr = true;
        P.Pointer = VrPointer * P.Size;
        P.Hits = &PageHits;
        P.Box(0.0f, 0.0f, P.Size.X, P.Size.Y, FLinearColor(0.015f, 0.024f, 0.042f, 1.0f));
        if (bMenuHelpPage) WindSimPages::DrawControls(P, *this);
        else if (bSitePage) WindSimPages::DrawSite(P, *this);
        else WindSimPages::DrawHome(P, *this);
        if (VrPointer.X >= 0.0)
        {
            P.Disc(P.Pointer.X, P.Pointer.Y, 11.0f, FLinearColor(0.0f, 0.0f, 0.0f, 1.0f));
            P.Disc(P.Pointer.X, P.Pointer.Y, 8.0f, FLinearColor(1.0f, 0.55f, 0.12f, 1.0f));
        }
        return;
    }

    // Design space is 1440x960; scale cleanly to higher render-target resolution (1920x1280) for crisp VR text.
    const float Sx = static_cast<float>(Width) / 1440.0f;
    const float Sy = static_cast<float>(Height) / 960.0f;
    const float W = 1440.0f;
    const float H = 960.0f;

    UFont* Font = VrMenuFont != nullptr
        ? static_cast<UFont*>(VrMenuFont)
        : (GEngine->GetLargeFont() ? GEngine->GetLargeFont() : GEngine->GetMediumFont());
    auto DrawBox = [&](float X, float Y, float BW, float BH, const FLinearColor& Col)
    {
        FCanvasTileItem Tile(FVector2D(X * Sx, Y * Sy), FVector2D(BW * Sx, BH * Sy), Col);
        Tile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Tile);
    };
    auto DrawStr = [&](const FString& Text, float X, float Y, float MaxW, float MaxH, const FLinearColor& Col, bool bRight = false)
    {
        if (Font == nullptr || Text.IsEmpty()) return;
        float Tw = 0.0f, Th = 0.0f;
        Canvas->StrLen(Font, Text, Tw, Th);
        if (Tw <= 1e-3f || Th <= 1e-3f) return;
        const float TargetW = MaxW * Sx;
        const float TargetH = MaxH * Sy;
        const float Scale = FMath::Min(TargetW / Tw, TargetH / Th);
        const float Dx = bRight ? (X * Sx + TargetW - Tw * Scale) : (X * Sx);
        const float Dy = Y * Sy + (TargetH - Th * Scale) * 0.5f;
        FCanvasTextItem Item(FVector2D(Dx, Dy), FText::FromString(Text), Font, Col);
        Item.Scale = FVector2D(Scale, Scale);
        Item.bOutlined = true;
        Item.OutlineColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.95f);
        Canvas->DrawItem(Item);
    };

    const FLinearColor Cyan(0.36f, 0.92f, 1.0f, 1.0f);
    const FLinearColor Green(0.32f, 0.98f, 0.52f, 1.0f);
    const FLinearColor Amber(1.0f, 0.86f, 0.36f, 1.0f);
    DrawBox(0, 0, W, H, FLinearColor(0.015f, 0.024f, 0.042f, 1.0f));
    // High-contrast outer border so the panel is immediately legible against sky or bright rock.
    DrawBox(0, 0, W, 8.0f, Cyan);
    DrawBox(0, H - 4.0f, W, 4.0f, Cyan);
    DrawBox(0, 0, 4.0f, H, Cyan);
    DrawBox(W - 4.0f, 0, 4.0f, H, Cyan);

    const FString EndText = GetFlightEndText();
    const FString RouteText = GetRouteText();
    if (bMenuFeedbackPage)
    {
        DrawStr(WsTr(TEXT("VOTRE AVIS SUR CE VOL"), TEXT("YOUR OPINION OF THIS FLIGHT")), 28.0f, 18.0f, W - 56.0f, 46.0f, Cyan);
    }
    else if (!bMenuAerologyPage && !EndText.IsEmpty())
    {
        if (!RouteText.IsEmpty()) DrawStr(RouteText, 28.0f, 46.0f, W - 56.0f, 26.0f, Amber);
        DrawStr(EndText, 28.0f, RouteText.IsEmpty() ? 18.0f : 10.0f, W - 56.0f, RouteText.IsEmpty() ? 44.0f : 34.0f, HasCrashed() ? FLinearColor(1.0f, 0.42f, 0.30f) : Green);
    }
    else
    {
        DrawStr(bMenuAerologyPage ? WsTr(TEXT("CONDITIONS AEROLOGIQUES & METEO (VR)"), TEXT("AIR & WEATHER (VR)")) : WsTr(TEXT("MENU DE VOL (PAUSE)"), TEXT("FLIGHT MENU (PAUSED)")),
                28.0f, 18.0f, W - 56.0f, 46.0f, Cyan);
    }
    const int32 ItemCount = GetCurrentMenuItemCount();
    const float RowH = FMath::Min(50.0f, (H - 134.0f) / static_cast<float>(ItemCount));
    for (int32 i = 0; i < ItemCount; ++i)
    {
        const float Ry = 78.0f + static_cast<float>(i) * RowH;
        const bool bSel = (i == MenuSelectedIndex);
        PageHits.Add({FBox2D(FVector2D(24.0 / W, Ry / H), FVector2D((W - 24.0) / W, (Ry + RowH) / H)), EWindSimHit::Row, i});
        if (bSel)
        {
            DrawBox(24.0f, Ry, W - 48.0f, RowH - 4.0f, FLinearColor(0.16f, 0.44f, 0.66f, 1.0f));
            DrawBox(24.0f, Ry, 8.0f, RowH - 4.0f, Cyan);
        }
        else if ((i % 2) == 1)
        {
            DrawBox(24.0f, Ry, W - 48.0f, RowH - 4.0f, FLinearColor(0.032f, 0.052f, 0.086f, 0.95f));
        }
        const FString LabelText = bSel ? (TEXT("> ") + GetMenuItemLabel(i)) : GetMenuItemLabel(i);
        DrawStr(LabelText, 42.0f, Ry + 5.0f, 700.0f, RowH - 12.0f, bSel ? FLinearColor::White : FLinearColor(0.88f, 0.93f, 0.98f));
        const FString Val = GetMenuItemValue(i);
        if (!Val.IsEmpty())
        {
            const bool bOn = Val.Contains(WsTr(TEXT("OUI"), TEXT("YES"))) || Val == TEXT("ON");
            const FLinearColor ValCol = IsMenuConfirmPending(i) ? Amber : bOn ? Green : Cyan;
            DrawStr(Val, 748.0f, Ry + 5.0f, W - 790.0f, RowH - 12.0f, ValCol, true);
        }
    }
    DrawStr(bMenuAerologyPage
                ? WsTr(TEXT("[Stick H/B] Ligne  |  [Stick G/D] Regler  |  [A / Gachette] Valider  |  [B / Menu] Retour"), TEXT("[Stick up/down] Row  |  [Stick left/right] Adjust  |  [A / Trigger] Select  |  [B / Menu] Back"))
                : WsTr(TEXT("[Stick H/B] Naviguer  |  [Stick G/D] Regler  |  [A / Gachette] Valider  |  [B / Menu] Fermer"), TEXT("[Stick up/down] Move  |  [Stick left/right] Adjust  |  [A / Trigger] Select  |  [B / Menu] Close")),
            28.0f, H - 50.0f, W - 56.0f, 32.0f, Amber);
    if (VrPointer.X >= 0.0) DrawBox(VrPointer.X * W - 7.0f, VrPointer.Y * H - 7.0f, 14.0f, 14.0f, FLinearColor(1.0f, 0.55f, 0.12f, 1.0f));
}

void AWindSimFlightPawn::HandleVrHudCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height)
{
    if (Canvas == nullptr || GEngine == nullptr)
    {
        return;
    }

    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    const float Fps = (SmoothedFrameTimeMs > 1e-3f) ? (1000.0f / SmoothedFrameTimeMs) : 0.0f;
    UFont* Font = GEngine->GetLargeFont();
    if (Font == nullptr)
    {
        Font = GEngine->GetMediumFont();
    }

    auto DrawStr = [&](const FString& Text, float X, float Y, const FLinearColor& Col, float Scale)
    {
        FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font, Col);
        Item.Scale = FVector2D(Scale, Scale);
        Item.bOutlined = true;
        Item.OutlineColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.9f);
        Canvas->DrawItem(Item);
    };

    auto DrawBox = [&](float X, float Y, float W, float H, const FLinearColor& Col)
    {
        FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Col);
        Tile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Tile);
    };

    // Fit by measured glyph size so font substitutions cannot clip the instruments.
    auto Label = [&](const FString& Text, float X, float Y, float W, float H, FLinearColor Color)
    {
        float Tw = 0, Th = 0;
        Canvas->StrLen(Font, Text, Tw, Th);
        if (Tw > 0 && Th > 0)
        {
            DrawStr(Text, X, Y, Color, FMath::Min(W / Tw, H / Th));
        }
    };
    const FLinearColor Cyan(0.35f, 0.88f, 1.0f);
    const FLinearColor White = FLinearColor::White;
    const double Indicated = VarioComponent ? VarioComponent->GetIndicatedVarioMs() : T.VarioMs;
    const FLinearColor Vario = Indicated > 0.15 ? FLinearColor(0.35f, 1.0f, 0.48f)
        : (Indicated < -2.0 ? FLinearColor(1.0f, 0.45f, 0.3f) : White);
    DrawBox(0, 0, Width, Height, FLinearColor(0.008f, 0.018f, 0.04f));
    // Keep digits large by moving units into the column headings.
    auto Instrument = [&](float X, const TCHAR* Name, const FString& Value, FLinearColor Color)
    {
        Label(Name, X, 8, 232, 34, Cyan);
        Label(Value, X, 42, 232, 74, Color);
    };
    Instrument(18, TEXT("AIR km/h"), FString::Printf(TEXT("%.1f"), T.AirspeedMs * 3.6), White);
    Instrument(270, TEXT("VARIO m/s"), FString::Printf(TEXT("%+.1f"), Indicated), Vario);
    Instrument(522, TEXT("AGL m"), FString::Printf(TEXT("%.1f"), T.AltitudeAglM), White);
    Instrument(774, TEXT("MSL m"), FString::Printf(TEXT("%.0f"), T.AltitudeMslM), White);

    auto Control = [&](float X, const TCHAR* Name, float Value)
    {
        Label(Name, X, 122, 224, 29, White);
        DrawBox(X, 156, 224, 12, FLinearColor(0.12f, 0.16f, 0.22f));
        DrawBox(X, 156, 224 * FMath::Clamp(Value, 0.f, 1.f), 12, Cyan);
    };
    Control(18, WsTr(TEXT("FREIN G"), TEXT("L BRAKE")), T.AppliedLeftBrake);
    Control(270, WsTr(TEXT("FREIN D"), TEXT("R BRAKE")), T.AppliedRightBrake);
    Control(522, WsTr(TEXT("ACCELERATEUR"), TEXT("SPEED BAR")), T.AppliedSpeedBar);
    Control(774, WsTr(TEXT("SELLETTE"), TEXT("SHIFT")), 0.5f + 0.5f * T.AppliedWeightShift);
    DrawBox(885, 152, 3, 20, White);

    const TCHAR* Mode = T.WindMode == EWindSimWindMode::Soaring ? WsTr(TEXT("DYNAMIQUE"), TEXT("SOARING")) :
        T.WindMode == EWindSimWindMode::RidgeWindNinja ? WsTr(TEXT("RELIEF"), TEXT("RIDGE")) :
        (T.bGroundLaunchStart ? WsTr(TEXT("ECOLE"), TEXT("PRACTICE")) : WsTr(TEXT("UNIFORME"), TEXT("UNIFORM")));
    FString StatusStr = Mode;
    switch (T.FlightPhase)
    {
        case EWindSimFlightPhase::PreLaunch:      StatusStr = Mode; break;
        case EWindSimFlightPhase::Inflating:      StatusStr = WS_PRINTF(TEXT("GONFLAGE %.0f%%"), TEXT("INFLATE %.0f%%"), T.InflationProgress * 100.f); break;
        case EWindSimFlightPhase::GroundHandling: StatusStr = WsTr(TEXT("AU SOL"), TEXT("GROUND")); break;
        case EWindSimFlightPhase::LaunchRun:      StatusStr = WsTr(TEXT("DECOLLAGE"), TEXT("LAUNCH")); break;
        case EWindSimFlightPhase::LandingRun:     StatusStr = WsTr(TEXT("ATTERRISSAGE"), TEXT("LANDING")); break;
        case EWindSimFlightPhase::Landed:         StatusStr = WsTr(TEXT("POSE"), TEXT("LANDED")); break;
        case EWindSimFlightPhase::Crashed:        StatusStr = TEXT("CRASH"); break;
        case EWindSimFlightPhase::Airborne:       StatusStr = T.bTouchdown ? WsTr(TEXT("CONTACT SOL"), TEXT("TOUCHDOWN")) : Mode; break;
    }

    if (TrackingLossState.IsAnyTrackingLost())
    {
        DrawBox(0, 178, Width, 46, FLinearColor(0.65f, 0.12f, 0.05f, 0.95f));
        Label(TrackingLossState.HudWarningText, 18, 182, Width - 36, 36, FLinearColor(1.0f, 0.95f, 0.45f));
    }
    else
    {
        if (VarioComponent && !VarioComponent->GetIncidentText().IsEmpty())
        {
            DrawBox(0, 178, Width, 46, FLinearColor(0.65f, 0.09f, 0.02f));
            Label(VarioComponent->GetIncidentText(), 18, 182, Width - 36, 36, White);
            return;
        }
        if (T.FlightPhase == EWindSimFlightPhase::Landed || T.FlightPhase == EWindSimFlightPhase::Crashed)
        {
            const FString End = GetFlightEndText();
            DrawBox(0, 178, Width, 46, HasCrashed() ? FLinearColor(0.65f, 0.05f, 0.03f) : FLinearColor(0.04f, 0.30f, 0.16f));
            Label(End.IsEmpty() ? DescribeLanding(T) : End, 18, 182, Width - 36, 36, White);
            return;
        }
        Label(StatusStr, 18, 182, 232, 32, Cyan);
        Label(FString::Printf(TEXT("%.0f FPS  %s"), Fps, *FWindSimVrControls::GetQualityProfileShortLabel(QualityProfile)),
              270, 182, 240, 32, Cyan);
        // Same guidance as the desktop banner, phrased for the Touch controllers.
        const FString Descent = GetDescentText(true);
        const TCHAR* Prompt = Descent.IsEmpty() ? WsTr(TEXT("A Oreilles  B Menu  Clic D Vue"), TEXT("A Ears  B Menu  R-clk View")) : *Descent;
        FLinearColor PromptColor = Cyan;
        switch (T.FlightPhase)
        {
            case EWindSimFlightPhase::PreLaunch:
            case EWindSimFlightPhase::Inflating:
                Prompt = WsTr(TEXT("2 Grips + stick avant : gonfler et courir"), TEXT("Both grips + stick fwd: inflate & run"));
                PromptColor = FLinearColor(0.95f, 0.96f, 0.72f);
                break;
            case EWindSimFlightPhase::GroundHandling:
            case EWindSimFlightPhase::LaunchRun:
                Prompt = WsTr(TEXT("Stick avant : courez jusqu'en l'air"), TEXT("Stick fwd: run until you fly"));
                PromptColor = FLinearColor(0.45f, 0.98f, 0.55f);
                break;
            case EWindSimFlightPhase::LandingRun:
                Prompt = WsTr(TEXT("Courez, puis freins a fond"), TEXT("Run it out, then full brakes"));
                PromptColor = FLinearColor(0.45f, 0.98f, 0.55f);
                break;
            default:
                break;
        }
        Label(Prompt, 522, 182, 484, 32, PromptColor);
    }
}

void AWindSimFlightPawn::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    const float InstantMs = FMath::Max(DeltaSeconds, 1e-4f) * 1000.0f;
    SmoothedFrameTimeMs = FMath::Lerp(SmoothedFrameTimeMs, InstantMs, 0.1f);

    const FWindSimVrPoseInput VrPose = SampleVrPoseInput();
    UpdateHeadsetLink(VrPose.bHmdActive, DeltaSeconds);
    LogVrHealth(VrPose.bHmdActive, DeltaSeconds);
    // OpenXR may still return the previous origin on the recenter frame.
    if (bWaitForTrackingOrigin)
    {
        bWaitForTrackingOrigin = false;
    }
    else if (VrPose.bHmdActive && !VrCalibration.bCalibrated &&
        UHeadMountedDisplayFunctionLibrary::HasValidTrackingPosition())
    {
        FWindSimVrControls::CalibrateFromPose(VrPose, VrCalibration);
        UE_LOG(LogWindSimUE, Log, TEXT("VR recentered (seated=%s, recenterCount=%d, neutral=%s cm)"),
               ComfortSettings.bSeatedModeEnabled ? TEXT("true") : TEXT("false"),
               VrCalibration.RecenterCount, *VrCalibration.NeutralHmdPosCm.ToString());
    }
    SamplePlayerControls(DeltaSeconds);
    if (bHoldReviewInput && !IsSimulationPausedForUi())
    {
        CurrentInput = ReviewInput;
        if (ReviewThenS >= 0.0f && SessionAdapter.GetTelemetry().SimTimeS >= ReviewThenS)
        {
            CurrentInput.LeftBrake = ReviewThenBrakes.X;
            CurrentInput.RightBrake = ReviewThenBrakes.Y;
        }
    }

    // Pause simulation whenever the Start Page OR the in-flight Pilot Menu is open,
    // so navigating menus with sticks/keys never moves the pilot or wing!
    if (!IsSimulationPausedForUi())
    {
        const double StepSeconds = VrPose.bHmdActive
            ? FramePacer.Advance(static_cast<double>(DeltaSeconds))
            : static_cast<double>(DeltaSeconds);
        if (SessionAdapter.GetTelemetry().Tick == 0 && !TraceFolder.IsEmpty())
        {
            SessionAdapter.SetTraceContext(CaptureSettings().ToJson(), GetActiveGliderDisplayName());
        }
        SessionAdapter.AdvanceFrame(StepSeconds, CurrentInput);
        if (SessionAdapter.IsReplaying())
        {
            // The drawn hands and risers follow the recorded controls.
            CurrentInput = FWindSimControlInput();
            CurrentInput.BigEars = SessionAdapter.GetTelemetry().BigEars;
        }
    }
    else
    {
        FramePacer = FWindSimFramePacer();
    }
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();

    if (T.bValid)
    {
        SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
    }
    // Place the rig first: the wing, hands and lines below are drawn relative to it in the same frame.
    UpdateComfortVisuals(T, DeltaSeconds, VrPose.bHmdActive);
    if (T.bValid)
    {
        const float BodyLean = FWindSimVrControls::ComputeSwingingBodyLean(
            FWindSimVrControls::ComputeVisualBodyLean(
                T.AppliedWeightShift, T.AppliedLeftBrake, T.AppliedRightBrake),
            T.AppliedWeightShift, T.HarnessRollDeg);
        if (CanopyComponent != nullptr && T.SportMode == EWindSimSportMode::Paragliding)
        {
            CanopyComponent->SetHeldToggle(0, bLeftToggleGrabbed && VrPose.bLeftControllerTracked,
                GetHandInCraftCm(*LeftMotionController));
            CanopyComponent->SetHeldToggle(1, bRightToggleGrabbed && VrPose.bRightControllerTracked,
                GetHandInCraftCm(*RightMotionController));
            for (int32 i = 0; i < 2; ++i)
            {
                // The riser follows the hand that holds it, or the ears button.
                const FVector Pull = !RiserGrab.bOnRiser[i] ? FVector(0.0, 0.0, -FWindSimRiserGrab::EarsTravelCm * CurrentInput.BigEars)
                    : RiserGrab.BStall > 0.0f ? FVector::ZeroVector
                    : GetHandInCraftCm(i == 0 ? *LeftMotionController : *RightMotionController) - RiserGrabHandCm[i];
                CanopyComponent->SetOuterARiserPull(i == 0 ? -1.0 : 1.0, Pull);
            }
            if (T.LandingOutcome != EWindSimLandingOutcome::None)
            {
                // Ground where the wing comes down, behind the pilot.
                using FWing = UWindSimCanopyComponent;
                const FRotator Heading(0.0, GetActorRotation().Yaw, 0.0);
                TArray<float> Rise;
                Rise.Reserve(FWing::GroundRows * FWing::GroundColumns);
                for (int32 I = 0; I < FWing::GroundRows * FWing::GroundColumns; ++I)
                {
                    const FVector2D P = FWing::GroundPointCm(I / FWing::GroundColumns, I % FWing::GroundColumns);
                    double EastM, NorthM, UpM, GroundM;
                    WindSimCoord::UeCmToEnuMeters(T.PositionUeCm + Heading.RotateVector(FVector(P, 0.0)), EastM, NorthM, UpM);
                    Rise.Add(SessionAdapter.QueryTerrainElevationM(EastM, NorthM, GroundM)
                                 ? static_cast<float>((GroundM - T.TerrainElevationM) * 100.0) : 0.0f);
                }
                CanopyComponent->SetGroundCm(
                    static_cast<float>(HarnessPivot->GetComponentLocation().Z - T.PositionUeCm.Z), Rise);
            }
            CanopyComponent->SetWingHeading(T.CanopyYawDeg, DeltaSeconds);
            CanopyComponent->SetManoeuvreState(T.BigEars, T.BStall, T.Reserve, T.StallLeft, T.StallRight);
            CanopyComponent->UpdateVisualState(
                T.AppliedLeftBrake, T.AppliedRightBrake, T.AppliedSpeedBar,
                T.FlightPhase, T.InflationProgress, T.CanopyPitchDeg, T.CanopyRollDeg,
                BodyLean, T.CollapseLeft, T.CollapseRight, T.CanopySurgeDeg);
        }
        if (HarnessComponent != nullptr && T.SportMode == EWindSimSportMode::Paragliding)
        {
            FVector LeftHandTarget = (CanopyComponent != nullptr)
                ? CanopyComponent->GetBrakeTogglePosition(-1.0)
                : FVector(12.0, -34.0, 22.0);
            FVector RightHandTarget = (CanopyComponent != nullptr)
                ? CanopyComponent->GetBrakeTogglePosition(1.0)
                : FVector(12.0, 34.0, 22.0);
            if (CanopyComponent != nullptr && T.FlightPhase == EWindSimFlightPhase::Airborne)
            {
                // Big ears with a button: the pilot's hands go up to the outer A-risers.
                const float OnRisers = FMath::SmoothStep(0.0f, 0.4f, CurrentInput.BigEars);
                LeftHandTarget = FMath::Lerp(LeftHandTarget, CanopyComponent->GetOuterARiserGripCm(-1.0), OnRisers);
                RightHandTarget = FMath::Lerp(RightHandTarget, CanopyComponent->GetOuterARiserGripCm(1.0), OnRisers);
            }

            // In VR with tracked Touch controllers, drive the pilot's articulated arms/hands from live hand poses!
            if (VrPose.bHmdActive)
            {
                if (VrPose.bLeftControllerTracked && LeftMotionController != nullptr)
                {
                    LeftHandTarget = GetHandInCraftCm(*LeftMotionController);
                }
                if (VrPose.bRightControllerTracked && RightMotionController != nullptr)
                {
                    RightHandTarget = GetHandInCraftCm(*RightMotionController);
                }
            }

            if (CrashFall > 0.0f && !VrPose.bHmdActive)
            {
                // Lying on the side: the arms no longer reach for the brakes.
                LeftHandTarget = FMath::Lerp(LeftHandTarget, FVector(34.0, -20.0, -30.0), CrashFall);
                RightHandTarget = FMath::Lerp(RightHandTarget, FVector(22.0, 30.0, -52.0), CrashFall);
            }
            else if (T.FlightPhase == EWindSimFlightPhase::Landed && !VrPose.bHmdActive)
            {
                // Wing is down on the ground: relax the hands to chest/waist height.
                LeftHandTarget = FVector(16.0, -24.0, -34.0);
                RightHandTarget = FVector(16.0, 24.0, -34.0);
            }
            HarnessComponent->UpdateHarnessState(
                static_cast<float>(T.AltitudeAglM),
                T.AppliedSpeedBar,
                BodyLean,
                T.FlightPhase,
                LeftHandTarget,
                RightHandTarget,
                bExternalCamera,
                static_cast<float>(T.GroundspeedMs),
                static_cast<float>(T.SimTimeS));
        }

        if (VarioComponent != nullptr && T.SportMode == EWindSimSportMode::Paragliding)
        {
            const float Fps = (SmoothedFrameTimeMs > 1e-3f) ? (1000.0f / SmoothedFrameTimeMs) : 0.0f;
            VarioComponent->UpdateVario(
                DeltaSeconds,
                T,
                IsAudioMuted(),
                TrackingLossState.HudWarningText,
                Fps);
        }

        if (AudioComponent != nullptr)
        {
            const bool bAudioActive = !IsSimulationPausedForUi() &&
                                      (T.SportMode == EWindSimSportMode::Paragliding) &&
                                      (T.FlightPhase == EWindSimFlightPhase::Airborne ||
                                       T.FlightPhase == EWindSimFlightPhase::LaunchRun) &&
                                      !T.bTouchdown;
            FWindSimWindSoundInput Air;
            if (!IsSimulationPausedForUi() && T.SportMode == EWindSimSportMode::Paragliding)
            {
                // In flight the air comes from ahead, off by the sideslip. On the ground it is the wind.
                const FVector WindUe = WindSimCoord::EnuVectorToUe(T.AmbientWindEastMs, T.AmbientWindNorthMs, 0.0);
                const double FromYawDeg = bAudioActive ? T.AttitudeUe.Rotator().Yaw + T.BetaDeg : (-WindUe).Rotation().Yaw;
                Air.AirspeedMs = static_cast<float>(bAudioActive ? T.AirspeedMs : WindUe.Size());
                Air.Turbulence = T.TurbulenceIntensity;
                if (bAudioActive)
                {
                    Air.Flap = FMath::Max(FMath::Max3(FMath::Max(T.CollapseLeft, T.CollapseRight), T.StallLeft, T.StallRight),
                                          FMath::Max(0.6f * T.BStall, 0.12f * T.BigEars));
                }
                if (!bExternalCamera && PilotCamera != nullptr)
                {
                    Air.WindAngleRad = static_cast<float>(FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(
                        static_cast<double>(PilotCamera->GetComponentRotation().Yaw), FromYawDeg)));
                }
            }
            AudioComponent->UpdateFlightAudio(
                VarioComponent ? VarioComponent->GetIndicatedVarioMs() : static_cast<float>(T.VarioMs), bAudioActive, Air);
        }

        if (IsValid(AerologyActor))
        {
            if (AerologyActor->IsAerologyVisible()) AerologyActor->AdvanceFlow(SessionAdapter);
        }
        UpdateBrakeHaptics(T, VrPose);
    }
    UpdateRoute();
    UpdateGuide();
    UpdateGuidePath();
    Cloudscape->UpdateFromSession(SessionAdapter);
    UpdateWindsocks();
    UpdatePlaceMarkers();
    UpdateFlightEnd(T, DeltaSeconds);

    UpdateSiteDownloads();
    UpdateRegionMap(DeltaSeconds);
    UpdateStudio(DeltaSeconds);
    UpdateVrFlightDeck(DeltaSeconds);
    UpdateVrPointer(DeltaSeconds);
    UpdateRotorAlert(DeltaSeconds);
}

FString AWindSimFlightPawn::DescribeLanding(const FWindSimTelemetry& T)
{
    if (T.LandingOutcome == EWindSimLandingOutcome::Crash)
    {
        switch (T.CrashCause)
        {
            case EWindSimCrashCause::Speed:      return WsTr(TEXT("CRASH : contact trop rapide"), TEXT("CRASH: touched down too fast"));
            case EWindSimCrashCause::Bank:       return WsTr(TEXT("CRASH : contact en virage"), TEXT("CRASH: touched down in a turn"));
            case EWindSimCrashCause::Slope:      return WsTr(TEXT("CRASH dans le relief"), TEXT("CRASH into the terrain"));
            case EWindSimCrashCause::WingStrike: return WsTr(TEXT("CRASH : voile dans le relief"), TEXT("CRASH: wing into the terrain"));
            default:                             return WsTr(TEXT("CRASH : impact trop violent"), TEXT("CRASH: impact too hard"));
        }
    }
    // The simulation calls a landing hard for the impact or for the speed over the ground. Below its
    // impact limit (kHardImpactMs) only the speed is left.
    constexpr double HardImpactMs = 2.8;
    return T.LandingOutcome == EWindSimLandingOutcome::Hard
        ? (T.ImpactMs > HardImpactMs ? WsTr(TEXT("ATTERRISSAGE DUR"), TEXT("HARD LANDING")) : WsTr(TEXT("ATTERRISSAGE TROP RAPIDE"), TEXT("LANDING TOO FAST")))
        : T.LandingOutcome == EWindSimLandingOutcome::Soft  ? WsTr(TEXT("BEL ATTERRISSAGE"), TEXT("GOOD LANDING")) : WsTr(TEXT("AU SOL"), TEXT("ON THE GROUND"));
}

FString AWindSimFlightPawn::GetFlightEndText() const
{
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    if (!T.bTouchdown || T.SportMode != EWindSimSportMode::Paragliding)
    {
        return FString();
    }
    const int32 FlownS = LiftoffS >= 0.0 && ContactS >= LiftoffS ? FMath::RoundToInt32(ContactS - LiftoffS) : 0;
    return WS_PRINTF(TEXT("%s — vol %d min %02d s, sol %.0f km/h, impact %.1f m/s"), TEXT("%s — flight %d min %02d s, ground %.0f km/h, impact %.1f m/s"),
                           *DescribeLanding(T), FlownS / 60, FlownS % 60, ContactGroundspeedMs * 3.6, T.ImpactMs);
}

void AWindSimFlightPawn::ActionSelectRoute(int32 Index)
{
    if (Index != INDEX_NONE && FWindSimSiteOption::ActiveLaunchIndex() != 0)
    {
        // Every route starts at the main launch.
        SelectLaunch(0);
        if (!bIntroPageOpen && SessionAdapter.GetTelemetry().bGroundLaunchStart && SessionAdapter.CreateGroundLaunchSession())
        {
            ApplyAerologySettings(AerologySettings);
            SetActorLocationAndRotation(SessionAdapter.GetTelemetry().PositionUeCm, SessionAdapter.GetTelemetry().AttitudeUe);
        }
    }
    SessionAdapter.SelectRoute(Index);
    bRouteDayChanged = bRouteFinishHandled = false;
    UpdateRoute();
    bVrMenuDirty = true;
}

const FWindSimSiteOption& AWindSimFlightPawn::GetSelectedSite() const
{
    return !IsSelectedSiteLoaded() && AvailableSites.IsValidIndex(SelectedSiteIndex)
        ? AvailableSites[SelectedSiteIndex] : FWindSimSiteOption::Active();
}

int32 AWindSimFlightPawn::GetSelectedLaunchIndex() const
{
    return IsSelectedSiteLoaded() ? FWindSimSiteOption::ActiveLaunchIndex() : OtherSiteLaunch;
}

const FWindSimPlace& AWindSimFlightPawn::GetSelectedLaunch() const
{
    return GetSelectedSite().Launches[GetSelectedLaunchIndex()];
}

EWindSimStartKind AWindSimFlightPawn::GetSelectedStart() const
{
    return bIntroGroundStart ? EWindSimStartKind::Launch
        : bIntroHighStart ? EWindSimStartKind::High : EWindSimStartKind::InFlight;
}

void AWindSimFlightPawn::SetAvailableSites(const TArray<FWindSimSiteOption>& Sites)
{
    AvailableSites = Sites;
    ActiveSiteIndex = FMath::Max(0, AvailableSites.IndexOfByPredicate(
        [](const FWindSimSiteOption& S) { return S.Id == FWindSimSiteOption::Active().Id; }));
    SelectedSiteIndex = ActiveSiteIndex;
}

void AWindSimFlightPawn::ActionSelectSite(int32 SiteIndex)
{
    if (!bIntroPageOpen || bOpeningSite || !AvailableSites.IsValidIndex(SiteIndex) || SiteIndex == SelectedSiteIndex)
    {
        return;
    }
    if (IsSelectedSiteLoaded()) LoadedSiteAerology = AerologySettings;
    SiteToOpen.Reset(); // A download goes on, but its site does not open any more
    SelectedSiteIndex = SiteIndex;
    OtherSiteLaunch = 0;
    ActiveIntroPresetIndex = 0;
    // The wind of one site rarely suits another: take the usual day there, in the chosen month.
    FWindSimAerologySettings Next = LoadedSiteAerology;
    if (!IsSelectedSiteLoaded())
    {
        Next = FWindSimAerologySettings::ForSite(GetSelectedSite(), GetSelectedLaunch());
        Next.Month = AerologySettings.Month;
    }
    Next.bRealisticSlopeLift = AerologySettings.bRealisticSlopeLift;
    ApplyAerologySettings(Next);
}

void AWindSimFlightPawn::ActionSelectStart(EWindSimStartKind Kind)
{
    bIntroGroundStart = Kind == EWindSimStartKind::Launch;
    bIntroHighStart = Kind == EWindSimStartKind::High;
    bVrMenuDirty = true;
}

int32 AWindSimFlightPawn::SwitchToLevelOf(int32 LaunchIndex)
{
    const int32 Level = FWindSimSiteOption::LevelFor(AvailableSites, SelectedSiteIndex, LaunchIndex);
    if (!bIntroPageOpen || bOpeningSite || Level == SelectedSiteIndex) return LaunchIndex;
    const FString Name = GetSelectedSite().Launches[LaunchIndex].Name;
    // Same place, same day: the air that was chosen stays.
    FWindSimAerologySettings Air = AerologySettings;
    if (IsSelectedSiteLoaded()) LoadedSiteAerology = Air;
    if (bSitePage)
    {
        // The launch is in another level, which "continue" will open.
        LeaveSitePage();
        SetSiteSceneVisible(false);
        bWholeMap = false;
    }
    SelectedSiteIndex = Level;
    OtherSiteLaunch = 0;
    const int32 There = FMath::Max(0, GetSelectedSite().Launches.IndexOfByPredicate(
        [&](const FWindSimPlace& P) { return P.Name == Name; }));
    Air.BreezeFromDeg = GetSelectedSite().Launches[There].WindFromDeg;
    ApplyAerologySettings(Air);
    return There;
}

void AWindSimFlightPawn::ActionSelectLaunch(int32 LaunchIndex)
{
    LaunchIndex = SwitchToLevelOf(LaunchIndex);
    SelectLaunch(LaunchIndex);
    if (LaunchIndex > 0 && IsSelectedSiteLoaded()) ActionSelectRoute(INDEX_NONE); // Routes start at the main launch
    bVrMenuDirty = true;
}

void AWindSimFlightPawn::OpenSelectedSite(bool bTakeOff)
{
    if (bOpeningSite || GetWorld() == nullptr || !GetWorld()->IsGameWorld())
    {
        return;
    }
    if (!GetSelectedSite().bInstalled)
    {
        // Downloads the site, then opens it. A second press stops.
        const FString Id = GetSelectedSite().Id;
        bVrMenuDirty = true;
        if (SiteToOpen == Id)
        {
            SiteToOpen.Reset();
            FWindSimSiteStore::Get().Cancel(Id);
            return;
        }
        SiteToOpen = Id;
        bTakeOffWhenOpen = bTakeOff;
        FWindSimSiteStore::Get().Start(Id);
        return;
    }
    SiteToOpen.Reset();
    bOpeningSite = true;
    bVrMenuDirty = true;
    GPendingStart = CaptureSettings();
    GPendingTakeOff = bTakeOff;
    const FString MapPath = GetSelectedSite().MapPath;
    UE_LOG(LogWindSimUE, Log, TEXT("Opening site %s"), *GetSelectedSite().Id);
    // One frame later, so that the page can say that the site is loading.
    FTimerHandle Unused;
    GetWorldTimerManager().SetTimer(Unused, FTimerDelegate::CreateWeakLambda(this, [this, MapPath]()
    {
        UGameplayStatics::OpenLevel(this, FName(*MapPath));
    }), 0.15f, false);
}

void AWindSimFlightPawn::UpdateSiteDownloads()
{
    FWindSimSiteStore& Store = FWindSimSiteStore::Get();
    if (Store.GetRevision() == SeenDownloadRevision) return;
    SeenDownloadRevision = Store.GetRevision();
    if (bIntroPageOpen) bVrMenuDirty = true;
    if (!SiteToOpen.IsEmpty() && (Store.GetLoad(SiteToOpen) == EWindSimSiteLoad::Failed || Store.GetLoad(SiteToOpen) == EWindSimSiteLoad::None)) SiteToOpen.Reset();
    if (Store.GetInstalledCount() == SeenInstalledCount) return;
    SeenInstalledCount = Store.GetInstalledCount();
    // The order of the list changes: keep the choice of the player.
    const FString Selected = GetSelectedSite().Id;
    SetAvailableSites(FWindSimSiteOption::FindAll());
    const int32 Index = AvailableSites.IndexOfByPredicate([&](const FWindSimSiteOption& S) { return S.Id == Selected; });
    if (Index != INDEX_NONE) SelectedSiteIndex = Index;
    if (IsValid(RegionMap)) RegionMap->SetSites(AvailableSites);
    if (bIntroPageOpen && SiteToOpen == GetSelectedSite().Id && GetSelectedSite().bInstalled) OpenSelectedSite(bTakeOffWhenOpen);
}

FString AWindSimFlightPawn::GetSiteButtonText() const
{
    const FString Text = GetSiteDownloadText(GetSelectedSite());
    return SiteToOpen == GetSelectedSite().Id ? Text + WsTr(TEXT(" - annuler"), TEXT(" - cancel")) : Text;
}

FString AWindSimFlightPawn::GetSiteDownloadText(const FWindSimSiteOption& Site) const
{
    FWindSimSiteStore& Store = FWindSimSiteStore::Get();
    const FWindSimSitePack* Pack = Store.Find(Site.Id);
    if (Site.bInstalled || Pack == nullptr) return FString();
    switch (Store.GetLoad(Site.Id))
    {
        case EWindSimSiteLoad::Waiting: return WsTr(TEXT("En attente"), TEXT("Waiting"));
        case EWindSimSiteLoad::Downloading:
            return WS_PRINTF(TEXT("Telechargement %d %%"), TEXT("Downloading %d%%"), FMath::FloorToInt(100.0f * Store.GetProgress(Site.Id)));
        case EWindSimSiteLoad::Installing: return WsTr(TEXT("Installation..."), TEXT("Installing..."));
        case EWindSimSiteLoad::Failed:
            switch (Store.GetError(Site.Id))
            {
                case EWindSimSiteError::Disk: return WsTr(TEXT("Pas assez de place sur le disque"), TEXT("Not enough disk space"));
                case EWindSimSiteError::Locked: return WsTr(TEXT("Installation bloquee, reessayez"), TEXT("Installation blocked, try again"));
                case EWindSimSiteError::Missing: return WsTr(TEXT("Site indisponible, reessayez"), TEXT("Site not available, try again"));
                case EWindSimSiteError::Damaged: return WsTr(TEXT("Fichier abime, reessayez"), TEXT("Damaged file, try again"));
                default: return WsTr(TEXT("Pas de connexion, reessayez"), TEXT("No connection, try again"));
            }
        default: break;
    }
    return WS_PRINTF(TEXT("A telecharger, %d Mo"), TEXT("To download, %d MB"), FMath::CeilToInt(Pack->SizeBytes / 1.0e6));
}

FWindSimSavedSettings AWindSimFlightPawn::CaptureSettings() const
{
    FWindSimSavedSettings S;
    S.SiteId = GetSelectedSite().Id;
    S.LaunchName = GetSelectedLaunch().Name;
    S.Start = GetSelectedStart();
    if (EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex)) S.GliderId = EquipmentLibrary.GetGliders()[ActiveGliderIndex].Id;
    if (EquipmentLibrary.GetHarnesses().IsValidIndex(ActiveHarnessIndex)) S.HarnessId = EquipmentLibrary.GetHarnesses()[ActiveHarnessIndex].Id;
    S.bFemalePilot = ActivePilotGender == EWindSimPilotGender::Female;
    S.VrBrakeMode = static_cast<int32>(ComfortSettings.VrBrakeMode);
    S.bSeated = ComfortSettings.bSeatedModeEnabled;
    S.bHeadsetLean = ComfortSettings.bHeadsetLeanEnabled;
    S.Aerology = AerologySettings;
    S.LaunchWindFromDeg = GetSelectedLaunch().WindFromDeg;
    S.bStartDirect = bStartDirect;
    S.bRotorAlert = bRotorAlertEnabled;
    S.bGuide = bGuideEnabled;
    S.bAudioMuted = IsAudioMuted();
    S.bFullScreen = bFullScreenPreference;
    S.Language = FWindSimLanguage::Get();
    return S;
}

void AWindSimFlightPawn::ApplySettings(const FWindSimSavedSettings& Saved)
{
    // Not the language: a replay applies the settings of someone else.
    bStartDirect = Saved.bStartDirect;
    bRotorAlertEnabled = Saved.bRotorAlert;
    bGuideEnabled = Saved.bGuide;
    bFullScreenPreference = Saved.bFullScreen;
    if (AudioComponent != nullptr) AudioComponent->SetMuted(Saved.bAudioMuted);
    ComfortSettings.VrBrakeMode = static_cast<EWindSimVrBrakeMode>(FMath::Clamp(Saved.VrBrakeMode, 0, 3));
    if (ComfortSettings.bSeatedModeEnabled != Saved.bSeated) ActionToggleSeatedMode();
    ComfortSettings.bHeadsetLeanEnabled = Saved.bHeadsetLean;
    ActionSetPilotGender(Saved.bFemalePilot ? EWindSimPilotGender::Female : EWindSimPilotGender::Male);

    const int32 Harness = EquipmentLibrary.GetHarnesses().IndexOfByPredicate(
        [&](const FWindSimHarnessSpec& H) { return H.Id == Saved.HarnessId; });
    if (Harness != INDEX_NONE)
    {
        ActiveHarnessIndex = Harness;
        if (HarnessComponent != nullptr) HarnessComponent->ApplyHarnessSpec(EquipmentLibrary.GetHarnesses()[Harness]);
    }
    const int32 Wing = IntroSelectableGliderIndices.IndexOfByPredicate(
        [&](int32 I) { return EquipmentLibrary.GetGliders()[I].Id == Saved.GliderId; });
    if (Wing != INDEX_NONE)
    {
        ActiveIntroGliderIndex = Wing; // The wing itself changes at the launch
        ActiveGliderIndex = IntroSelectableGliderIndices[Wing];
    }

    const int32 Site = AvailableSites.IndexOfByPredicate([&](const FWindSimSiteOption& S) { return S.Id == Saved.SiteId; });
    if (Site == INDEX_NONE)
    {
        bVrMenuDirty = true;
        return; // A site that is no longer on this machine: its launch and wind mean nothing here
    }
    ActionSelectSite(Site);
    const int32 Launch = GetSelectedSite().Launches.IndexOfByPredicate([&](const FWindSimPlace& P) { return P.Name == Saved.LaunchName; });
    SelectLaunch(FMath::Max(Launch, 0));
    ActionSelectStart(Saved.Start);
    FWindSimAerologySettings Air = Saved.Aerology;
    const float LaunchWindDeg = GetSelectedLaunch().WindFromDeg;
    const bool bOldFile = Saved.LaunchWindFromDeg < 0.0f;
    if (bOldFile ? GetSelectedSite().bFar : Air.BreezeFromDeg == Saved.LaunchWindFromDeg)
    {
        // The usual wind of the launch, not one that was chosen: follow a corrected launch.
        Air.BreezeFromDeg = LaunchWindDeg;
    }
    ApplyAerologySettings(Air);
    FWindSimAerologySettings Usual = FWindSimAerologySettings::ForSite(GetSelectedSite(), GetSelectedLaunch());
    Usual.bRealisticSlopeLift = AerologySettings.bRealisticSlopeLift;
    ActiveIntroPresetIndex = AerologySettings == Usual ? 0 : INDEX_NONE;
    bVrMenuDirty = true;
}

void AWindSimFlightPawn::SaveSettings()
{
    if (SettingsPath.IsEmpty() || SessionAdapter.IsReplaying())
    {
        return; // The settings of a replay are those of the trace
    }
    const FWindSimSavedSettings S = CaptureSettings();
    const FString Text = S.ToJson();
    if (Text != LastSavedSettings && S.Save(SettingsPath))
    {
        LastSavedSettings = Text;
    }
}

void AWindSimFlightPawn::SetFullScreenPreference(bool bFullScreen)
{
    bFullScreenPreference = bFullScreen;
    SaveSettings();
}

void AWindSimFlightPawn::ApplyWindowMode()
{
    // The command line wins, the editor and the headset keep their own window.
    if (GIsEditor || GEngine == nullptr || SettingsPath.IsEmpty() || FParse::Param(FCommandLine::Get(), TEXT("windowed")) ||
        FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")) || UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
    {
        return;
    }
    UGameUserSettings* Window = GEngine->GetGameUserSettings();
    if (Window == nullptr)
    {
        return;
    }
    if (bFullScreenPreference)
    {
        Window->SetScreenResolution(Window->GetDesktopResolution());
        Window->SetFullscreenMode(EWindowMode::WindowedFullscreen);
    }
    else
    {
        Window->SetFullscreenMode(EWindowMode::Windowed);
    }
    Window->ApplyResolutionSettings(false);
}

void AWindSimFlightPawn::UpdateRegionMap(float DeltaSeconds)
{
    const bool bWanted = bIntroPageOpen && !bSitePage && !AvailableSites.IsEmpty() && GetWorld() != nullptr && GetWorld()->IsGameWorld() &&
                         FApp::CanEverRender();
    auto* PC = Cast<APlayerController>(GetController());
    if (!bWanted)
    {
        if (bRegionMapShown && IsValid(RegionMap))
        {
            RegionMap->SetActorHiddenInGame(true);
            if (PC != nullptr && PC->GetViewTarget() == RegionMap->GetMapCamera()) PC->SetViewTarget(this);
        }
        bRegionMapShown = false;
        return;
    }
    if (RegionMap == nullptr)
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        RegionMap = GetWorld()->SpawnActor<AWindSimRegionMap>(AWindSimRegionMap::StaticClass(), FTransform::Identity, Params);
        if (RegionMap == nullptr) return;
        RegionMap->SetSites(AvailableSites);
        RegionMap->SetActorHiddenInGame(true);
    }
    if (!RegionMap->HasRelief())
    {
        return;
    }
    RegionMap->Select(SelectedSiteIndex, GetSelectedLaunchIndex());
    RegionMap->SetWholeMap(bWholeMap);
    const bool bTable = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
    if (!bTable && (!bRegionMapShown || bRegionMapOnTable))
    {
        // High above the site, so that nothing of it shows through.
        RegionMap->ShowOnScreen(GetActorLocation() + FVector(0.0, 0.0, 250000.0));
        RegionMap->SetActorHiddenInGame(false);
        bRegionMapShown = true;
    }
    // In the headset UpdateVrFlightDeck places the map with the menu.
    else if (bTable && !bRegionMapShown) bVrMenuPlacementPending = true;
    bRegionMapOnTable = bTable;
    RegionMap->Advance(FMath::Min(DeltaSeconds, 0.05f));
    if (!bTable && PC != nullptr && RegionMap->GetMapCamera() != nullptr && PC->GetViewTarget() != RegionMap->GetMapCamera())
    {
        PC->SetViewTarget(RegionMap->GetMapCamera());
    }
}

void AWindSimFlightPawn::ShowWholeMap()
{
    bWholeMap = true;
    if (!GetIntroRows().Contains(MenuSelectedIndex)) MenuSelectedIndex = RowIntroContinue;
}

void AWindSimFlightPawn::UpdateStudio(float DeltaSeconds)
{
    const bool bHmd = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
    EWindSimStudioSubject Subject = EWindSimStudioSubject::None;
    if (bMenuOpen && bMenuHelpPage)
    {
        Subject = ControlsTab == EWindSimControlsTab::Quest ? EWindSimStudioSubject::Touch
            : ControlsTab == EWindSimControlsTab::Gamepad   ? EWindSimStudioSubject::Gamepad : EWindSimStudioSubject::None;
    }
    else if (IsPainterPageOpen() && !bSitePage) Subject = EWindSimStudioSubject::Pilot;
    if (GetWorld() == nullptr || !GetWorld()->IsGameWorld() || !FApp::CanEverRender()) return;
    if (Studio == nullptr)
    {
        if (Subject == EWindSimStudioSubject::None) return;
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        // Far from the site and from its map. Only the camera of the studio shows it.
        Studio = GetWorld()->SpawnActor<AWindSimStudio>(AWindSimStudio::StaticClass(), FTransform(GetActorLocation() + FVector(0.0, 0.0, 500000.0)), Params);
        if (Studio == nullptr) return;
    }
    Studio->Show(Subject);
    if (Subject == EWindSimStudioSubject::None)
    {
        bTurningModel = false;
        return;
    }
    if (Subject == EWindSimStudioSubject::Pilot && EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex) &&
        EquipmentLibrary.GetHarnesses().IsValidIndex(ActiveHarnessIndex))
    {
        Studio->SetEquipment(EquipmentLibrary.GetGliders()[ActiveGliderIndex], EquipmentLibrary.GetHarnesses()[ActiveHarnessIndex], ActivePilotGender);
        Studio->SetFocus(MenuSelectedIndex == RowIntroGlider ? EWindSimStudioFocus::Wing
            : MenuSelectedIndex == RowIntroPilot || MenuSelectedIndex == RowIntroHarness ? EWindSimStudioFocus::Pilot : EWindSimStudioFocus::Whole);
    }
    if (bTurningModel)
    {
        FVector2D Now = LastPointer;
        const auto* PC = Cast<APlayerController>(GetController());
        bool bHeld = bHmd ? bPrevMenuTriggerDown && VrPointer.X >= 0.0 : PC != nullptr && PC->IsInputKeyDown(EKeys::LeftMouseButton);
        if (bHmd) Now = VrPointer;
        else if (bHeld)
        {
            int32 W = 0, H = 0;
            float X = 0.0f, Y = 0.0f;
            PC->GetViewportSize(W, H);
            bHeld = W > 0 && H > 0 && PC->GetMousePosition(X, Y);
            if (bHeld) Now = FVector2D(X / W, Y / H);
        }
        if (bHeld)
        {
            const FVector2D Moved = Now - TurningFrom;
            Studio->Turn(static_cast<float>(-420.0 * Moved.X), static_cast<float>(-160.0 * Moved.Y));
            TurningFrom = Now;
        }
        bTurningModel = bHeld;
    }
    // The headset draws its pages less often than the screen. One picture for each is enough.
    StudioFilmS += DeltaSeconds;
    if (bHmd && StudioFilmS < 0.08f) return;
    Studio->Advance(FMath::Min(StudioFilmS, 0.1f));
    Studio->Film();
    StudioFilmS = 0.0f;
    if (bHmd) bVrMenuDirty = true;
}

void AWindSimFlightPawn::ActionToggleRotorAlert()
{
    bRotorAlertEnabled = !bRotorAlertEnabled;
    bVrMenuDirty = true;
    SaveSettings();
}

void AWindSimFlightPawn::UpdateRotorAlert(float DeltaSeconds)
{
    if (!bRotorAlertEnabled || IsSimulationPausedForUi())
    {
        RotorAlert = FWindSimRotorAlert();
    }
    else
    {
        RotorAlertTimerS -= DeltaSeconds;
        if (RotorAlertTimerS <= 0.0f)
        {
            RotorAlertTimerS = 0.15f;
            const float Glow = RotorAlert.Glow;
            RotorAlert = FWindSimRotorAlert::Compute(SessionAdapter.GetTelemetry(), SessionAdapter);
            RotorAlert.Glow = Glow;
        }
        const float Target = RotorAlert.Danger == EWindSimRotorDanger::Severe ? 1.0f
            : RotorAlert.Danger == EWindSimRotorDanger::Inside ? 0.55f : 0.0f;
        RotorAlert.Glow = FMath::FInterpTo(RotorAlert.Glow, Target, DeltaSeconds, 3.0f);
        LeeZonesTimerS -= DeltaSeconds;
        if (LeeZonesTimerS <= 0.0f && VarioComponent != nullptr)
        {
            LeeZonesTimerS = 1.0f;
            VarioComponent->UpdateLeeZones(SessionAdapter);
        }
    }

    const bool bShow = VrAlertLayer != nullptr && UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled() &&
        (RotorAlert.Danger != EWindSimRotorDanger::None || !GetGuidanceText(true).IsEmpty()) && !VrFlightDeckLayer->IsVisible() && !VrVarioZoomLayer->IsVisible();
    if (VrAlertLayer == nullptr) return;
    VrAlertTimerS -= DeltaSeconds;
    if (bShow && VrAlertRenderTarget != nullptr && (VrAlertTimerS <= 0.0f || !VrAlertLayer->IsVisible()))
    {
        VrAlertTimerS = 0.2f;
        VrAlertRenderTarget->FastUpdateResource();
        VrAlertLayer->MarkTextureForUpdate();
    }
    VrAlertLayer->SetVisibility(bShow);
}

void AWindSimFlightPawn::HandleVrAlertCanvasUpdate(UCanvas* Canvas, int32 Width, int32 Height)
{
    UFont* Font = VrMenuFont != nullptr ? VrMenuFont.Get() : GEngine != nullptr ? GEngine->GetLargeFont() : nullptr;
    if (Canvas == nullptr || Font == nullptr) return;
    const bool bSevere = RotorAlert.Danger == EWindSimRotorDanger::Severe;
    const bool bGuidance = RotorAlert.Danger == EWindSimRotorDanger::None;
    const FLinearColor Back = bGuidance ? FLinearColor(0.03f, 0.12f, 0.22f) : bSevere ? FLinearColor(0.70f, 0.03f, 0.02f)
        : RotorAlert.Danger == EWindSimRotorDanger::Inside ? FLinearColor(0.48f, 0.05f, 0.05f) : FLinearColor(0.45f, 0.22f, 0.02f);
    FCanvasTileItem Tile(FVector2D::ZeroVector, FVector2D(Width, Height), Back);
    Canvas->DrawItem(Tile);
    const FString Text = bGuidance ? GetGuidanceText(true) : RotorAlert.GetText();
    float Tw = 0.0f, Th = 0.0f;
    Canvas->StrLen(Font, Text, Tw, Th);
    if (Tw <= 0.0f || Th <= 0.0f) return;
    const float Scale = FMath::Min((Width - 40.0f) / Tw, (Height - 20.0f) / Th);
    FCanvasTextItem Item(FVector2D(0.5f * (Width - Tw * Scale), 0.5f * (Height - Th * Scale)), FText::FromString(Text), Font, FLinearColor::White);
    Item.Scale = FVector2D(Scale, Scale);
    Canvas->DrawItem(Item);
}

void AWindSimFlightPawn::SelectLaunch(int32 LaunchIndex)
{
    if (bIntroPageOpen && !IsSelectedSiteLoaded())
    {
        const int32 Previous = OtherSiteLaunch;
        OtherSiteLaunch = GetSelectedSite().Launches.IsValidIndex(LaunchIndex) ? LaunchIndex : 0;
        ActionSelectStart(EWindSimStartKind::Launch);
        if (Previous != OtherSiteLaunch)
        {
            FWindSimAerologySettings Next = AerologySettings;
            Next.BreezeFromDeg = GetSelectedLaunch().WindFromDeg;
            ApplyAerologySettings(Next);
        }
        return;
    }
    const int32 Before = FWindSimSiteOption::ActiveLaunchIndex();
    FWindSimSiteOption::SetActiveLaunch(LaunchIndex);
    bIntroGroundStart = true;
    bIntroHighStart = false;
    if (Before != FWindSimSiteOption::ActiveLaunchIndex())
    {
        FWindSimAerologySettings Next = AerologySettings;
        Next.BreezeFromDeg = FWindSimSiteOption::ActiveLaunch().WindFromDeg;
        ApplyAerologySettings(Next);
    }
}

void AWindSimFlightPawn::CycleThermalMode(FWindSimAerologySettings& Settings, int32 Delta) const
{
    int32 Mode = (static_cast<int32>(Settings.ThermalMode) + Delta + 5) % 5;
    if (Mode == 0 && GetSelectedSite().bFar)
    {
        Mode = Delta < 0 ? 4 : 1; // Free has thermals at La Romaniere only
    }
    Settings.SelectThermalMode(static_cast<EWindSimThermalMode>(Mode));
    if (Mode == static_cast<int32>(EWindSimThermalMode::Stable)) Settings.BreezeFromDeg = GetSelectedLaunch().WindFromDeg;
}

FString AWindSimFlightPawn::GetGroundStartLabel() const
{
    return WS_PRINTF(TEXT("Au sol (%s)"), TEXT("On the ground (%s)"), *GetSelectedLaunch().Name);
}

void AWindSimFlightPawn::CycleRoute(int32 Delta)
{
    // No route, then each route of the site.
    const int32 Count = SessionAdapter.GetRoutes().Num() + 1;
    ActionSelectRoute((SessionAdapter.GetSelectedRoute() + 1 + Delta + Count) % Count - 1);
}

void AWindSimFlightPawn::UpdateRoute()
{
    const TArray<FWindSimRoute>& Routes = SessionAdapter.GetRoutes();
    const int32 Selected = SessionAdapter.GetSelectedRoute();
    const FWindSimRoute* Route = Routes.IsValidIndex(Selected) ? &Routes[Selected] : nullptr;
    const FWindSimRouteProgress Progress = SessionAdapter.GetRouteProgress();
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    if (!Progress.bStarted)
    {
        bRouteDayChanged = bRouteFinishHandled = false;
    }
    if (Route != nullptr && Progress.bFinished && !bRouteFinishHandled)
    {
        bRouteFinishHandled = true;
        RouteFinishedS = T.SimTimeS;
        FWindSimRouteResult Result;
        Result.RouteId = Route->Id;
        Result.Day = bCustomAerologyActive ? AerologySettings.DescribeDay()
                                           : FString::Printf(TEXT("vent de scenario %d"), static_cast<int32>(T.WindMode));
        Result.Start = FString::Printf(TEXT("%s, %s"), T.bGroundLaunchStart ? TEXT("sol") : T.bHighStart ? TEXT("haut") : TEXT("vol"),
                                       *GetActiveGliderDisplayName());
        Result.TimeS = Progress.ElapsedS;
        RoutePreviousBestS = Result.FindBestS(RouteResultsPath);
        if (!bRouteDayChanged && !Result.AppendTo(RouteResultsPath))
        {
            UE_LOG(LogWindSimUE, Warning, TEXT("Could not save the route result in %s"), *RouteResultsPath);
        }
        UE_LOG(LogWindSimUE, Log, TEXT("Route %s finished in %.1f s (%s, %s)"),
               *Route->Id, Result.TimeS, *Result.Day, *Result.Start);
    }
    if (VarioComponent != nullptr)
    {
        VarioComponent->SetRoute(Route, Progress);
    }
}

FString AWindSimFlightPawn::GetRouteText() const
{
    const TArray<FWindSimRoute>& Routes = SessionAdapter.GetRoutes();
    const int32 Selected = SessionAdapter.GetSelectedRoute();
    const FWindSimRouteProgress Progress = SessionAdapter.GetRouteProgress();
    if (!Routes.IsValidIndex(Selected) || !Progress.bStarted)
    {
        return FString();
    }
    const FWindSimRoute& Route = Routes[Selected];
    if (!Progress.bFinished)
    {
        return WS_PRINTF(TEXT("PARCOURS %s : non termine, balise %d/%d"), TEXT("ROUTE %s: not finished, beacon %d/%d"),
                               *WsName(Route.Name), Progress.Next + 1, Route.Turnpoints.Num());
    }
    const FString Compared = bRouteDayChanged ? FString(WsTr(TEXT("aerologie changee en route, non classe"), TEXT("air changed on the way, not ranked")))
        : RoutePreviousBestS < 0.0             ? FString(WsTr(TEXT("premier temps"), TEXT("first time")))
        : Progress.ElapsedS < RoutePreviousBestS
            ? WS_PRINTF(TEXT("record ! (avant : %s)"), TEXT("record! (before: %s)"), *FWindSimRouteResult::FormatTime(RoutePreviousBestS))
            : WS_PRINTF(TEXT("record : %s"), TEXT("record: %s"), *FWindSimRouteResult::FormatTime(RoutePreviousBestS));
    const FString Day = !bCustomAerologyActive ? FString(WsTr(TEXT("vent de scenario"), TEXT("scenario wind")))
        : WS_PRINTF(TEXT("%s, %s, jour %d"), TEXT("%s, %s, day %d"), *FWindSimAerologySettings::GetThermalModeLabel(AerologySettings.ThermalMode),
                          *FWindSimAerologySettings::GetIntensityLabel(AerologySettings.TurbulenceMode), AerologySettings.DaySeed);
    return WS_PRINTF(TEXT("PARCOURS %s : termine en %s (%s) — %s"), TEXT("ROUTE %s: finished in %s (%s) — %s"), *WsName(Route.Name),
                           *FWindSimRouteResult::FormatTime(Progress.ElapsedS), *Day, *Compared);
}

bool AWindSimFlightPawn::IsRouteJustFinished() const
{
    return bRouteFinishHandled && SessionAdapter.GetTelemetry().SimTimeS - RouteFinishedS < 15.0;
}

FString AWindSimFlightPawn::FormatRoute() const
{
    const TArray<FWindSimRoute>& Routes = SessionAdapter.GetRoutes();
    const int32 Selected = SessionAdapter.GetSelectedRoute();
    if (Routes.IsEmpty())
    {
        return WsTr(TEXT("Aucun parcours pour ce site"), TEXT("No route for this site"));
    }
    if (!Routes.IsValidIndex(Selected))
    {
        return WS_PRINTF(TEXT("< Aucun (%d disponibles) >"), TEXT("< None (%d available) >"), Routes.Num());
    }
    const FWindSimRoute& R = Routes[Selected];
    return WS_PRINTF(TEXT("< Niv. %d : %s, %.1f km >"), TEXT("< Level %d: %s, %.1f km >"), R.Level, *WsName(R.Name), R.DistanceM / 1000.0);
}

void AWindSimFlightPawn::UpdateFlightEnd(const FWindSimTelemetry& T, float DeltaSeconds)
{
    const bool bFlying = T.bValid && T.FlightPhase == EWindSimFlightPhase::Airborne;
    if (bFlying && (LiftoffS < 0.0 || ContactS >= 0.0 || T.SimTimeS < LiftoffS))
    {
        LiftoffS = T.SimTimeS;
        ContactS = -1.0;
    }
    const bool bContact = T.LandingOutcome != EWindSimLandingOutcome::None;
    if (bContact && ContactS < 0.0)
    {
        ContactS = T.SimTimeS;
        ContactGroundspeedMs = T.GroundspeedMs;
        if (HasCrashed()) LeftGrabPulseS = RightGrabPulseS = 0.6f;
        UE_LOG(LogWindSimUE, Log, TEXT("Ground contact: %s, %.1f m/s over the ground, impact %.2f m/s"),
               *DescribeLanding(T), T.GroundspeedMs, T.ImpactMs);
    }
    if (SessionAdapter.IsReplayFinished() && !bReplayEndLogged)
    {
        bReplayEndLogged = true;
        UE_LOG(LogWindSimUE, Log, TEXT("Replay finished: %.1f s, %d states compared, %d differ"),
               T.SimTimeS, SessionAdapter.GetReplayChecks(), SessionAdapter.GetReplayMismatches());
    }
    if ((!T.bTouchdown && !SessionAdapter.IsReplayFinished()) || T.SportMode != EWindSimSportMode::Paragliding)
    {
        FlightEndedS = 0.0f;
        bEndMenuShown = false;
        return;
    }
    if (bEndMenuShown || IsSimulationPausedForUi() || bHoldReviewInput)
    {
        return;
    }
    FlightEndedS += DeltaSeconds;
    const float MenuDelayS = HasCrashed() ? CrashEndMenuDelayS : EndMenuDelayS;
    if (FlightEndedS >= MenuDelayS)
    {
        bEndMenuShown = true;
        ActionToggleMenu();
    }
}

FWindSimVrPoseInput AWindSimFlightPawn::SampleVrPoseInput() const
{
    FWindSimVrPoseInput Pose;
    Pose.bHmdActive = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
    if (!Pose.bHmdActive)
    {
        return Pose;
    }

    FRotator HmdRot = FRotator::ZeroRotator;
    FVector HmdPos = FVector::ZeroVector;
    UHeadMountedDisplayFunctionLibrary::GetOrientationAndPosition(HmdRot, HmdPos);
    Pose.HmdLocalRot = HmdRot;
    Pose.HmdLocalPosCm = HmdPos;

    if (LeftMotionController != nullptr)
    {
        Pose.bLeftControllerTracked = LeftMotionController->IsTracked();
        Pose.LeftControllerLocalPosCm = LeftMotionController->GetRelativeLocation();
    }
    if (RightMotionController != nullptr)
    {
        Pose.bRightControllerTracked = RightMotionController->IsTracked();
        Pose.RightControllerLocalPosCm = RightMotionController->GetRelativeLocation();
    }

    if (const APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        auto ReadGrip = [PC](const TArray<FKey>& Axes, const TArray<FKey>& Buttons)
        {
            float Best = 0.0f;
            for (const FKey& Key : Axes)
            {
                Best = FMath::Max(Best, PC->GetInputAnalogKeyState(Key));
            }
            for (const FKey& Key : Buttons)
            {
                if (PC->IsInputKeyDown(Key)) Best = 1.0f;
            }
            return Best;
        };
        Pose.LeftGrip = ReadGrip(FWindSimOpenXrInput::LeftGripAxes(), FWindSimOpenXrInput::LeftGripButtons());
        Pose.RightGrip = ReadGrip(FWindSimOpenXrInput::RightGripAxes(), FWindSimOpenXrInput::RightGripButtons());
    }

    return Pose;
}

void AWindSimFlightPawn::ApplyTrackingOriginForSeatedMode()
{
    if (!UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
    {
        return;
    }

    bWaitForTrackingOrigin = true;
    VrCalibration.bCalibrated = false;
    UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(
        ComfortSettings.bSeatedModeEnabled ? EHMDTrackingOrigin::View : EHMDTrackingOrigin::LocalFloor);
}

void AWindSimFlightPawn::UpdateBrakeHaptics(const FWindSimTelemetry& Telemetry, const FWindSimVrPoseInput& VrPose)
{
    if (!VrPose.bHmdActive || IsSimulationPausedForUi())
    {
        LastBrakeHaptics = FWindSimBrakeHaptics();
        if (VrPose.bHmdActive)
        {
            if (APlayerController* PC = Cast<APlayerController>(GetController()))
            {
                PC->SetHapticsByValue(0.0f, 0.0f, EControllerHand::Left);
                PC->SetHapticsByValue(0.0f, 0.0f, EControllerHand::Right);
            }
        }
        return;
    }

    LastBrakeHaptics = FWindSimVrControls::ComputeBrakeHaptics(
        Telemetry.AppliedLeftBrake,
        Telemetry.AppliedRightBrake,
        static_cast<float>(Telemetry.AirspeedMs),
        VrPose.bLeftControllerTracked,
        VrPose.bRightControllerTracked);

    // Pedagogical tactile turbulence & collapse feedback on Touch controllers
    if (Telemetry.FlightPhase == EWindSimFlightPhase::Airborne)
    {
        const float TurbPulse = FMath::Clamp(Telemetry.TurbulenceIntensity * 0.45f, 0.0f, 0.45f);
        if (VrPose.bLeftControllerTracked)
        {
            LastBrakeHaptics.LeftAmplitude = FMath::Clamp(
                LastBrakeHaptics.LeftAmplitude + TurbPulse + FMath::Max(Telemetry.CollapseLeft, Telemetry.StallLeft) * 0.45f, 0.0f, 1.0f);
        }
        if (VrPose.bRightControllerTracked)
        {
            LastBrakeHaptics.RightAmplitude = FMath::Clamp(
                LastBrakeHaptics.RightAmplitude + TurbPulse + FMath::Max(Telemetry.CollapseRight, Telemetry.StallRight) * 0.45f, 0.0f, 1.0f);
        }
    }

    // Subtle crisp grab confirmation haptic pulse when pilot squeezes Grip to seize a brake toggle
    if (LeftGrabPulseS > 0.0f)
    {
        LastBrakeHaptics.LeftFrequency = FMath::Max(LastBrakeHaptics.LeftFrequency, 0.85f);
        LastBrakeHaptics.LeftAmplitude = FMath::Max(LastBrakeHaptics.LeftAmplitude, 0.35f);
    }
    if (RightGrabPulseS > 0.0f)
    {
        LastBrakeHaptics.RightFrequency = FMath::Max(LastBrakeHaptics.RightFrequency, 0.85f);
        LastBrakeHaptics.RightAmplitude = FMath::Max(LastBrakeHaptics.RightAmplitude, 0.35f);
    }

    if (APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        PC->SetHapticsByValue(LastBrakeHaptics.LeftFrequency, LastBrakeHaptics.LeftAmplitude, EControllerHand::Left);
        PC->SetHapticsByValue(LastBrakeHaptics.RightFrequency, LastBrakeHaptics.RightAmplitude, EControllerHand::Right);
    }
}

FVector AWindSimFlightPawn::ComputeHarnessOffsetCm(
    const FRotator& PawnWorldRotation, double AltitudeAglM, bool bSeatedVrMode, float Fallen)
{
    // In seated VR mode, keep eye height constant across takeoff at standing height so the camera
    // never drops 40 cm at lift-off (no vertical vection) AND the pilot's legs never sink into the ground.
    const float UprightCm = bSeatedVrMode
        ? PilotStandingEyeHeightCm
        : FMath::Lerp(PilotStandingEyeHeightCm, PilotSeatedEyeHeightCm,
                      FMath::SmoothStep(1.0f, 8.0f, static_cast<float>(AltitudeAglM)));
    const float EyeCm = FMath::Lerp(UprightCm, PilotFallenEyeHeightCm, FMath::SmoothStep(0.0f, 1.0f, Fallen));
    return PawnWorldRotation.UnrotateVector(FVector(0.0f, 0.0f, EyeCm));
}

void AWindSimFlightPawn::UpdateComfortVisuals(const FWindSimTelemetry& Telemetry, float DeltaSeconds, bool bHmdActive)
{
    const float Dt = FMath::Max(DeltaSeconds, 1e-3f);
    // Frame-to-frame vario differences are noisy; unfiltered they made the tunnel pulse.
    const float RawVerticalAccelMs2 = Telemetry.bValid
        ? FMath::Clamp(static_cast<float>((Telemetry.VarioMs - PrevVarioMs) / static_cast<double>(Dt)), -20.0f, 20.0f)
        : 0.0f;
    FilteredVerticalAccelMs2 += (RawVerticalAccelMs2 - FilteredVerticalAccelMs2) * (1.0f - FMath::Exp(-Dt / 0.4f));

    // In a levelled rig the pilot only sees the heading turn, not the wing's pitch and roll.
    const bool bLevelRig = bHmdActive && ComfortSettings.bStabilizedHorizonEnabled &&
                           ComfortSettings.HorizonStabilizeFactor >= 1.0f;
    if (bLevelRig && Telemetry.bValid)
    {
        RigHeading.Update(GetActorQuat(), DeltaSeconds);
    }
    else
    {
        RigHeading.Reset();
    }
    const bool bChase = bExternalCamera && Telemetry.bValid && Telemetry.SportMode != EWindSimSportMode::DriftPoint;
    const float SeenRotationDegS = bChase
        ? FMath::Abs(ChaseHeading.YawRateDegS + VrOrbit.RateDegS.X) + FMath::Abs(VrOrbit.RateDegS.Y)
        : bLevelRig
        ? FMath::Abs(RigHeading.YawRateDegS)
        : static_cast<float>(Telemetry.AngularSpeedDegPerSec);
    if (Telemetry.bValid)
    {
        PrevVarioMs = Telemetry.VarioMs;
    }

    const float TargetVignette = FWindSimVrControls::ComputeDynamicVignette(
        ComfortSettings,
        SeenRotationDegS,
        FilteredVerticalAccelMs2,
        bHmdActive);
    // Close quickly enough to help, reopen slowly so the edge never flickers.
    CurrentVignetteIntensity = FMath::FInterpTo(
        CurrentVignetteIntensity, TargetVignette, Dt, TargetVignette > CurrentVignetteIntensity ? 4.0f : 1.2f);

    if (PilotCamera != nullptr)
    {
        // Prefer the true peripheral VR comfort tunnel post-process material when present;
        // also keep standard VignetteIntensity as a gentle fallback.
        if (VrComfortTunnelMatInst == nullptr)
        {
            if (UMaterialInterface* TunnelBase = LoadObject<UMaterialInterface>(
                    nullptr, TEXT("/Game/Generated/Equipment/M_VrComfortTunnel.M_VrComfortTunnel")))
            {
                VrComfortTunnelMatInst = UMaterialInstanceDynamic::Create(TunnelBase, this);
                if (VrComfortTunnelMatInst != nullptr)
                {
                    PilotCamera->PostProcessSettings.WeightedBlendables.Array.Add(
                        FWeightedBlendable(1.0f, VrComfortTunnelMatInst));
                }
            }
        }

        if (VrComfortTunnelMatInst != nullptr)
        {
            const float TunnelNorm = FMath::Clamp(
                CurrentVignetteIntensity / FMath::Max(ComfortSettings.MaxVignetteIntensity, 0.01f),
                0.0f, 1.0f);
            VrComfortTunnelMatInst->SetScalarParameterValue(FName(TEXT("TunnelStrength")), TunnelNorm);
            PilotCamera->PostProcessSettings.bOverride_VignetteIntensity = false;
        }
        else
        {
            PilotCamera->PostProcessSettings.bOverride_VignetteIntensity = (CurrentVignetteIntensity > 0.001f);
            PilotCamera->PostProcessSettings.VignetteIntensity = CurrentVignetteIntensity;
        }
    }

    if (CameraGimbal != nullptr)
    {
        const FQuat StabilizeOffset = RigHeading.bValid
            ? GetActorQuat().Inverse() * FRotator(0.0f, RigHeading.YawDeg, 0.0f).Quaternion()
            : FWindSimVrControls::ComputeStabilizedHorizonOffset(GetActorRotation(), ComfortSettings).Quaternion();
        // Stabilize the rig as a whole. Only free look and real head motion
        // belong below this pivot. Never chase the live pose with the wing.
        // The eye offset is expressed in world up so that rolling into a turn
        // does not swing the head sideways around the contact point.
        const bool bSeatedVr = bHmdActive && ComfortSettings.bSeatedModeEnabled;
        // After a crash the pilot goes down, then a drone view frames the fallen pilot and collapsed wing.
        if (Telemetry.FlightPhase != EWindSimFlightPhase::Crashed)
        {
            CrashFall = 0.0f;
            CrashElapsedS = 0.0f;
            if (bCrashDroneCamera)
            {
                bCrashDroneCamera = false;
                if (!bSiteCamera && bExternalCamera != bSavedExternalBeforeCrash)
                {
                    bExternalCamera = bSavedExternalBeforeCrash;
                    ChaseHeading.Reset();
                    ExternalOrbitYawDeg = 0.0f;
                    ExternalOrbitPitchDeg = ChaseDefaultPitchDeg;
                }
            }
        }
        else if (!IsSimulationPausedForUi())
        {
            CrashFall = FMath::Min(1.0f, CrashFall + DeltaSeconds / (bHmdActive ? 1.5f : 0.7f));
            CrashElapsedS += DeltaSeconds;
            const float DroneDelayS = bHmdActive ? CrashDroneDelayVrS : CrashDroneDelayDesktopS;
            if (!bCrashDroneCamera && CrashElapsedS >= DroneDelayS && !bHoldReviewInput &&
                Telemetry.SportMode == EWindSimSportMode::Paragliding)
            {
                bCrashDroneCamera = true;
                bSavedExternalBeforeCrash = bExternalCamera;
                if (!bExternalCamera)
                {
                    bExternalCamera = true;
                    ChaseHeading.Reset();
                    ExternalOrbitYawDeg = 38.0f;
                    ExternalOrbitPitchDeg = CrashDronePitchDeg;
                    bVrMenuDirty = true;
                    bVrMenuPlacementPending = true;
                }
            }
            if (bCrashDroneCamera && !bHmdActive)
            {
                // Gentle drone orbit on desktop; VR stays steady with a level horizon for comfort.
                ExternalOrbitYawDeg = FMath::UnwindDegrees(ExternalOrbitYawDeg + CrashDroneOrbitRateDegS * DeltaSeconds);
            }
        }
        HarnessPivot->SetRelativeLocationAndRotation(
            ComputeHarnessOffsetCm(GetActorRotation(), Telemetry.AltitudeAglM, bSeatedVr, CrashFall), StabilizeOffset);
        // Only the view is levelled. The pilot, harness, lines and wing turn together about the eye with
        // the real bank and pitch, so the pilot hangs in line with the lines.
        CraftInRig = StabilizeOffset.Inverse();
        CanopyComponent->SetRelativeRotation(CraftInRig);
        const float Fallen = FMath::SmoothStep(0.0f, 1.0f, CrashFall);
        HarnessComponent->SetRelativeRotation(CraftInRig * FRotator(-12.0f * Fallen, 0.0f, 78.0f * Fallen).Quaternion());

        const bool bIsDrift = (Telemetry.SportMode == EWindSimSportMode::DriftPoint);
        const bool bChaseNow = bExternalCamera && Telemetry.bValid && !bIsDrift;
        PilotRigOffsetCm = bHmdActive ? -VrCalibration.NeutralHmdPosCm : FVector::ZeroVector;
        if (bChaseNow)
        {
            UpdateChaseCamera(Telemetry, DeltaSeconds, bHmdActive);
        }
        else
        {
            const float RunBobCm = (!bHmdActive && HarnessComponent != nullptr)
                ? HarnessComponent->GetLastRunningBobCm() : 0.0f;
            CameraGimbal->SetRelativeLocationAndRotation(
                PilotRigOffsetCm + FVector(0.0f, 0.0f, RunBobCm),
                bHmdActive ? FRotator::ZeroRotator : FRotator(LookPitchDeg, LookYawDeg, 0));
            if (PilotCamera != nullptr)
            {
                SetPilotCameraOffset(*PilotCamera, bIsDrift, bHmdActive);
            }
        }
    }
}

void AWindSimFlightPawn::SetPilotCameraOffset(USceneComponent& Camera, bool bDriftPoint, bool bHmdActive)
{
    if (bDriftPoint || !bHmdActive)
    {
        Camera.SetRelativeLocation(bDriftPoint ? FVector(-450.0f, 0.0f, 120.0f) : FVector::ZeroVector);
    }
}

void AWindSimFlightPawn::UpdateChaseCamera(const FWindSimTelemetry& Telemetry, float DeltaSeconds, bool bHmdActive)
{
    // Hold still behind an open menu, which is fixed in space.
    const float Dt = IsSimulationPausedForUi() ? 0.0f : DeltaSeconds;
    const bool bPlaced = ChaseHeading.Update(GetActorQuat(), GetActorLocation(), Dt);

    // Midway between pilot and wing in flight, or focused low on the fallen pilot and collapsed wing on a crash.
    const bool bCrashShot = bCrashDroneCamera && Telemetry.FlightPhase == EWindSimFlightPhase::Crashed;
    const FVector CrashBack = FRotator(0.0f, ChaseHeading.YawDeg, 0.0f).Vector() * (-110.0f);
    const FVector Focus = bCrashShot
        ? (HarnessPivot->GetComponentLocation() + CrashBack + FVector(0.0, 0.0, 55.0))
        : (HarnessPivot->GetComponentLocation() + FVector(0.0, 0.0, ReviewFocusUpCm));
    const float DistCm = bCrashShot ? CrashDroneDistanceCm : ReviewChaseDistanceCm;
    const FRotator Orbit(ExternalOrbitPitchDeg, ChaseHeading.YawDeg + ExternalOrbitYawDeg, 0.0f);
    FVector Eye = Focus - Orbit.Vector() * DistCm;

    // Launch is on a slope, so the ground behind the pilot is higher: climb over it.
    const auto RaiseAbove = [this](const FVector& Point, double ClearanceCm)
    {
        double EastM, NorthM, UpM, GroundM;
        WindSimCoord::UeCmToEnuMeters(Point, EastM, NorthM, UpM);
        return SessionAdapter.QueryTerrainElevationM(EastM, NorthM, GroundM)
            ? static_cast<float>(FMath::Max(0.0, (GroundM - UpM) * 100.0 + ClearanceCm)) : 0.0f;
    };
    // Raising the eye by R raises the middle of the sight line by R / 2.
    const float WantedRaise = FMath::Max(RaiseAbove(Eye, 300.0), 2.0f * RaiseAbove((Eye + Focus) * 0.5, 150.0));
    ChaseRaiseCm = bPlaced ? WantedRaise
        : FMath::FInterpTo(ChaseRaiseCm, WantedRaise, Dt, WantedRaise > ChaseRaiseCm ? 5.0f : 1.0f);
    ChaseRaiseCm = FMath::Max(ChaseRaiseCm, RaiseAbove(Eye, 100.0));
    Eye.Z += ChaseRaiseCm;

    if (bHmdActive)
    {
        // Level horizon: only the heading turns, the head does the rest.
        const FRotator Level(0.0f, Orbit.Yaw, 0.0f);
        CameraGimbal->SetWorldLocationAndRotation(Eye + Level.RotateVector(PilotRigOffsetCm), Level);
    }
    else
    {
        CameraGimbal->SetWorldLocationAndRotation(Eye, (Focus - Eye).Rotation());
        PilotCamera->SetRelativeLocation(FVector::ZeroVector);
    }
}

FVector AWindSimFlightPawn::GetHandInCraftCm(const UMotionControllerComponent& Hand) const
{
    // Not through world space: in the chase view the tracking space is at the camera, not the pilot.
    const FVector InRig = PilotRigOffsetCm + Hand.GetRelativeLocation();
    // In the pilot view the hands must meet what the eyes see. From the drone the pilot does not see
    // the own hands, so they move in the frame of the seat.
    return bExternalCamera ? InRig : CraftInRig.UnrotateVector(InRig);
}

void AWindSimFlightPawn::ProcessStickMenuNavigation(
    float StickX, float StickY, float TriggerClickValue, float DeltaSeconds)
{
    if (!bMenuOpen && !bIntroPageOpen)
    {
        bPrevMenuTriggerDown = false;
        return;
    }

    // Rising-edge trigger click activates the highlighted menu row
    const bool bTriggerDown = (TriggerClickValue > 0.75f);
    if (bTriggerDown && !bPrevMenuTriggerDown)
    {
        ActionMenuActivate();
    }
    bPrevMenuTriggerDown = bTriggerDown;

    // Instant cooldown reset when stick returns near center so rapid flicks are immediate
    if (FMath::Abs(StickX) < 0.25f && FMath::Abs(StickY) < 0.25f)
    {
        bMenuStickWaitForCenter = false;
        VrMenuStickCooldownS = 0.0f;
        return;
    }
    if (bMenuStickWaitForCenter)
    {
        return;
    }

    VrMenuStickCooldownS = FMath::Max(0.0f, VrMenuStickCooldownS - DeltaSeconds);
    if (VrMenuStickCooldownS > 0.0f)
    {
        return;
    }

    if (FMath::Abs(StickY) > 0.45f && FMath::Abs(StickY) >= FMath::Abs(StickX))
    {
        ActionMenuNavigate(StickY > 0.0f ? -1 : 1);
        VrMenuStickCooldownS = 0.22f;
    }
    else if (FMath::Abs(StickX) > 0.45f)
    {
        ActionMenuAdjust(StickX > 0.0f ? 1 : -1);
        VrMenuStickCooldownS = 0.22f;
    }
}

bool FWindSimTriggerGrab::Update(float& Trigger, bool bEligible, double DistanceCm)
{
    if (Trigger <= 0.03f)
    {
        *this = {};
        return false;
    }
    if (bCaptured && !bEligible)
    {
        bCaptured = false;
        bWaitForRelease = true;
    }
    if (bWaitForRelease)
    {
        Trigger = 0.0f;
        return false;
    }
    if (!bPressed && Trigger >= 0.08f)
    {
        bPressed = true;
        bCaptured = bEligible && DistanceCm <= 18.0;
    }
    if (bCaptured) Trigger = 0.0f;
    return bCaptured;
}

void AWindSimFlightPawn::SamplePlayerControls(float DeltaSeconds)
{
    APlayerController* PC = Cast<APlayerController>(GetController());
    if (PC == nullptr)
    {
        return;
    }

    auto ReadVrAxisMax = [PC](const TArray<FKey>& Axes, const TArray<FKey>* Buttons = nullptr)
    {
        float Best = 0.0f;
        for (const FKey& Key : Axes)
        {
            Best = FMath::Max(Best, PC->GetInputAnalogKeyState(Key));
        }
        if (Buttons != nullptr)
        {
            for (const FKey& Key : *Buttons)
            {
                if (PC->IsInputKeyDown(Key)) Best = 1.0f;
            }
        }
        return Best;
    };
    auto ReadVrSignedAxis = [PC](const TArray<FKey>& Axes)
    {
        float Best = 0.0f;
        for (const FKey& Key : Axes)
        {
            const float Value = PC->GetInputAnalogKeyState(Key);
            if (FMath::Abs(Value) > FMath::Abs(Best)) Best = Value;
        }
        return Best;
    };
    auto IsAnyVrKeyDown = [PC](const TArray<FKey>& Keys)
    {
        for (const FKey& Key : Keys)
        {
            if (PC->IsInputKeyDown(Key)) return true;
        }
        return false;
    };

    // When ANY menu (Start Page or in-flight Pilot Menu) is open:
    // - Route ALL sticks (VR OpenXR L/R + Gamepad L/R) & Right Trigger EXCLUSIVELY to menu navigation.
    // - NEVER pass stick/key/trigger inputs to the wing or pilot!
    if (IsSimulationPausedForUi())
    {
        const float StickCandidatesX[] = {
            ReadVrSignedAxis(FWindSimOpenXrInput::LeftStickXAxes()),
            ReadVrSignedAxis(FWindSimOpenXrInput::RightStickXAxes()),
            PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX),
            PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX)
        };
        const float StickCandidatesY[] = {
            ReadVrSignedAxis(FWindSimOpenXrInput::LeftStickYAxes()),
            ReadVrSignedAxis(FWindSimOpenXrInput::RightStickYAxes()),
            PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY),
            PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY)
        };

        float BestX = 0.0f;
        for (float V : StickCandidatesX)
        {
            if (FMath::Abs(V) > FMath::Abs(BestX)) BestX = V;
        }
        float BestY = 0.0f;
        for (float V : StickCandidatesY)
        {
            if (FMath::Abs(V) > FMath::Abs(BestY)) BestY = V;
        }
        const float RightTrig = FMath::Max(
            ReadVrAxisMax(FWindSimOpenXrInput::RightTriggerAxes()),
            PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis));

        // A menu click cannot become a pull on the first frame back in flight.
        RightTriggerGrab.bWaitForRelease = RightTrig > 0.03f;
        RiserGrab = FWindSimRiserGrab();
        VrOrbit = FWindSimVrOrbit();
        bEarsButtonWaitRelease = IsAnyVrKeyDown(FWindSimOpenXrInput::BigEarsButtons());
        EarsButton.ForgetPress();
        ReserveGrab = FWindSimReserveGrab();
        ReserveHold = FWindSimHoldButton();
        ThrowReserveS = 0.0f;
        LeftTriggerGrab.bWaitForRelease = ReadVrAxisMax(FWindSimOpenXrInput::LeftTriggerAxes()) > 0.03f;
        bLeftToggleGrabbed = bRightToggleGrabbed = false;
        // Pointing at something wins over the selected row.
        if (RightTrig > 0.75f && !bPrevMenuTriggerDown && PressVrPointer()) bPrevMenuTriggerDown = true;
        ProcessStickMenuNavigation(BestX, BestY, RightTrig, DeltaSeconds);
        CurrentInput = FWindSimControlInput();
        return;
    }

    bPrevMenuTriggerDown = false;

    FWindSimRawInputs Raw;
    Raw.bKeyLeftBrake = PC->IsInputKeyDown(EKeys::Q) || PC->IsInputKeyDown(EKeys::A);
    Raw.bKeyRightBrake = PC->IsInputKeyDown(EKeys::E) || PC->IsInputKeyDown(EKeys::D);
    Raw.bKeySymBrake = PC->IsInputKeyDown(EKeys::S) || PC->IsInputKeyDown(EKeys::Down);
    if (PC->IsInputKeyDown(EKeys::Left) || PC->IsInputKeyDown(EKeys::Z))
    {
        Raw.KeyWeightShift -= 1.0f;
    }
    if (PC->IsInputKeyDown(EKeys::Right) || PC->IsInputKeyDown(EKeys::C))
    {
        Raw.KeyWeightShift += 1.0f;
    }
    Raw.bKeySpeedBar = PC->IsInputKeyDown(EKeys::LeftShift) ||
                       PC->IsInputKeyDown(EKeys::SpaceBar) ||
                       PC->IsInputKeyDown(EKeys::Up);
    Raw.bKeyLaunchRun = PC->IsInputKeyDown(EKeys::SpaceBar) || PC->IsInputKeyDown(EKeys::Up);
    Raw.bKeyInflationPull = PC->IsInputKeyDown(EKeys::I) || PC->IsInputKeyDown(EKeys::LeftShift) ||
                             PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Left);

    // Gamepad axes
    Raw.GamepadLeftTrigger = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis);
    Raw.GamepadRightTrigger = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis);
    Raw.GamepadLeftStickX = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
    Raw.GamepadLeftStickY = PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY);

    // OpenXR motion controller axes (Oculus Touch, Valve Index, HTC Vive, Windows Mixed Reality)
    Raw.VrLeftTrigger = ReadVrAxisMax(FWindSimOpenXrInput::LeftTriggerAxes());
    Raw.VrRightTrigger = ReadVrAxisMax(FWindSimOpenXrInput::RightTriggerAxes());
    Raw.VrLeftGrip = ReadVrAxisMax(FWindSimOpenXrInput::LeftGripAxes(), &FWindSimOpenXrInput::LeftGripButtons());
    Raw.VrRightGrip = ReadVrAxisMax(FWindSimOpenXrInput::RightGripAxes(), &FWindSimOpenXrInput::RightGripButtons());
    Raw.VrLeftStickX = ReadVrSignedAxis(FWindSimOpenXrInput::LeftStickXAxes());
    Raw.VrLeftStickY = ReadVrSignedAxis(FWindSimOpenXrInput::LeftStickYAxes());
    Raw.VrRightStickX = ReadVrSignedAxis(FWindSimOpenXrInput::RightStickXAxes());
    Raw.VrRightStickY = ReadVrSignedAxis(FWindSimOpenXrInput::RightStickYAxes());

    FWindSimVrPoseInput VrPose = SampleVrPoseInput();
    if (bExternalCamera && VrPose.bHmdActive)
    {
        // Chase view: the right stick moves the view. Weight shift and speed bar stay on the left stick.
        VrOrbit.Update(Raw.VrRightStickX, Raw.VrRightStickY, DeltaSeconds, ExternalOrbitYawDeg, ExternalOrbitPitchDeg);
        Raw.VrRightStickX = Raw.VrRightStickY = 0.0f;
    }
    else
    {
        VrOrbit = FWindSimVrOrbit();
    }
    // Reserve both grips for inflation until released, even across liftoff.
    const auto Phase = SessionAdapter.GetTelemetry().FlightPhase;
    const bool bOnLaunch = Phase == EWindSimFlightPhase::PreLaunch || Phase == EWindSimFlightPhase::Inflating ||
        Phase == EWindSimFlightPhase::GroundHandling || Phase == EWindSimFlightPhase::LaunchRun;
    bLaunchRunHeld = FWindSimLaunchRunLatch::Update(bLaunchRunHeld, bOnLaunch, Raw);
    Raw.bLaunchRunHeld = bLaunchRunHeld;
    if (bOnLaunch)
    {
        bLaunchGripsHeld = Raw.VrLeftGrip > 0.1f || Raw.VrRightGrip > 0.1f;
    }
    else if (Raw.VrLeftGrip <= 0.1f && Raw.VrRightGrip <= 0.1f)
    {
        bLaunchGripsHeld = false;
    }
    Raw.bLaunchGrips = bLaunchGripsHeld;

    // Descent manoeuvres: hold a button, or use the hands as on a real wing.
    const bool bAirborne = Phase == EWindSimFlightPhase::Airborne;
    Raw.bBigEarsButton = PC->IsInputKeyDown(EKeys::PageDown) || PC->IsInputKeyDown(EKeys::Gamepad_LeftShoulder);
    const bool bTouchA = IsAnyVrKeyDown(FWindSimOpenXrInput::BigEarsButtons());
    bEarsButtonWaitRelease &= bTouchA;
    Raw.bBigEarsButton |= bTouchA && !bEarsButtonWaitRelease;
    Raw.bBStallButton = PC->IsInputKeyDown(EKeys::End) || PC->IsInputKeyDown(EKeys::Gamepad_RightShoulder);
    const bool bEarsBefore = EarsButton.bLatched;
    Raw.bBigEarsButton = EarsButton.Update(Raw.bBigEarsButton,
        bAirborne && !Raw.bBStallButton && SessionAdapter.GetTelemetry().Reserve <= 0.0f, DeltaSeconds);
    if (EarsButton.bLatched != bEarsBefore) LeftGrabPulseS = RightGrabPulseS = 0.10f; // Kept or opened: felt in the hands
    const bool bReserveButton = ReserveHold.Update(bAirborne && (PC->IsInputKeyDown(EKeys::Delete) ||
        (PC->IsInputKeyDown(EKeys::Gamepad_LeftThumbstick) && PC->IsInputKeyDown(EKeys::Gamepad_RightThumbstick))),
        DeltaSeconds);
    const bool bHandsFree = VrPose.bHmdActive && bAirborne && !bLaunchGripsHeld;
    const float EyeZCm = VrCalibration.bCalibrated ? VrCalibration.NeutralHmdPosCm.Z : VrPose.HmdLocalPosCm.Z;
    const bool bWasOnRiser[2] = {RiserGrab.bOnRiser[0], RiserGrab.bOnRiser[1]};
    const FVector HandCm[2] = {GetHandInCraftCm(*LeftMotionController), GetHandInCraftCm(*RightMotionController)};
    bool bNearRiser[2] = {};
    for (int32 i = 0; i < 2 && bHandsFree && CanopyComponent != nullptr; ++i)
    {
        FVector Low, High;
        CanopyComponent->GetOuterARiserCm(i == 0 ? -1.0 : 1.0, Low, High);
        bNearRiser[i] = FMath::PointDistToSegment(HandCm[i], Low, High) <= FWindSimRiserGrab::LineReachCm;
    }
    Raw.bRisersHeld = RiserGrab.Update(VrPose, Raw.VrLeftTrigger, Raw.VrRightTrigger, EyeZCm, bHandsFree,
                                       DeltaSeconds, bNearRiser[0], bNearRiser[1]);
    for (int32 i = 0; i < 2; ++i)
    {
        if (RiserGrab.bOnRiser[i] && !bWasOnRiser[i])
        {
            RiserGrabHandCm[i] = HandCm[i];
            (i == 0 ? LeftGrabPulseS : RightGrabPulseS) = 0.12f;
        }
    }
    Raw.VrBigEars = RiserGrab.BigEars;
    Raw.VrBStall = RiserGrab.BStall;
    bool bHandlePulled = false;
    if (HarnessComponent != nullptr && RightMotionController != nullptr)
    {
        const bool bHandleWasHeld = ReserveGrab.bHeld;
        // In a steep bank the seat leans away from the pilot's own hip. Accept the hand at the visible
        // handle and at the hip, where the reflex goes in an emergency.
        const FVector Handle = HarnessComponent->GetReserveHandleLocalCm();
        const FVector HandAtHip = bExternalCamera ? HandCm[1] : CraftInRig.RotateVector(HandCm[1]);
        bHandlePulled = ReserveGrab.Update(
            bHandsFree && VrPose.bRightControllerTracked && !RiserGrab.bOnRiser[1], VrPose.RightGrip,
            FVector::Dist(HandAtHip, Handle) < FVector::Dist(HandCm[1], Handle) ? HandAtHip : HandCm[1], Handle);
        if (ReserveGrab.bHeld && !bHandleWasHeld) RightGrabPulseS = 0.20f;
    }
    if (bReserveButton || bHandlePulled) ThrowReserveS = 0.5f;
    Raw.bThrowReserve = ThrowReserveS > 0.0f;
    ThrowReserveS = FMath::Max(0.0f, ThrowReserveS - DeltaSeconds);
    // A hand on a riser does not hold the brake.
    if (RiserGrab.bOnRiser[0]) Raw.VrLeftTrigger = Raw.VrLeftGrip = VrPose.LeftGrip = 0.0f;
    if (RiserGrab.bOnRiser[1]) Raw.VrRightTrigger = Raw.VrRightGrip = VrPose.RightGrip = 0.0f;
    if (ReserveGrab.bHeld)
    {
        Raw.VrRightGrip = VrPose.RightGrip = 0.0f;
    }

    const bool bCanGrab = VrPose.bHmdActive && !bLaunchGripsHeld && CanopyComponent &&
        (ComfortSettings.VrBrakeMode == EWindSimVrBrakeMode::Both ||
         ComfortSettings.VrBrakeMode == EWindSimVrBrakeMode::GrabToggles);
    auto DistanceToLoop = [&](UMotionControllerComponent* HandController, double Side)
    {
        if (!bCanGrab || !HandController) return 1.e6;
        const FVector Hand = GetHandInCraftCm(*HandController);
        return FVector::Distance(Hand, CanopyComponent->GetBrakeTogglePosition(Side));
    };
    Raw.bLeftTriggerGrab = LeftTriggerGrab.Update(Raw.VrLeftTrigger,
        bCanGrab && VrPose.bLeftControllerTracked, DistanceToLoop(LeftMotionController, -1));
    Raw.bRightTriggerGrab = RightTriggerGrab.Update(Raw.VrRightTrigger,
        bCanGrab && VrPose.bRightControllerTracked, DistanceToLoop(RightMotionController, 1));

    // Smart dynamic VR brake handle anchor so gesture flying works naturally whether seated or standing:
    // - In GrabToggles & Hybrid modes, squeezing Grip anchors the handle at the hand's grab height
    //   (fixed until release) and gives a grab click pulse.
    // - DirectHands uses the same relaxed trim height as the hanging loops.
    LeftGrabPulseS = FMath::Max(0.0f, LeftGrabPulseS - DeltaSeconds);
    RightGrabPulseS = FMath::Max(0.0f, RightGrabPulseS - DeltaSeconds);
    FWindSimVrCalibration EffectiveCalib = VrCalibration;
    if (VrPose.bHmdActive && !bLaunchGripsHeld)
    {
        const float HmdZ = VrPose.HmdLocalPosCm.Z;
        if (ComfortSettings.VrBrakeMode == EWindSimVrBrakeMode::GrabToggles ||
            ComfortSettings.VrBrakeMode == EWindSimVrBrakeMode::Both)
        {
            auto UpdateGrabHand = [&](bool bTracked, float HandZ, float GripVal,
                                      bool& bGrabbed, float& AnchorZ, float& PulseS, float& OutTopZ)
            {
                const bool bGripping = bTracked && (GripVal >= 0.25f);
                if (bGripping)
                {
                    if (!bGrabbed)
                    {
                        bGrabbed = true;
                        AnchorZ = HandZ;
                        PulseS = 0.06f; // Crisp tactile confirmation of grabbing the brake handle
                    }
                    // Raising an arm must not ratchet hands-up above the original grip height.
                    OutTopZ = AnchorZ;
                }
                else
                {
                    bGrabbed = false;
                }
            };
            UpdateGrabHand(VrPose.bLeftControllerTracked, VrPose.LeftControllerLocalPosCm.Z,
                           Raw.bLeftTriggerGrab ? 1.0f : FMath::Max(Raw.VrLeftGrip, VrPose.LeftGrip),
                           bLeftToggleGrabbed, LeftGrabAnchorZCm, LeftGrabPulseS, EffectiveCalib.LeftToggleTopZCm);
            UpdateGrabHand(VrPose.bRightControllerTracked, VrPose.RightControllerLocalPosCm.Z,
                           Raw.bRightTriggerGrab ? 1.0f : FMath::Max(Raw.VrRightGrip, VrPose.RightGrip),
                           bRightToggleGrabbed, RightGrabAnchorZCm, RightGrabPulseS, EffectiveCalib.RightToggleTopZCm);
            EffectiveCalib.ToggleFullTravelCm = 34.0f;
        }
        else if (ComfortSettings.VrBrakeMode == EWindSimVrBrakeMode::DirectHands)
        {
            bLeftToggleGrabbed = false;
            bRightToggleGrabbed = false;
            const float NeutralZ = VrCalibration.bCalibrated ? VrCalibration.NeutralHmdPosCm.Z : HmdZ;
            EffectiveCalib.LeftToggleTopZCm = EffectiveCalib.RightToggleTopZCm = NeutralZ - 15.4f;
            EffectiveCalib.ToggleFullTravelCm = 34.0f;
        }
        else
        {
            bLeftToggleGrabbed = false;
            bRightToggleGrabbed = false;
        }
    }
    else
    {
        bLeftToggleGrabbed = false;
        bRightToggleGrabbed = false;
    }

    FWindSimControlInput RawTarget = ComputeMappedControlsP2(Raw, VrPose, EffectiveCalib, ComfortSettings);
    // Hand height carries tracking noise and arm tremor. Low-pass it; triggers stay direct.
    const float HandBlend = 1.0f - FMath::Exp(-FMath::Max(DeltaSeconds, 0.0f) / 0.10f);
    const auto FilterHand = [HandBlend](float Target, bool bHandDriven, float& Filtered)
    {
        Filtered = bHandDriven ? FMath::Lerp(Filtered, Target, HandBlend) : Target;
        return Filtered;
    };
    const bool bDirectHands = VrPose.bHmdActive && !bLaunchGripsHeld &&
        ComfortSettings.VrBrakeMode == EWindSimVrBrakeMode::DirectHands;
    RawTarget.LeftBrake = FilterHand(RawTarget.LeftBrake, bLeftToggleGrabbed || bDirectHands, FilteredHandBrakeTarget[0]);
    RawTarget.RightBrake = FilterHand(RawTarget.RightBrake, bRightToggleGrabbed || bDirectHands, FilteredHandBrakeTarget[1]);
    const FWindSimControlInput SafeTarget = FWindSimVrControls::ApplyTrackingLossGuard(
        RawTarget,
        VrPose.bHmdActive,
        VrPose.bLeftControllerTracked,
        VrPose.bRightControllerTracked,
        DeltaSeconds,
        TrackingLossState);

    // Keep each keyboard pull progressive even when the opposite trigger is held.
    // Releasing the last trigger must not switch to a slow keyboard ramp.
    const bool bLost = TrackingLossState.IsAnyTrackingLost();
    const auto RampBrake = [DeltaSeconds, bLost](float Current, float Target, bool bKey)
    {
        const float Rate = bLost ? 3.5f : (bKey && Target > Current ? 0.95f : 4.0f);
        return FMath::FInterpConstantTo(Current, Target, DeltaSeconds, Rate);
    };
    CurrentInput.LeftBrake = RampBrake(CurrentInput.LeftBrake, SafeTarget.LeftBrake, Raw.bKeyLeftBrake || Raw.bKeySymBrake);
    CurrentInput.RightBrake = RampBrake(CurrentInput.RightBrake, SafeTarget.RightBrake, Raw.bKeyRightBrake || Raw.bKeySymBrake);
    const bool bAnalog = Raw.VrLeftTrigger > 0.02f || Raw.VrRightTrigger > 0.02f ||
                         Raw.VrLeftGrip > 0.02f || Raw.VrRightGrip > 0.02f ||
                         Raw.GamepadLeftTrigger > 0.02f || Raw.GamepadRightTrigger > 0.02f;
    const float RampRate = bLost ? 3.5f : (bAnalog ? 12.0f : 2.6f);
    CurrentInput.WeightShift = FMath::FInterpConstantTo(CurrentInput.WeightShift, SafeTarget.WeightShift, DeltaSeconds, RampRate * 1.4f);
    CurrentInput.SpeedBar = FMath::FInterpConstantTo(CurrentInput.SpeedBar, SafeTarget.SpeedBar, DeltaSeconds, RampRate);
    CurrentInput.LaunchThrottle = FMath::FInterpConstantTo(CurrentInput.LaunchThrottle, SafeTarget.LaunchThrottle, DeltaSeconds, RampRate);
    CurrentInput.InflationPull = FMath::FInterpConstantTo(CurrentInput.InflationPull, SafeTarget.InflationPull, DeltaSeconds, RampRate);
    CurrentInput.GroundYawRate = FMath::FInterpConstantTo(CurrentInput.GroundYawRate, SafeTarget.GroundYawRate, DeltaSeconds, RampRate * 1.4f);
    CurrentInput.BigEars = FMath::FInterpConstantTo(CurrentInput.BigEars, SafeTarget.BigEars, DeltaSeconds, 2.0f);
    CurrentInput.BStall = FMath::FInterpConstantTo(CurrentInput.BStall, SafeTarget.BStall, DeltaSeconds, 2.5f);
    CurrentInput.bThrowReserve = SafeTarget.bThrowReserve;

    // Desktop free-look camera (Mouse + Gamepad Right Stick): strictly visual, never steers the wing!
    if (!VrPose.bHmdActive && !bMenuOpen)
    {
        float MouseDx = 0.0f;
        float MouseDy = 0.0f;
        PC->GetInputMouseDelta(MouseDx, MouseDy);
        const float PadLookX = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
        const float PadLookY = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY);

        if (bExternalCamera)
        {
            ExternalOrbitYawDeg = FMath::UnwindDegrees(ExternalOrbitYawDeg + MouseDx * 2.2f + PadLookX * 110.0f * DeltaSeconds);
            ExternalOrbitPitchDeg = FMath::Clamp(ExternalOrbitPitchDeg + MouseDy * 2.0f + PadLookY * 85.0f * DeltaSeconds, -55.0f, 65.0f);
        }
        else
        {
            LookYawDeg = FMath::Clamp(LookYawDeg + MouseDx * 2.0f + PadLookX * 110.0f * DeltaSeconds, -150.0f, 150.0f);
            LookPitchDeg = FMath::Clamp(LookPitchDeg + MouseDy * 2.0f + PadLookY * 85.0f * DeltaSeconds, -75.0f, 80.0f);
        }
    }
}

void AWindSimFlightPawn::UpdateModeVisuals()
{
    if (bSiteSceneHidden)
    {
        if (CanopyComponent != nullptr) CanopyComponent->SetCanopyVisible(false);
        if (HarnessComponent != nullptr) HarnessComponent->SetHarnessVisible(false);
        if (DriftMarkerMesh != nullptr) DriftMarkerMesh->SetVisibility(false);
        return;
    }

    const bool bIsDrift = (SessionAdapter.GetTelemetry().SportMode == EWindSimSportMode::DriftPoint);
    if (CanopyComponent != nullptr)
    {
        CanopyComponent->SetCanopyVisible(!bIsDrift);
    }
    if (HarnessComponent != nullptr)
    {
        HarnessComponent->SetHarnessVisible(!bIsDrift);
    }
    if (DriftMarkerMesh != nullptr)
    {
        DriftMarkerMesh->SetVisibility(bIsDrift);
    }
    if (PilotCamera != nullptr && !bExternalCamera)
    {
        PilotCamera->SetRelativeLocation(bIsDrift ? FVector(-450.0f, 0.0f, 120.0f) : FVector::ZeroVector);
    }
}

void AWindSimFlightPawn::SetSiteSceneVisible(bool bVisible)
{
    const bool bWantHidden = !bVisible;
    if (bSiteSceneHidden == bWantHidden)
    {
        return;
    }
    bSiteSceneHidden = bWantHidden;

    if (bWantHidden)
    {
        bSavedPathOverlayVisible = IsPathOverlayVisible();
        bSavedAerologyVisible = IsAerologyVisible();
    }

    UpdateModeVisuals();
    Cloudscape->SetShown(bVisible);
    if (IsValid(RouteActor)) RouteActor->SetActorHiddenInGame(bWantHidden);
    for (AWindSimWindsockActor* Sock : Windsocks)
    {
        if (IsValid(Sock)) Sock->SetActorHiddenInGame(bWantHidden);
    }

    if (UWorld* World = GetWorld())
    {
        for (TActorIterator<ALandscape> It(World); It; ++It)
        {
            if (ALandscape* Land = *It)
            {
                Land->SetActorHiddenInGame(bWantHidden);
            }
        }
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            // Lake, horizon and streamed forest of a far area
            if (It->ActorHasTag(TEXT("WindSimSiteScenery"))) It->SetActorHiddenInGame(bWantHidden);
        }
        for (TActorIterator<AWindSimVegetationActor> It(World); It; ++It)
        {
            if (AWindSimVegetationActor* Veg = *It)
            {
                Veg->SetActorHiddenInGame(bWantHidden);
            }
        }
        for (TActorIterator<AWindSimPathOverlayActor> It(World); It; ++It)
        {
            if (AWindSimPathOverlayActor* Ov = *It)
            {
                Ov->SetOverlayVisible(bWantHidden ? false : bSavedPathOverlayVisible);
            }
        }
        for (TActorIterator<AWindSimAerologyActor> It(World); It; ++It)
        {
            if (AWindSimAerologyActor* Aero = *It)
            {
                Aero->SetAerologyVisible(bWantHidden ? false : bSavedAerologyVisible);
            }
        }
    }
}

AWindSimPathOverlayActor* AWindSimFlightPawn::FindOrSpawnPathOverlay()
{
    if (PathOverlayActor != nullptr && IsValid(PathOverlayActor))
    {
        return PathOverlayActor;
    }

    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return nullptr;
    }

    for (TActorIterator<AWindSimPathOverlayActor> It(World); It; ++It)
    {
        PathOverlayActor = *It;
        return PathOverlayActor;
    }

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    PathOverlayActor = World->SpawnActor<AWindSimPathOverlayActor>(
        AWindSimPathOverlayActor::StaticClass(), FTransform::Identity, Params);
    return PathOverlayActor;
}

AWindSimAerologyActor* AWindSimFlightPawn::FindOrSpawnAerologyActor()
{
    if (AerologyActor != nullptr && IsValid(AerologyActor))
    {
        return AerologyActor;
    }

    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return nullptr;
    }

    for (TActorIterator<AWindSimAerologyActor> It(World); It; ++It)
    {
        AerologyActor = *It;
        return AerologyActor;
    }

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AerologyActor = World->SpawnActor<AWindSimAerologyActor>(
        AWindSimAerologyActor::StaticClass(), FTransform::Identity, Params);
    return AerologyActor;
}

void AWindSimFlightPawn::ActionToggleWindMode()
{
    if (StopReplay()) return;
    if (SessionAdapter.GetTelemetry().SportMode != EWindSimSportMode::Paragliding)
    {
        return;
    }
    if (SessionAdapter.ToggleWindMode())
    {
        bRouteDayChanged |= SessionAdapter.GetRouteProgress().bStarted;
        bCustomAerologyActive = false;
        RefreshCumulus();
        if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor())
        {
            Aero->RebuildFromSession(SessionAdapter);
        }
        bVrMenuDirty = true;
        UE_LOG(LogWindSimUE, Log, TEXT("Toggled wind mode -> %s"), *SessionAdapter.GetTelemetry().WindDescription);
    }
}

void AWindSimFlightPawn::ComputeSolarAnglesDeg(
    float LatitudeDeg, int32 Month1To12, float TimeOfDayHours,
    float& OutElevationDeg, float& OutAzimuthUeDeg)
{
    const int32 ClampedMonth = FMath::Clamp(Month1To12, 1, 12);
    const float Hour = FMath::Clamp(TimeOfDayHours, 6.0f, 21.0f);

    // Mid-month day of year (15..349) -> solar declination [-23.44, +23.44] deg
    const float DayOfYear = (static_cast<float>(ClampedMonth) - 0.5f) * 30.4375f;
    const float DeclRad = FMath::DegreesToRadians(23.44f * FMath::Sin(2.0f * PI * (DayOfYear - 81.0f) / 365.0f));
    const float LatRad = FMath::DegreesToRadians(FMath::Clamp(LatitudeDeg, -89.0f, 89.0f));

    // Solar noon around 13:30 local time in Provence (UTC+1/UTC+2)
    const float HourAngleRad = FMath::DegreesToRadians(15.0f * (Hour - 13.5f));
    const float SinElev = FMath::Sin(LatRad) * FMath::Sin(DeclRad) +
                          FMath::Cos(LatRad) * FMath::Cos(DeclRad) * FMath::Cos(HourAngleRad);
    const float RawElevDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SinElev, -1.0f, 1.0f)));
    OutElevationDeg = FMath::Clamp(RawElevDeg, 4.5f, 82.0f);

    // UE ESU azimuth: +X East (0 deg), +Y South (+90 deg), -X West (+180 deg)
    const float CosElev = FMath::Max(FMath::Cos(FMath::DegreesToRadians(OutElevationDeg)), 0.05f);
    const float SinAzFromSouth = (FMath::Cos(DeclRad) * FMath::Sin(HourAngleRad)) / CosElev;
    const float AzFromSouthDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SinAzFromSouth, -1.0f, 1.0f)));
    OutAzimuthUeDeg = FMath::Clamp(90.0f + AzFromSouthDeg, 0.0f, 180.0f);
}

void AWindSimFlightPawn::UpdateEnvironmentForConditions(const FWindSimAerologySettings& Settings)
{
    UWorld* World = GetWorld();
    if (World == nullptr)
    {
        return;
    }

    const float SiteLat = AvailableSites.IsValidIndex(ActiveSiteIndex)
        ? AvailableSites[ActiveSiteIndex].LatitudeDeg : 43.7021f;
    float ElevDeg = 42.0f;
    float SunAzimuthUeDeg = 90.0f;
    ComputeSolarAnglesDeg(SiteLat, Settings.Month, Settings.TimeOfDayHours, ElevDeg, SunAzimuthUeDeg);

    const float LightYawDeg = FMath::UnwindDegrees(SunAzimuthUeDeg + 180.0f);
    const float LightPitchDeg = -ElevDeg;

    const float ElevFactor = FMath::Clamp((ElevDeg - 4.5f) / 52.0f, 0.0f, 1.0f);
    float BaseSunIntensity = FMath::Lerp(3.6f, 10.6f, ElevFactor);
    const FLinearColor WarmDawn(1.0f, 0.72f, 0.46f, 1.0f);
    const FLinearColor BrightNoon(1.0f, 0.97f, 0.92f, 1.0f);
    FLinearColor SunColor = FMath::Lerp(WarmDawn, BrightNoon, FMath::SmoothStep(0.0f, 0.65f, ElevFactor));

    float SunWeatherMul = 1.0f;
    float SkyIntensity = 1.40f;
    FLinearColor SkyColor(0.95f, 0.98f, 1.0f, 1.0f);
    float FogDensity = 0.0040f;
    FLinearColor FogColor(0.45f, 0.62f, 0.85f, 1.0f);

    switch (Settings.Weather)
    {
        case EWindSimWeatherCondition::Clear:
            SunWeatherMul = 1.08f;
            SkyIntensity = 1.30f;
            SkyColor = FLinearColor(0.92f, 0.97f, 1.0f, 1.0f);
            FogDensity = 0.0022f;
            FogColor = FLinearColor(0.42f, 0.64f, 0.92f, 1.0f);
            break;
        case EWindSimWeatherCondition::ScatteredCumulus:
            SunWeatherMul = 0.98f;
            SkyIntensity = 1.45f;
            SkyColor = FLinearColor(0.96f, 0.98f, 1.0f, 1.0f);
            FogDensity = 0.0038f;
            FogColor = FLinearColor(0.50f, 0.66f, 0.86f, 1.0f);
            break;
        case EWindSimWeatherCondition::PartlyCloudy:
            SunWeatherMul = 0.64f;
            SunColor = FMath::Lerp(SunColor, FLinearColor(0.90f, 0.93f, 0.98f, 1.0f), 0.35f);
            SkyIntensity = 1.65f;
            SkyColor = FLinearColor(0.86f, 0.90f, 0.96f, 1.0f);
            FogDensity = 0.0072f;
            FogColor = FLinearColor(0.56f, 0.64f, 0.74f, 1.0f);
            break;
        case EWindSimWeatherCondition::Overcast:
            SunWeatherMul = 0.32f;
            SunColor = FLinearColor(0.80f, 0.85f, 0.92f, 1.0f);
            SkyIntensity = 2.05f;
            SkyColor = FLinearColor(0.76f, 0.82f, 0.90f, 1.0f);
            FogDensity = 0.0135f;
            FogColor = FLinearColor(0.58f, 0.63f, 0.70f, 1.0f);
            break;
        case EWindSimWeatherCondition::MistralStrong:
            SunWeatherMul = 1.04f;
            SunColor = FMath::Lerp(SunColor, FLinearColor(0.96f, 0.98f, 1.0f, 1.0f), 0.25f);
            SkyIntensity = 1.25f;
            SkyColor = FLinearColor(0.88f, 0.95f, 1.0f, 1.0f);
            FogDensity = 0.0016f;
            FogColor = FLinearColor(0.38f, 0.60f, 0.92f, 1.0f);
            break;
    }

    for (TActorIterator<ADirectionalLight> It(World); It; ++It)
    {
        if (ADirectionalLight* SunActor = *It)
        {
            SunActor->SetActorRotation(FRotator(LightPitchDeg, LightYawDeg, 0.0f));
            if (UDirectionalLightComponent* LightComp = Cast<UDirectionalLightComponent>(SunActor->GetLightComponent()))
            {
                LightComp->SetAtmosphereSunLight(true);
                LightComp->SetIntensity(BaseSunIntensity * SunWeatherMul);
                LightComp->SetLightColor(SunColor);
                // Cloud shadows on the ground, 25 km around the pilot.
                LightComp->bCastCloudShadows = true;
                LightComp->CloudShadowExtent = 25.0f;
                LightComp->CloudShadowStrength = 0.8f;
                LightComp->CloudShadowOnSurfaceStrength = 0.8f;
                LightComp->MarkRenderStateDirty();
            }
            break;
        }
    }

    for (TActorIterator<ASkyLight> It(World); It; ++It)
    {
        if (ASkyLight* SkyActor = *It)
        {
            if (USkyLightComponent* SkyComp = SkyActor->GetLightComponent())
            {
                SkyComp->SetIntensity(SkyIntensity);
                SkyComp->SetLightColor(SkyColor);
            }
            break;
        }
    }

    for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
    {
        if (AExponentialHeightFog* FogActor = *It)
        {
            if (UExponentialHeightFogComponent* FogComp = FogActor->GetComponent())
            {
                FogComp->SetFogDensity(FogDensity);
                FogComp->SetFogInscatteringColor(FogColor);
            }
            break;
        }
    }
}

void AWindSimFlightPawn::UpdateSunForTimeOfDay(float TimeOfDayHours)
{
    FWindSimAerologySettings Temp = AerologySettings;
    Temp.TimeOfDayHours = TimeOfDayHours;
    UpdateEnvironmentForConditions(Temp);
}

void AWindSimFlightPawn::RefreshCumulus()
{
    // Without its own settings the session keeps the thermals of its scenario.
    const bool bThermals = SessionAdapter.GetTelemetry().SportMode == EWindSimSportMode::Paragliding &&
        (!bCustomAerologyActive || AerologySettings.bThermals);
    Cloudscape->Rebuild(SessionAdapter, AerologySettings.Weather, bThermals);
}

void AWindSimFlightPawn::UpdateWindsocks()
{
    if (SessionAdapter.GetTelemetry().SportMode != EWindSimSportMode::Paragliding || !SessionAdapter.IsValid())
    {
        return;
    }
    if (Windsocks.IsEmpty() && GetWorld() != nullptr)
    {
        // Beside each launch and landing field, clear of them.
        TArray<FVector2D> Places;
        for (const FWindSimPlace& P : FWindSimSiteOption::Active().Launches)
        {
            const double Heading = FMath::DegreesToRadians(FMath::RoundToDouble(P.HeadingDeg / 90.0) * 90.0);
            Places.Emplace(P.EastM - 15.0 * FMath::Cos(Heading), P.NorthM + 15.0 * FMath::Sin(Heading));
        }
        for (const FWindSimPlace& P : FWindSimSiteOption::Active().Landings) Places.Emplace(P.EastM + 30.0, P.NorthM);
        for (const FVector2D& Place : Places)
        {
            if (AWindSimWindsockActor* Sock = GetWorld()->SpawnActor<AWindSimWindsockActor>())
            {
                Sock->Place(SessionAdapter, Place.X, Place.Y);
                Sock->SetActorHiddenInGame(bSiteSceneHidden);
                Windsocks.Add(Sock);
            }
        }
    }
    for (AWindSimWindsockActor* Sock : Windsocks)
    {
        if (IsValid(Sock)) Sock->UpdateFromSession(SessionAdapter);
    }
}

void AWindSimFlightPawn::UpdatePlaceMarkers()
{
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    const bool bShow = IsAerologyVisible() && !bSiteSceneHidden && SessionAdapter.IsValid() &&
        T.SportMode == EWindSimSportMode::Paragliding;
    if (PlaceMarkers == nullptr && bShow && GetWorld() != nullptr)
    {
        PlaceMarkers = GetWorld()->SpawnActor<AWindSimPlaceMarkersActor>();
    }
    if (!IsValid(PlaceMarkers))
    {
        return;
    }
    PlaceMarkers->SetActorHiddenInGame(!bShow);
    if (bShow)
    {
        FVector Eye = GetActorLocation();
        FRotator Look = FRotator::ZeroRotator;
        if (const APlayerController* PC = Cast<APlayerController>(GetController())) PC->GetPlayerViewPoint(Eye, Look);
        PlaceMarkers->Build(SessionAdapter);
        PlaceMarkers->UpdateView(Eye, T.EastM, T.NorthM, Guide.IsActive() && !Guide.IsOver() ? Guide.GetLanding().Name : FString());
    }
}

bool AWindSimFlightPawn::ActionStartReplay(const FString& TracePath)
{
    SessionAdapter.ReleaseTrace();
    const FString Path = !TracePath.IsEmpty() ? TracePath
        : TraceFolder.IsEmpty() ? FString() : FWindSimTrace::FindLatest(TraceFolder, FWindSimSiteOption::Active().Id);
    const bool bAgain = SessionAdapter.IsReplaying();
    const int32 Route = SessionAdapter.GetSelectedRoute();
    if (Path.IsEmpty() || !SessionAdapter.StartReplay(Path))
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("No replay of %s: %s"), *Path, *SessionAdapter.GetLastError());
        return false;
    }
    if (!bAgain)
    {
        AerologyBeforeReplay = AerologySettings;
        RouteBeforeReplay = Route;
    }
    bReplayEndLogged = false;
    Guide.Stop();
    ActionSelectRoute(INDEX_NONE); // A replay is not a new result
    FWindSimSavedSettings Then;
    if (FWindSimSavedSettings::FromJson(SessionAdapter.GetReplayHeader().SettingsJson, Then))
    {
        AerologySettings = Then.Aerology;
        AerologySettings.ClampRanges();
        UpdateEnvironmentForConditions(AerologySettings);
    }
    RefreshCumulus();
    if (VarioComponent != nullptr)
    {
        VarioComponent->ResetFlightTrack();
        VarioComponent->RebuildTerrainCache(SessionAdapter);
    }
    if (GetWorld() != nullptr)
    {
        if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor()) Aero->RebuildFromSession(SessionAdapter);
        SetSiteSceneVisible(true);
    }
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
    LiftoffS = ContactS = -1.0;
    bHasLaunchedOnce = true;
    LeaveSitePage();
    bIntroPageOpen = bMenuOpen = bMenuHelpPage = bMenuAerologyPage = bMenuFeedbackPage = false;
    MenuSelectedIndex = 0;
    bVrMenuDirty = true;
    SyncDesktopCursorForMenu();
    UE_LOG(LogWindSimUE, Log, TEXT("Replay of %s (%.0f s, flown with %s)"), *FPaths::GetCleanFilename(Path),
           SessionAdapter.GetReplayLengthS(), *SessionAdapter.GetReplayHeader().Glider);
    return true;
}

bool AWindSimFlightPawn::StopReplay()
{
    if (!SessionAdapter.IsReplaying())
    {
        return false;
    }
    const FWindSimTraceHeader Header = SessionAdapter.GetReplayHeader();
    const bool bOk = Header.bGroundLaunch ? SessionAdapter.CreateGroundLaunchSession()
        : Header.bHighStart               ? SessionAdapter.CreateHighSession()
                                          : SessionAdapter.CreateAirborneSession();
    if (!bOk)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("No flight after the replay: %s"), *SessionAdapter.GetLastError());
        return false;
    }
    ApplyAerologySettings(AerologyBeforeReplay);
    ActionSelectRoute(RouteBeforeReplay);
    if (VarioComponent != nullptr) VarioComponent->ResetFlightTrack();
    LiftoffS = ContactS = -1.0;
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
    bVrMenuDirty = true;
    return true;
}

void AWindSimFlightPawn::UpdateGuide()
{
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    const bool bNewFlight = T.Tick < GuideTick;
    GuideTick = T.Tick;
    if (bNewFlight || (Guide.IsActive() && !Guide.IsOver() && !bGuideEnabled)) Guide.Stop();
    if (IsSimulationPausedForUi() || SessionAdapter.IsReplaying()) return;
    if (bGuideEnabled && !Guide.IsActive() && T.bGroundLaunchStart)
    {
        Guide.Start(FWindSimSiteOption::Active(), FWindSimSiteOption::ActiveLaunch(), SessionAdapter);
    }
    Guide.Update(T);
    if (Guide.GetStep() == EWindSimGuideStep::Done && bGuideEnabled)
    {
        bGuideEnabled = false; // Learnt. The start page turns it on again
        SaveSettings();
        UE_LOG(LogWindSimUE, Log, TEXT("Guided flight complete at %s"), *Guide.GetLanding().Name);
    }
}

void AWindSimFlightPawn::UpdateGuidePath()
{
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    const TArray<FWindSimRoute>& Routes = SessionAdapter.GetRoutes();
    const int32 Selected = SessionAdapter.GetSelectedRoute();
    const FWindSimRouteProgress Progress = SessionAdapter.GetRouteProgress();
    const FWindSimRoute* Route = Routes.IsValidIndex(Selected) && !Progress.bFinished ? &Routes[Selected] : nullptr;
    const bool bShow = (Guide.IsActive() || Route != nullptr) && !bSiteSceneHidden && T.bValid && T.SportMode == EWindSimSportMode::Paragliding &&
        T.FlightPhase != EWindSimFlightPhase::Landed && T.FlightPhase != EWindSimFlightPhase::Crashed && !SessionAdapter.IsReplaying();
    if (bShow && GetWorld() != nullptr)
    {
        if (GuidePathActor == nullptr) GuidePathActor = GetWorld()->SpawnActor<AWindSimGuidePathActor>();
        if (RouteActor == nullptr) RouteActor = GetWorld()->SpawnActor<AWindSimRouteActor>();
    }
    if (IsValid(GuidePathActor))
    {
        GuidePathActor->SetActorHiddenInGame(!bShow);
        if (bShow) GuidePathActor->ShowPath(Guide, Route, Progress.Next, SessionAdapter);
    }
    if (IsValid(RouteActor))
    {
        RouteActor->SetActorHiddenInGame(!bShow);
        if (!bShow) return;
        FVector Eye = GetActorLocation();
        FRotator Look = FRotator::ZeroRotator;
        if (const APlayerController* PC = Cast<APlayerController>(GetController())) PC->GetPlayerViewPoint(Eye, Look);
        RouteActor->ShowTargets(AWindSimRouteActor::FindTargets(Guide, Route, Progress.Next, SessionAdapter), SessionAdapter, Eye);
    }
}

FString AWindSimFlightPawn::GetGuidanceText(bool bVr) const
{
    if (IsSimulationPausedForUi()) return FString();
    if (!SessionAdapter.IsReplaying())
    {
        const TArray<FWindSimRoute>& Routes = SessionAdapter.GetRoutes();
        const int32 Selected = SessionAdapter.GetSelectedRoute();
        const bool bGuided = Guide.IsActive() && !Guide.IsOver();
        const FString Order = bGuided || !Routes.IsValidIndex(Selected) ? FString()
            : FWindSimGuide::GetRouteOrder(Routes[Selected], SessionAdapter.GetRouteProgress(), SessionAdapter.GetTelemetry());
        return Order.IsEmpty() ? Guide.GetText(bVr) : Order;
    }
    const FString Exact = SessionAdapter.GetReplayMismatches() == 0 ? FString()
        : FString(WsTr(TEXT(" (ecart avec le vol d'origine)"), TEXT(" (differs from the original flight)")));
    if (SessionAdapter.IsReplayFinished())
    {
        const int32 Checks = SessionAdapter.GetReplayChecks(), Differ = SessionAdapter.GetReplayMismatches();
        return WS_PRINTF(TEXT("FIN DU VOL REVU : %s  |  %s"), TEXT("END OF THE REPLAY: %s  |  %s"),
                               *(Differ == 0 && Checks > 0 ? WS_PRINTF(TEXT("IDENTIQUE a l'original (%d controles)"), TEXT("IDENTICAL to the original (%d checks)"), Checks)
                                                           : WS_PRINTF(TEXT("DIFFERENT de l'original (%d controles sur %d)"), TEXT("DIFFERENT from the original (%d checks of %d)"), Differ, Checks)),
                               bVr ? WsTr(TEXT("B : menu"), TEXT("B: menu")) : WsTr(TEXT("[Tab] Menu  [R] Redecoller"), TEXT("[Tab] Menu  [R] Take off again")));
    }
    return WS_PRINTF(TEXT("REVOIR LE VOL  %s / %s%s  |  %s"), TEXT("REPLAY  %s / %s%s  |  %s"), *FWindSimRouteResult::FormatTime(SessionAdapter.GetTelemetry().SimTimeS),
                           *FWindSimRouteResult::FormatTime(SessionAdapter.GetReplayLengthS()), *Exact,
                           bVr ? WsTr(TEXT("B : menu"), TEXT("B: menu")) : WsTr(TEXT("[Tab] Menu  [R] Redecoller"), TEXT("[Tab] Menu  [R] Take off again")));
}

FString AWindSimFlightPawn::SaveFeedback()
{
    if (FeedbackFolder.IsEmpty()) return FString();
    SessionAdapter.ReleaseTrace();
    FWindSimFeedback::FContext C;
    C.SiteId = FWindSimSiteOption::Active().Id;
    C.Glider = GetActiveGliderDisplayName();
    C.Day = bCustomAerologyActive ? AerologySettings.DescribeDay() : FString(TEXT("scenario"));
    C.Result = GetFlightEndText();
    C.bVr = bHmdWasActive;
    // The flight under way, else the last one of the site.
    C.TracePath = SessionAdapter.GetTelemetry().Tick > 0 && !SessionAdapter.IsReplaying() ? SessionAdapter.GetTracePath()
        : TraceFolder.IsEmpty() ? FString() : FWindSimTrace::FindLatest(TraceFolder, C.SiteId);
    FeedbackSavedIn = Feedback.SaveTo(FeedbackFolder, C);
    if (!FeedbackSavedIn.IsEmpty()) UE_LOG(LogWindSimUE, Log, TEXT("Feedback saved"));
    bVrMenuDirty = true;
    return FeedbackSavedIn;
}

void AWindSimFlightPawn::ApplyAerologySettings(const FWindSimAerologySettings& NewSettings)
{
    if (SessionAdapter.IsReplaying())
    {
        return; // The air of a replay is the one of the flight
    }
    if (bIntroPageOpen && !IsSelectedSiteLoaded())
    {
        // For a site that is not loaded yet: keep the choice, and leave the flight under way alone.
        AerologySettings = NewSettings;
        AerologySettings.AdaptToSite(GetSelectedSite());
        AerologySettings.ClampRanges();
        UpdateEnvironmentForConditions(AerologySettings);
        bVrMenuDirty = true;
        return;
    }
    if (SessionAdapter.GetRouteProgress().bStarted && !(bCustomAerologyActive && NewSettings == AerologySettings))
    {
        bRouteDayChanged = true;
    }
    AerologySettings = NewSettings;
    AerologySettings.AdaptToActiveSite();
    AerologySettings.ClampRanges();

    bCustomAerologyActive = true;
    UpdateEnvironmentForConditions(AerologySettings);

    if (SessionAdapter.GetTelemetry().SportMode == EWindSimSportMode::Paragliding &&
        SessionAdapter.ApplyCustomAerology(AerologySettings))
    {
        RefreshCumulus();
        if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor())
        {
            Aero->RebuildFromSession(SessionAdapter);
        }
        UE_LOG(LogWindSimUE, Log,
               TEXT("Applied flight conditions: %.1f km/h from %.0f deg, month=%d, hour=%.0fh, weather=%s, instab=%d, turb=%d, mode=%s, day=%d"),
               AerologySettings.BreezeSpeedMs * 3.6f, AerologySettings.BreezeFromDeg,
               AerologySettings.Month, AerologySettings.TimeOfDayHours,
               *FWindSimAerologySettings::GetWeatherLabel(AerologySettings.Weather),
               AerologySettings.InstabilityLevel, AerologySettings.TurbulenceMode,
               *FWindSimAerologySettings::GetThermalModeLabel(AerologySettings.ThermalMode), AerologySettings.DaySeed);
    }
    bVrMenuDirty = true;
}

void AWindSimFlightPawn::ActionRestartSession()
{
    if (StopReplay()) return;
    ThrowReserveS = 0.0f;
    CurrentInput = FWindSimControlInput();
    if (SessionAdapter.ResetSession())
    {
        if (bCustomAerologyActive) ApplyAerologySettings(AerologySettings);
        else RefreshCumulus();
        if (VarioComponent != nullptr)
        {
            VarioComponent->ResetFlightTrack();
        }
        const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
        SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
        UE_LOG(LogWindSimUE, Log, TEXT("Session restarted (hash=0x%016llX)"), T.StateHash);
    }
}

void AWindSimFlightPawn::ActionToggleStartMode()
{
    if (StopReplay()) return;
    const FWindSimTelemetry& Prev = SessionAdapter.GetTelemetry();
    const EWindSimWindMode ActiveWind = Prev.WindMode;
    const bool bWasGround = Prev.bGroundLaunchStart;

    bool bOk = false;
    if (bWasGround)
    {
        bOk = SessionAdapter.CreateAirborneSession(ActiveWind);
    }
    else if (!Prev.bHighStart)
    {
        bOk = SessionAdapter.CreateHighSession();
    }
    else
    {
        bOk = SessionAdapter.CreateGroundLaunchSession(ActiveWind);
    }

    if (bOk)
    {
        if (bCustomAerologyActive) ApplyAerologySettings(AerologySettings);
        else RefreshCumulus();
        if (VarioComponent != nullptr)
        {
            VarioComponent->ResetFlightTrack();
            VarioComponent->RebuildTerrainCache(SessionAdapter);
        }
        if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor())
        {
            Aero->RebuildFromSession(SessionAdapter);
        }
        bVrMenuDirty = true;
        UpdateModeVisuals();
        const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
        SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
        UE_LOG(LogWindSimUE, Log, TEXT("Switched start mode -> %s (hash=0x%016llX)"),
               T.bGroundLaunchStart ? TEXT("Ground Launch")
                   : T.bHighStart ? TEXT("Airborne High (P3)") : TEXT("Airborne Ridge (P1)"),
               T.StateHash);
    }
}

void AWindSimFlightPawn::ActionTogglePathOverlay()
{
    if (AWindSimPathOverlayActor* Overlay = FindOrSpawnPathOverlay())
    {
        // One button for all flight aids: the aerology follows the path.
        const bool bShow = !Overlay->IsOverlayVisible();
        Overlay->SetOverlayVisible(bShow);
        SetAerologyShown(bShow);
        UE_LOG(LogWindSimUE, Log, TEXT("Flight path and aerology -> %s (replay hash unchanged: 0x%016llX)"),
               bShow ? TEXT("ON") : TEXT("OFF"),
               SessionAdapter.GetStateHash());
    }
}

void AWindSimFlightPawn::ActionToggleSportMode()
{
    if (StopReplay()) return;
    const bool bCurrentlyDrift = (SessionAdapter.GetTelemetry().SportMode == EWindSimSportMode::DriftPoint);
    if (bCurrentlyDrift)
    {
        SessionAdapter.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja);
    }
    else
    {
        if (!SessionAdapter.CreateDriftPointSession())
        {
            UE_LOG(LogWindSimUE, Warning, TEXT("test.drift_point not available in this build (%s)"),
                   *SessionAdapter.GetLastError());
            return;
        }
    }
    Cloudscape->Clear();
    if (bCurrentlyDrift && bCustomAerologyActive) ApplyAerologySettings(AerologySettings);
    else if (bCurrentlyDrift) RefreshCumulus();
    UpdateModeVisuals();
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    if (T.bValid)
    {
        SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
    }
}

void AWindSimFlightPawn::ActionToggleMuteAudio()
{
    if (AudioComponent != nullptr)
    {
        AudioComponent->ToggleMute();
    }
}

void AWindSimFlightPawn::ActionRecenterLook()
{
    LookYawDeg = 0.0f;
    LookPitchDeg = -8.0f;
    ExternalOrbitYawDeg = 0.0f;
    ExternalOrbitPitchDeg = ChaseDefaultPitchDeg;
    bVrMenuPlacementPending = true;
    ApplyTrackingOriginForSeatedMode();
    UE_LOG(LogWindSimUE, Log, TEXT("Recenter requested; VR calibration waits for a valid headset pose"));
}

void AWindSimFlightPawn::ActionToggleVrFlightDeck()
{
    bVrFlightDeckEnabled = !bVrFlightDeckEnabled;
}

void AWindSimFlightPawn::ActionCycleQualityProfile()
{
    ActionSetQualityProfile(FWindSimVrControls::NextQualityProfile(QualityProfile));
}

void AWindSimFlightPawn::ActionSetQualityProfile(EWindSimQualityProfile NewProfile)
{
    QualityProfile = NewProfile;
    FWindSimVrControls::ApplyQualityProfile(QualityProfile, ComfortSettings, true);
}

void AWindSimFlightPawn::ActionToggleDynamicVignette()
{
    ComfortSettings.TunnelMode = FWindSimVrControls::NextComfortTunnelMode(ComfortSettings.TunnelMode);
    ComfortSettings.bDynamicVignetteEnabled = (ComfortSettings.TunnelMode != EWindSimComfortTunnelMode::Off);
    bVrMenuDirty = true;
    UE_LOG(LogWindSimUE, Log, TEXT("VR comfort tunnel -> %s"),
           *FWindSimVrControls::GetComfortTunnelLabel(ComfortSettings.TunnelMode));
}

void AWindSimFlightPawn::ActionToggleStabilizedHorizon()
{
    ComfortSettings.bStabilizedHorizonEnabled = !ComfortSettings.bStabilizedHorizonEnabled;
    UE_LOG(LogWindSimUE, Log, TEXT("Stabilized horizon -> %s"),
           ComfortSettings.bStabilizedHorizonEnabled ? TEXT("ON") : TEXT("OFF"));
}

void AWindSimFlightPawn::ActionToggleSeatedMode()
{
    ComfortSettings.bSeatedModeEnabled = !ComfortSettings.bSeatedModeEnabled;
    ApplyTrackingOriginForSeatedMode();
    UE_LOG(LogWindSimUE, Log, TEXT("Seated VR mode -> %s"),
           ComfortSettings.bSeatedModeEnabled ? TEXT("SEATED") : TEXT("STANDING"));
}

void AWindSimFlightPawn::ActionToggleHeadsetLean()
{
    ComfortSettings.bHeadsetLeanEnabled = !ComfortSettings.bHeadsetLeanEnabled;
    UE_LOG(LogWindSimUE, Log, TEXT("Calibrated headset lean weight-shift -> %s"),
           ComfortSettings.bHeadsetLeanEnabled ? TEXT("ON") : TEXT("OFF"));
}

void AWindSimFlightPawn::ActionCycleGlider()
{
    if (StopReplay()) return;
    const TArray<FWindSimGliderVisualSpec>& Gliders = EquipmentLibrary.GetGliders();
    if (Gliders.Num() == 0)
    {
        return;
    }

    ActiveGliderIndex = (ActiveGliderIndex + 1) % Gliders.Num();
    const FWindSimGliderVisualSpec& Selected = Gliders[ActiveGliderIndex];
    SessionAdapter.SetEquipmentOverride(Selected.Id, Selected.EquipmentFilePath);
    if (CanopyComponent != nullptr)
    {
        CanopyComponent->ApplyGliderSpec(Selected);
    }

    const FWindSimTelemetry Prev = SessionAdapter.GetTelemetry();
    if (Prev.SportMode == EWindSimSportMode::Paragliding)
    {
        const bool bOk = Prev.bGroundLaunchStart
            ? SessionAdapter.CreateGroundLaunchSession(Prev.WindMode)
            : Prev.bHighStart ? SessionAdapter.CreateHighSession()
                              : SessionAdapter.CreateAirborneSession(Prev.WindMode);
        if (bOk)
        {
            if (bCustomAerologyActive) ApplyAerologySettings(AerologySettings);
            else RefreshCumulus();
            if (VarioComponent != nullptr)
            {
                VarioComponent->ResetFlightTrack();
            }
            const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
            SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
        }
    }

    UE_LOG(LogWindSimUE, Log, TEXT("Switched glider from library -> %s (%s)"),
           *Selected.DisplayName, *Selected.Id);
}

void AWindSimFlightPawn::ActionCycleHarness()
{
    const TArray<FWindSimHarnessSpec>& Harnesses = EquipmentLibrary.GetHarnesses();
    if (Harnesses.Num() == 0)
    {
        return;
    }

    ActiveHarnessIndex = (ActiveHarnessIndex + 1) % Harnesses.Num();
    const FWindSimHarnessSpec& Selected = Harnesses[ActiveHarnessIndex];
    if (HarnessComponent != nullptr)
    {
        HarnessComponent->ApplyHarnessSpec(Selected);
    }
    UE_LOG(LogWindSimUE, Log, TEXT("Switched harness from library -> %s (%s)"),
           *Selected.DisplayName, *Selected.Id);
}

void AWindSimFlightPawn::ActionToggleCameraView()
{
    bCrashDroneCamera = false;
    bExternalCamera = !bExternalCamera;
    ChaseHeading.Reset(); // start right behind the glider
    ExternalOrbitYawDeg = 0.0f;
    ExternalOrbitPitchDeg = ChaseDefaultPitchDeg;
    bVrMenuDirty = true;
    bVrMenuPlacementPending = true; // an open VR menu moves with the view
    UE_LOG(LogWindSimUE, Log, TEXT("Camera view -> %s (replay hash unchanged: 0x%016llX)"),
           bExternalCamera ? TEXT("Chase") : TEXT("First-Person Pilot"),
           SessionAdapter.GetStateHash());
}

void AWindSimFlightPawn::ActionSetPilotGender(EWindSimPilotGender NewGender)
{
    ActivePilotGender = NewGender;
    if (HarnessComponent != nullptr)
    {
        HarnessComponent->SetPilotGender(ActivePilotGender);
    }
    bVrMenuDirty = true;
    UE_LOG(LogWindSimUE, Log, TEXT("Pilot avatar -> %s (replay hash unchanged: 0x%016llX)"),
           *GetPilotGenderLabel(), SessionAdapter.GetStateHash());
}

void AWindSimFlightPawn::ActionTogglePilotGender()
{
    ActionSetPilotGender(
        ActivePilotGender == EWindSimPilotGender::Male
            ? EWindSimPilotGender::Female
            : EWindSimPilotGender::Male);
}

void AWindSimFlightPawn::SyncDesktopCursorForMenu()
{
    // Subtle crisp grab confirmation haptic pulse when pilot squeezes Grip to seize a brake toggle
    if (LeftGrabPulseS > 0.0f)
    {
        LastBrakeHaptics.LeftFrequency = FMath::Max(LastBrakeHaptics.LeftFrequency, 0.85f);
        LastBrakeHaptics.LeftAmplitude = FMath::Max(LastBrakeHaptics.LeftAmplitude, 0.35f);
    }
    if (RightGrabPulseS > 0.0f)
    {
        LastBrakeHaptics.RightFrequency = FMath::Max(LastBrakeHaptics.RightFrequency, 0.85f);
        LastBrakeHaptics.RightAmplitude = FMath::Max(LastBrakeHaptics.RightAmplitude, 0.35f);
    }

    if (APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        if (!UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
        {
            PC->SetShowMouseCursor(bMenuOpen || bIntroPageOpen);
        }
    }
}

void AWindSimFlightPawn::ActionOpenIntroPage()
{
    StopReplay();
    LeaveSitePage();
    bIntroPageOpen = true;
    bWholeMap = true;
    bMenuOpen = true;
    bMenuHelpPage = false;
    bMenuAerologyPage = false;
    bMenuFeedbackPage = false;
    MenuSelectedIndex = RowIntroContinue;
    CurrentInput = FWindSimControlInput();
    SelectedSiteIndex = ActiveSiteIndex;
    if (SessionAdapter.GetTelemetry().bValid)
    {
        bIntroGroundStart = SessionAdapter.GetTelemetry().bGroundLaunchStart;
        bIntroHighStart = SessionAdapter.GetTelemetry().bHighStart;
    }
    SetSiteSceneVisible(false);
    bVrMenuDirty = true;
    bVrMenuPlacementPending = true;
    SyncDesktopCursorForMenu();
    UE_LOG(LogWindSimUE, Log, TEXT("Opened the main menu"));
}

void AWindSimFlightPawn::ActionContinueToSite()
{
    if (bOpeningSite) return;
    SaveSettings();
    if (IsSelectedSiteLoaded()) ActionOpenSitePage();
    else OpenSelectedSite(false);
}

void AWindSimFlightPawn::ActionOpenSitePage()
{
    if (!bIntroPageOpen) ActionOpenIntroPage();
    if (bOpeningSite || !IsSelectedSiteLoaded()) return;
    bSitePage = true;
    bMenuHelpPage = bMenuAerologyPage = bMenuFeedbackPage = false;
    MenuSelectedIndex = RowIntroTakeOff;
    // The press that opened the page must not take off as well.
    bPrevMenuTriggerDown = bMenuStickWaitForCenter = true;
    ShowChosenLaunch();
    SetSiteSceneVisible(true);
    if (GetWorld() != nullptr && GetWorld()->IsGameWorld() && !bExternalCamera &&
        !UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
    {
        bSiteCamera = true; // The pilot and the wing that were chosen, on the launch
        ActionToggleCameraView();
    }
    bVrMenuDirty = bVrMenuPlacementPending = true;
    UE_LOG(LogWindSimUE, Log, TEXT("Opened the page of the site %s, launch %s"), *GetSelectedSite().Id, *GetSelectedLaunch().Name);
}

void AWindSimFlightPawn::LeaveSitePage()
{
    if (bSiteCamera && bExternalCamera) ActionToggleCameraView();
    bSiteCamera = bSitePage = false;
    bVrMenuPlacementPending = true;
}

void AWindSimFlightPawn::ShowChosenLaunch()
{
    // A paused flight stays where it is until the next take-off.
    if (bHasLaunchedOnce || !SessionAdapter.CreateGroundLaunchSession()) return;
    ApplyAerologySettings(AerologySettings);
    if (VarioComponent != nullptr) VarioComponent->ResetFlightTrack();
    SetActorLocationAndRotation(SessionAdapter.GetTelemetry().PositionUeCm, SessionAdapter.GetTelemetry().AttitudeUe);
    ChaseHeading.Reset();
}

void AWindSimFlightPawn::ActionOpenControlsPage()
{
    bMenuOpen = bMenuHelpPage = true;
    ControlsTab = bHmdWasActive ? EWindSimControlsTab::Quest : ControlsTab;
    bVrMenuDirty = true;
    SyncDesktopCursorForMenu();
}

void AWindSimFlightPawn::CloseIntroPages()
{
    if (bOpeningSite) return;
    ActionSelectSite(ActiveSiteIndex); // Back to the flight that is under way
    LeaveSitePage();
    bIntroPageOpen = bMenuOpen = bMenuHelpPage = bMenuAerologyPage = bMenuFeedbackPage = false;
    CurrentInput = FWindSimControlInput();
    SetSiteSceneVisible(true);
    bVrMenuDirty = true;
    SyncDesktopCursorForMenu();
}

void AWindSimFlightPawn::ActionApplyIntroPreset(int32 PresetIndex)
{
    ActiveIntroPresetIndex = ((PresetIndex % IntroPresetCount) + IntroPresetCount) % IntroPresetCount;
    // On the start page the choice may be a site that is not loaded yet.
    const FWindSimSiteOption& Site = GetSelectedSite();
    FWindSimAerologySettings Preset = FWindSimAerologySettings::ForSite(Site, GetSelectedLaunch()); // Thermal afternoon (default)
    // Three presets are also scenario files, so the command line flies the same day (P3-C1).
    static const TCHAR* Scenarios[IntroPresetCount] = {nullptr, TEXT("calm-morning"), nullptr, TEXT("strong-ridge"), TEXT("spring-thermal")};
    if (const TCHAR* Name = Scenarios[ActiveIntroPresetIndex])
    {
        const FString Path = FWindSimSessionAdapter::GetPresetScenarioPath(Name, &Site);
        if (!FWindSimSessionAdapter::LoadScenarioConditions(Path, Preset))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("No conditions in %s: the weather stays as it is"), *Path);
            return;
        }
    }
    else if (ActiveIntroPresetIndex == 2) // SSW soaring
    {
        Preset.BreezeSpeedMs = 20.0f / 3.6f;
        Preset.BreezeFromDeg = 202.5f; // Elsewhere the wind of the launch, below
        Preset.InstabilityLevel = 3;
        Preset.TimeOfDayHours = 15.0f;
        Preset.TurbulenceMode = 2;
    }
    if (Site.bFar)
    {
        Preset.BreezeFromDeg = GetSelectedLaunch().WindFromDeg;
    }
    Preset.bRealisticSlopeLift = AerologySettings.bRealisticSlopeLift; // A choice of the pilot, not of the day
    ApplyAerologySettings(Preset);
    bVrMenuDirty = true;
}

void AWindSimFlightPawn::ActionResetIntroDefaults()
{
    if (IsSelectedSiteLoaded()) FWindSimSiteOption::SetActiveLaunch(0);
    OtherSiteLaunch = 0;
    bStartDirect = false;
    bRotorAlertEnabled = true;
    bGuideEnabled = false;
    ActiveIntroGliderIndex = 0;
    ActiveIntroPresetIndex = 0;
    if (IntroSelectableGliderIndices.IsValidIndex(0))
    {
        ActiveGliderIndex = IntroSelectableGliderIndices[0];
        if (EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex))
        {
            const FWindSimGliderVisualSpec& Wing = EquipmentLibrary.GetGliders()[ActiveGliderIndex];
            SessionAdapter.SetEquipmentOverride(Wing.Id, Wing.EquipmentFilePath);
            if (CanopyComponent != nullptr)
            {
                CanopyComponent->ApplyGliderSpec(Wing);
            }
        }
    }
    if (EquipmentLibrary.GetHarnesses().IsValidIndex(EquipmentLibrary.GetDefaultHarnessIndex()))
    {
        ActiveHarnessIndex = EquipmentLibrary.GetDefaultHarnessIndex();
        if (HarnessComponent != nullptr)
        {
            HarnessComponent->ApplyHarnessSpec(EquipmentLibrary.GetHarnesses()[ActiveHarnessIndex]);
        }
    }
    bIntroGroundStart = true;
    bIntroHighStart = false;
    ActionSetPilotGender(EWindSimPilotGender::Male);
    ApplyAerologySettings(FWindSimAerologySettings::ForSite(GetSelectedSite(), GetSelectedLaunch()));
    if (IsSelectedSiteLoaded()) ActionSelectRoute(INDEX_NONE);
    ComfortSettings.bHeadsetLeanEnabled = true;
    if (bSitePage) ShowChosenLaunch();
    SaveSettings();
    bVrMenuDirty = true;
    UE_LOG(LogWindSimUE, Log, TEXT("Reset Start Page settings to defaults"));
}

void AWindSimFlightPawn::ActionLaunchFromIntro()
{
    SaveSettings();
    if (!IsSelectedSiteLoaded())
    {
        OpenSelectedSite(true);
        return;
    }
    // Apply selected wing
    if (IntroSelectableGliderIndices.IsValidIndex(ActiveIntroGliderIndex))
    {
        ActiveGliderIndex = IntroSelectableGliderIndices[ActiveIntroGliderIndex];
    }
    if (EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex))
    {
        const FWindSimGliderVisualSpec& Glider = EquipmentLibrary.GetGliders()[ActiveGliderIndex];
        SessionAdapter.SetEquipmentOverride(Glider.Id, Glider.EquipmentFilePath);
        if (CanopyComponent != nullptr)
        {
            CanopyComponent->ApplyGliderSpec(Glider);
        }
    }

    // Apply selected harness & pilot avatar (Male/Female)
    if (HarnessComponent != nullptr)
    {
        if (EquipmentLibrary.GetHarnesses().IsValidIndex(ActiveHarnessIndex))
        {
            HarnessComponent->ApplyHarnessSpec(EquipmentLibrary.GetHarnesses()[ActiveHarnessIndex]);
        }
        HarnessComponent->SetPilotGender(ActivePilotGender);
    }

    // Start cleanly at the selected takeoff mode (on the ground by default, or in the air)
    bool bSessionOk = false;
    if (bIntroGroundStart)
    {
        bSessionOk = SessionAdapter.CreateGroundLaunchSession(EWindSimWindMode::Soaring);
    }
    else if (bIntroHighStart)
    {
        bSessionOk = SessionAdapter.CreateHighSession();
    }
    else
    {
        bSessionOk = SessionAdapter.CreateAirborneSession(EWindSimWindMode::RidgeWindNinja);
    }

    if (bSessionOk)
    {
        ApplyAerologySettings(AerologySettings);
        if (VarioComponent != nullptr)
        {
            VarioComponent->ResetFlightTrack();
            VarioComponent->RebuildTerrainCache(SessionAdapter);
        }
        if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor())
        {
            Aero->RebuildFromSession(SessionAdapter);
        }
        const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
        if (T.bValid)
        {
            SetActorLocationAndRotation(T.PositionUeCm, T.AttitudeUe);
        }
    }

    CurrentInput = FWindSimControlInput();
    bHasLaunchedOnce = true;
    LeaveSitePage();
    bIntroPageOpen = false;
    bMenuOpen = false;
    bMenuHelpPage = false;
    bMenuAerologyPage = false;
    bMenuFeedbackPage = false;
    MenuSelectedIndex = 0;
    SetSiteSceneVisible(true);
    bVrMenuDirty = true;
    SyncDesktopCursorForMenu();

    UE_LOG(LogWindSimUE, Log,
           TEXT("Launched to takeoff from Start Page: site=%s, wing=%s, harness=%s, pilot=%s, start=%s, %.0f km/h %02.0fh %s (%s)"),
           *GetActiveSiteDisplayName(), *GetIntroGliderDisplayName(), *GetActiveHarnessDisplayName(), *GetPilotGenderLabel(),
           bIntroGroundStart ? TEXT("Ground") : TEXT("Airborne"),
           AerologySettings.BreezeSpeedMs * 3.6f, AerologySettings.TimeOfDayHours,
           *FWindSimAerologySettings::GetMonthLabel(AerologySettings.Month),
           *FWindSimAerologySettings::GetWeatherLabel(AerologySettings.Weather));
}

FString AWindSimFlightPawn::GetActiveSiteDisplayName() const
{
    if (AvailableSites.IsValidIndex(ActiveSiteIndex))
    {
        return AvailableSites[ActiveSiteIndex].DisplayName;
    }
    return FWindSimSiteOption::MakeRomaniereDefault().DisplayName;
}

FString AWindSimFlightPawn::GetActiveGliderDisplayName() const
{
    if (EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex))
    {
        return EquipmentLibrary.GetGliders()[ActiveGliderIndex].DisplayName;
    }
    return CanopyComponent != nullptr ? CanopyComponent->GetActiveGliderSpec().DisplayName : TEXT("Voile EN-B 24");
}

FString AWindSimFlightPawn::GetIntroGliderDisplayName() const
{
    if (IntroSelectableGliderIndices.IsValidIndex(ActiveIntroGliderIndex))
    {
        const int32 LibIdx = IntroSelectableGliderIndices[ActiveIntroGliderIndex];
        if (EquipmentLibrary.GetGliders().IsValidIndex(LibIdx))
        {
            return EquipmentLibrary.GetGliders()[LibIdx].DisplayName;
        }
    }
    return TEXT("Voile EN-B 24");
}

FString AWindSimFlightPawn::GetPilotGenderLabel() const
{
    return (ActivePilotGender == EWindSimPilotGender::Female) ? WsTr(TEXT("Femme"), TEXT("Woman")) : WsTr(TEXT("Homme"), TEXT("Man"));
}

FString AWindSimFlightPawn::GetActiveHarnessDisplayName() const
{
    if (EquipmentLibrary.GetHarnesses().IsValidIndex(ActiveHarnessIndex))
    {
        return EquipmentLibrary.GetHarnesses()[ActiveHarnessIndex].DisplayName;
    }
    return HarnessComponent != nullptr ? HarnessComponent->GetActiveHarnessSpec().DisplayName : TEXT("Light Pod XC");
}

bool AWindSimFlightPawn::IsPathOverlayVisible() const
{
    return (PathOverlayActor != nullptr && IsValid(PathOverlayActor)) && PathOverlayActor->IsOverlayVisible();
}

bool AWindSimFlightPawn::IsAudioMuted() const
{
    return (AudioComponent != nullptr) && AudioComponent->IsMuted();
}

bool AWindSimFlightPawn::IsAerologyVisible() const
{
    return (AerologyActor != nullptr && IsValid(AerologyActor)) && AerologyActor->IsAerologyVisible();
}

void AWindSimFlightPawn::ActionToggleAerology()
{
    SetAerologyShown(!IsAerologyVisible());
}

void AWindSimFlightPawn::SetAerologyShown(bool bShow)
{
    if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor())
    {
        if (bShow && !Aero->IsAerologyVisible())
        {
            Aero->RebuildFromSession(SessionAdapter);
        }
        Aero->SetAerologyVisible(bShow);
        bVrMenuDirty = true;
        UE_LOG(LogWindSimUE, Log, TEXT("Aerology visualization -> %s (replay hash unchanged: 0x%016llX)"),
               Aero->IsAerologyVisible() ? TEXT("ON") : TEXT("OFF"),
               SessionAdapter.GetStateHash());
    }
}

void AWindSimFlightPawn::ActionCycleVrBrakeMode()
{
    ComfortSettings.VrBrakeMode = FWindSimVrControls::NextVrBrakeMode(ComfortSettings.VrBrakeMode);
    bLeftToggleGrabbed = false;
    bRightToggleGrabbed = false;
    bVrMenuDirty = true;
    UE_LOG(LogWindSimUE, Log, TEXT("VR brake control mode -> %s"),
           *FWindSimVrControls::GetVrBrakeModeLabel(ComfortSettings.VrBrakeMode));
}

void AWindSimFlightPawn::ActionSetVarioZoom(EWindSimVarioZoomMode NewMode)
{
    VarioZoomMode = NewMode;
    if (VarioComponent != nullptr)
    {
        switch (VarioZoomMode)
        {
            case EWindSimVarioZoomMode::Zoomed2p5x:
                VarioComponent->SetMapZoomLevel(1);
                break;
            case EWindSimVarioZoomMode::Zoomed5x:
                VarioComponent->SetMapZoomLevel(2);
                break;
            case EWindSimVarioZoomMode::ZoomedArea:
                VarioComponent->SetMapZoomLevel(3);
                break;
            case EWindSimVarioZoomMode::Zoomed1x:
            case EWindSimVarioZoomMode::CockpitOnly:
            default:
                VarioComponent->SetMapZoomLevel(0);
                break;
        }
    }
    bVrMenuDirty = true;
    UE_LOG(LogWindSimUE, Log, TEXT("Vario tablet zoom -> %s (replay hash unchanged: 0x%016llX)"),
           *GetVarioZoomLabel(), SessionAdapter.GetStateHash());
}

void AWindSimFlightPawn::ActionCycleVarioZoom()
{
    const int32 NextInt = (static_cast<int32>(VarioZoomMode) + 1) % (FWindSimSiteOption::Active().bFar ? 5 : 4);
    ActionSetVarioZoom(static_cast<EWindSimVarioZoomMode>(NextInt));
}

FString AWindSimFlightPawn::GetVarioZoomLabel() const
{
    switch (VarioZoomMode)
    {
        case EWindSimVarioZoomMode::Zoomed1x:   return WsTr(TEXT("Loupe Vario (GPS 1x)"), TEXT("Vario zoom (GPS 1x)"));
        case EWindSimVarioZoomMode::Zoomed2p5x: return WsTr(TEXT("Loupe Vario (GPS 2.5x)"), TEXT("Vario zoom (GPS 2.5x)"));
        case EWindSimVarioZoomMode::Zoomed5x:   return WsTr(TEXT("Loupe Vario (GPS 5x)"), TEXT("Vario zoom (GPS 5x)"));
        case EWindSimVarioZoomMode::ZoomedArea: return WsTr(TEXT("Loupe Vario (carte 12 km)"), TEXT("Vario zoom (12 km map)"));
        case EWindSimVarioZoomMode::CockpitOnly:
        default:                                return WsTr(TEXT("Tablette cockpit (1x)"), TEXT("Cockpit tablet (1x)"));
    }
}

void AWindSimFlightPawn::ActionToggleMenu()
{
    if (bIntroPageOpen)
    {
        if (bMenuHelpPage || bMenuAerologyPage) ActionCloseMenu();
        else if (bHasLaunchedOnce) CloseIntroPages();
        else if (bSitePage) ActionLaunchFromIntro();
        else ActionContinueToSite();
        return;
    }

    bMenuOpen = !bMenuOpen;
    bMenuHelpPage = false;
    bMenuAerologyPage = false;
    bMenuFeedbackPage = false;
    // After a landing the pilot most likely wants to take off again.
    MenuSelectedIndex = SessionAdapter.GetTelemetry().FlightPhase == EWindSimFlightPhase::Landed || HasCrashed()
        ? RowFlightTakeOff : RowFlightResume;
    MenuConfirmIndex = INDEX_NONE;
    CurrentInput = FWindSimControlInput();
    VrMenuStickCooldownS = 0.0f;
    bVrMenuDirty = true;
    if (bMenuOpen)
    {
        bVrMenuPlacementPending = true;
        // The pilot may still hold a brake trigger or the weight shift stick: neither may act on the menu.
        bPrevMenuTriggerDown = true;
        bMenuStickWaitForCenter = true;
    }
    SyncDesktopCursorForMenu();
}

void AWindSimFlightPawn::ActionCloseMenu()
{
    // One step back at a time.
    if (bMenuHelpPage)
    {
        bMenuHelpPage = false;
        bVrMenuDirty = true;
        return;
    }
    if (bMenuAerologyPage || bMenuFeedbackPage)
    {
        MenuSelectedIndex = bIntroPageOpen ? RowIntroAerology : bMenuAerologyPage ? RowFlightAerology : RowFlightFeedback;
        bMenuAerologyPage = false;
        bMenuFeedbackPage = false;
        bVrMenuDirty = true;
        return;
    }
    if (bIntroPageOpen)
    {
        if (bSitePage)
        {
            LeaveSitePage();
            SetSiteSceneVisible(false);
            bWholeMap = false;
            MenuSelectedIndex = RowIntroContinue;
        }
        else if (!bWholeMap) ShowWholeMap();
        else if (bHasLaunchedOnce) CloseIntroPages();
        bVrMenuDirty = true;
        return;
    }
    if (bMenuOpen)
    {
        ActionToggleMenu();
    }
}

void AWindSimFlightPawn::ActionMenuNavigate(int32 Delta)
{
    if (bMenuHelpPage)
    {
        return;
    }
    if (bIntroPageOpen && !bMenuAerologyPage)
    {
        const TArray<int32> Rows = GetIntroRows();
        const int32 Now = Rows.Find(MenuSelectedIndex);
        SetMenuSelectedIndex(Rows[Now == INDEX_NONE ? 0 : (Now + Delta + Rows.Num()) % Rows.Num()]);
        return;
    }
    const int32 Count = GetCurrentMenuItemCount();
    SetMenuSelectedIndex((MenuSelectedIndex + Delta + Count) % Count);
}

bool AWindSimFlightPawn::DoesFlightMenuRowNeedConfirm(int32 Index) const
{
    if (Index == RowFlightQuit)
    {
        return true;
    }
    // These rows create or reset the session, which ends the current flight.
    if (Index != RowFlightTakeOff && Index != RowFlightReplay)
    {
        return false;
    }
    if (SessionAdapter.IsReplaying())
    {
        return false; // Nothing is lost
    }
    const EWindSimFlightPhase Phase = SessionAdapter.GetTelemetry().FlightPhase;
    return Phase != EWindSimFlightPhase::PreLaunch && Phase != EWindSimFlightPhase::Landed &&
        Phase != EWindSimFlightPhase::Crashed;
}

void AWindSimFlightPawn::ActionMenuAdjust(int32 Delta)
{
    if (!bMenuOpen || Delta == 0)
    {
        return;
    }
    if (bMenuHelpPage)
    {
        constexpr int32 Tabs = static_cast<int32>(EWindSimControlsTab::Count);
        ControlsTab = static_cast<EWindSimControlsTab>((static_cast<int32>(ControlsTab) + Delta + Tabs) % Tabs);
        bVrMenuDirty = true;
        return;
    }
    if (bIntroPageOpen && !bMenuAerologyPage)
    {
        AdjustIntroRow(Delta);
        return;
    }

    if (bMenuFeedbackPage)
    {
        const int32 Row = MenuSelectedIndex;
        if (Row < FWindSimFeedback::QuestionCount) Feedback.Ratings[Row] = (Feedback.Ratings[Row] + Delta + 6) % 6;
        else if (Row == RowFeedbackProblem) Feedback.Problem = (Feedback.Problem + Delta + FWindSimFeedback::ProblemCount) % FWindSimFeedback::ProblemCount;
        else if (Row == RowFeedbackTrace) Feedback.bAttachTrace = !Feedback.bAttachTrace;
        if (Row <= RowFeedbackTrace) FeedbackSavedIn.Reset();
        bVrMenuDirty = true;
        return;
    }

    if (!bMenuAerologyPage)
    {
        // Left/Right changes settings only. Leaving the page or ending the flight takes a button press.
        const bool bSetting = MenuSelectedIndex >= RowFlightVarioZoom && MenuSelectedIndex <= RowFlightAudio;
        if (bSetting && !DoesFlightMenuRowNeedConfirm(MenuSelectedIndex))
        {
            ActionMenuActivate();
        }
        return;
    }

    FWindSimAerologySettings Next = AerologySettings;
    switch (MenuSelectedIndex)
    {
        case RowAeroWeather: // Meteo (0..4)
        {
            const int32 WeatherInt = (static_cast<int32>(Next.Weather) + Delta + 5) % 5;
            Next.Weather = static_cast<EWindSimWeatherCondition>(WeatherInt);
            ApplyAerologySettings(Next);
            break;
        }
        case RowAeroMonth: // Mois (1..12)
            Next.Month = ((Next.Month - 1 + Delta + 12) % 12) + 1;
            ApplyAerologySettings(Next);
            break;
        case RowAeroHour: // Heure de la journee (07h..20h)
            Next.TimeOfDayHours = FMath::Clamp(FMath::RoundToFloat(Next.TimeOfDayHours) + Delta, 7.0f, 20.0f);
            ApplyAerologySettings(Next);
            break;
        case RowAeroWindSpeed: // Force de la brise (0..45 km/h by 5 km/h steps)
        {
            const float CurKmh = FMath::RoundToFloat(Next.BreezeSpeedMs * 3.6f / 5.0f) * 5.0f;
            const float NewKmh = FMath::Clamp(CurKmh + Delta * 5.0f, 0.0f, 45.0f);
            Next.BreezeSpeedMs = NewKmh / 3.6f;
            ApplyAerologySettings(Next);
            break;
        }
        case RowAeroWindDirection: // Direction de la brise (22.5 deg compass steps)
        {
            const float Step = 22.5f;
            const float Snapped = FMath::RoundToFloat(Next.BreezeFromDeg / Step) * Step;
            Next.BreezeFromDeg = FMath::Fmod(Snapped + Delta * Step + 360.0f, 360.0f);
            ApplyAerologySettings(Next);
            break;
        }
        case RowAeroInstability: // Instabilite de la masse d'air (0..4)
            Next.InstabilityLevel = (Next.InstabilityLevel + Delta + 5) % 5;
            ApplyAerologySettings(Next);
            break;
        case RowAeroSlopeLift: // Facile ou realiste
            Next.bRealisticSlopeLift = !Next.bRealisticSlopeLift;
            ApplyAerologySettings(Next);
            break;
        case RowAeroTurbulence: // Turbulences & Fermetures (0..2)
            Next.TurbulenceMode = (Next.TurbulenceMode + Delta + 3) % 3;
            ApplyAerologySettings(Next);
            break;
        case RowAeroThermalMode:
            CycleThermalMode(Next, Delta);
            ApplyAerologySettings(Next);
            break;
        case RowAeroDaySeed:
            Next.DaySeed = (Next.DaySeed - 1 + Delta + 999) % 999 + 1;
            ApplyAerologySettings(Next);
            break;
        case RowAeroRoute:
            CycleRoute(Delta);
            break;
        case RowAeroThermals:
        case RowAeroGusts:
        case RowAeroRoughAir:
        case RowAeroRotors:
        case RowAeroLakeBreeze:
        {
            bool& bEffect = MenuSelectedIndex == RowAeroThermals ? Next.bThermals
                : MenuSelectedIndex == RowAeroGusts              ? Next.bGusts
                : MenuSelectedIndex == RowAeroRoughAir           ? Next.bTurbulence
                : MenuSelectedIndex == RowAeroRotors             ? Next.bRotors : Next.bLakeBreeze;
            if (MenuSelectedIndex == RowAeroLakeBreeze && !FPaths::FileExists(FWindSimSessionAdapter::GetSiteLakeFilePath()))
            {
                break; // No lake here
            }
            bEffect = !bEffect;
            ApplyAerologySettings(Next);
            break;
        }
        case RowAeroShow3D: // Afficher aerologie 3D
            ActionToggleAerology();
            break;
        default:
            ActionMenuActivate();
            break;
    }
    bVrMenuDirty = true;
}

void AWindSimFlightPawn::ActionMenuSelectAndActivate(int32 Index)
{
    SetMenuSelectedIndex(Index);
    ActionMenuActivate();
}

void AWindSimFlightPawn::ActionMenuActivate()
{
    if (bMenuHelpPage)
    {
        bMenuHelpPage = false;
        bVrMenuDirty = true;
        return;
    }

    if (bIntroPageOpen && !bMenuAerologyPage)
    {
        switch (MenuSelectedIndex)
        {
            case RowIntroContinue: ActionContinueToSite(); break;
            case RowIntroTakeOff: ActionLaunchFromIntro(); break;
            case RowIntroResume: CloseIntroPages(); break;
            case RowIntroControls: ActionOpenControlsPage(); break;
            case RowIntroDefaults: ActionResetIntroDefaults(); break;
            case RowIntroMap: ActionCloseMenu(); break;
            case RowIntroAerology:
                bMenuAerologyPage = true;
                MenuSelectedIndex = 0;
                break;
            case RowIntroQuit:
                UE_LOG(LogWindSimUE, Log, TEXT("Quit requested from the main menu"));
                UKismetSystemLibrary::QuitGame(this, Cast<APlayerController>(GetController()), EQuitPreference::Quit, false);
                break;
            // Pressing Enter/A wraps around the range
            case RowIntroHour:
                AdjustIntroRow(AerologySettings.TimeOfDayHours > 19.5f ? -13 : 1);
                break;
            case RowIntroWindSpeed:
                AdjustIntroRow(AerologySettings.BreezeSpeedMs * 3.6f > 44.0f ? -9 : 1);
                break;
            default:
                AdjustIntroRow(1);
                break;
        }
        bVrMenuDirty = true;
        return;
    }

    if (bMenuAerologyPage)
    {
        switch (MenuSelectedIndex)
        {
            case RowAeroShow3D:
                ActionToggleAerology();
                break;
            case RowAeroPresetCalm:
                ActionApplyIntroPreset(1);
                break;
            case RowAeroPresetThermal:
            {
                FWindSimAerologySettings ThermalDay = FWindSimAerologySettings::ForActiveSite();
                ThermalDay.BreezeSpeedMs = 18.0f / 3.6f;
                ThermalDay.InstabilityLevel = 3;
                ThermalDay.bRealisticSlopeLift = AerologySettings.bRealisticSlopeLift;
                ApplyAerologySettings(ThermalDay);
                break;
            }
            case RowAeroPresetStrong:
                ActionApplyIntroPreset(3);
                if (AWindSimAerologyActor* Aero = FindOrSpawnAerologyActor())
                {
                    Aero->SetAerologyVisible(true);
                }
                break;
            case RowAeroBack:
                ActionCloseMenu();
                break;
            default:
                ActionMenuAdjust(1);
                break;
        }
        bVrMenuDirty = true;
        return;
    }

    if (bMenuFeedbackPage)
    {
        switch (MenuSelectedIndex)
        {
            case RowFeedbackSave:
                if (!Feedback.IsEmpty()) SaveFeedback();
                break;
            case RowFeedbackOpenFolder:
                // Explorer would open behind the headset.
                if (!bHmdWasActive && !FeedbackSavedIn.IsEmpty()) FPlatformProcess::ExploreFolder(*FPaths::ConvertRelativePathToFull(FeedbackSavedIn));
                break;
            case RowFeedbackBack:
                bMenuFeedbackPage = false;
                MenuSelectedIndex = RowFlightFeedback;
                break;
            default:
                ActionMenuAdjust(1);
                break;
        }
        bVrMenuDirty = true;
        return;
    }

    if (DoesFlightMenuRowNeedConfirm(MenuSelectedIndex) && !IsMenuConfirmPending(MenuSelectedIndex))
    {
        MenuConfirmIndex = MenuSelectedIndex;
        bVrMenuDirty = true;
        return;
    }
    MenuConfirmIndex = INDEX_NONE;

    switch (MenuSelectedIndex)
    {
        case RowFlightResume:
            ActionCloseMenu();
            break;
        case RowFlightTakeOff: // Retourner au decollage
            ActionRestartSession();
            ActionCloseMenu();
            break;
        case RowFlightSiteMenu:
            ActionOpenIntroPage();
            ActionOpenSitePage();
            break;
        case RowFlightMainMenu: // Map, pilot, wing
            ActionOpenIntroPage();
            break;
        case RowFlightHelp: // Aide sur les commandes & guide de vol
            ActionOpenControlsPage();
            break;
        case RowFlightAerology: // Conditions Aerologiques & Meteo (Sous-menu)
            bMenuAerologyPage = true;
            MenuSelectedIndex = 0;
            if (!bCustomAerologyActive)
            {
                ApplyAerologySettings(AerologySettings);
            }
            break;
        case RowFlightReplay:
            ActionStartReplay();
            break;
        case RowFlightFeedback:
            bMenuFeedbackPage = true;
            MenuSelectedIndex = 0;
            break;
        case RowFlightVarioZoom: // Zoom Tablette Vario & Carte GPS
            ActionCycleVarioZoom();
            break;
        case RowFlightShowAerology: // Afficher l'aerologie (thermiques + dynamique + rouleaux)
            ActionToggleAerology();
            break;
        case RowFlightShowPath: // Afficher les trajectoires a suivre
            ActionTogglePathOverlay();
            break;
        case RowFlightRotorAlert:
            ActionToggleRotorAlert();
            break;
        case RowFlightVrBrakes: // Mode commandes VR (Boutons / Attraper poignees / Bras directs / Hybride)
            ActionCycleVrBrakeMode();
            break;
        case RowFlightCamera: // Camera
            ActionToggleCameraView();
            break;
        case RowFlightAudio: // Audio vario
            ActionToggleMuteAudio();
            break;
        case RowFlightQuit:
            UE_LOG(LogWindSimUE, Log, TEXT("Quit requested from the flight menu"));
            UKismetSystemLibrary::QuitGame(this, Cast<APlayerController>(GetController()), EQuitPreference::Quit, false);
            break;
        default:
            break;
    }
    bVrMenuDirty = true;
}

FString AWindSimFlightPawn::GetMenuItemLabel(int32 Index) const
{
    if (bIntroPageOpen && !bMenuAerologyPage)
    {
        switch (Index)
        {
            case RowIntroContinue: return bWholeMap ? WsTr(TEXT("PREPARER LE VOL"), TEXT("PREPARE THE FLIGHT")) : WsTr(TEXT("Tous les reglages, sur place"), TEXT("All settings, on the spot"));
            case RowIntroPilot: return WsTr(TEXT("Pilote"), TEXT("Pilot"));
            case RowIntroGlider: return WsTr(TEXT("Voile"), TEXT("Wing"));
            case RowIntroHarness: return WsTr(TEXT("Sellette"), TEXT("Harness"));
            case RowIntroSite: return TEXT("Site");
            case RowIntroNextStart: return WsTr(TEXT("Au demarrage"), TEXT("At start-up"));
            case RowIntroLanguage: return TEXT("Langue / Language"); // Found by a reader of either
            case RowIntroDefaults: return WsTr(TEXT("Valeurs par defaut"), TEXT("Default values"));
            case RowIntroQuit: return WsTr(TEXT("Quitter le jeu"), TEXT("Quit the game"));
            case RowIntroStart: return WsTr(TEXT("Depart"), TEXT("Start"));
            case RowIntroControls: return WsTr(TEXT("Voir les manettes et le clavier"), TEXT("Show controllers and keyboard"));
            case RowIntroResume: return WsTr(TEXT("Reprendre le vol en pause"), TEXT("Resume the paused flight"));
            case RowIntroTakeOff: return WsTr(TEXT("ALLER AU DECOLLAGE"), TEXT("GO TO THE LAUNCH"));
            case RowIntroGuide: return WsTr(TEXT("Vol guide"), TEXT("Guided flight"));
            case RowIntroRoute: return WsTr(TEXT("Parcours"), TEXT("Route"));
            case RowIntroRotorAlert: return WsTr(TEXT("Alerte rouleaux"), TEXT("Rotor alert"));
            case RowIntroPreset: return WsTr(TEXT("Ambiance"), TEXT("Type of day"));
            case RowIntroWindSpeed: return WsTr(TEXT("Vent"), TEXT("Wind"));
            case RowIntroWindDirection: return WsTr(TEXT("Il vient de"), TEXT("It blows from"));
            case RowIntroHour: return WsTr(TEXT("Heure"), TEXT("Hour"));
            case RowIntroMonth: return WsTr(TEXT("Mois"), TEXT("Month"));
            case RowIntroWeather: return WsTr(TEXT("Ciel"), TEXT("Sky"));
            case RowIntroThermalMode: return WsTr(TEXT("Thermiques"), TEXT("Thermals"));
            case RowIntroAerology: return WsTr(TEXT("Reglages fins de l'air"), TEXT("Fine settings of the air"));
            case RowIntroVrBrakes: return WsTr(TEXT("Freins"), TEXT("Brakes"));
            case RowIntroHeadsetLean: return WsTr(TEXT("Se pencher"), TEXT("Lean"));
            case RowIntroMap: return WsTr(TEXT("Changer de site, de pilote ou de voile"), TEXT("Change the site, pilot or wing"));
            default: return FString();
        }
    }

    if (bMenuAerologyPage)
    {
        switch (Index)
        {
            case RowAeroWeather: return WsTr(TEXT("Meteo"), TEXT("Weather"));
            case RowAeroMonth: return WsTr(TEXT("Mois"), TEXT("Month"));
            case RowAeroHour: return WsTr(TEXT("Heure de la journee (Soleil & Aerologie)"), TEXT("Time of day (sun & air)"));
            case RowAeroWindSpeed: return WsTr(TEXT("Force de la brise"), TEXT("Wind speed"));
            case RowAeroWindDirection: return WsTr(TEXT("Direction de la brise"), TEXT("Wind direction"));
            case RowAeroInstability: return WsTr(TEXT("Instabilite masse d'air (Thermiques)"), TEXT("Instability of the air (thermals)"));
            case RowAeroSlopeLift: return WsTr(TEXT("Ascendance de pente (estimation)"), TEXT("Slope lift (estimate)"));
            case RowAeroTurbulence: return AerologySettings.ThermalMode == EWindSimThermalMode::Free
                ? WsTr(TEXT("Turbulences, Rouleaux & Fermetures"), TEXT("Turbulence, rotors & collapses")) : WsTr(TEXT("Intensite de l'air"), TEXT("Strength of the air"));
            case RowAeroThermalMode: return WsTr(TEXT("Mode des thermiques"), TEXT("Thermal mode"));
            case RowAeroDaySeed: return WsTr(TEXT("Jour (meme numero = meme jour)"), TEXT("Day (same number = same day)"));
            case RowAeroRoute: return WsTr(TEXT("Parcours (choisir recommence)"), TEXT("Route (choosing one restarts)"));
            case RowAeroThermals: return WsTr(TEXT("Effet : thermiques"), TEXT("Effect: thermals"));
            case RowAeroGusts: return WsTr(TEXT("Effet : rafales"), TEXT("Effect: gusts"));
            case RowAeroRoughAir: return WsTr(TEXT("Effet : turbulences"), TEXT("Effect: turbulence"));
            case RowAeroRotors: return WsTr(TEXT("Effet : rouleaux sous le vent"), TEXT("Effect: lee rotors"));
            case RowAeroLakeBreeze: return WsTr(TEXT("Effet : brises du lac et des pentes (estimation)"), TEXT("Effect: lake and slope breezes (estimate)"));
            case RowAeroShow3D: return WsTr(TEXT("Afficher l'aerologie 3D [Y]"), TEXT("Show the air in 3D [Y]"));
            case RowAeroPresetCalm: return WsTr(TEXT("Prereglage : Matin calme (08h)"), TEXT("Preset: calm morning (08h)"));
            case RowAeroPresetThermal: return WsTr(TEXT("Prereglage : Apres-midi thermique (14h)"), TEXT("Preset: thermal afternoon (14h)"));
            case RowAeroPresetStrong: return WsTr(TEXT("Prereglage : Vent fort & Rouleaux (15h)"), TEXT("Preset: strong wind & rotors (15h)"));
            case RowAeroBack: return WsTr(TEXT("< Retour"), TEXT("< Back"));
            default: return FString();
        }
    }

    if (bMenuFeedbackPage)
    {
        if (Index < FWindSimFeedback::QuestionCount) return FWindSimFeedback::GetQuestionLabel(Index);
        switch (Index)
        {
            case RowFeedbackProblem: return WsTr(TEXT("Un probleme bloquant ?"), TEXT("A blocking problem?"));
            case RowFeedbackTrace: return WsTr(TEXT("Joindre la trace du vol"), TEXT("Attach the flight trace"));
            case RowFeedbackSave: return WsTr(TEXT("ENREGISTRER (sur cet ordinateur, rien n'est envoye)"), TEXT("SAVE (on this computer, nothing is sent)"));
            case RowFeedbackOpenFolder: return WsTr(TEXT("Ouvrir le dossier"), TEXT("Open the folder"));
            case RowFeedbackBack: return WsTr(TEXT("< Retour"), TEXT("< Back"));
            default: return FString();
        }
    }

    switch (Index)
    {
        case RowFlightReplay: return WsTr(TEXT("Revoir le dernier vol"), TEXT("Replay the last flight"));
        case RowFlightFeedback: return WsTr(TEXT("Donner mon avis (1 minute)"), TEXT("Give my opinion (1 minute)"));
        case RowFlightResume: return SessionAdapter.IsReplaying() ? WsTr(TEXT("Reprendre la lecture"), TEXT("Resume the replay")) : WsTr(TEXT("Reprendre le vol"), TEXT("Resume the flight"));
        case RowFlightTakeOff: return WsTr(TEXT("Retourner au decollage"), TEXT("Back to the launch"));
        case RowFlightMainMenu: return WsTr(TEXT("Menu principal (Carte, Pilote, Voile)"), TEXT("Main menu (map, pilot, wing)"));
        case RowFlightSiteMenu: return WsTr(TEXT("Menu du site (Depart, Air, Guide)"), TEXT("Site menu (start, air, guide)"));
        case RowFlightHelp: return WsTr(TEXT("Voir les manettes et le clavier"), TEXT("Show controllers and keyboard"));
        case RowFlightAerology: return WsTr(TEXT("Conditions Aerologiques & Meteo"), TEXT("Air & weather"));
        case RowFlightVarioZoom: return WsTr(TEXT("Zoom Tablette Vario & Carte GPS"), TEXT("Zoom of the vario & GPS map"));
        case RowFlightShowAerology: return WsTr(TEXT("Afficher l'aerologie (Thermiques & Rouleaux)"), TEXT("Show the air (thermals & rotors)"));
        case RowFlightShowPath: return WsTr(TEXT("Afficher trajectoires + aerologie"), TEXT("Show tracks + air"));
        case RowFlightRotorAlert: return WsTr(TEXT("Alerte rouleaux sous le vent"), TEXT("Lee rotor alert"));
        case RowFlightVrBrakes: return WsTr(TEXT("Commandes VR (Freins)"), TEXT("VR controls (brakes)"));
        case RowFlightCamera: return WsTr(TEXT("Vue (Pilote / Drone)"), TEXT("View (pilot / drone)"));
        case RowFlightAudio: return WsTr(TEXT("Audio vario"), TEXT("Vario sound"));
        case RowFlightQuit: return WsTr(TEXT("Quitter le jeu"), TEXT("Quit the game"));
        default: return FString();
    }
}

FString AWindSimFlightPawn::GetMenuItemValue(int32 Index) const
{
    auto FormatWindSpeed = [&]() -> FString
    {
        const float Kmh = AerologySettings.BreezeSpeedMs * 3.6f;
        const TCHAR* Desc = (Kmh < 4.0f) ? WsTr(TEXT("Calme"), TEXT("Calm"))
            : (Kmh < 14.0f) ? WsTr(TEXT("Legere"), TEXT("Light"))
            : (Kmh < 24.0f) ? WsTr(TEXT("Moderee"), TEXT("Moderate"))
            : (Kmh < 34.0f) ? WsTr(TEXT("Soutenue !"), TEXT("Fresh!"))
            : WsTr(TEXT("Forte — Rouleaux !"), TEXT("Strong — rotors!"));
        return WS_PRINTF(TEXT("< %.0f km/h (%.1f m/s) %s >"), TEXT("< %.0f km/h (%.1f m/s) %s >"), Kmh, AerologySettings.BreezeSpeedMs, Desc);
    };

    auto FormatWindDir = [&]() -> FString
    {
        const TCHAR* Compass16[16] = {
            TEXT("N"), TEXT("NNE"), TEXT("NE"), TEXT("ENE"),
            TEXT("E"), TEXT("ESE"), TEXT("SE"), TEXT("SSE"),
            TEXT("S"), WsTr(TEXT("SSO"), TEXT("SSW")), WsTr(TEXT("SO"), TEXT("SW")), WsTr(TEXT("OSO"), TEXT("WSW")),
            WsTr(TEXT("O"), TEXT("W")), WsTr(TEXT("ONO"), TEXT("WNW")), WsTr(TEXT("NO"), TEXT("NW")), WsTr(TEXT("NNO"), TEXT("NNW"))
        };
        const int32 Sector = FMath::RoundToInt(AerologySettings.BreezeFromDeg / 22.5f) % 16;
        const float DiffSouth = FMath::Abs(FMath::FindDeltaAngleDegrees(AerologySettings.BreezeFromDeg, GetSelectedLaunch().WindFromDeg));
        const TCHAR* SiteHint = (DiffSouth <= 35.0f) ? WsTr(TEXT("Face"), TEXT("Headwind"))
            : (DiffSouth >= 135.0f) ? WsTr(TEXT("Arriere !"), TEXT("Tailwind!")) : WsTr(TEXT("Travers"), TEXT("Crosswind"));
        return FString::Printf(TEXT("< %s (%.0f deg) %s >"), Compass16[Sector], AerologySettings.BreezeFromDeg, SiteHint);
    };

    auto FormatInstability = [&]() -> FString
    {
        if (AerologySettings.ThermalMode == EWindSimThermalMode::Stable)
        {
            return WsTr(TEXT("Fixe (mode Stable)"), TEXT("Fixed (Stable mode)"));
        }
        if (AerologySettings.ThermalMode != EWindSimThermalMode::Free)
        {
            const TCHAR* Levels[5] = {TEXT("< Stable >"), WsTr(TEXT("< Faible >"), TEXT("< Weak >")), WsTr(TEXT("< Moderee >"), TEXT("< Moderate >")),
                                             WsTr(TEXT("< Instable >"), TEXT("< Unstable >")), WsTr(TEXT("< Tres instable >"), TEXT("< Very unstable >"))};
            return Levels[FMath::Clamp(AerologySettings.InstabilityLevel, 0, 4)];
        }
        const TCHAR* InstabLabels[5] = {
            TEXT("< Stable (0 therm.) >"),
            WsTr(TEXT("< Faible (1 therm.) >"), TEXT("< Weak (1 therm.) >")),
            WsTr(TEXT("< Moderee (2-3 therm.) >"), TEXT("< Moderate (2-3 therm.) >")),
            WsTr(TEXT("< Instable (4 therm.) >"), TEXT("< Unstable (4 therm.) >")),
            WsTr(TEXT("< Tres instable (5 therm.) >"), TEXT("< Very unstable (5 therm.) >"))
        };
        return FString(InstabLabels[FMath::Clamp(AerologySettings.InstabilityLevel, 0, 4)]);
    };

    auto FormatHour = [&]() -> FString
    {
        const float H = AerologySettings.TimeOfDayHours;
        const float Delta = (H - 14.25f) / 3.10f;
        const int32 ActPct = FMath::RoundToInt(FMath::Clamp(FMath::Exp(-0.5f * Delta * Delta), 0.05f, 1.0f) * 100.0f);
        const TCHAR* Phase = (H < 9.5f) ? WsTr(TEXT("Matin calme"), TEXT("Calm morning"))
            : (H < 12.5f) ? WsTr(TEXT("Montee"), TEXT("Building up"))
            : (H <= 16.5f) ? WsTr(TEXT("Pic thermique"), TEXT("Thermal peak"))
            : (H <= 18.5f) ? WsTr(TEXT("Fin aprem"), TEXT("Late afternoon")) : WsTr(TEXT("Restitution"), TEXT("Evening lift"));
        return FString::Printf(TEXT("< %02.0fh00 — %s (%d%%) >"), H, Phase, ActPct);
    };

    auto FormatTurbulence = [&]() -> FString
    {
        if (AerologySettings.ThermalMode != EWindSimThermalMode::Free)
        {
            return FString::Printf(TEXT("< %s >"), *FWindSimAerologySettings::GetIntensityLabel(AerologySettings.TurbulenceMode));
        }
        const TCHAR* TurbLabels[3] = {
            WsTr(TEXT("< Desactivee >"), TEXT("< Off >")),
            WsTr(TEXT("< Douce (50%) >"), TEXT("< Gentle (50%) >")),
            WsTr(TEXT("< Realiste (100%) >"), TEXT("< Realistic (100%) >"))
        };
        return FString(TurbLabels[FMath::Clamp(AerologySettings.TurbulenceMode, 0, 2)]);
    };

    const FString Mode = FString::Printf(TEXT("< %s >"), *FWindSimAerologySettings::GetThermalModeLabel(AerologySettings.ThermalMode));
    const FString Day = AerologySettings.ThermalMode == EWindSimThermalMode::Free
        ? FString(WsTr(TEXT("Sans effet (mode Libre)"), TEXT("No effect (Free mode)"))) : FString::Printf(TEXT("< %d >"), AerologySettings.DaySeed);

    if (bIntroPageOpen && !bMenuAerologyPage)
    {
        const TCHAR* PresetNames[IntroPresetCount] = {
            WsTr(TEXT("< Apres-midi thermique >"), TEXT("< Thermal afternoon >")),
            WsTr(TEXT("< Matin calme (08h) >"), TEXT("< Calm morning (08h) >")),
            GetSelectedSite().bFar ? WsTr(TEXT("< Soaring soutenu >"), TEXT("< Fresh soaring wind >")) : WsTr(TEXT("< Soaring soutenu SSO >"), TEXT("< Fresh soaring wind SSW >")),
            WsTr(TEXT("< Vent fort & Rouleaux >"), TEXT("< Strong wind & rotors >")),
            WsTr(TEXT("< Printemps thermique >"), TEXT("< Spring thermals >"))
        };
        switch (Index)
        {
            case RowIntroContinue: return !GetSelectedSite().bInstalled ? GetSiteButtonText() : bOpeningSite ? FString(WsTr(TEXT("Chargement du site..."), TEXT("Loading the site...")))
                : bHasLaunchedOnce && !IsSelectedSiteLoaded() ? FString(WsTr(TEXT("Arrete le vol en pause"), TEXT("Ends the paused flight")))
                : !bWholeMap ? FString(TEXT(">")) : bIntroGroundStart ? GetSelectedLaunch().Name : GetSelectedSite().MenuName();
            case RowIntroPilot: return FString::Printf(TEXT("< %s >"), *GetPilotGenderLabel());
            case RowIntroGlider: return FString::Printf(TEXT("< %s >"), *WsName(GetIntroGliderDisplayName()));
            case RowIntroHarness: return FString::Printf(TEXT("< %s >"), *GetActiveHarnessDisplayName());
            case RowIntroSite: return FString::Printf(TEXT("< %s >"), *GetSelectedSite().MenuName());
            case RowIntroNextStart: return bStartDirect ? WsTr(TEXT("< Directement au decollage >"), TEXT("< Straight to the launch >")) : WsTr(TEXT("< Carte et menu >"), TEXT("< Map and menu >"));
            case RowIntroLanguage: return FString::Printf(TEXT("< %s >"), FWindSimLanguage::GetName(FWindSimLanguage::Get()));
            case RowIntroDefaults: return TEXT("[R]");
            case RowIntroQuit: return TEXT(">");
            case RowIntroStart: return bIntroGroundStart ? *FString::Printf(TEXT("< %s >"), *GetGroundStartLabel())
                            : bIntroHighStart ? WsTr(TEXT("< En hauteur (+1000 m) >"), TEXT("< High up (+1000 m) >")) : WsTr(TEXT("< En vol >"), TEXT("< In flight >"));
            case RowIntroControls: return WsTr(TEXT("Ouvrir >"), TEXT("Open >"));
            case RowIntroResume: return TEXT("[Tab]");
            case RowIntroTakeOff: return !GetSelectedSite().bInstalled ? GetSiteButtonText() : bHasLaunchedOnce ? WsTr(TEXT("Arrete le vol en pause"), TEXT("Ends the paused flight")) : WsTr(TEXT("[Entree / A]"), TEXT("[Enter / A]"));
            case RowIntroGuide: return bGuideEnabled ? WsTr(TEXT("< OUI, jusqu'a l'atterrissage >"), TEXT("< YES, down to the landing >")) : WsTr(TEXT("< NON >"), TEXT("< NO >"));
            case RowIntroRoute: return IsSelectedSiteLoaded() ? FormatRoute() : WsTr(TEXT("Une fois le site charge"), TEXT("Once the site is loaded"));
            case RowIntroRotorAlert: return bRotorAlertEnabled ? WsTr(TEXT("< OUI >"), TEXT("< YES >")) : WsTr(TEXT("< NON >"), TEXT("< NO >"));
            case RowIntroPreset: return ActiveIntroPresetIndex == INDEX_NONE ? FString(WsTr(TEXT("< Personnalisee >"), TEXT("< Custom >")))
                : FString(PresetNames[FMath::Clamp(ActiveIntroPresetIndex, 0, IntroPresetCount - 1)]);
            case RowIntroWindSpeed: return FormatWindSpeed();
            case RowIntroWindDirection: return FormatWindDir();
            case RowIntroHour: return FormatHour();
            case RowIntroMonth: return FString::Printf(TEXT("< %s >"), *FWindSimAerologySettings::GetMonthLabel(AerologySettings.Month));
            case RowIntroWeather: return FString::Printf(TEXT("< %s >"), *FWindSimAerologySettings::GetWeatherLabel(AerologySettings.Weather));
            case RowIntroThermalMode: return Mode;
            case RowIntroAerology: return WsTr(TEXT("Ouvrir >"), TEXT("Open >"));
            case RowIntroVrBrakes: return FString::Printf(TEXT("< %s >"), *FWindSimVrControls::GetVrBrakeModeLabel(ComfortSettings.VrBrakeMode));
            case RowIntroHeadsetLean: return ComfortSettings.bHeadsetLeanEnabled ? WsTr(TEXT("< Avec le corps, ou le stick >"), TEXT("< With the body, or the stick >")) : WsTr(TEXT("< Avec le stick >"), TEXT("< With the stick >"));
            case RowIntroMap: return TEXT("[Esc / B]");
            default: return FString();
        }
    }

    if (bMenuAerologyPage)
    {
        switch (Index)
        {
            case RowAeroWeather: return FString::Printf(TEXT("< %s >"), *FWindSimAerologySettings::GetWeatherLabel(AerologySettings.Weather));
            case RowAeroMonth: return FString::Printf(TEXT("< %s >"), *FWindSimAerologySettings::GetMonthLabel(AerologySettings.Month));
            case RowAeroHour: return FormatHour();
            case RowAeroWindSpeed: return FormatWindSpeed();
            case RowAeroWindDirection: return FormatWindDir();
            case RowAeroInstability: return FormatInstability();
            case RowAeroSlopeLift: return AerologySettings.bRealisticSlopeLift
                ? WsTr(TEXT("< Realiste (calee sur WindNinja) >"), TEXT("< Realistic (fitted on WindNinja) >"))
                : WsTr(TEXT("< Facile (tenir en l'air sans souci) >"), TEXT("< Easy (stay up without trouble) >"));
            case RowAeroTurbulence: return FormatTurbulence();
            case RowAeroThermalMode: return Mode;
            case RowAeroDaySeed: return Day;
            case RowAeroRoute: return FormatRoute();
            case RowAeroThermals: return AerologySettings.bThermals ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
            case RowAeroGusts: return AerologySettings.bGusts ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
            case RowAeroRoughAir: return AerologySettings.bTurbulence ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
            case RowAeroRotors: return AerologySettings.bRotors ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
            case RowAeroLakeBreeze: return !FPaths::FileExists(FWindSimSessionAdapter::GetSiteLakeFilePath()) ? WsTr(TEXT("Pas de lac ici"), TEXT("No lake here"))
                : AerologySettings.bLakeBreeze ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
            case RowAeroShow3D: return IsAerologyVisible() ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
            case RowAeroPresetCalm: return WsTr(TEXT("Appliquer"), TEXT("Apply"));
            case RowAeroPresetThermal: return WsTr(TEXT("Appliquer"), TEXT("Apply"));
            case RowAeroPresetStrong: return WsTr(TEXT("Appliquer + 3D"), TEXT("Apply + 3D"));
            case RowAeroBack: return TEXT("[Esc]");
            default: return FString();
        }
    }

    if (bMenuFeedbackPage)
    {
        if (Index < FWindSimFeedback::QuestionCount) return FString::Printf(TEXT("< %s >"), *FWindSimFeedback::FormatRating(Feedback.Ratings[Index]));
        switch (Index)
        {
            case RowFeedbackProblem: return FString::Printf(TEXT("< %s >"), FWindSimFeedback::GetProblemLabel(Feedback.Problem));
            case RowFeedbackTrace: return Feedback.bAttachTrace ? WsTr(TEXT("< OUI >"), TEXT("< YES >")) : WsTr(TEXT("< NON >"), TEXT("< NO >"));
            case RowFeedbackSave: return Feedback.IsEmpty() ? WsTr(TEXT("Repondez d'abord"), TEXT("Answer first"))
                : FeedbackSavedIn.IsEmpty() ? WsTr(TEXT("[Entree / A]"), TEXT("[Enter / A]")) : WsTr(TEXT("OUI, merci !"), TEXT("YES, thank you!"));
            case RowFeedbackOpenFolder: return FeedbackSavedIn.IsEmpty() ? WsTr(TEXT("Apres l'enregistrement"), TEXT("After saving")) : TEXT("Saved/WindSim/feedback");
            case RowFeedbackBack: return TEXT("[Esc]");
            default: return FString();
        }
    }

    if (IsMenuConfirmPending(Index))
    {
        return WsTr(TEXT("Arreter ce vol ? [A / Entree]"), TEXT("End this flight? [A / Enter]"));
    }

    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    switch (Index)
    {
        case RowFlightResume: return TEXT("[Esc]");
        case RowFlightTakeOff: return TEXT("[R]");
        case RowFlightSiteMenu: return FString::Printf(TEXT("%s >"), *GetSelectedLaunch().Name);
        case RowFlightMainMenu: return WsTr(TEXT("Ouvrir >"), TEXT("Open >"));
        case RowFlightHelp: return WsTr(TEXT("Ouvrir >"), TEXT("Open >"));
        case RowFlightReplay:
            if (SessionAdapter.IsReplayFinished())
            {
                return SessionAdapter.GetReplayMismatches() == 0 && SessionAdapter.GetReplayChecks() > 0
                    ? WsTr(TEXT("Fini, IDENTIQUE a l'original"), TEXT("Done, IDENTICAL to the original")) : WsTr(TEXT("Fini, DIFFERENT de l'original"), TEXT("Done, DIFFERENT from the original"));
            }
            return SessionAdapter.IsReplaying() ? WsTr(TEXT("Depuis le debut >"), TEXT("From the start >")) : WsTr(TEXT("Lire >"), TEXT("Play >"));
        case RowFlightFeedback: return WsTr(TEXT("Ouvrir >"), TEXT("Open >"));
        case RowFlightAerology: return FString::Printf(TEXT("%.0f km/h %s %02.0fh >"),
                                        AerologySettings.BreezeSpeedMs * 3.6f,
                                        *FWindSimAerologySettings::GetMonthLabel(AerologySettings.Month),
                                        AerologySettings.TimeOfDayHours);
        case RowFlightVarioZoom: return GetVarioZoomLabel();
        case RowFlightShowAerology: return IsAerologyVisible() ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
        case RowFlightShowPath: return IsPathOverlayVisible() ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
        case RowFlightRotorAlert: return bRotorAlertEnabled ? WsTr(TEXT("OUI"), TEXT("YES")) : WsTr(TEXT("NON"), TEXT("NO"));
        case RowFlightVrBrakes: return FWindSimVrControls::GetVrBrakeModeLabel(ComfortSettings.VrBrakeMode);
        case RowFlightCamera: return IsExternalCameraActive() ? TEXT("Drone") : WsTr(TEXT("Pilote"), TEXT("Pilot"));
        case RowFlightAudio: return IsAudioMuted() ? WsTr(TEXT("MUET"), TEXT("MUTED")) : TEXT("ON");
        case RowFlightQuit: return FString();
        default: return FString();
    }
}

TArray<int32> AWindSimFlightPawn::GetIntroRows() const
{
    TArray<int32> Rows;
    if (!bSitePage)
    {
        // Down the panel beside the map, then the pilot and wing, then the header.
        if (bWholeMap)
        {
            if (bHasLaunchedOnce) Rows.Add(RowIntroResume);
            Rows.Append({RowIntroContinue, RowIntroSite});
        }
        else
        {
            Rows.Append({RowIntroSite, RowIntroStart, RowIntroGuide});
            if (IsSelectedSiteLoaded()) Rows.Add(RowIntroRoute); // Known once the level is there
            Rows.Append({RowIntroPreset, RowIntroWindSpeed, RowIntroWindDirection, RowIntroHour, RowIntroMonth, RowIntroThermalMode,
                         RowIntroTakeOff, RowIntroContinue});
            if (bHasLaunchedOnce) Rows.Add(RowIntroResume);
        }
        Rows.Append({RowIntroGlider, RowIntroHarness, RowIntroPilot,
                     RowIntroControls, RowIntroLanguage, RowIntroNextStart, RowIntroDefaults, RowIntroQuit});
        return Rows;
    }
    Rows.Add(RowIntroTakeOff);
    if (bHasLaunchedOnce) Rows.Add(RowIntroResume);
    Rows.Append({RowIntroStart, RowIntroGuide, RowIntroRoute, RowIntroRotorAlert,
                 RowIntroPreset, RowIntroWindSpeed, RowIntroWindDirection, RowIntroHour, RowIntroMonth, RowIntroWeather,
                 RowIntroThermalMode, RowIntroAerology, RowIntroControls});
    if (bHmdWasActive || bVrPageReview) Rows.Append({RowIntroVrBrakes, RowIntroHeadsetLean});
    Rows.Add(RowIntroMap);
    return Rows;
}

bool AWindSimFlightPawn::IsIntroRowSetting(int32 Row)
{
    switch (Row)
    {
        case RowIntroContinue:
        case RowIntroDefaults:
        case RowIntroQuit:
        case RowIntroControls:
        case RowIntroResume:
        case RowIntroTakeOff:
        case RowIntroAerology:
        case RowIntroMap:
            return false;
        default:
            return true;
    }
}

bool AWindSimFlightPawn::IsFlightPanelRow(int32 Row)
{
    return Row == RowIntroSite || Row == RowIntroStart || Row == RowIntroGuide || Row == RowIntroRoute ||
        (Row >= RowIntroPreset && Row <= RowIntroThermalMode);
}

FString AWindSimFlightPawn::GetIntroRowHeading(int32 Row)
{
    switch (Row)
    {
        case RowIntroPilot: return WsTr(TEXT("PILOTE ET MATERIEL"), TEXT("PILOT AND EQUIPMENT"));
        case RowIntroSite: return WsTr(TEXT("DECOLLAGE"), TEXT("LAUNCH"));
        case RowIntroGuide: return WsTr(TEXT("AIDES EN VOL"), TEXT("HELP IN FLIGHT"));
        case RowIntroPreset: return WsTr(TEXT("L'AIR DU JOUR"), TEXT("THE AIR TODAY"));
        case RowIntroControls: return WsTr(TEXT("COMMANDES"), TEXT("CONTROLS"));
        default: return FString();
    }
}

FString AWindSimFlightPawn::GetIntroRowHelp(int32 Row)
{
    switch (Row)
    {
        case RowIntroContinue: return WsTr(TEXT("Va sur place, avec tous les reglages : ciel, air, vol guide et manettes, puis le decollage."), TEXT("Goes there, with every setting: sky, air, guided flight and controllers, then the launch."));
        case RowIntroPilot: return WsTr(TEXT("Le personnage que l'on voit sous la voile. Il ne change pas le vol."), TEXT("The person you see under the wing. It does not change the flight."));
        case RowIntroGlider: return WsTr(TEXT("Chaque voile a sa vitesse et sa finesse. Toutes sont accessibles a un debutant."), TEXT("Each wing has its own speed and glide. A beginner can fly them all."));
        case RowIntroHarness: return WsTr(TEXT("Assise ouverte, ou cocon ferme autour des jambes. L'aspect seulement."), TEXT("Open seat, or a pod closed around the legs. The look only."));
        case RowIntroSite: return WsTr(TEXT("On peut aussi le choisir directement sur la carte."), TEXT("You can also choose it directly on the map."));
        case RowIntroNextStart: return WsTr(TEXT("Ce que le jeu montre a son prochain lancement."), TEXT("What the game shows the next time it starts."));
        case RowIntroLanguage: return WsTr(TEXT("La langue du jeu : menus, consignes en vol et vario."), TEXT("The language of the game: menus, instructions in flight and vario."));
        case RowIntroDefaults: return WsTr(TEXT("Remet tous les choix comme au premier jour, sauf la langue."), TEXT("Puts every choice back as on the first day, except the language."));
        case RowIntroQuit: return WsTr(TEXT("Ferme le jeu. Vos choix sont gardes."), TEXT("Closes the game. Your choices are kept."));
        case RowIntroStart: return WsTr(TEXT("Au sol, il faut lever la voile et courir. En vol, on est deja en l'air. En hauteur, on a le temps d'essayer des manoeuvres."), TEXT("On the ground, you raise the wing and run. In flight, you are already in the air. High up, you have time to try manoeuvres."));
        case RowIntroControls: return WsTr(TEXT("Les manettes en 3D, avec l'action de chaque bouton."), TEXT("The controllers in 3D, with the action of each button."));
        case RowIntroResume: return WsTr(TEXT("Retourne au vol en cours, la ou il s'est arrete."), TEXT("Goes back to the current flight, where it stopped."));
        case RowIntroTakeOff: return WsTr(TEXT("Commence le vol avec ces reglages."), TEXT("Starts the flight with these settings."));
        case RowIntroGuide: return WsTr(TEXT("Une instruction a la fois, du decollage a l'atterrissage. Des fleches et une cible magenta montrent ou aller."), TEXT("One instruction at a time, from the launch to the landing. Arrows and a magenta target show where to go."));
        case RowIntroRoute: return WsTr(TEXT("Des balises a passer dans l'ordre, chronometrees. Des fleches et une cible magenta montrent la prochaine. Depart du premier decollage."), TEXT("Beacons to pass in order, against the clock. Arrows and a magenta target show the next one. Starts from the first launch."));
        case RowIntroRotorAlert: return WsTr(TEXT("Previent quand l'air tourbillonne derriere le relief, devant ou autour de vous."), TEXT("Warns when the air tumbles behind the relief, ahead of you or around you."));
        case RowIntroPreset: return WsTr(TEXT("Un jour tout fait. Matin calme pour debuter, apres-midi thermique pour monter."), TEXT("A ready-made day. Calm morning to begin, thermal afternoon to climb."));
        case RowIntroWindSpeed: return WsTr(TEXT("10 a 20 km/h de face : ideal. Au-dela de 25 km/h, c'est pour pilotes experimentes."), TEXT("10 to 20 km/h from the front: ideal. Above 25 km/h, for experienced pilots."));
        case RowIntroWindDirection: return WsTr(TEXT("Le vent doit venir de face au decollage : la fleche part de la zone verte."), TEXT("The wind must come from the front at the launch: the arrow starts in the green zone."));
        case RowIntroHour: return WsTr(TEXT("Le matin est calme. Les thermiques sont les plus forts vers 14 h."), TEXT("The morning is calm. Thermals are strongest around 14 h."));
        case RowIntroMonth: return WsTr(TEXT("Change la hauteur du soleil et la force des thermiques."), TEXT("Changes the height of the sun and the strength of the thermals."));
        case RowIntroWeather: return WsTr(TEXT("Les nuages que l'on voit, et le soleil au sol."), TEXT("The clouds you see, and the sun on the ground."));
        case RowIntroThermalMode: return WsTr(TEXT("Ou et comment l'air monte, du plus regulier au plus vivant."), TEXT("Where and how the air rises, from the steadiest to the liveliest."));
        case RowIntroAerology: return WsTr(TEXT("Instabilite, rafales, turbulences, rouleaux, brises : chaque effet separement."), TEXT("Instability, gusts, turbulence, rotors, breezes: each effect on its own."));
        case RowIntroVrBrakes: return WsTr(TEXT("Avec les gachettes, ou en tirant sur les poignees comme en vrai."), TEXT("With the triggers, or by pulling the toggles as in real life."));
        case RowIntroHeadsetLean: return WsTr(TEXT("Pencher votre buste deplace votre poids dans la sellette. Bouton Y pour recentrer."), TEXT("Leaning your body shifts your weight in the harness. Button Y to recentre."));
        case RowIntroMap: return WsTr(TEXT("Retourne a la carte. Vos reglages sont gardes."), TEXT("Goes back to the map. Your settings are kept."));
        default: return FString();
    }
}

bool AWindSimFlightPawn::IsMenuValueDanger(int32 Row) const
{
    if (bMenuFeedbackPage || (!bIntroPageOpen && !bMenuAerologyPage)) return false;
    const bool bAirPage = bMenuAerologyPage;
    if (Row == (bAirPage ? static_cast<int32>(RowAeroWindSpeed) : static_cast<int32>(RowIntroWindSpeed)))
    {
        return AerologySettings.BreezeSpeedMs * 3.6f >= 24.0f;
    }
    if (Row == (bAirPage ? static_cast<int32>(RowAeroWindDirection) : static_cast<int32>(RowIntroWindDirection)))
    {
        return FMath::Abs(FMath::FindDeltaAngleDegrees(AerologySettings.BreezeFromDeg, GetSelectedLaunch().WindFromDeg)) >= 135.0f;
    }
    return !bAirPage && Row == RowIntroPreset && ActiveIntroPresetIndex == 3; // Strong wind and rotors
}

void AWindSimFlightPawn::AdjustIntroRow(int32 Delta)
{
    FWindSimAerologySettings Next = AerologySettings;
    bool bAir = true;
    switch (MenuSelectedIndex)
    {
        case RowIntroWeather:
            Next.Weather = static_cast<EWindSimWeatherCondition>((static_cast<int32>(Next.Weather) + Delta + 5) % 5);
            break;
        case RowIntroMonth:
            Next.Month = ((Next.Month - 1 + Delta + 12) % 12) + 1;
            break;
        case RowIntroHour: // 7 to 20 h
            Next.TimeOfDayHours = FMath::Clamp(FMath::RoundToFloat(Next.TimeOfDayHours) + Delta, 7.0f, 20.0f);
            break;
        case RowIntroWindSpeed: // 0 to 45 km/h by 5 km/h
        {
            const float CurKmh = FMath::RoundToFloat(Next.BreezeSpeedMs * 3.6f / 5.0f) * 5.0f;
            Next.BreezeSpeedMs = FMath::Clamp(CurKmh + Delta * 5.0f, 0.0f, 45.0f) / 3.6f;
            break;
        }
        case RowIntroWindDirection:
        {
            const float Step = 22.5f;
            Next.BreezeFromDeg = FMath::Fmod(FMath::RoundToFloat(Next.BreezeFromDeg / Step) * Step + Delta * Step + 360.0f, 360.0f);
            break;
        }
        case RowIntroThermalMode:
            CycleThermalMode(Next, Delta);
            break;
        default:
            bAir = false;
            break;
    }
    if (bAir)
    {
        ApplyAerologySettings(Next);
        ActiveIntroPresetIndex = INDEX_NONE; // No longer the day of the list
    }
    switch (MenuSelectedIndex)
    {
        case RowIntroSite:
        {
            TArray<int32> Places;
            for (int32 I = 0; I < AvailableSites.Num(); ++I)
            {
                if (FWindSimSiteOption::PlaceHead(AvailableSites, I) == I) Places.Add(I);
            }
            if (Places.Num() > 1)
            {
                const int32 At = Places.IndexOfByKey(FWindSimSiteOption::PlaceHead(AvailableSites, SelectedSiteIndex));
                bWholeMap = false;
                ActionSelectSite(Places[(FMath::Max(At, 0) + Delta + Places.Num()) % Places.Num()]);
            }
            break;
        }
        case RowIntroStart:
        {
            // Each launch of the site, then in flight, then high.
            const int32 Launches = GetSelectedSite().Launches.Num();
            const TArray<int32> Order = GetSelectedSite().LaunchOrder();
            const int32 Current = bIntroGroundStart ? Order.IndexOfByKey(GetSelectedLaunchIndex())
                : bIntroHighStart ? Launches + 1 : Launches;
            const int32 Chosen = (Current + (Delta < 0 ? Launches + 1 : 1)) % (Launches + 2);
            ActionSelectLaunch(Chosen < Launches ? Order[Chosen] : 0);
            ActionSelectStart(Chosen < Launches ? EWindSimStartKind::Launch
                : Chosen == Launches ? EWindSimStartKind::InFlight : EWindSimStartKind::High);
            if (bSitePage) ShowChosenLaunch();
            break;
        }
        case RowIntroGlider:
            if (IntroSelectableGliderIndices.Num() > 1)
            {
                ActiveIntroGliderIndex = (ActiveIntroGliderIndex + Delta + IntroSelectableGliderIndices.Num()) % IntroSelectableGliderIndices.Num();
                ActiveGliderIndex = IntroSelectableGliderIndices[ActiveIntroGliderIndex];
                if (EquipmentLibrary.GetGliders().IsValidIndex(ActiveGliderIndex) && CanopyComponent != nullptr)
                {
                    CanopyComponent->ApplyGliderSpec(EquipmentLibrary.GetGliders()[ActiveGliderIndex]);
                }
            }
            break;
        case RowIntroHarness: ActionCycleHarness(); break;
        case RowIntroPilot: ActionTogglePilotGender(); break;
        case RowIntroNextStart: bStartDirect = !bStartDirect; break;
        case RowIntroLanguage:
            FWindSimLanguage::Set(FWindSimLanguage::IsEnglish() ? EWindSimLanguage::French : EWindSimLanguage::English);
            break;
        case RowIntroGuide: bGuideEnabled = !bGuideEnabled; break;
        case RowIntroRotorAlert: ActionToggleRotorAlert(); break;
        case RowIntroPreset: ActionApplyIntroPreset(FMath::Max(ActiveIntroPresetIndex, Delta > 0 ? -1 : 0) + Delta); break;
        case RowIntroVrBrakes: ActionCycleVrBrakeMode(); break;
        case RowIntroHeadsetLean: ActionToggleHeadsetLean(); break;
        case RowIntroRoute:
            if (IsSelectedSiteLoaded())
            {
                const int32 Before = GetSelectedLaunchIndex();
                CycleRoute(Delta);
                if (bSitePage && Before != GetSelectedLaunchIndex()) ShowChosenLaunch(); // Routes start at the main launch
            }
            break;
        default: break;
    }
    bVrMenuDirty = true;
    SaveSettings();
}

void AWindSimFlightPawn::HandlePageHit(const FWindSimHit& Hit)
{
    if (bOpeningSite) return;
    switch (Hit.Kind)
    {
        case EWindSimHit::Row:
            ActionMenuSelectAndActivate(Hit.Index);
            return;
        case EWindSimHit::RowLess:
        case EWindSimHit::RowMore:
            SetMenuSelectedIndex(Hit.Index);
            ActionMenuAdjust(Hit.Kind == EWindSimHit::RowMore ? 1 : -1);
            return;
        case EWindSimHit::Site:
            bWholeMap = false;
            // The place that is already chosen keeps its launch.
            if (!AvailableSites.IsValidIndex(Hit.Index) || !AvailableSites.IsValidIndex(SelectedSiteIndex) ||
                !AvailableSites[Hit.Index].SamePlace(AvailableSites[SelectedSiteIndex]))
            {
                ActionSelectSite(Hit.Index);
            }
            // Ready sooner: the download starts while the player looks at the launches.
            if (!GetSelectedSite().bInstalled) FWindSimSiteStore::Get().Start(GetSelectedSite().Id);
            MenuSelectedIndex = RowIntroTakeOff; // The settings of the site are open beside the map
            break;
        case EWindSimHit::Launch:
            ActionSelectLaunch(Hit.Index);
            ActionSelectStart(EWindSimStartKind::Launch);
            break;
        case EWindSimHit::WholeMap: ShowWholeMap(); break;
        case EWindSimHit::Model:
            bTurningModel = true;
            TurningFrom = bHmdWasActive ? VrPointer : LastPointer;
            return;
        case EWindSimHit::ControlsTab: ControlsTab = static_cast<EWindSimControlsTab>(Hit.Index); break;
        case EWindSimHit::Close: bMenuHelpPage = false; break;
    }
    bVrMenuDirty = true;
    SaveSettings();
}

bool AWindSimFlightPawn::PressPageAt(const FVector2D& Point)
{
    // What was drawn last lies on top.
    for (int32 I = PageHits.Num() - 1; I >= 0; --I)
    {
        if (PageHits[I].Box.IsInside(Point))
        {
            const FWindSimHit Hit = PageHits[I]; // The press may change the list
            HandlePageHit(Hit);
            return true;
        }
    }
    return false;
}

void AWindSimFlightPawn::HoverPageAt(const FVector2D& Point)
{
    // A pointer that lies still leaves the selection to the keys and the stick.
    if (FVector2D::Distance(Point, LastPointer) < 0.002) return;
    LastPointer = Point;
    for (int32 I = PageHits.Num() - 1; I >= 0; --I)
    {
        const FWindSimHit& Hit = PageHits[I];
        if (!Hit.Box.IsInside(Point)) continue;
        if (Hit.Kind == EWindSimHit::Row || Hit.Kind == EWindSimHit::RowLess || Hit.Kind == EWindSimHit::RowMore) SetMenuSelectedIndex(Hit.Index);
        return;
    }
}

void AWindSimFlightPawn::UpdateVrPointer(float DeltaSeconds)
{
    const FVector2D Before = VrPointer;
    VrPointer = FVector2D(-1.0, -1.0);
    VrPointedSite = INDEX_NONE;
    const bool bShow = bHmdWasActive && IsSimulationPausedForUi() && VrMenuLayer != nullptr && PointerController->IsTracked();
    PointerBeam->SetVisibility(bShow);
    if (!bShow) return;

    const FVector Eye = PointerController->GetComponentLocation();
    const FVector Aim = PointerController->GetForwardVector();
    const FTransform Quad = VrMenuLayer->GetComponentTransform();
    const FVector O = Quad.InverseTransformPosition(Eye), D = Quad.InverseTransformVector(Aim);
    const FVector2D Size = VrMenuLayer->GetQuadSize();
    double LengthCm = 260.0;
    if (D.X > 0.05)
    {
        const FVector At = O - D * (O.X / D.X);
        const FVector2D Uv(0.5 + At.Y / Size.X, 0.5 - At.Z / Size.Y);
        if (O.X < 0.0 && Uv.X >= 0.0 && Uv.X <= 1.0 && Uv.Y >= 0.0 && Uv.Y <= 1.0)
        {
            VrPointer = Uv;
            LengthCm = -O.X / D.X;
        }
    }
    if (VrPointer.X < 0.0 && bIntroPageOpen && !bSitePage && !bMenuHelpPage && bRegionMapShown && IsValid(RegionMap))
    {
        // The pin nearest to the beam, within 4 degrees.
        double Best = FMath::Cos(FMath::DegreesToRadians(4.0));
        for (int32 I = 0; I < AvailableSites.Num(); ++I)
        {
            const FVector To = RegionMap->GetPinTopCm(I) - Eye;
            const double Cos = FVector::DotProduct(To.GetSafeNormal(), Aim);
            if (Cos > Best && FWindSimSiteOption::PlaceHead(AvailableSites, I) == I)
            {
                Best = Cos;
                VrPointedSite = I;
                LengthCm = To.Size();
            }
        }
    }
    // The engine cylinder is 100 cm high and wide, along z.
    PointerBeam->SetRelativeLocationAndRotation(FVector(0.5 * LengthCm, 0.0, 0.0), FRotator(90.0, 0.0, 0.0));
    PointerBeam->SetRelativeScale3D(FVector(VrPointedSite != INDEX_NONE ? 0.008 : 0.004, VrPointedSite != INDEX_NONE ? 0.008 : 0.004, 0.01 * LengthCm));
    if (VrPointer.X >= 0.0) HoverPageAt(VrPointer);
    if (FVector2D::Distance(Before, VrPointer) > 0.002 && VrMenuRedrawTimer > 0.03f) bVrMenuDirty = true;
}

bool AWindSimFlightPawn::PressVrPointer()
{
    if (!bHmdWasActive) return false;
    if (VrPointedSite != INDEX_NONE)
    {
        FWindSimHit Pin;
        Pin.Kind = EWindSimHit::Site;
        Pin.Index = VrPointedSite;
        HandlePageHit(Pin);
        return true;
    }
    if (VrPointer.X < 0.0) return false;
    PressPageAt(VrPointer);
    return true; // Beside the rows nothing happens: a row far from the beam must not start a flight
}

FString AWindSimFlightPawn::GetDescentText(bool bVr) const
{
    const FWindSimTelemetry& T = SessionAdapter.GetTelemetry();
    if (T.FlightPhase != EWindSimFlightPhase::Airborne || T.BigEars < 0.3f || SessionAdapter.IsReplaying()) return FString();
    FString Text = WsTr(TEXT("OREILLES"), TEXT("EARS"));
    if (T.AppliedSpeedBar > 0.3f) Text += WsTr(TEXT(" + ACCELERATEUR"), TEXT(" + SPEED BAR"));
    if (FMath::Abs(T.AppliedWeightShift) > 0.3f) Text += T.AppliedWeightShift < 0.0f ? WsTr(TEXT(" + SELLETTE GAUCHE"), TEXT(" + LEAN LEFT")) : WsTr(TEXT(" + SELLETTE DROITE"), TEXT(" + LEAN RIGHT"));
    if (EarsButton.bLatched) Text += bVr ? WsTr(TEXT("  |  A : rouvrir"), TEXT("  |  A: open again")) : WsTr(TEXT("  |  [Pg Suiv] ou LB : rouvrir"), TEXT("  |  [Page Down] or LB: open again"));
    return Text;
}
