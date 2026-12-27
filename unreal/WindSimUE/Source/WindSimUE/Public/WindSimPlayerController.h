#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "WindSimPlayerController.generated.h"

UCLASS()
class WINDSIMUE_API AWindSimPlayerController : public APlayerController
{
    GENERATED_BODY()

protected:
    virtual void SetupInputComponent() override;

private:
    void HandleQuit();
    void HandleRestartOrRecenter();
    void HandleToggleStartMode();
    void HandleToggleFullscreen();
    void HandleToggleWindMode();
    void HandleToggleOverlay();
    void HandleToggleHud();
    void HandleToggleSportMode();
    void HandleToggleMute();
    void HandleRecenterLookAndVr();
    void HandleCycleQualityProfile();
    void HandleToggleVignette();
    void HandleToggleStabilizedHorizon();
    void HandleToggleSeatedMode();
    void HandleToggleHeadsetLean();
    void HandleCycleGlider();
    void HandleCycleHarness();
    void HandleToggleCameraView();
    void HandleToggleAerology();
    void HandleCycleVarioZoom();
    void HandleToggleMenu();
    void HandleMenuUp();
    void HandleMenuDown();
    void HandleMenuLeft();
    void HandleMenuRight();
    void HandleMenuActivate();
    void HandleMenuBack();
    void HandleIntroQuickLaunch();
    void HandleRightBClick();
    void HandleMenuClick();
};
