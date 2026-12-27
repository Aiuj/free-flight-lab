#include "WindSimEditorLibrary.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/AssetUserData.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/Texture2D.h"
#include "Animation/Skeleton.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPreSkinnedNormal.h"
#include "Materials/MaterialExpressionPreSkinnedPosition.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionVertexInterpolator.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Misc/PackageName.h"
#include "ReferenceSkeleton.h"
#include "UObject/SavePackage.h"
#include "WindSimPilotRig.h"
#include "WindSimUE.h"

namespace
{
    const TCHAR* const PilotFolder = TEXT("/Game/Generated/Pilot/");

    bool SavePilotAsset(UObject* Asset)
    {
        FAssetRegistryModule::AssetCreated(Asset);
        Asset->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        const FString Name = Asset->GetPackage()->GetName();
        return UPackage::SavePackage(
            Asset->GetPackage(), Asset,
            *FPackageName::LongPackageNameToFilename(Name, FPackageName::GetAssetPackageExtension()), Args);
    }

    UPackage* PilotPackage(const FString& Name)
    {
        UPackage* Package = CreatePackage(*(PilotFolder + Name));
        Package->FullyLoad();
        return Package;
    }

    FVector RefBonePos(const FReferenceSkeleton& Skeleton, const TCHAR* Bone)
    {
        FTransform Xf = FTransform::Identity;
        for (int32 B = Skeleton.FindBoneIndex(FName(Bone)); B != INDEX_NONE; B = Skeleton.GetParentIndex(B))
        {
            Xf *= Skeleton.GetRefBonePose()[B];
        }
        return Xf.GetLocation();
    }

    /** Tileable cloth normal map: soft folds with a fine weave. */
    UTexture2D* CreateClothNormal()
    {
        constexpr int32 Size = 512;
        TArray<float> Height;
        Height.SetNumUninitialized(Size * Size);
        for (int32 Y = 0; Y < Size; ++Y)
        {
            for (int32 X = 0; X < Size; ++X)
            {
                const float U = UE_TWO_PI * X / Size;
                const float V = UE_TWO_PI * Y / Size;
                const float Warp = 1.3f * FMath::Sin(2 * U + V) + 0.9f * FMath::Sin(3 * V - U + 1.7f);
                const float Folds = FMath::Pow(0.5f + 0.5f * FMath::Sin(3 * V + 2 * U + Warp), 3.0f) +
                                    0.6f * FMath::Pow(0.5f + 0.5f * FMath::Sin(5 * V - 3 * U - 1.4f * Warp), 4.0f);
                const float Weave = 0.012f * (FMath::Sin(128 * U) + FMath::Sin(128 * V));
                Height[Y * Size + X] = 3.0f * Folds + Weave * 8.0f;
            }
        }
        TArray<uint8> Bgra;
        Bgra.SetNumUninitialized(Size * Size * 4);
        const auto At = [&Height](int32 X, int32 Y) { return Height[(Y & (Size - 1)) * Size + (X & (Size - 1))]; };
        for (int32 Y = 0; Y < Size; ++Y)
        {
            for (int32 X = 0; X < Size; ++X)
            {
                const FVector N = FVector(At(X - 1, Y) - At(X + 1, Y), At(X, Y - 1) - At(X, Y + 1), 2.0f).GetSafeNormal();
                uint8* Px = &Bgra[(Y * Size + X) * 4];
                Px[0] = static_cast<uint8>((N.Z * 0.5 + 0.5) * 255);
                Px[1] = static_cast<uint8>((N.Y * 0.5 + 0.5) * 255);
                Px[2] = static_cast<uint8>((N.X * 0.5 + 0.5) * 255);
                Px[3] = 255;
            }
        }
        auto* Tex = NewObject<UTexture2D>(PilotPackage(TEXT("T_PilotCloth_Normal")), TEXT("T_PilotCloth_Normal"),
                                          RF_Public | RF_Standalone);
        Tex->Source.Init(Size, Size, 1, 1, TSF_BGRA8, Bgra.GetData());
        Tex->SRGB = false;
        Tex->CompressionSettings = TC_Normalmap;
        Tex->LODGroup = TEXTUREGROUP_CharacterNormalMap;
        Tex->PostEditChange();
        return SavePilotAsset(Tex) ? Tex : nullptr;
    }

    /**
     * Flight suit drawn on a bare humanoid body. The mesh is pushed out along its normals to the
     * thickness of the garment, and the regions come from the reference pose, so no clothing mesh
     * or painted mask is needed.
     */
    UMaterial* CreateSuitMaterial(const FString& Name, const FReferenceSkeleton& Skeleton, UTexture2D* Cloth, bool bFemale)
    {
        const FVector Shoulder = RefBonePos(Skeleton, TEXT("upperarm_l"));
        const FVector Elbow = RefBonePos(Skeleton, TEXT("lowerarm_l"));
        const FVector Wrist = RefBonePos(Skeleton, TEXT("hand_l"));
        const FVector Pelvis = RefBonePos(Skeleton, TEXT("pelvis"));
        const FVector Knee = RefBonePos(Skeleton, TEXT("calf_l"));
        const FVector Neck = RefBonePos(Skeleton, TEXT("neck_01"));
        const FVector2D ArmDir =
            FVector2D(FMath::Abs(Wrist.X) - FMath::Abs(Elbow.X), Wrist.Z - Elbow.Z).GetSafeNormal();

        auto* Mat = NewObject<UMaterial>(PilotPackage(Name), *Name, RF_Public | RF_Standalone);
        Mat->SetUsageByFlag(MATUSAGE_SkeletalMesh, true);
        Mat->TwoSided = true;
        const auto Add = [Mat](auto* Node) { Mat->GetExpressionCollection().AddExpression(Node); return Node; };
        const auto Input = [](UMaterialExpressionCustom* Node, const TCHAR* InName, UMaterialExpression* Source) {
            FCustomInput& In = Node->Inputs.AddDefaulted_GetRef();
            In.InputName = InName;
            In.Input.Expression = Source;
        };
        // Shared by the vertex and the pixel code. +Y is the front of the body, Z is up.
        const FString Regions = FString::Printf(
            TEXT("float ax = abs(p.x);\n")
            TEXT("float along = dot(float2(ax, p.z) - float2(%.2f, %.2f), float2(%.4f, %.4f));\n") // cm past the wrist
            TEXT("bool arm = ax > %.2f && p.z < %.2f;\n")
            TEXT("bool glove = arm && along > -4.5;\n")
            TEXT("bool pants = !arm && p.z < %.2f;\n")
            TEXT("float kneeZ = %.2f; float shoulderZ = %.2f; float collarZ = %.2f;\n"),
            FMath::Abs(Wrist.X), Wrist.Z, ArmDir.X, ArmDir.Y, FMath::Abs(Shoulder.X) + 5.0, Shoulder.Z + 6.0, Pelvis.Z + 1.0,
            Knee.Z, Shoulder.Z, Neck.Z);

        auto* Position = Add(NewObject<UMaterialExpressionPreSkinnedPosition>(Mat));
        auto* Offset = Add(NewObject<UMaterialExpressionCustom>(Mat));
        Offset->Description = TEXT("GarmentThickness");
        Offset->OutputType = CMOT_Float3;
        Offset->Code = Regions + TEXT(
            // The gauntlet overlaps the sleeve. Padding covers the knuckles.
            "float t = !glove ? (pants ? 2.3 : 1.7) : along < 1.0 ? 1.0 : 0.30;\n"
            "if (glove && rest.z > 0.35) t += 0.45 * smoothstep(1.6, 0.0, abs(along - 8.2));\n"
            "if (arm && !glove) t += 0.35 * sin(along * 1.1 + p.y * 0.35) * smoothstep(-34.0, -20.0, along);\n"
            "if (!glove) t += 0.4 * sin(p.z * 0.55 + p.x * 0.3) * sin(p.y * 0.4 + p.z * 0.21);\n"
            "if (p.z > collarZ - 2.0) t = 0.6;\n"
            "return n * t;");
        Offset->Inputs.Empty();
        Input(Offset, TEXT("p"), Position);
        Input(Offset, TEXT("rest"), Add(NewObject<UMaterialExpressionPreSkinnedNormal>(Mat)));
        Input(Offset, TEXT("n"), Add(NewObject<UMaterialExpressionVertexNormalWS>(Mat)));

        auto* PixelPosition = Add(NewObject<UMaterialExpressionVertexInterpolator>(Mat));
        PixelPosition->Input.Expression = Position;
        auto* Color = Add(NewObject<UMaterialExpressionCustom>(Mat));
        Color->Description = TEXT("SuitColour");
        Color->OutputType = CMOT_Float3;
        Color->Code = Regions + (bFemale
            ? TEXT("float3 main = float3(0.013, 0.115, 0.165), panel = float3(0.030, 0.21, 0.27), trim = float3(0.85, 0.11, 0.19);\n")
            : TEXT("float3 main = float3(0.020, 0.028, 0.050), panel = float3(0.036, 0.050, 0.082), trim = float3(0.78, 0.09, 0.03);\n"));
        Color->Code += TEXT(
            "float3 c = main;\n"
            "if (glove) {\n"
            // Back of the hand in grey stretch cloth, leather elsewhere, tab and edging on the gauntlet.
            "  bool back = n.z > 0.25;\n"
            "  c = back ? float3(0.040, 0.043, 0.049) : float3(0.022, 0.020, 0.019);\n"
            "  if (abs(along - 8.2) < 1.5 && back) c = float3(0.013, 0.013, 0.015);\n"
            "  if (abs(abs(along - 8.2) - 1.7) < 0.14 && back) c = trim * 0.55;\n"
            "  if (along > 14.5) c = float3(0.016, 0.015, 0.015);\n"
            "  if (along < 1.2) c = float3(0.030, 0.031, 0.036);\n"
            "  if (along > -2.4 && along < -0.6) c = float3(0.014, 0.014, 0.016);\n"
            "  if (along < -4.0) c = trim;\n"
            "}\n"
            "else if (pants) c = (abs(p.z - kneeZ) < 8.0 && p.y > 0.0) ? float3(0.010, 0.010, 0.012) : float3(0.026, 0.027, 0.032);\n"
            "else {\n"
            "  if (p.z > shoulderZ - 9.0) c = panel;\n"
            "  if (!arm && abs(p.z - (shoulderZ - 9.5)) < 0.6) c = trim;\n"
            // Lighter forearm panel, darker cuff.
            "  if (arm && along > -21.0) c = lerp(main, panel, 0.5);\n"
            "  if (arm && along > -7.5) c = main * 0.7;\n"
            "  if (!arm && p.y > 0.0 && ax < 0.7) c = trim;\n"
            "  if (p.z > collarZ - 2.0) c = panel * 0.6;\n"
            "}\n"
            "return c;");
        Color->Inputs.Empty();
        Input(Color, TEXT("p"), PixelPosition);
        auto* PixelNormal = Add(NewObject<UMaterialExpressionVertexInterpolator>(Mat));
        PixelNormal->Input.Expression = Add(NewObject<UMaterialExpressionPreSkinnedNormal>(Mat));
        Input(Color, TEXT("n"), PixelNormal);

        auto* Uv = Add(NewObject<UMaterialExpressionTextureCoordinate>(Mat));
        Uv->UTiling = Uv->VTiling = 3.0f;
        auto* Normal = Add(NewObject<UMaterialExpressionTextureSample>(Mat));
        Normal->Texture = Cloth;
        Normal->SamplerType = SAMPLERTYPE_Normal;
        Normal->Coordinates.Expression = Uv;
        auto* Rough = Add(NewObject<UMaterialExpressionConstant>(Mat));
        Rough->R = 0.78f;
        auto* Spec = Add(NewObject<UMaterialExpressionConstant>(Mat));
        Spec->R = 0.25f;

        UMaterialEditorOnlyData* Data = Mat->GetEditorOnlyData();
        Data->BaseColor.Connect(0, Color);
        Data->Normal.Connect(0, Normal);
        Data->Roughness.Connect(0, Rough);
        Data->Specular.Connect(0, Spec);
        Data->WorldPositionOffset.Connect(0, Offset);
        Mat->PreEditChange(nullptr);
        Mat->PostEditChange();
        return SavePilotAsset(Mat) ? Mat : nullptr;
    }
}
#endif

bool UWindSimEditorLibrary::CreateSuitedPilot(USkeletalMesh* Body, bool bFemale)
{
#if WITH_EDITOR
    if (Body == nullptr || !WindSimPilotRig::IsSupported(*Body))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("CreateSuitedPilot: needs a body with UE humanoid bones"));
        return false;
    }
    const FString Suffix = bFemale ? TEXT("_Female") : TEXT("");
    const FString MeshName = TEXT("SK_SuitPilot") + Suffix;
    UTexture2D* Cloth = CreateClothNormal();
    UMaterial* Suit = CreateSuitMaterial(TEXT("M_PilotSuit") + Suffix, Body->GetRefSkeleton(), Cloth, bFemale);
    USkeletalMesh* Mesh = DuplicateObject<USkeletalMesh>(Body, PilotPackage(MeshName), *MeshName);
    if (Cloth == nullptr || Suit == nullptr || Mesh == nullptr)
    {
        return false;
    }
    Mesh->SetFlags(RF_Public | RF_Standalone);
    Mesh->ClearFlags(RF_Transient);

    // Cut every link to the character tool, so that the game does not need its plugin.
    TArray<UAssetUserData*> UserData;
    if (const TArray<UAssetUserData*>* Existing = Mesh->GetAssetUserDataArray())
    {
        UserData = *Existing;
    }
    for (UAssetUserData* Entry : UserData)
    {
        if (Entry != nullptr)
        {
            Mesh->RemoveUserDataOfClass(Entry->GetClass());
        }
    }
    Mesh->SetPostProcessAnimBlueprint(nullptr);
    Mesh->SetPhysicsAsset(nullptr);
    Mesh->SetDefaultAnimatingRig(nullptr);
    Mesh->SetLODSettings(nullptr);
    auto* Skeleton = NewObject<USkeleton>(PilotPackage(MeshName + TEXT("_Skeleton")), *(MeshName + TEXT("_Skeleton")),
                                          RF_Public | RF_Standalone);
    Skeleton->MergeAllBonesToBoneTree(Mesh);
    Mesh->SetSkeleton(Skeleton);
    TArray<FSkeletalMaterial> Materials = Mesh->GetMaterials();
    for (FSkeletalMaterial& Slot : Materials)
    {
        Slot.MaterialInterface = Suit;
    }
    Mesh->SetMaterials(Materials);
    Mesh->PostEditChange();
    const bool bOk = SavePilotAsset(Skeleton) && SavePilotAsset(Mesh);
    UE_LOG(LogWindSimUE, Log, TEXT("CreateSuitedPilot: %s %s"), *Mesh->GetPathName(), bOk ? TEXT("saved") : TEXT("FAILED"));
    return bOk;
#else
    return false;
#endif
}
