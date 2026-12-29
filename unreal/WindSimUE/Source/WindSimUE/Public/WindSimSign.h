#pragma once

#include "CoreMinimal.h"
#include "WindSimSign.generated.h"

class UProceduralMeshComponent;
class UTextRenderComponent;

/**
 * A name in the air on a dark board, turned to the eye. Shared by the places, the thermals and the way
 * to fly, so that everything drawn in the world can say what it is.
 */
USTRUCT()
struct FWindSimSign
{
    GENERATED_BODY()

    void Create(AActor& Owner, const FColor& BoardColor);
    void Destroy();
    /** `<br>` starts a new line. The bottom of the text stands at AtUeCm. */
    void Show(const FString& Text, const FVector& AtUeCm, const FVector& EyeUeCm, double LetterCm);
    void Hide();
    bool IsCreated() const { return Label != nullptr; }
    bool IsShown() const { return bShown; }
    const FString& GetText() const { return Shown; }
    /** Letters that keep their size to the eye. */
    static double LetterFor(const FVector& AtUeCm, const FVector& EyeUeCm) { return FMath::Max(80.0, 0.024 * FVector::Dist(AtUeCm, EyeUeCm)); }
    /** A distance as it is written on the signs. */
    static FString Distance(double Metres);

private:
    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> Label = nullptr;
    /** Behind the name, so that it reads against the sky and the ground. */
    UPROPERTY(Transient)
    TObjectPtr<UProceduralMeshComponent> Board = nullptr;
    FString Shown;
    bool bShown = false;
};
