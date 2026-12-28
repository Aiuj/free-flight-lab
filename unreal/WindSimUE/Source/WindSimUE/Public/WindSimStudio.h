#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WindSimEquipmentLibrary.h"
#include "WindSimStudio.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTextureRenderTarget2D;
class UWindSimCanopyComponent;
class UWindSimHarnessComponent;
enum class EWindSimPilotGender : uint8;
namespace WindSimGear
{
    struct FMeshBuf;
}

/** What stands in the studio. */
enum class EWindSimStudioSubject : uint8
{
    None,
    Pilot,   // The chosen wing, harness and pilot
    Touch,   // Both Quest controllers
    Gamepad
};

/** Part of the pilot and wing that the camera shows. */
enum class EWindSimStudioFocus : uint8
{
    Whole,
    Wing,
    Pilot
};

/**
 * A small photo studio for the menu pages (ADR-0030): real 3D models, filmed into a picture that the
 * pages draw on the screen and in the headset. Only its own camera sees it. Visual only: it never
 * reads or changes the simulation.
 */
UCLASS()
class WINDSIMUE_API AWindSimStudio : public AActor
{
    GENERATED_BODY()

public:
    AWindSimStudio();

    void Show(EWindSimStudioSubject NewSubject);
    EWindSimStudioSubject GetSubject() const { return Subject; }
    void SetFocus(EWindSimStudioFocus NewFocus) { Focus = NewFocus; }
    /** Dresses the model. Does nothing when it already wears this. */
    void SetEquipment(const FWindSimGliderVisualSpec& Wing, const FWindSimHarnessSpec& Harness, EWindSimPilotGender Gender);
    /** Width over height of the place for the picture on the page. */
    void SetAspect(float NewAspect);
    /** The player turns the model by hand (degrees). */
    void Turn(float YawDeg, float PitchDeg);
    void Advance(float DeltaSeconds);
    /** Takes the picture of this frame. */
    void Film();

    UTextureRenderTarget2D* GetPicture() const { return Picture; }
    /**
     * Where each control of WindSimPages::GetControls lies in the picture, in [0, 1] from the top left.
     * Empty for the pilot.
     */
    TArray<FVector2D> GetControlPoints() const;
    /** Letters printed on the buttons, in the picture. */
    TArray<TPair<FString, FVector2D>> GetButtonNames() const;

    /** Points on the models, in the order of WindSimPages::GetControls (cm on the real object). */
    static TArray<FVector> GetTouchPointsCm();
    static TArray<FVector> GetGamepadPointsCm();

private:
    FVector2D ToPicture(const FVector& WorldCm) const;
    void BuildGamepad();
    void BuildTouch();
    /** Puts the shapes on the mesh, in smooth plastic. */
    void Moulded(UProceduralMeshComponent* Mesh, TConstArrayView<WindSimGear::FMeshBuf*> Bufs);
    void DressForStudio();

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> PilotFrame = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UWindSimCanopyComponent> Canopy = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UWindSimHarnessComponent> Harness = nullptr;
    /** Left and right controller, each turning around its own middle. */
    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> TouchPivot[2];
    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> TouchMesh[2];
    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> GamepadMesh = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Backdrop = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> Camera = nullptr;
    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> Picture = nullptr;

    EWindSimStudioSubject Subject = EWindSimStudioSubject::None;
    EWindSimStudioFocus Focus = EWindSimStudioFocus::Whole;
    FString WingId;
    FString HarnessId;
    int32 GenderShown = INDEX_NONE;
    float Aspect = 1.0f;
    float AgeS = 0.0f;
    float SinceTurnedS = 1000.0f;
    float YawDeg = 0.0f;
    float PitchDeg = 0.0f;
    double FocusUpCm = 280.0;
    double SizeCm = 1050.0;
    bool bJump = true; // No glide on the first picture of a subject
};
