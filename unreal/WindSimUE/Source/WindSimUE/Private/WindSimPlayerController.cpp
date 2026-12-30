#include "WindSimPlayerController.h"

#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "InputCoreTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "WindSimFlightPawn.h"
#include "WindSimHUD.h"
#include "WindSimUE.h"
#include "WindSimVrControls.h"

void AWindSimPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();

    if (InputComponent != nullptr)
    {
        InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AWindSimPlayerController::HandleQuit);
        InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AWindSimPlayerController::HandleRestartOrRecenter);
        InputComponent->BindKey(EKeys::N, IE_Pressed, this, &AWindSimPlayerController::HandleToggleStartMode);
        InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AWindSimPlayerController::HandleToggleFullscreen);
        InputComponent->BindKey(EKeys::W, IE_Pressed, this, &AWindSimPlayerController::HandleToggleWindMode);
        InputComponent->BindKey(EKeys::O, IE_Pressed, this, &AWindSimPlayerController::HandleToggleOverlay);
        InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AWindSimPlayerController::HandleToggleHud);
        InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AWindSimPlayerController::HandleToggleSportMode);
        InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AWindSimPlayerController::HandleToggleMute);
        InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AWindSimPlayerController::HandleRecenterLookAndVr);
        InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AWindSimPlayerController::HandleCycleQualityProfile);
        InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AWindSimPlayerController::HandleToggleVignette);
        InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AWindSimPlayerController::HandleToggleStabilizedHorizon);
        InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AWindSimPlayerController::HandleToggleSeatedMode);
        InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AWindSimPlayerController::HandleToggleHeadsetLean);
        InputComponent->BindKey(EKeys::U, IE_Pressed, this, &AWindSimPlayerController::HandleCycleGlider);
        InputComponent->BindKey(EKeys::J, IE_Pressed, this, &AWindSimPlayerController::HandleCycleHarness);
        InputComponent->BindKey(EKeys::X, IE_Pressed, this, &AWindSimPlayerController::HandleToggleCameraView);
        InputComponent->BindKey(EKeys::F2, IE_Pressed, this, &AWindSimPlayerController::HandleToggleCameraView);
        InputComponent->BindKey(EKeys::F3, IE_Pressed, this, &AWindSimPlayerController::HandleCycleVarioZoom);
        InputComponent->BindKey(EKeys::PageUp, IE_Pressed, this, &AWindSimPlayerController::HandleCycleVarioZoom);
        InputComponent->BindKey(EKeys::Y, IE_Pressed, this, &AWindSimPlayerController::HandleToggleAerology);
        InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AWindSimPlayerController::HandleToggleMenu);
        InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AWindSimPlayerController::HandleToggleMenu);
        InputComponent->BindKey(EKeys::Up, IE_Pressed, this, &AWindSimPlayerController::HandleMenuUp);
        InputComponent->BindKey(EKeys::Down, IE_Pressed, this, &AWindSimPlayerController::HandleMenuDown);
        InputComponent->BindKey(EKeys::Left, IE_Pressed, this, &AWindSimPlayerController::HandleMenuLeft);
        InputComponent->BindKey(EKeys::Right, IE_Pressed, this, &AWindSimPlayerController::HandleMenuRight);
        InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AWindSimPlayerController::HandleMenuActivate);
        {
            FInputKeyBinding& SpaceQuick = InputComponent->BindKey(
                EKeys::SpaceBar, IE_Pressed, this, &AWindSimPlayerController::HandleIntroQuickLaunch);
            SpaceQuick.bConsumeInput = false;
        }
        InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AWindSimPlayerController::HandleMenuClick);

        // Gamepad menu & quick actions
        InputComponent->BindKey(EKeys::Gamepad_DPad_Up, IE_Pressed, this, &AWindSimPlayerController::HandleMenuUp);
        InputComponent->BindKey(EKeys::Gamepad_DPad_Down, IE_Pressed, this, &AWindSimPlayerController::HandleMenuDown);
        InputComponent->BindKey(EKeys::Gamepad_DPad_Left, IE_Pressed, this, &AWindSimPlayerController::HandleMenuLeft);
        InputComponent->BindKey(EKeys::Gamepad_DPad_Right, IE_Pressed, this, &AWindSimPlayerController::HandleMenuRight);
        InputComponent->BindKey(EKeys::Gamepad_FaceButton_Bottom, IE_Pressed, this, &AWindSimPlayerController::HandleMenuActivate);
        InputComponent->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Pressed, this, &AWindSimPlayerController::HandleMenuBack);
        InputComponent->BindKey(EKeys::Gamepad_FaceButton_Top, IE_Pressed, this, &AWindSimPlayerController::HandleToggleCameraView);
        InputComponent->BindKey(EKeys::Gamepad_Special_Right, IE_Pressed, this, &AWindSimPlayerController::HandleToggleMenu);

        // OpenXR controller quick actions (Oculus Touch, Valve Index, HTC Vive, Windows Mixed Reality)
        auto BindAll = [this](const TArray<FKey>& Keys, void (AWindSimPlayerController::*Handler)())
        {
            for (const FKey& Key : Keys)
            {
                InputComponent->BindKey(Key, IE_Pressed, this, Handler);
            }
        };
        BindAll(FWindSimOpenXrInput::MenuActivateKeys(), &AWindSimPlayerController::HandleMenuActivate);
        BindAll(FWindSimOpenXrInput::RightBackOrMenuKeys(), &AWindSimPlayerController::HandleRightBClick);
        BindAll(FWindSimOpenXrInput::ToggleOverlayKeys(), &AWindSimPlayerController::HandleToggleOverlay);
        BindAll(FWindSimOpenXrInput::RecenterKeys(), &AWindSimPlayerController::HandleRecenterLookAndVr);
        BindAll(FWindSimOpenXrInput::VarioZoomKeys(), &AWindSimPlayerController::HandleCycleVarioZoom);
        BindAll(FWindSimOpenXrInput::CameraViewKeys(), &AWindSimPlayerController::HandleToggleCameraView);
        BindAll(FWindSimOpenXrInput::FlightMenuKeys(), &AWindSimPlayerController::HandleToggleMenu);
        InputComponent->BindKey(EKeys::Gamepad_Special_Left, IE_Pressed, this, &AWindSimPlayerController::HandleToggleMenu);
    }
}

void AWindSimPlayerController::HandleQuit()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionCloseMenu();
            return;
        }
    }
    UE_LOG(LogWindSimUE, Log, TEXT("Quit requested via Esc key"));
    UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void AWindSimPlayerController::HandleRestartOrRecenter()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsIntroPageOpen() && !FlightPawn->IsMenuHelpPageOpen() && !FlightPawn->IsMenuAerologyPageOpen())
        {
            FlightPawn->ActionResetIntroDefaults();
            return;
        }
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionCloseMenu();
            return;
        }
        FlightPawn->ActionRestartSession();
        return;
    }

    // P0 smoke test fallback: recenter VR
    HandleRecenterLookAndVr();
}

void AWindSimPlayerController::HandleMenuBack()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionCloseMenu();
        }
    }
}

void AWindSimPlayerController::HandleToggleStartMode()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleStartMode();
        }
    }
}

void AWindSimPlayerController::HandleRecenterLookAndVr()
{
    UE_LOG(LogWindSimUE, Log, TEXT("Recenter look & VR requested"));
    UHeadMountedDisplayFunctionLibrary::ResetOrientationAndPosition(
        0.0f, EOrientPositionSelector::OrientationAndPosition);
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        FlightPawn->ActionRecenterLook();
    }
    if (AWindSimHUD* WindHud = Cast<AWindSimHUD>(GetHUD()))
    {
        WindHud->RequestRepositionVrPanel();
    }
}

void AWindSimPlayerController::HandleToggleWindMode()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleWindMode();
        }
    }
}

void AWindSimPlayerController::HandleToggleOverlay()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionTogglePathOverlay();
        }
    }
}

void AWindSimPlayerController::HandleToggleHud()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            return;
        }
        FlightPawn->ActionToggleVrFlightDeck();
    }
    if (AWindSimHUD* WindHud = Cast<AWindSimHUD>(GetHUD()))
    {
        WindHud->ToggleTelemetryHud();
    }
}

void AWindSimPlayerController::HandleToggleSportMode()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleSportMode();
        }
    }
}

void AWindSimPlayerController::HandleToggleMute()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleMuteAudio();
        }
    }
}

void AWindSimPlayerController::HandleCycleQualityProfile()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionCycleQualityProfile();
        }
    }
}

void AWindSimPlayerController::HandleToggleVignette()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleDynamicVignette();
        }
    }
}

void AWindSimPlayerController::HandleToggleStabilizedHorizon()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleStabilizedHorizon();
        }
    }
}

void AWindSimPlayerController::HandleToggleSeatedMode()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleSeatedMode();
        }
    }
}

void AWindSimPlayerController::HandleToggleHeadsetLean()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleHeadsetLean();
        }
    }
}

void AWindSimPlayerController::HandleCycleGlider()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionCycleGlider();
        }
    }
}

void AWindSimPlayerController::HandleCycleHarness()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionCycleHarness();
        }
    }
}

void AWindSimPlayerController::HandleToggleCameraView()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleCameraView();
        }
    }
}

void AWindSimPlayerController::HandleToggleAerology()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionToggleAerology();
        }
    }
}

void AWindSimPlayerController::HandleCycleVarioZoom()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (!FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionCycleVarioZoom();
        }
    }
}

void AWindSimPlayerController::HandleToggleMenu()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        FlightPawn->ActionToggleMenu();
    }
}

void AWindSimPlayerController::HandleMenuUp()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionMenuNavigate(-1);
        }
    }
}

void AWindSimPlayerController::HandleMenuDown()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionMenuNavigate(1);
        }
    }
}

void AWindSimPlayerController::HandleMenuLeft()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionMenuAdjust(-1);
        }
    }
}

void AWindSimPlayerController::HandleMenuRight()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionMenuAdjust(1);
        }
    }
}

void AWindSimPlayerController::HandleMenuActivate()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if (FlightPawn->IsMenuOpen())
        {
            FlightPawn->ActionMenuActivate();
        }
    }
}

void AWindSimPlayerController::HandleIntroQuickLaunch()
{
    if (AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn()))
    {
        if ((FlightPawn->IsSitePageOpen() || (FlightPawn->IsIntroPageOpen() && !FlightPawn->IsWholeMapShown())) && !FlightPawn->IsMenuHelpPageOpen() && !FlightPawn->IsMenuAerologyPageOpen())
        {
            FlightPawn->ActionLaunchFromIntro();
        }
    }
}

void AWindSimPlayerController::HandleRightBClick()
{
    AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn());
    if (FlightPawn == nullptr)
    {
        HandleRecenterLookAndVr(); // P0 smoke test
    }
    else if (FlightPawn->IsMenuOpen())
    {
        FlightPawn->ActionCloseMenu(); // back, or resume the flight
    }
    else
    {
        FlightPawn->ActionToggleMenu();
    }
}

void AWindSimPlayerController::HandleMenuClick()
{
    AWindSimFlightPawn* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn());
    AWindSimHUD* WindHud = Cast<AWindSimHUD>(GetHUD());
    if (FlightPawn == nullptr || WindHud == nullptr || !FlightPawn->IsMenuOpen())
    {
        return;
    }

    float MouseX = 0.0f;
    float MouseY = 0.0f;
    if (GetMousePosition(MouseX, MouseY))
    {
        WindHud->HandleMenuClick(FlightPawn, MouseX, MouseY);
    }
}

void AWindSimPlayerController::HandleToggleFullscreen()
{
    if (GEngine == nullptr)
    {
        return;
    }
    if (UGameUserSettings* Settings = GEngine->GetGameUserSettings())
    {
        const EWindowMode::Type Current = Settings->GetFullscreenMode();
        const EWindowMode::Type Next =
            (Current == EWindowMode::Windowed) ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed;
        Settings->SetFullscreenMode(Next);
        if (Next == EWindowMode::WindowedFullscreen) Settings->SetScreenResolution(Settings->GetDesktopResolution());
        Settings->ApplyResolutionSettings(false);
        if (auto* FlightPawn = Cast<AWindSimFlightPawn>(GetPawn())) FlightPawn->SetFullScreenPreference(Next != EWindowMode::Windowed);
        UE_LOG(LogWindSimUE, Log, TEXT("Toggled window mode via F key (mode=%d)"), static_cast<int32>(Next));
    }
}
