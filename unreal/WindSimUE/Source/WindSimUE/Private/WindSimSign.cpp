#include "WindSimSign.h"

#include "Components/TextRenderComponent.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

void FWindSimSign::Create(AActor& Owner, const FColor& BoardColor)
{
    Label = NewObject<UTextRenderComponent>(&Owner);
    Label->SetupAttachment(Owner.GetRootComponent());
    Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Label->SetCastShadow(false);
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetVerticalAlignment(EVRTA_TextBottom);
    Label->SetTextRenderColor(FColor::White);

    // One metre square in the plane of the name, seen from both sides.
    Board = NewObject<UProceduralMeshComponent>(&Owner);
    Board->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Board->SetCastShadow(false);
    Board->bUseAsyncCooking = false;
    Board->SetupAttachment(Label);
    TArray<FVector> Normals;
    TArray<FColor> Colors;
    Normals.Init(FVector::ForwardVector, 4);
    Colors.Init(BoardColor, 4);
    TArray<FVector2D> UV;
    UV.Init(FVector2D::ZeroVector, 4);
    Board->CreateMeshSection(0, {{0.0, 50.0, -50.0}, {0.0, -50.0, -50.0}, {0.0, -50.0, 50.0}, {0.0, 50.0, 50.0}},
                             {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2}, Normals, UV, Colors, TArray<FProcMeshTangent>(), false);
    if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(
            nullptr, TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor.M_ProvenceVertexColor")))
    {
        Board->SetMaterial(0, Material);
    }
    if (Owner.GetWorld() != nullptr)
    {
        Label->RegisterComponent();
        Board->RegisterComponent();
    }
    Hide();
}

void FWindSimSign::Destroy()
{
    if (IsValid(Board)) Board->DestroyComponent();
    if (IsValid(Label)) Label->DestroyComponent();
    Board = nullptr;
    Label = nullptr;
    Shown.Reset();
    bShown = false;
}

void FWindSimSign::Show(const FString& Text, const FVector& AtUeCm, const FVector& EyeUeCm, double LetterCm)
{
    if (!IsValid(Label)) return;
    if (Shown != Text)
    {
        Shown = Text;
        Label->SetText(FText::FromString(Text));
    }
    Label->SetWorldSize(static_cast<float>(LetterCm));
    Label->SetWorldLocationAndRotation(AtUeCm, FRotator(0.0, (EyeUeCm - AtUeCm).Rotation().Yaw, 0.0));
    const FVector Size = Label->GetTextLocalSize();
    const double Margin = 0.35 * LetterCm;
    Board->SetRelativeLocation(FVector(-0.1 * LetterCm, 0.0, 0.5 * Size.Z));
    Board->SetRelativeScale3D(FVector(1.0, FMath::Max(Size.Y + Margin, 1.0) / 100.0, FMath::Max(Size.Z + Margin, 1.0) / 100.0));
    Label->SetVisibility(true, true);
    bShown = true;
}

void FWindSimSign::Hide()
{
    if (IsValid(Label)) Label->SetVisibility(false, true);
    bShown = false;
}

FString FWindSimSign::Distance(double Metres)
{
    return Metres < 1000.0 ? FString::Printf(TEXT("%d m"), FMath::RoundToInt32(Metres / 10.0) * 10)
                           : FString::Printf(TEXT("%.1f km"), Metres / 1000.0);
}
