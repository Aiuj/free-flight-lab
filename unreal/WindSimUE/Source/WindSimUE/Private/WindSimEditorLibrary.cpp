#include "WindSimEditorLibrary.h"

#include "WindSimUE.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Landscape.h"
#include "LandscapeEditorUtils.h"
#include "LandscapeInfo.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeProxy.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDistance.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionLandscapeLayerCoords.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionPerInstanceRandom.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshDescription.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#endif

#if WITH_EDITOR
namespace
{
    struct FSimpleMeshBuilder
    {
        TArray<FVector3f> Positions;
        TArray<FColor> Colors;
        TArray<int32> Indices;

        void AddConeFrustum(const FVector3f& BaseCenter, float BottomRadius, float TopRadius,
                            float Height, int32 Sides, const FColor& BottomColor, const FColor& TopColor)
        {
            const int32 BaseIdx = Positions.Num();
            for (int32 i = 0; i < Sides; ++i)
            {
                const float Angle = (2.0f * PI * static_cast<float>(i)) / static_cast<float>(Sides);
                const float C = FMath::Cos(Angle);
                const float S = FMath::Sin(Angle);
                Positions.Add(BaseCenter + FVector3f(BottomRadius * C, BottomRadius * S, 0.0f));
                Colors.Add(BottomColor);
                Positions.Add(BaseCenter + FVector3f(TopRadius * C, TopRadius * S, Height));
                Colors.Add(TopColor);
            }

            const int32 TopCenterIdx = Positions.Num();
            Positions.Add(BaseCenter + FVector3f(0.0f, 0.0f, Height));
            Colors.Add(TopColor);

            for (int32 i = 0; i < Sides; ++i)
            {
                const int32 Next = (i + 1) % Sides;
                const int32 B0 = BaseIdx + i * 2;
                const int32 T0 = B0 + 1;
                const int32 B1 = BaseIdx + Next * 2;
                const int32 T1 = B1 + 1;

                // Outward-facing side quad
                Indices.Add(B0); Indices.Add(T1); Indices.Add(B1);
                Indices.Add(B0); Indices.Add(T0); Indices.Add(T1);

                // Top cap
                Indices.Add(T0); Indices.Add(TopCenterIdx); Indices.Add(T1);
            }
        }

        void AddEllipsoid(const FVector3f& Center, const FVector3f& Radii, int32 LonSegs, int32 LatSegs,
                          const FColor& LowColor, const FColor& HighColor)
        {
            const int32 BaseIdx = Positions.Num();
            for (int32 lat = 0; lat <= LatSegs; ++lat)
            {
                const float V = static_cast<float>(lat) / static_cast<float>(LatSegs);
                const float Phi = -0.5f * PI + V * PI;
                const float CosP = (lat == 0 || lat == LatSegs) ? 0.f : FMath::Cos(Phi);
                const float SinP = FMath::Sin(Phi);

                const FColor RowCol(
                    static_cast<uint8>(FMath::Lerp(static_cast<float>(LowColor.R), static_cast<float>(HighColor.R), V)),
                    static_cast<uint8>(FMath::Lerp(static_cast<float>(LowColor.G), static_cast<float>(HighColor.G), V)),
                    static_cast<uint8>(FMath::Lerp(static_cast<float>(LowColor.B), static_cast<float>(HighColor.B), V)),
                    255);

                const int32 RingSize = (lat == 0 || lat == LatSegs) ? 1 : LonSegs;
                for (int32 lon = 0; lon < RingSize; ++lon)
                {
                    const float Theta = (2.0f * PI * static_cast<float>(lon)) / static_cast<float>(LonSegs);
                    const FVector3f Offset(
                        Radii.X * CosP * FMath::Cos(Theta),
                        Radii.Y * CosP * FMath::Sin(Theta),
                        Radii.Z * SinP);
                    // Vary crown contours and light within each ring. Keep pole vertices coincident.
                    const float Grain = FMath::Sin(Theta * 3.f + lat * 2.3f + Center.X);
                    const float Shade = 0.79f + 0.19f * Grain * CosP;
                    Positions.Add(Center + Offset * (1.f + 0.21f * Grain * CosP));
                    Colors.Add(FColor(RowCol.R * Shade, RowCol.G * Shade, RowCol.B * Shade));
                }
            }

            for (int32 lat = 0; lat < LatSegs; ++lat)
            {
                for (int32 lon = 0; lon < LonSegs; ++lon)
                {
                    const int32 NextLon = (lon + 1) % LonSegs;
                    // Each pole is a single vertex. A full quad there creates a zero-area face.
                    const int32 Upper = BaseIdx + 1 + lat * LonSegs;
                    const int32 Lower = Upper - LonSegs;
                    const int32 I00 = lat == 0 ? BaseIdx : Lower + lon;
                    const int32 I11 = lat == LatSegs - 1 ? Upper : Upper + NextLon;
                    if (lat > 0)
                    {
                        Indices.Add(I00); Indices.Add(I11); Indices.Add(Lower + NextLon);
                    }
                    if (lat < LatSegs - 1)
                    {
                        Indices.Add(I00); Indices.Add(Upper + lon); Indices.Add(I11);
                    }
                }
            }
        }
    };

    bool SaveStaticMeshAsset(const FString& PackagePath, const FString& AssetName,
                             const FSimpleMeshBuilder& Builder, UMaterialInterface* Material)
    {
        UPackage* Package = CreatePackage(*PackagePath);
        if (Package == nullptr)
        {
            return false;
        }
        Package->FullyLoad();

        UStaticMesh* StaticMesh = NewObject<UStaticMesh>(Package, *AssetName, RF_Public | RF_Standalone);
        if (StaticMesh == nullptr)
        {
            return false;
        }

        // Compute smooth outward vertex normals so foliage & rocks receive proper DirectionalLight & SkyLight illumination!
        TArray<FVector3f> AccumNormals;
        AccumNormals.SetNumZeroed(Builder.Positions.Num());
        for (int32 t = 0; t + 2 < Builder.Indices.Num(); t += 3)
        {
            const int32 I0 = Builder.Indices[t + 0];
            const int32 I1 = Builder.Indices[t + 1];
            const int32 I2 = Builder.Indices[t + 2];
            const FVector3f E1 = Builder.Positions[I1] - Builder.Positions[I0];
            const FVector3f E2 = Builder.Positions[I2] - Builder.Positions[I0];
            FVector3f FaceN = FVector3f::CrossProduct(E2, E1);
            if (!FaceN.IsNearlyZero())
            {
                AccumNormals[I0] += FaceN;
                AccumNormals[I1] += FaceN;
                AccumNormals[I2] += FaceN;
            }
        }
        for (int32 i = 0; i < AccumNormals.Num(); ++i)
        {
            if (!AccumNormals[i].Normalize())
            {
                AccumNormals[i] = FVector3f(0.0f, 0.0f, 1.0f);
            }
        }

        FMeshDescription MeshDesc;
        FStaticMeshAttributes Attrs(MeshDesc);
        Attrs.Register();

        TVertexAttributesRef<FVector3f> VertexPositions = Attrs.GetVertexPositions();
        TVertexInstanceAttributesRef<FVector3f> VertexNormals = Attrs.GetVertexInstanceNormals();
        TVertexInstanceAttributesRef<FVector3f> VertexTangents = Attrs.GetVertexInstanceTangents();
        TVertexInstanceAttributesRef<float> VertexBinormalSigns = Attrs.GetVertexInstanceBinormalSigns();
        TVertexInstanceAttributesRef<FVector4f> VertexColors = Attrs.GetVertexInstanceColors();
        TVertexInstanceAttributesRef<FVector2f> VertexUVs = Attrs.GetVertexInstanceUVs();
        VertexUVs.SetNumChannels(1);

        const FPolygonGroupID PolyGroup = MeshDesc.CreatePolygonGroup();
        Attrs.GetPolygonGroupMaterialSlotNames()[PolyGroup] = TEXT("Default");

        TArray<FVertexID> VertexIDs;
        VertexIDs.SetNum(Builder.Positions.Num());
        for (int32 i = 0; i < Builder.Positions.Num(); ++i)
        {
            VertexIDs[i] = MeshDesc.CreateVertex();
            VertexPositions[VertexIDs[i]] = Builder.Positions[i];
        }

        for (int32 t = 0; t + 2 < Builder.Indices.Num(); t += 3)
        {
            const int32 I0 = Builder.Indices[t + 0];
            const int32 I1 = Builder.Indices[t + 1];
            const int32 I2 = Builder.Indices[t + 2];
            if (I0 == I1 || I1 == I2 || I2 == I0)
            {
                continue;
            }

            TArray<FVertexInstanceID> TriInstances;
            TriInstances.Reserve(3);
            const int32 Tri[3] = {I0, I1, I2};
            for (int32 k = 0; k < 3; ++k)
            {
                const int32 Vi = Tri[k];
                const FVertexInstanceID Inst = MeshDesc.CreateVertexInstance(VertexIDs[Vi]);
                const FVector3f N = AccumNormals[Vi];
                FVector3f Tan = FVector3f::CrossProduct(FVector3f(0.0f, 0.0f, 1.0f), N);
                if (!Tan.Normalize())
                {
                    Tan = FVector3f(1.0f, 0.0f, 0.0f);
                }
                VertexNormals[Inst] = N;
                VertexTangents[Inst] = Tan;
                VertexBinormalSigns[Inst] = 1.0f;

                // Match the darker aerial canopy under the P1 directional light.
                const FLinearColor LinCol = FLinearColor(Builder.Colors[Vi]) * 0.42f;
                VertexColors[Inst] = FVector4f(LinCol.R, LinCol.G, LinCol.B, 1.0f);
                VertexUVs.Set(Inst, 0, FVector2f(0.0f, 0.0f));
                TriInstances.Add(Inst);
            }
            MeshDesc.CreatePolygon(PolyGroup, TriInstances);
        }

        if (Material != nullptr)
        {
            StaticMesh->GetStaticMaterials().Add(FStaticMaterial(Material, TEXT("Default")));
        }

        UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
        BuildParams.bBuildSimpleCollision = false;
        BuildParams.bFastBuild = false;
        if (!StaticMesh->BuildFromMeshDescriptions({&MeshDesc}, BuildParams))
        {
            return false;
        }
        StaticMesh->PostEditChange();

        FAssetRegistryModule::AssetCreated(StaticMesh);
        Package->MarkPackageDirty();

        const FString PackageFileName = FPackageName::LongPackageNameToFilename(
            PackagePath, FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        return UPackage::SavePackage(Package, StaticMesh, *PackageFileName, SaveArgs);
    }
}
#endif

bool UWindSimEditorLibrary::GenerateProvenceFoliageMeshes()
{
#if WITH_EDITOR
    // Create a clean matte two-sided VertexColor material WITH bUsedWithInstancedStaticMeshes = true
    // so HISM foliage renders with rich lit Provence colours in packaged builds (never pitch black!).
    UMaterialInterface* VertexColorMat = nullptr;
    {
        const FString MatPkgPath = TEXT("/Game/Generated/Romaniere/M_ProvenceVertexColor");
        UPackage* MatPkg = CreatePackage(*MatPkgPath);
        if (MatPkg != nullptr)
        {
            MatPkg->FullyLoad();
            UMaterial* Mat = NewObject<UMaterial>(MatPkg, TEXT("M_ProvenceVertexColor"), RF_Public | RF_Standalone);
            if (Mat != nullptr)
            {
                Mat->TwoSided = true;
                Mat->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes, true);

                UMaterialExpressionVertexColor* VcExpr = NewObject<UMaterialExpressionVertexColor>(Mat);
                VcExpr->MaterialExpressionEditorX = -300;
                VcExpr->MaterialExpressionEditorY = 0;
                Mat->GetExpressionCollection().AddExpression(VcExpr);

                UMaterialExpressionConstant* RoughExpr = NewObject<UMaterialExpressionConstant>(Mat);
                RoughExpr->R = 0.88f;
                RoughExpr->MaterialExpressionEditorX = -300;
                RoughExpr->MaterialExpressionEditorY = 180;
                Mat->GetExpressionCollection().AddExpression(RoughExpr);

                UMaterialExpressionConstant* SpecExpr = NewObject<UMaterialExpressionConstant>(Mat);
                SpecExpr->R = 0.12f;
                SpecExpr->MaterialExpressionEditorX = -300;
                SpecExpr->MaterialExpressionEditorY = 280;
                Mat->GetExpressionCollection().AddExpression(SpecExpr);

                if (UMaterialEditorOnlyData* EdData = Mat->GetEditorOnlyData())
                {
                    EdData->BaseColor.Connect(0, VcExpr);
                    EdData->Roughness.Connect(0, RoughExpr);
                    EdData->Specular.Connect(0, SpecExpr);
                }

                Mat->PreEditChange(nullptr);
                Mat->PostEditChange();
                FAssetRegistryModule::AssetCreated(Mat);
                MatPkg->MarkPackageDirty();

                const FString MatFileName = FPackageName::LongPackageNameToFilename(
                    MatPkgPath, FPackageName::GetAssetPackageExtension());
                FSavePackageArgs SaveArgs;
                SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
                UPackage::SavePackage(MatPkg, Mat, *MatFileName, SaveArgs);
                VertexColorMat = Mat;
            }
        }
    }

    // Break up the outer canopy with small, uneven clusters at branch tips.
    auto AddCrownClusters = [](FSimpleMeshBuilder& Mesh, float BaseZ, float Depth)
    {
        for (int32 I = 0; I < 11; ++I)
        {
            const float Angle = I * 2.4f;
            const float Radius = 32.f + 6.f * FMath::Sin(I * 1.7f);
            const float Z = BaseZ + Depth * FMath::Cos(I * 1.3f);
            Mesh.AddEllipsoid(FVector3f(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Z),
                              FVector3f(19.f, 18.f, Depth + 6.f), 6, 3,
                              FColor(34, 55, 33), FColor(87, 115, 58));
        }
    };

    // 1. Mediterranean Aleppo Pine (lush umbrella/tiered Provence pine silhouette)
    {
        FSimpleMeshBuilder Pine;
        const FColor BarkLow(96, 72, 52, 255);
        const FColor BarkHigh(118, 90, 66, 255);
        const FColor NeedleDark(48, 86, 44, 255);
        const FColor NeedleMid(66, 112, 54, 255);
        const FColor NeedleSun(94, 138, 68, 255);

        Pine.AddConeFrustum(FVector3f(0.0f, 0.0f, 0.0f), 4.0f, 2.5f, 54.0f, 7, BarkLow, BarkHigh);
        // Full multi-lobe Mediterranean umbrella pine crown
        Pine.AddEllipsoid(FVector3f(0.0f, 0.0f, 62.0f), FVector3f(48.0f, 46.0f, 24.0f), 8, 5, NeedleDark, NeedleMid);
        Pine.AddEllipsoid(FVector3f(22.0f, -14.0f, 72.0f), FVector3f(36.0f, 34.0f, 20.0f), 7, 4, NeedleMid, NeedleSun);
        Pine.AddEllipsoid(FVector3f(-20.0f, 16.0f, 74.0f), FVector3f(34.0f, 36.0f, 20.0f), 7, 4, NeedleMid, NeedleSun);
        Pine.AddEllipsoid(FVector3f(0.0f, 0.0f, 86.0f), FVector3f(34.0f, 32.0f, 16.0f), 7, 4, NeedleMid, NeedleSun);

        AddCrownClusters(Pine, 70.f, 11.f);
        if (!SaveStaticMeshAsset(TEXT("/Game/Generated/Romaniere/Foliage/SM_ProvencePine"),
                                 TEXT("SM_ProvencePine"), Pine, VertexColorMat))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save SM_ProvencePine"));
            return false;
        }
    }

    // 2. Provence Holm Oak (full organic rounded crown)
    {
        FSimpleMeshBuilder Oak;
        Oak.AddConeFrustum(FVector3f(0.0f, 0.0f, 0.0f), 5.0f, 3.0f, 40.0f, 7,
                           FColor(88, 68, 52, 255), FColor(108, 86, 64, 255));
        Oak.AddEllipsoid(FVector3f(0.0f, 0.0f, 64.0f), FVector3f(48.0f, 46.0f, 34.0f), 8, 5,
                         FColor(56, 88, 46, 255), FColor(92, 126, 66, 255));
        Oak.AddEllipsoid(FVector3f(22.0f, 14.0f, 58.0f), FVector3f(32.0f, 30.0f, 26.0f), 7, 4,
                         FColor(62, 96, 50, 255), FColor(98, 132, 70, 255));
        Oak.AddEllipsoid(FVector3f(-20.0f, -12.0f, 62.0f), FVector3f(30.0f, 32.0f, 26.0f), 7, 4,
                         FColor(52, 82, 44, 255), FColor(86, 118, 62, 255));

        AddCrownClusters(Oak, 62.f, 16.f);
        if (!SaveStaticMeshAsset(TEXT("/Game/Generated/Romaniere/Foliage/SM_ProvenceOak"),
                                 TEXT("SM_ProvenceOak"), Oak, VertexColorMat))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save SM_ProvenceOak"));
            return false;
        }
    }

    // 3. Mediterranean Garrigue / Maquis Shrub (warm sage & olive scrub)
    {
        FSimpleMeshBuilder Shrub;
        Shrub.AddEllipsoid(FVector3f(0.0f, 0.0f, 42.0f), FVector3f(48.0f, 44.0f, 44.0f), 7, 4,
                           FColor(86, 98, 60, 255), FColor(128, 140, 86, 255));
        Shrub.AddEllipsoid(FVector3f(24.0f, -16.0f, 34.0f), FVector3f(32.0f, 30.0f, 34.0f), 6, 4,
                           FColor(78, 92, 56, 255), FColor(118, 130, 80, 255));
        Shrub.AddEllipsoid(FVector3f(-22.0f, 16.0f, 36.0f), FVector3f(30.0f, 34.0f, 36.0f), 6, 4,
                           FColor(94, 102, 64, 255), FColor(138, 146, 94, 255));

        if (!SaveStaticMeshAsset(TEXT("/Game/Generated/Romaniere/Foliage/SM_GarrigueShrub"),
                                 TEXT("SM_GarrigueShrub"), Shrub, VertexColorMat))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save SM_GarrigueShrub"));
            return false;
        }
    }

    // 4. Provence Limestone Rock Outcrop (pale grey / warm ochre Barres Rouges limestone)
    {
        FSimpleMeshBuilder Rock;
        Rock.AddEllipsoid(FVector3f(0.0f, 0.0f, 42.0f), FVector3f(50.0f, 40.0f, 48.0f), 6, 3,
                          FColor(168, 160, 146, 255), FColor(222, 214, 198, 255));
        Rock.AddEllipsoid(FVector3f(24.0f, 12.0f, 32.0f), FVector3f(28.0f, 30.0f, 34.0f), 5, 3,
                          FColor(156, 148, 134, 255), FColor(208, 198, 180, 255));

        if (!SaveStaticMeshAsset(TEXT("/Game/Generated/Romaniere/Foliage/SM_LimestoneRock"),
                                 TEXT("SM_LimestoneRock"), Rock, VertexColorMat))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save SM_LimestoneRock"));
            return false;
        }
    }

    UE_LOG(LogWindSimUE, Log, TEXT("WindSimEditorLibrary: Generated 4 lit Provence foliage StaticMeshes + M_ProvenceVertexColor (ISM enabled)"));
    return true;
#else
    return false;
#endif
}

bool UWindSimEditorLibrary::GenerateEquipmentMaterials()
{
#if WITH_EDITOR
    // 1. M_ParagliderFabric: silky two-sided backlit ripstop nylon (MSM_TwoSidedFoliage)
    {
        const FString MatPkgPath = TEXT("/Game/Generated/Equipment/M_ParagliderFabric");
        UPackage* MatPkg = CreatePackage(*MatPkgPath);
        if (MatPkg == nullptr)
        {
            return false;
        }
        MatPkg->FullyLoad();

        UMaterial* Mat = NewObject<UMaterial>(MatPkg, TEXT("M_ParagliderFabric"), RF_Public | RF_Standalone);
        if (Mat == nullptr)
        {
            return false;
        }

        Mat->TwoSided = true;
        Mat->SetShadingModel(MSM_TwoSidedFoliage);

        UMaterialExpressionTextureSampleParameter2D* TexParam =
            NewObject<UMaterialExpressionTextureSampleParameter2D>(Mat);
        TexParam->ParameterName = FName(TEXT("LiveryTexture"));
        TexParam->SamplerType = SAMPLERTYPE_Color;
        if (UTexture* DefaultTex = LoadObject<UTexture>(
                nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture")))
        {
            TexParam->Texture = DefaultTex;
        }
        TexParam->MaterialExpressionEditorX = -540;
        TexParam->MaterialExpressionEditorY = -120;
        Mat->GetExpressionCollection().AddExpression(TexParam);

        UMaterialExpressionVertexColor* VcExpr = NewObject<UMaterialExpressionVertexColor>(Mat);
        VcExpr->MaterialExpressionEditorX = -540;
        VcExpr->MaterialExpressionEditorY = 120;
        Mat->GetExpressionCollection().AddExpression(VcExpr);

        UMaterialExpressionMultiply* BaseMul = NewObject<UMaterialExpressionMultiply>(Mat);
        BaseMul->A.Connect(0, TexParam);
        BaseMul->B.Connect(0, VcExpr);
        BaseMul->MaterialExpressionEditorX = -260;
        BaseMul->MaterialExpressionEditorY = 0;
        Mat->GetExpressionCollection().AddExpression(BaseMul);

        UMaterialExpressionScalarParameter* SssParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
        SssParam->ParameterName = FName(TEXT("SubsurfaceStrength"));
        SssParam->DefaultValue = 0.58f;
        SssParam->MaterialExpressionEditorX = -540;
        SssParam->MaterialExpressionEditorY = 300;
        Mat->GetExpressionCollection().AddExpression(SssParam);

        UMaterialExpressionMultiply* SssMul = NewObject<UMaterialExpressionMultiply>(Mat);
        SssMul->A.Connect(0, BaseMul);
        SssMul->B.Connect(0, SssParam);
        SssMul->MaterialExpressionEditorX = -120;
        SssMul->MaterialExpressionEditorY = 240;
        Mat->GetExpressionCollection().AddExpression(SssMul);

        UMaterialExpressionScalarParameter* RoughParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
        RoughParam->ParameterName = FName(TEXT("Roughness"));
        RoughParam->DefaultValue = 0.36f;
        RoughParam->MaterialExpressionEditorX = -460;
        RoughParam->MaterialExpressionEditorY = 420;
        Mat->GetExpressionCollection().AddExpression(RoughParam);

        // Fine ripstop weave roughness modulation so sunlight catches the nylon fabric realistically
        UMaterialExpressionNoise* RipstopNoise = NewObject<UMaterialExpressionNoise>(Mat);
        RipstopNoise->Scale = 1.8f;
        RipstopNoise->Quality = 1;
        RipstopNoise->NoiseFunction = NOISEFUNCTION_SimplexTex;
        RipstopNoise->Levels = 2;
        RipstopNoise->OutputMin = -0.06f;
        RipstopNoise->OutputMax = 0.06f;
        RipstopNoise->MaterialExpressionEditorX = -460;
        RipstopNoise->MaterialExpressionEditorY = 540;
        Mat->GetExpressionCollection().AddExpression(RipstopNoise);

        UMaterialExpressionAdd* RoughOut = NewObject<UMaterialExpressionAdd>(Mat);
        RoughOut->A.Connect(0, RoughParam);
        RoughOut->B.Connect(0, RipstopNoise);
        RoughOut->MaterialExpressionEditorX = -220;
        RoughOut->MaterialExpressionEditorY = 440;
        Mat->GetExpressionCollection().AddExpression(RoughOut);

        UMaterialExpressionScalarParameter* SpecParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
        SpecParam->ParameterName = FName(TEXT("Specular"));
        SpecParam->DefaultValue = 0.48f;
        SpecParam->MaterialExpressionEditorX = -320;
        SpecParam->MaterialExpressionEditorY = 640;
        Mat->GetExpressionCollection().AddExpression(SpecParam);

        if (UMaterialEditorOnlyData* EdData = Mat->GetEditorOnlyData())
        {
            EdData->BaseColor.Connect(0, BaseMul);
            EdData->SubsurfaceColor.Connect(0, SssMul);
            EdData->Roughness.Connect(0, RoughOut);
            EdData->Specular.Connect(0, SpecParam);
        }

        Mat->PreEditChange(nullptr);
        Mat->PostEditChange();
        FAssetRegistryModule::AssetCreated(Mat);
        MatPkg->MarkPackageDirty();

        const FString MatFileName = FPackageName::LongPackageNameToFilename(
            MatPkgPath, FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(MatPkg, Mat, *MatFileName, SaveArgs))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save M_ParagliderFabric"));
            return false;
        }
    }

    // 2. M_HarnessFabric: configurable PBR material for Cordura, carbon, and anodized hardware
    {
        const FString MatPkgPath = TEXT("/Game/Generated/Equipment/M_HarnessFabric");
        UPackage* MatPkg = CreatePackage(*MatPkgPath);
        if (MatPkg == nullptr)
        {
            return false;
        }
        MatPkg->FullyLoad();

        UMaterial* Mat = NewObject<UMaterial>(MatPkg, TEXT("M_HarnessFabric"), RF_Public | RF_Standalone);
        if (Mat == nullptr)
        {
            return false;
        }

        Mat->TwoSided = true;
        Mat->SetShadingModel(MSM_DefaultLit);

        UMaterialExpressionVertexColor* VcExpr = NewObject<UMaterialExpressionVertexColor>(Mat);
        VcExpr->MaterialExpressionEditorX = -520;
        VcExpr->MaterialExpressionEditorY = 0;
        Mat->GetExpressionCollection().AddExpression(VcExpr);

        // Micro-weave Cordura/softshell surface variation so harness & pilot clothing avoid flat plastic shading
        UMaterialExpressionNoise* WeaveNoise = NewObject<UMaterialExpressionNoise>(Mat);
        WeaveNoise->Scale = 2.4f;
        WeaveNoise->Quality = 1;
        WeaveNoise->NoiseFunction = NOISEFUNCTION_SimplexTex;
        WeaveNoise->Levels = 2;
        WeaveNoise->OutputMin = 0.0f;
        WeaveNoise->OutputMax = 1.0f;
        WeaveNoise->MaterialExpressionEditorX = -560;
        WeaveNoise->MaterialExpressionEditorY = 120;
        Mat->GetExpressionCollection().AddExpression(WeaveNoise);

        UMaterialExpressionLinearInterpolate* ColorMod = NewObject<UMaterialExpressionLinearInterpolate>(Mat);
        ColorMod->ConstA = 0.90f;
        ColorMod->ConstB = 1.08f;
        ColorMod->Alpha.Connect(0, WeaveNoise);
        ColorMod->MaterialExpressionEditorX = -360;
        ColorMod->MaterialExpressionEditorY = 80;
        Mat->GetExpressionCollection().AddExpression(ColorMod);

        UMaterialExpressionMultiply* FabricColor = NewObject<UMaterialExpressionMultiply>(Mat);
        FabricColor->A.Connect(0, VcExpr);
        FabricColor->B.Connect(0, ColorMod);
        FabricColor->MaterialExpressionEditorX = -180;
        FabricColor->MaterialExpressionEditorY = 0;
        Mat->GetExpressionCollection().AddExpression(FabricColor);

        UMaterialExpressionScalarParameter* MetalParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
        MetalParam->ParameterName = FName(TEXT("Metallic"));
        MetalParam->DefaultValue = 0.0f;
        MetalParam->MaterialExpressionEditorX = -320;
        MetalParam->MaterialExpressionEditorY = 200;
        Mat->GetExpressionCollection().AddExpression(MetalParam);

        UMaterialExpressionScalarParameter* RoughParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
        RoughParam->ParameterName = FName(TEXT("Roughness"));
        RoughParam->DefaultValue = 0.68f;
        RoughParam->MaterialExpressionEditorX = -460;
        RoughParam->MaterialExpressionEditorY = 300;
        Mat->GetExpressionCollection().AddExpression(RoughParam);

        UMaterialExpressionLinearInterpolate* RoughJitter = NewObject<UMaterialExpressionLinearInterpolate>(Mat);
        RoughJitter->ConstA = -0.08f;
        RoughJitter->ConstB = 0.08f;
        RoughJitter->Alpha.Connect(0, WeaveNoise);
        RoughJitter->MaterialExpressionEditorX = -360;
        RoughJitter->MaterialExpressionEditorY = 380;
        Mat->GetExpressionCollection().AddExpression(RoughJitter);

        UMaterialExpressionAdd* RoughOut = NewObject<UMaterialExpressionAdd>(Mat);
        RoughOut->A.Connect(0, RoughParam);
        RoughOut->B.Connect(0, RoughJitter);
        RoughOut->MaterialExpressionEditorX = -180;
        RoughOut->MaterialExpressionEditorY = 300;
        Mat->GetExpressionCollection().AddExpression(RoughOut);

        UMaterialExpressionScalarParameter* SpecParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
        SpecParam->ParameterName = FName(TEXT("Specular"));
        SpecParam->DefaultValue = 0.35f;
        SpecParam->MaterialExpressionEditorX = -320;
        SpecParam->MaterialExpressionEditorY = 480;
        Mat->GetExpressionCollection().AddExpression(SpecParam);

        // Woven threads and soft creases, in cm along the cloth. Shapes without UVs stay smooth, because
        // both slopes are zero at the origin. The weave fades before it gets finer than a pixel.
        const auto Param = [Mat](const TCHAR* Name, float Value, int32 Y) {
            auto* Node = NewObject<UMaterialExpressionScalarParameter>(Mat);
            Node->ParameterName = FName(Name);
            Node->DefaultValue = Value;
            Node->MaterialExpressionEditorX = -700;
            Node->MaterialExpressionEditorY = Y;
            Mat->GetExpressionCollection().AddExpression(Node);
            return Node;
        };
        UMaterialExpression* WeaveParam = Param(TEXT("Weave"), 0.0f, 560);
        UMaterialExpression* WrinkleParam = Param(TEXT("Wrinkles"), 0.0f, 640);
        auto* ClothUv = NewObject<UMaterialExpressionTextureCoordinate>(Mat);
        Mat->GetExpressionCollection().AddExpression(ClothUv);
        const auto Cloth = [&](const TCHAR* Description, ECustomMaterialOutputType Type, const TCHAR* Code) {
            auto* Node = NewObject<UMaterialExpressionCustom>(Mat);
            Node->Description = Description;
            Node->OutputType = Type;
            Node->Code = FString(TEXT(
                "float2 q = uv * 7.0;\n" // threads per cm
                "float2 fw = fwidth(q);\n"
                "float fade = weave * saturate(1.5 - 2.0 * max(fw.x, fw.y));\n"
                "float2 s, c; sincos(q * 3.14159, s, c);\n")) + Code;
            Node->Inputs.Empty();
            const auto Input = [Node](const TCHAR* InName, UMaterialExpression* Source) {
                FCustomInput& In = Node->Inputs.AddDefaulted_GetRef();
                In.InputName = InName;
                In.Input.Expression = Source;
            };
            Input(TEXT("uv"), ClothUv);
            Input(TEXT("weave"), WeaveParam);
            Input(TEXT("wrinkles"), WrinkleParam);
            Mat->GetExpressionCollection().AddExpression(Node);
            return Node;
        };
        auto* ClothNormal = Cloth(TEXT("ClothNormal"), CMOT_Float3, TEXT(
            "#define CREASE(x, y) (sin((x) * 0.55 + 1.7 * sin((y) * 0.31)) * sin((y) * 0.43 + 1.3 * sin((x) * 0.27)))\n"
            "float h = CREASE(uv.x, uv.y);\n"
            "float2 crease = float2(CREASE(uv.x + 0.2, uv.y) - h, CREASE(uv.x, uv.y + 0.2) - h) * 5.0;\n"
            "return normalize(float3(-(0.30 * fade * float2(c.x * s.y, s.x * c.y) + 0.20 * wrinkles * crease), 1.0));"));
        auto* ClothShade = Cloth(TEXT("ClothShade"), CMOT_Float1, TEXT(
            "return 1.0 - 0.30 * fade * (1.0 - abs(s.x * s.y)) + 0.14 * fade;"));
        auto* ClothColor = NewObject<UMaterialExpressionMultiply>(Mat);
        ClothColor->A.Connect(0, FabricColor);
        ClothColor->B.Connect(0, ClothShade);
        Mat->GetExpressionCollection().AddExpression(ClothColor);

        if (UMaterialEditorOnlyData* EdData = Mat->GetEditorOnlyData())
        {
            EdData->BaseColor.Connect(0, ClothColor);
            EdData->Normal.Connect(0, ClothNormal);
            EdData->Metallic.Connect(0, MetalParam);
            EdData->Roughness.Connect(0, RoughOut);
            EdData->Specular.Connect(0, SpecParam);
        }

        Mat->PreEditChange(nullptr);
        Mat->PostEditChange();
        FAssetRegistryModule::AssetCreated(Mat);
        MatPkg->MarkPackageDirty();

        const FString MatFileName = FPackageName::LongPackageNameToFilename(
            MatPkgPath, FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(MatPkg, Mat, *MatFileName, SaveArgs))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save M_HarnessFabric"));
            return false;
        }
    }

    // 3. M_VarioScreen: crisp unlit emissive material for the 3D cockpit GPS-vario screen
    {
        const FString MatPkgPath = TEXT("/Game/Generated/Equipment/M_VarioScreen");
        UPackage* MatPkg = CreatePackage(*MatPkgPath);
        if (MatPkg == nullptr)
        {
            return false;
        }
        MatPkg->FullyLoad();

        UMaterial* Mat = NewObject<UMaterial>(MatPkg, TEXT("M_VarioScreen"), RF_Public | RF_Standalone);
        if (Mat == nullptr)
        {
            return false;
        }

        Mat->TwoSided = true;
        Mat->SetShadingModel(MSM_Unlit);

        UMaterialExpressionTextureSampleParameter2D* TexParam =
            NewObject<UMaterialExpressionTextureSampleParameter2D>(Mat);
        TexParam->ParameterName = FName(TEXT("ScreenTexture"));
        TexParam->Texture = LoadObject<UTexture>(
            nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
        TexParam->MaterialExpressionEditorX = -380;
        TexParam->MaterialExpressionEditorY = 0;
        Mat->GetExpressionCollection().AddExpression(TexParam);

        UMaterialExpressionScalarParameter* BrightParam =
            NewObject<UMaterialExpressionScalarParameter>(Mat);
        BrightParam->ParameterName = FName(TEXT("Brightness"));
        BrightParam->DefaultValue = 1.30f;
        BrightParam->MaterialExpressionEditorX = -380;
        BrightParam->MaterialExpressionEditorY = 220;
        Mat->GetExpressionCollection().AddExpression(BrightParam);

        UMaterialExpressionMultiply* EmissiveMul = NewObject<UMaterialExpressionMultiply>(Mat);
        EmissiveMul->A.Connect(0, TexParam);
        EmissiveMul->B.Connect(0, BrightParam);
        EmissiveMul->MaterialExpressionEditorX = -140;
        EmissiveMul->MaterialExpressionEditorY = 60;
        Mat->GetExpressionCollection().AddExpression(EmissiveMul);

        if (UMaterialEditorOnlyData* EdData = Mat->GetEditorOnlyData())
        {
            EdData->EmissiveColor.Connect(0, EmissiveMul);
        }

        Mat->PreEditChange(nullptr);
        Mat->PostEditChange();
        FAssetRegistryModule::AssetCreated(Mat);
        MatPkg->MarkPackageDirty();

        const FString MatFileName = FPackageName::LongPackageNameToFilename(
            MatPkgPath, FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(MatPkg, Mat, *MatFileName, SaveArgs))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save M_VarioScreen"));
            return false;
        }
    }

    // 4. M_VrComfortTunnel: true peripheral VR comfort blinders post-process material (anti-nausea)
    {
        const FString MatPkgPath = TEXT("/Game/Generated/Equipment/M_VrComfortTunnel");
        UPackage* MatPkg = CreatePackage(*MatPkgPath);
        if (MatPkg == nullptr)
        {
            return false;
        }
        MatPkg->FullyLoad();

        UMaterial* Mat = NewObject<UMaterial>(MatPkg, TEXT("M_VrComfortTunnel"), RF_Public | RF_Standalone);
        if (Mat == nullptr)
        {
            return false;
        }

        Mat->MaterialDomain = MD_PostProcess;
        Mat->BlendableLocation = BL_SceneColorAfterTonemapping;

        UMaterialExpressionSceneTexture* SceneTex = NewObject<UMaterialExpressionSceneTexture>(Mat);
        SceneTex->SceneTextureId = PPI_PostProcessInput0;
        SceneTex->MaterialExpressionEditorX = -560;
        SceneTex->MaterialExpressionEditorY = -120;
        Mat->GetExpressionCollection().AddExpression(SceneTex);

        UMaterialExpressionTextureCoordinate* TexCoord = NewObject<UMaterialExpressionTextureCoordinate>(Mat);
        TexCoord->MaterialExpressionEditorX = -560;
        TexCoord->MaterialExpressionEditorY = 60;
        Mat->GetExpressionCollection().AddExpression(TexCoord);

        UMaterialExpressionScalarParameter* StrengthParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
        StrengthParam->ParameterName = FName(TEXT("TunnelStrength"));
        StrengthParam->DefaultValue = 0.0f;
        StrengthParam->MaterialExpressionEditorX = -560;
        StrengthParam->MaterialExpressionEditorY = 180;
        Mat->GetExpressionCollection().AddExpression(StrengthParam);

        UMaterialExpressionCustom* MaskExpr = NewObject<UMaterialExpressionCustom>(Mat);
        MaskExpr->OutputType = CMOT_Float3;
        MaskExpr->Code = TEXT(
            "float s = saturate(Strength);\n"
            "if (s <= 0.001) return SceneCol.rgb;\n"
            "float2 d = (UV - 0.5) * 2.0;\n"
            "float r = length(d);\n"
            "float innerR = lerp(0.95, 0.42, s);\n"
            "float outerR = innerR + lerp(0.28, 0.20, s);\n"
            "float mask = 1.0 - smoothstep(innerR, outerR, r);\n"
            "return SceneCol.rgb * mask;");
        MaskExpr->Inputs.Reset();
        {
            FCustomInput In0;
            In0.InputName = FName(TEXT("SceneCol"));
            In0.Input.Connect(0, SceneTex);
            MaskExpr->Inputs.Add(In0);

            FCustomInput In1;
            In1.InputName = FName(TEXT("UV"));
            In1.Input.Connect(0, TexCoord);
            MaskExpr->Inputs.Add(In1);

            FCustomInput In2;
            In2.InputName = FName(TEXT("Strength"));
            In2.Input.Connect(0, StrengthParam);
            MaskExpr->Inputs.Add(In2);
        }
        MaskExpr->MaterialExpressionEditorX = -220;
        MaskExpr->MaterialExpressionEditorY = 20;
        Mat->GetExpressionCollection().AddExpression(MaskExpr);

        if (UMaterialEditorOnlyData* EdData = Mat->GetEditorOnlyData())
        {
            EdData->EmissiveColor.Connect(0, MaskExpr);
        }

        Mat->PreEditChange(nullptr);
        Mat->PostEditChange();
        FAssetRegistryModule::AssetCreated(Mat);
        MatPkg->MarkPackageDirty();

        const FString MatFileName = FPackageName::LongPackageNameToFilename(
            MatPkgPath, FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(MatPkg, Mat, *MatFileName, SaveArgs))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("Failed to save M_VrComfortTunnel"));
            return false;
        }
    }

    UE_LOG(LogWindSimUE, Log, TEXT("WindSimEditorLibrary: Generated M_ParagliderFabric, M_HarnessFabric, M_VarioScreen, and M_VrComfortTunnel under /Game/Generated/Equipment/"));
    return true;
#else
    return false;
#endif
}

FString UWindSimEditorLibrary::BuildSiteOrthoHighResTexture(const FString& OrthoTilesDir,
                                                            const FString& PkgPath)
{
#if WITH_EDITOR
    if (!FPaths::DirectoryExists(OrthoTilesDir))
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("BuildSiteOrthoHighResTexture: Directory not found %s"), *OrthoTilesDir);
        return FString();
    }

    constexpr int32 GridN = 8;
    constexpr int32 TileOutSize = 2048;
    constexpr int32 FullSize = GridN * TileOutSize; // 16384 x 16384

    TArray<uint8> Bgra16K;
    Bgra16K.SetNumUninitialized(static_cast<int64>(FullSize) * FullSize * 4);

    IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));

    for (int32 Ty = 0; Ty < GridN; ++Ty)
    {
        // ty=7 is North (top of north-to-south texture, rowBlock=0); ty=0 is South (rowBlock=7)
        const int32 RowBlock = (GridN - 1) - Ty;
        for (int32 Tx = 0; Tx < GridN; ++Tx)
        {
            const FString TilePath = FPaths::Combine(OrthoTilesDir, FString::Printf(TEXT("ortho_%d_%d.png"), Tx, Ty));
            TArray<uint8> Compressed;
            if (!FFileHelper::LoadFileToArray(Compressed, *TilePath))
            {
                UE_LOG(LogWindSimUE, Warning, TEXT("BuildSiteOrthoHighResTexture: Missing tile %s"), *TilePath);
                return FString();
            }

            TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
            if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Compressed.GetData(), Compressed.Num()))
            {
                return FString();
            }

            const int32 SrcW = Wrapper->GetWidth();
            const int32 SrcH = Wrapper->GetHeight();
            TArray64<uint8> SrcBgra;
            if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, SrcBgra))
            {
                return FString();
            }

            // Box downsample SrcW x SrcH -> 2048 x 2048 into the 16384x16384 mosaic
            const uint8* SrcPtr = SrcBgra.GetData();
            uint8* DstPtr = Bgra16K.GetData();
            const double ScaleX = static_cast<double>(SrcW) / static_cast<double>(TileOutSize);
            const double ScaleY = static_cast<double>(SrcH) / static_cast<double>(TileOutSize);

            for (int32 Dy = 0; Dy < TileOutSize; ++Dy)
            {
                const int32 Sy0 = FMath::Clamp(static_cast<int32>(Dy * ScaleY), 0, SrcH - 1);
                const int32 Sy1 = FMath::Clamp(static_cast<int32>((Dy + 1) * ScaleY), Sy0 + 1, SrcH);
                const int64 GlobalY = static_cast<int64>(RowBlock) * TileOutSize + Dy;
                const int64 DstRowBase = GlobalY * FullSize + static_cast<int64>(Tx) * TileOutSize;

                for (int32 Dx = 0; Dx < TileOutSize; ++Dx)
                {
                    const int32 Sx0 = FMath::Clamp(static_cast<int32>(Dx * ScaleX), 0, SrcW - 1);
                    const int32 Sx1 = FMath::Clamp(static_cast<int32>((Dx + 1) * ScaleX), Sx0 + 1, SrcW);

                    uint32 SumB = 0, SumG = 0, SumR = 0, Count = 0;
                    for (int32 Sy = Sy0; Sy < Sy1; ++Sy)
                    {
                        const int64 RowOff = static_cast<int64>(Sy) * SrcW;
                        for (int32 Sx = Sx0; Sx < Sx1; ++Sx)
                        {
                            const int64 P = (RowOff + Sx) * 4;
                            SumB += SrcPtr[P + 0];
                            SumG += SrcPtr[P + 1];
                            SumR += SrcPtr[P + 2];
                            ++Count;
                        }
                    }

                    const int64 OutP = (DstRowBase + Dx) * 4;
                    DstPtr[OutP + 0] = static_cast<uint8>(SumB / Count);
                    DstPtr[OutP + 1] = static_cast<uint8>(SumG / Count);
                    DstPtr[OutP + 2] = static_cast<uint8>(SumR / Count);
                    DstPtr[OutP + 3] = 255;
                }
            }
        }
    }

    UPackage* Package = CreatePackage(*PkgPath);
    if (Package == nullptr)
    {
        return FString();
    }
    Package->FullyLoad();

    UTexture2D* Tex = NewObject<UTexture2D>(Package, *FPackageName::GetShortName(PkgPath), RF_Public | RF_Standalone);
    if (Tex == nullptr)
    {
        return FString();
    }

    Tex->Source.Init(FullSize, FullSize, 1, 1, TSF_BGRA8, Bgra16K.GetData());
    Tex->SRGB = true;
    Tex->CompressionSettings = TC_Default;
    Tex->MipGenSettings = TMGS_Sharpen2;
    Tex->LODGroup = TEXTUREGROUP_World;
    Tex->AddressX = TA_Clamp;
    Tex->AddressY = TA_Clamp;
    Tex->Filter = TF_Default;
    Tex->MaxTextureSize = FullSize;
    Tex->NeverStream = true;
    Tex->UpdateResource();
    Tex->PostEditChange();

    FAssetRegistryModule::AssetCreated(Tex);
    Package->MarkPackageDirty();

    const FString PackageFileName = FPackageName::LongPackageNameToFilename(
        PkgPath, FPackageName::GetAssetPackageExtension());
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    if (!UPackage::SavePackage(Package, Tex, *PackageFileName, SaveArgs))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("BuildSiteOrthoHighResTexture: Failed to save %s"), *PkgPath);
        return FString();
    }

    UE_LOG(LogWindSimUE, Log, TEXT("WindSimEditorLibrary: Stitched 16384x16384 IGN BD ORTHO texture -> %s"), *PkgPath);
    return PkgPath;
#else
    (void)OrthoTilesDir;
    return FString();
#endif
}

namespace
{
#if WITH_EDITOR
    // Deterministic hash in [0, 1] for periodic tileable procedural PBR fallback textures.
    float PeriodicHash01(int32 Ix, int32 Iy, int32 PeriodX, int32 PeriodY, uint32 Seed)
    {
        const uint32 Wx = static_cast<uint32>(((Ix % PeriodX) + PeriodX) % PeriodX);
        const uint32 Wy = static_cast<uint32>(((Iy % PeriodY) + PeriodY) % PeriodY);
        uint32 H = Wx * 374761393u + Wy * 668265263u + Seed * 2246822519u;
        H = (H ^ (H >> 13u)) * 1274126177u;
        H = H ^ (H >> 16u);
        return static_cast<float>(H & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    }

    float PeriodicValueNoise(float U, float V, int32 PeriodX, int32 PeriodY, uint32 Seed)
    {
        const float Fx = U * static_cast<float>(PeriodX);
        const float Fy = V * static_cast<float>(PeriodY);
        const int32 Ix = FMath::FloorToInt(Fx);
        const int32 Iy = FMath::FloorToInt(Fy);
        const float Tx = Fx - static_cast<float>(Ix);
        const float Ty = Fy - static_cast<float>(Iy);
        const float Sx = Tx * Tx * (3.0f - 2.0f * Tx);
        const float Sy = Ty * Ty * (3.0f - 2.0f * Ty);

        const float V00 = PeriodicHash01(Ix, Iy, PeriodX, PeriodY, Seed);
        const float V10 = PeriodicHash01(Ix + 1, Iy, PeriodX, PeriodY, Seed);
        const float V01 = PeriodicHash01(Ix, Iy + 1, PeriodX, PeriodY, Seed);
        const float V11 = PeriodicHash01(Ix + 1, Iy + 1, PeriodX, PeriodY, Seed);

        const float Top = FMath::Lerp(V00, V10, Sx);
        const float Bot = FMath::Lerp(V01, V11, Sx);
        return FMath::Lerp(Top, Bot, Sy);
    }

    float PeriodicFbm(float U, float V, int32 BasePeriodX, int32 BasePeriodY, int32 Octaves, uint32 Seed)
    {
        float Sum = 0.0f;
        float Amp = 0.5f;
        float Norm = 0.0f;
        int32 Px = BasePeriodX;
        int32 Py = BasePeriodY;
        for (int32 Oct = 0; Oct < Octaves; ++Oct)
        {
            Sum += Amp * PeriodicValueNoise(U, V, Px, Py, Seed + static_cast<uint32>(Oct) * 1013u);
            Norm += Amp;
            Amp *= 0.5f;
            Px *= 2;
            Py *= 2;
        }
        return (Norm > 0.0f) ? (Sum / Norm) : 0.5f;
    }

    bool SaveTextureAsset2D(
        const FString& PkgPath,
        const FString& AssetName,
        int32 Width,
        int32 Height,
        const TArray<uint8>& BgraData,
        bool bSRGB,
        TextureCompressionSettings Compression,
        TextureAddress AddressMode,
        TextureMipGenSettings MipGen = TMGS_FromTextureGroup)
    {
        UPackage* Package = CreatePackage(*PkgPath);
        if (Package == nullptr)
        {
            return false;
        }
        Package->FullyLoad();

        UTexture2D* Tex = NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone);
        if (Tex == nullptr)
        {
            return false;
        }

        Tex->Source.Init(Width, Height, 1, 1, TSF_BGRA8, BgraData.GetData());
        Tex->SRGB = bSRGB;
        Tex->CompressionSettings = Compression;
        Tex->MipGenSettings = MipGen;
        Tex->LODGroup = (Compression == TC_Normalmap) ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
        Tex->AddressX = AddressMode;
        Tex->AddressY = AddressMode;
        Tex->Filter = TF_Default;
        Tex->UpdateResource();
        Tex->PostEditChange();

        FAssetRegistryModule::AssetCreated(Tex);
        Package->MarkPackageDirty();

        const FString PackageFileName =
            FPackageName::LongPackageNameToFilename(PkgPath, FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        return UPackage::SavePackage(Package, Tex, *PackageFileName, SaveArgs);
    }

    struct FBiomeFallbackSpec
    {
        const TCHAR* Name;
        uint32 Seed;
        FLinearColor LowColor;
        FLinearColor HighColor;
        float BaseRoughness;
        float RoughnessRange;
        float NormalStrength;
        int32 Mode; // 0=Rock (stratified limestone), 1=Grass (fine blades), 2=Garrigue (pebbles+soil), 3=Forest (needles)
    };

    bool GenerateSingleFallbackBiome(const FBiomeFallbackSpec& Spec)
    {
        constexpr int32 Size = 512;
        TArray<float> HeightField;
        HeightField.SetNumUninitialized(Size * Size);

        for (int32 Y = 0; Y < Size; ++Y)
        {
            const float V = static_cast<float>(Y) / static_cast<float>(Size);
            for (int32 X = 0; X < Size; ++X)
            {
                const float U = static_cast<float>(X) / static_cast<float>(Size);
                float H = 0.5f;
                if (Spec.Mode == 0)
                {
                    // Stratified Provence limestone: horizontal bedding planes + fractures + fine grain
                    const float Warp = PeriodicFbm(U, V, 4, 4, 3, Spec.Seed + 17u) * 0.14f;
                    const float Strata = PeriodicFbm(U, V + Warp, 4, 16, 4, Spec.Seed + 31u);
                    const float Cracks = FMath::Abs(PeriodicFbm(U, V, 8, 8, 4, Spec.Seed + 59u) - 0.5f) * 2.0f;
                    const float Grain = PeriodicFbm(U, V, 32, 32, 3, Spec.Seed + 97u);
                    H = FMath::Clamp(0.50f * Strata + 0.32f * FMath::Pow(Cracks, 0.7f) + 0.18f * Grain, 0.0f, 1.0f);
                }
                else if (Spec.Mode == 1)
                {
                    // Mediterranean dry grass: anisotropic fine blades + clumping
                    const float Clumps = PeriodicFbm(U, V, 8, 8, 3, Spec.Seed + 11u);
                    const float BladesA = PeriodicFbm(U, V, 32, 96, 3, Spec.Seed + 41u);
                    const float BladesB = PeriodicFbm(U, V, 96, 32, 2, Spec.Seed + 73u);
                    H = FMath::Clamp(0.35f * Clumps + 0.45f * BladesA + 0.20f * BladesB, 0.0f, 1.0f);
                }
                else if (Spec.Mode == 2)
                {
                    // Garrigue rocky soil & scattered limestone pebbles
                    const float Soil = PeriodicFbm(U, V, 8, 8, 4, Spec.Seed + 19u);
                    const float PebbleNoise = PeriodicFbm(U, V, 24, 24, 3, Spec.Seed + 67u);
                    const float Pebbles = FMath::SmoothStep(0.58f, 0.78f, PebbleNoise);
                    const float Grit = PeriodicFbm(U, V, 64, 64, 2, Spec.Seed + 109u);
                    H = FMath::Clamp(0.42f * Soil + 0.38f * Pebbles + 0.20f * Grit, 0.0f, 1.0f);
                }
                else
                {
                    // Forest floor: pine needles & humus clumps
                    const float Humus = PeriodicFbm(U, V, 6, 6, 4, Spec.Seed + 23u);
                    const float NeedlesA = PeriodicFbm(U, V, 48, 16, 3, Spec.Seed + 53u);
                    const float NeedlesB = PeriodicFbm(U, V, 16, 48, 3, Spec.Seed + 89u);
                    H = FMath::Clamp(0.40f * Humus + 0.30f * NeedlesA + 0.30f * NeedlesB, 0.0f, 1.0f);
                }
                HeightField[Y * Size + X] = H;
            }
        }

        TArray<uint8> AlbedoBgra;
        TArray<uint8> NormalBgra;
        TArray<uint8> RoughBgra;
        AlbedoBgra.SetNumUninitialized(Size * Size * 4);
        NormalBgra.SetNumUninitialized(Size * Size * 4);
        RoughBgra.SetNumUninitialized(Size * Size * 4);

        for (int32 Y = 0; Y < Size; ++Y)
        {
            const int32 Ym = (Y - 1 + Size) % Size;
            const int32 Yp = (Y + 1) % Size;
            for (int32 X = 0; X < Size; ++X)
            {
                const int32 Xm = (X - 1 + Size) % Size;
                const int32 Xp = (X + 1) % Size;
                const int32 Idx = Y * Size + X;
                const float H = HeightField[Idx];

                // Albedo (sRGB)
                const FLinearColor LinCol = FMath::Lerp(Spec.LowColor, Spec.HighColor, H);
                const FColor SrgbCol = LinCol.ToFColor(true);
                AlbedoBgra[Idx * 4 + 0] = SrgbCol.B;
                AlbedoBgra[Idx * 4 + 1] = SrgbCol.G;
                AlbedoBgra[Idx * 4 + 2] = SrgbCol.R;
                AlbedoBgra[Idx * 4 + 3] = 255;

                // Tangent-space Normal via periodic central differences
                const float Dx = (HeightField[Y * Size + Xp] - HeightField[Y * Size + Xm]) * Spec.NormalStrength;
                const float Dy = (HeightField[Yp * Size + X] - HeightField[Ym * Size + X]) * Spec.NormalStrength;
                FVector3f N(-Dx, -Dy, 1.0f);
                N.Normalize();
                NormalBgra[Idx * 4 + 0] = static_cast<uint8>(FMath::Clamp((N.Z * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                NormalBgra[Idx * 4 + 1] = static_cast<uint8>(FMath::Clamp((N.Y * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                NormalBgra[Idx * 4 + 2] = static_cast<uint8>(FMath::Clamp((N.X * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                NormalBgra[Idx * 4 + 3] = 255;

                // Roughness (linear, higher in crevices, slightly smoother on worn rock tops)
                const float Rgh = FMath::Clamp(Spec.BaseRoughness + (0.5f - H) * Spec.RoughnessRange, 0.50f, 0.98f);
                const uint8 RghByte = static_cast<uint8>(Rgh * 255.0f);
                RoughBgra[Idx * 4 + 0] = RghByte;
                RoughBgra[Idx * 4 + 1] = RghByte;
                RoughBgra[Idx * 4 + 2] = RghByte;
                RoughBgra[Idx * 4 + 3] = 255;
            }
        }

        const FString BaseDir = TEXT("/Game/Generated/Romaniere/Surfaces");
        const FString AlbedoName = FString::Printf(TEXT("T_Fallback_%s_Albedo"), Spec.Name);
        const FString NormalName = FString::Printf(TEXT("T_Fallback_%s_Normal"), Spec.Name);
        const FString RoughName = FString::Printf(TEXT("T_Fallback_%s_Roughness"), Spec.Name);

        const bool bOkA = SaveTextureAsset2D(
            BaseDir + TEXT("/") + AlbedoName, AlbedoName, Size, Size, AlbedoBgra, true, TC_Default, TA_Wrap);
        const bool bOkN = SaveTextureAsset2D(
            BaseDir + TEXT("/") + NormalName, NormalName, Size, Size, NormalBgra, false, TC_Normalmap, TA_Wrap);
        const bool bOkR = SaveTextureAsset2D(
            BaseDir + TEXT("/") + RoughName, RoughName, Size, Size, RoughBgra, false, TC_Masks, TA_Wrap);
        return bOkA && bOkN && bOkR;
    }

    UTexture2D* ResolveTerrainSurfaceTexture(const TCHAR* BiomeName, const TCHAR* MapName, bool& bOutUsedDropIn)
    {
        const FString DropInPath = FString::Printf(TEXT("/Game/Assets/Terrain/T_%s_%s"), BiomeName, MapName);
        if (UTexture2D* DropIn = LoadObject<UTexture2D>(nullptr, *DropInPath))
        {
            bOutUsedDropIn = true;
            return DropIn;
        }
        bOutUsedDropIn = false;
        const FString FallbackPath =
            FString::Printf(TEXT("/Game/Generated/Romaniere/Surfaces/T_Fallback_%s_%s"), BiomeName, MapName);
        return LoadObject<UTexture2D>(nullptr, *FallbackPath);
    }

    /** Linear-light mean of a texture source, so tiled detail can be normalised to average 1. */
    FLinearColor AverageLinearColor(UTexture2D* Tex)
    {
        const FLinearColor Fallback(0.18f, 0.18f, 0.18f);
        TArray64<uint8> Bytes;
        const ETextureSourceFormat Format = Tex->Source.GetFormat();
        if ((Format != TSF_BGRA8 && Format != TSF_RGBA16) || !Tex->Source.GetMipData(Bytes, 0))
        {
            return Fallback;
        }
        const int64 Texels = Tex->Source.GetSizeX() * Tex->Source.GetSizeY();
        // Unreal reads 16-bit sources as linear unless the texture declares their encoding.
        const bool bGammaEncoded =
            Tex->SRGB && (Format == TSF_BGRA8 || Tex->SourceColorSettings.EncodingOverride == ETextureSourceEncoding::TSE_sRGB);
        const auto ToLinear = [bGammaEncoded](double V) { return bGammaEncoded ? FMath::Pow(V, 2.2) : V; };
        double Sum[3] = {0.0, 0.0, 0.0};
        int64 Count = 0;
        for (int64 I = 0; I < Texels; I += 7, ++Count)
        {
            if (Format == TSF_BGRA8)
            {
                for (int32 C = 0; C < 3; ++C) Sum[C] += ToLinear(Bytes[I * 4 + (2 - C)] / 255.0);
            }
            else
            {
                const uint16* Px = reinterpret_cast<const uint16*>(Bytes.GetData()) + I * 4;
                for (int32 C = 0; C < 3; ++C) Sum[C] += ToLinear(Px[C] / 65535.0);
            }
        }
        const double N = static_cast<double>(FMath::Max<int64>(Count, 1));
        const FLinearColor Mean(Sum[0] / N, Sum[1] / N, Sum[2] / N);
        UE_LOG(LogWindSimUE, Log, TEXT("Surface %s: mean linear colour %s (source format %d)"), *Tex->GetName(),
               *Mean.ToString(), static_cast<int32>(Format));
        return Mean;
    }

    EMaterialSamplerType ChooseRoughnessSamplerType(const UTexture2D* Tex)
    {
        if (Tex == nullptr)
        {
            return SAMPLERTYPE_Masks;
        }
        if (Tex->CompressionSettings == TC_Grayscale)
        {
            return Tex->SRGB ? SAMPLERTYPE_Grayscale : SAMPLERTYPE_LinearGrayscale;
        }
        if (Tex->SRGB)
        {
            return SAMPLERTYPE_Color;
        }
        return SAMPLERTYPE_Masks;
    }
#endif
} // namespace

FString UWindSimEditorLibrary::BuildSiteLandcoverSplatTexture(const FString& LandcoverPngPath,
                                                              const FString& PkgPath)
{
#if WITH_EDITOR
    TArray<uint8> FileData;
    if (!FFileHelper::LoadFileToArray(FileData, *LandcoverPngPath))
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("BuildSiteLandcoverSplatTexture: File not found: %s"),
               *LandcoverPngPath);
        return FString();
    }

    IImageWrapperModule& ImageWrapperModule =
        FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
    TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
    if (!Wrapper.IsValid() || !Wrapper->SetCompressed(FileData.GetData(), FileData.Num()))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("BuildSiteLandcoverSplatTexture: Failed to decode PNG: %s"),
               *LandcoverPngPath);
        return FString();
    }

    TArray<uint8> RawGray;
    if (!Wrapper->GetRaw(ERGBFormat::Gray, 8, RawGray))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("BuildSiteLandcoverSplatTexture: Failed to read 8-bit grayscale PNG"));
        return FString();
    }

    const int32 SrcW = Wrapper->GetWidth();
    const int32 SrcH = Wrapper->GetHeight();
    if (SrcW <= 0 || SrcH <= 0)
    {
        return FString();
    }

    // Downsample 2x to ~1300x1300 (~4 m/px) and accumulate into 4 smooth biome weight channels:
    //   R = Rock/Cliff (classes 1, 6), G = Grass/Meadow (class 0),
    //   B = Garrigue/Scrub/Gravel (classes 2, 3), A = Forest Floor (classes 4, 5).
    const int32 DstW = FMath::Max(1, SrcW / 2);
    const int32 DstH = FMath::Max(1, SrcH / 2);
    TArray<FVector4f> BufA;
    TArray<FVector4f> BufB;
    BufA.SetNumZeroed(DstW * DstH);
    BufB.SetNumZeroed(DstW * DstH);

    for (int32 Dy = 0; Dy < DstH; ++Dy)
    {
        const int32 Sy0 = Dy * 2;
        const int32 Sy1 = FMath::Min(Sy0 + 2, SrcH);
        for (int32 Dx = 0; Dx < DstW; ++Dx)
        {
            const int32 Sx0 = Dx * 2;
            const int32 Sx1 = FMath::Min(Sx0 + 2, SrcW);
            FVector4f Acc(0.0f, 0.0f, 0.0f, 0.0f);
            float Count = 0.0f;
            for (int32 Sy = Sy0; Sy < Sy1; ++Sy)
            {
                const int64 Row = static_cast<int64>(Sy) * SrcW;
                for (int32 Sx = Sx0; Sx < Sx1; ++Sx)
                {
                    const uint8 Cls = RawGray[Row + Sx];
                    switch (Cls)
                    {
                        case 1:
                        case 6:
                            Acc.X += 1.0f; // Rock / Cliff
                            break;
                        case 0:
                        case 7: // Water: its own mesh covers it
                            Acc.Y += 1.0f; // Grass / Meadow
                            break;
                        case 4:
                        case 5:
                            Acc.W += 1.0f; // Forest Floor
                            break;
                        case 2:
                        case 3:
                        default:
                            Acc.Z += 1.0f; // Garrigue / Scrub / Rocky soil
                            break;
                    }
                    Count += 1.0f;
                }
            }
            BufA[Dy * DstW + Dx] = (Count > 0.0f) ? (Acc / Count) : FVector4f(0.0f, 0.0f, 1.0f, 0.0f);
        }
    }

    // Two passes of separable 5-tap binomial blur ([1, 4, 6, 4, 1] / 16) for organic biome transitions.
    constexpr float Kernel[5] = {1.0f / 16.0f, 4.0f / 16.0f, 6.0f / 16.0f, 4.0f / 16.0f, 1.0f / 16.0f};
    for (int32 Pass = 0; Pass < 2; ++Pass)
    {
        for (int32 Y = 0; Y < DstH; ++Y)
        {
            const int32 Row = Y * DstW;
            for (int32 X = 0; X < DstW; ++X)
            {
                FVector4f Sum(0.0f, 0.0f, 0.0f, 0.0f);
                for (int32 K = -2; K <= 2; ++K)
                {
                    const int32 Sx = FMath::Clamp(X + K, 0, DstW - 1);
                    Sum += BufA[Row + Sx] * Kernel[K + 2];
                }
                BufB[Row + X] = Sum;
            }
        }
        for (int32 Y = 0; Y < DstH; ++Y)
        {
            for (int32 X = 0; X < DstW; ++X)
            {
                FVector4f Sum(0.0f, 0.0f, 0.0f, 0.0f);
                for (int32 K = -2; K <= 2; ++K)
                {
                    const int32 Sy = FMath::Clamp(Y + K, 0, DstH - 1);
                    Sum += BufB[Sy * DstW + X] * Kernel[K + 2];
                }
                BufA[Y * DstW + X] = Sum;
            }
        }
    }

    TArray<uint8> Bgra;
    Bgra.SetNumUninitialized(DstW * DstH * 4);
    for (int32 Idx = 0; Idx < DstW * DstH; ++Idx)
    {
        const FVector4f& W = BufA[Idx];
        const float Sum = FMath::Max(W.X + W.Y + W.Z + W.W, 1e-5f);
        Bgra[Idx * 4 + 0] = static_cast<uint8>(FMath::Clamp((W.Z / Sum) * 255.0f, 0.0f, 255.0f)); // B = Garrigue
        Bgra[Idx * 4 + 1] = static_cast<uint8>(FMath::Clamp((W.Y / Sum) * 255.0f, 0.0f, 255.0f)); // G = Grass
        Bgra[Idx * 4 + 2] = static_cast<uint8>(FMath::Clamp((W.X / Sum) * 255.0f, 0.0f, 255.0f)); // R = Rock
        Bgra[Idx * 4 + 3] = static_cast<uint8>(FMath::Clamp((W.W / Sum) * 255.0f, 0.0f, 255.0f)); // A = Forest
    }

    if (!SaveTextureAsset2D(
            PkgPath, *FPackageName::GetShortName(PkgPath), DstW, DstH, Bgra, false, TC_Masks, TA_Clamp))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("BuildSiteLandcoverSplatTexture: Failed to save %s"), *PkgPath);
        return FString();
    }

    UE_LOG(LogWindSimUE, Log, TEXT("WindSimEditorLibrary: Built %dx%d landcover splatmap -> %s"), DstW, DstH,
           *PkgPath);
    return PkgPath;
#else
    (void)LandcoverPngPath;
    return FString();
#endif
}

bool UWindSimEditorLibrary::GenerateTerrainFallbackSurfaces()
{
#if WITH_EDITOR
    const FBiomeFallbackSpec Specs[4] = {
        // Rock: warm pale Provence limestone with crisp stratified fractures
        {TEXT("Rock"), 101u, FLinearColor(0.14f, 0.12f, 0.10f), FLinearColor(0.46f, 0.42f, 0.36f), 0.84f, 0.18f, 5.5f,
         0},
        // Grass: dry Mediterranean meadow blades
        {TEXT("Grass"), 202u, FLinearColor(0.10f, 0.13f, 0.07f), FLinearColor(0.32f, 0.34f, 0.18f), 0.88f, 0.14f, 3.8f,
         1},
        // Garrigue: calcareous soil + limestone pebbles
        {TEXT("Garrigue"), 303u, FLinearColor(0.13f, 0.11f, 0.08f), FLinearColor(0.40f, 0.36f, 0.28f), 0.89f, 0.16f,
         4.6f, 2},
        // Forest: pine needle litter + dark humus
        {TEXT("Forest"), 404u, FLinearColor(0.08f, 0.07f, 0.05f), FLinearColor(0.26f, 0.22f, 0.14f), 0.91f, 0.12f, 3.6f,
         3},
    };

    for (const FBiomeFallbackSpec& Spec : Specs)
    {
        if (!GenerateSingleFallbackBiome(Spec))
        {
            UE_LOG(LogWindSimUE, Error, TEXT("GenerateTerrainFallbackSurfaces: Failed generating %s"), Spec.Name);
            return false;
        }
    }

    UE_LOG(LogWindSimUE, Log,
           TEXT("WindSimEditorLibrary: Generated tileable PBR fallback terrain surfaces under "
                "/Game/Generated/Romaniere/Surfaces/"));
    return true;
#else
    return false;
#endif
}

namespace
{
    /** The photo already contains sunlight. This brings sunlit limestone back to a plausible albedo. */
    constexpr float PhotoAlbedoScaleDefault = 0.62f;
}

UMaterialInterface* UWindSimEditorLibrary::CreateDistantGroundMaterial(const FString& OrthoTextureAssetPath,
                                                                      const FString& MatPath)
{
#if WITH_EDITOR
    auto* Ortho = LoadObject<UTexture2D>(nullptr, *OrthoTextureAssetPath);
    if (Ortho == nullptr)
    {
        return nullptr;
    }
    UPackage* Package = CreatePackage(*MatPath);
    Package->FullyLoad();
    auto* Mat = NewObject<UMaterial>(Package, *FPackageName::GetShortName(MatPath), RF_Public | RF_Standalone);
    const auto Add = [Mat](auto* Node) { Mat->GetExpressionCollection().AddExpression(Node); return Node; };

    // Mirroring the photo at each site edge keeps the colour continuous across the border.
    auto* Uv = Add(NewObject<UMaterialExpressionCustom>(Mat));
    Uv->Description = TEXT("MirroredSiteUv");
    Uv->OutputType = CMOT_Float2;
    Uv->Code = TEXT("float2 u = p.xy / 520000.0 + 0.5;\nreturn 1.0 - abs(2.0 * frac(u * 0.5) - 1.0);");
    Uv->Inputs.Empty();
    FCustomInput& PosIn = Uv->Inputs.AddDefaulted_GetRef();
    PosIn.InputName = TEXT("p");
    PosIn.Input.Expression = Add(NewObject<UMaterialExpressionWorldPosition>(Mat));
    auto* Photo = Add(NewObject<UMaterialExpressionTextureSample>(Mat));
    Photo->Texture = Ortho;
    Photo->SamplerType = SAMPLERTYPE_Color;
    Photo->SamplerSource = SSM_Clamp_WorldGroupSettings;
    Photo->Coordinates.Expression = Uv;
    auto* Scaled = Add(NewObject<UMaterialExpressionMultiply>(Mat));
    Scaled->A.Expression = Photo;
    Scaled->ConstB = PhotoAlbedoScaleDefault;
    auto* Rough = Add(NewObject<UMaterialExpressionConstant>(Mat));
    Rough->R = 0.95f;
    auto* Spec = Add(NewObject<UMaterialExpressionConstant>(Mat));
    Spec->R = 0.1f;
    auto* Data = Mat->GetEditorOnlyData();
    Data->BaseColor.Connect(0, Scaled);
    Data->Roughness.Connect(0, Rough);
    Data->Specular.Connect(0, Spec);
    Mat->PreEditChange(nullptr);
    Mat->PostEditChange();
    FAssetRegistryModule::AssetCreated(Mat);
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    return UPackage::SavePackage(Package, Mat, *FPackageName::LongPackageNameToFilename(
               MatPath, FPackageName::GetAssetPackageExtension()), SaveArgs) ? Mat : nullptr;
#else
    (void)OrthoTextureAssetPath;
    (void)MatPath;
    return nullptr;
#endif
}

UMaterialInterface* UWindSimEditorLibrary::CreateSiteGroundMaterial(
    const FString& OrthoTextureAssetPath, float LandscapeQuads, const FString& LandcoverSplatAssetPath,
    const FString& MatPackagePath, bool bStonyGround)
{
#if WITH_EDITOR
    UTexture2D* OrthoTex = LoadObject<UTexture2D>(nullptr, *OrthoTextureAssetPath);
    if (OrthoTex == nullptr)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("CreateSiteGroundMaterial: Texture not found at %s"),
               *OrthoTextureAssetPath);
        return nullptr;
    }

    // Ensure fallback PBR surfaces exist so the material always compiles cleanly on fresh checkouts.
    if (LoadObject<UTexture2D>(nullptr, TEXT("/Game/Generated/Romaniere/Surfaces/T_Fallback_Rock_Albedo")) == nullptr)
    {
        GenerateTerrainFallbackSurfaces();
    }

    UTexture2D* SplatTex = !LandcoverSplatAssetPath.IsEmpty()
                               ? LoadObject<UTexture2D>(nullptr, *LandcoverSplatAssetPath)
                               : nullptr;

    struct FResolvedSurface
    {
        const TCHAR* Name;
        UTexture2D* Albedo = nullptr;
        UTexture2D* Normal = nullptr;
        UTexture2D* Roughness = nullptr;
        float DefaultTileCm = 800.0f;
        bool bAnyDropIn = false;
    };

    FResolvedSurface Surfaces[4] = {
        {TEXT("Rock"), nullptr, nullptr, nullptr, 800.0f, false},
        {TEXT("Grass"), nullptr, nullptr, nullptr, 350.0f, false},
        {TEXT("Garrigue"), nullptr, nullptr, nullptr, 450.0f, false},
        {TEXT("Forest"), nullptr, nullptr, nullptr, 400.0f, false},
    };

    int32 DropInCount = 0;
    for (FResolvedSurface& S : Surfaces)
    {
        bool bA = false, bN = false, bR = false;
        S.Albedo = ResolveTerrainSurfaceTexture(S.Name, TEXT("Albedo"), bA);
        S.Normal = ResolveTerrainSurfaceTexture(S.Name, TEXT("Normal"), bN);
        S.Roughness = ResolveTerrainSurfaceTexture(S.Name, TEXT("Roughness"), bR);
        S.bAnyDropIn = bA || bN || bR;
        if (S.bAnyDropIn)
        {
            ++DropInCount;
        }
        if (S.Albedo == nullptr || S.Normal == nullptr || S.Roughness == nullptr)
        {
            UE_LOG(LogWindSimUE, Error, TEXT("CreateSiteGroundMaterial: Missing PBR textures for %s"), S.Name);
            return nullptr;
        }
    }

    UPackage* Package = CreatePackage(*MatPackagePath);
    if (Package == nullptr)
    {
        return nullptr;
    }
    Package->FullyLoad();

    UMaterial* Mat = NewObject<UMaterial>(Package, *FPackageName::GetShortName(MatPackagePath), RF_Public | RF_Standalone);
    if (Mat == nullptr)
    {
        return nullptr;
    }

    auto AddNode = [Mat](auto* Node, int32 X, int32 Y) {
        Node->MaterialExpressionEditorX = X;
        Node->MaterialExpressionEditorY = Y;
        Mat->GetExpressionCollection().AddExpression(Node);
        return Node;
    };

    auto MakeScalarParam = [&](const TCHAR* Name, float DefaultVal, int32 X, int32 Y) {
        auto* P = AddNode(NewObject<UMaterialExpressionScalarParameter>(Mat), X, Y);
        P->ParameterName = FName(Name);
        P->DefaultValue = DefaultVal;
        return P;
    };

    auto MakeTexParam = [&](const FString& ParamName, UTexture2D* Tex, EMaterialSamplerType SamplerType,
                            UMaterialExpression* Coords, int32 X, int32 Y) {
        auto* S = AddNode(NewObject<UMaterialExpressionTextureSampleParameter2D>(Mat), X, Y);
        S->ParameterName = FName(*ParamName);
        S->Texture = Tex;
        S->SamplerType = SamplerType;
        S->SamplerSource = SSM_Wrap_WorldGroupSettings;
        S->Coordinates.Expression = Coords;
        return S;
    };

    auto MakeMask = [&](UMaterialExpression* In, bool bR, bool bG, bool bB, bool bA, int32 X, int32 Y) {
        auto* M = AddNode(NewObject<UMaterialExpressionComponentMask>(Mat), X, Y);
        M->Input.Expression = In;
        M->R = bR ? 1 : 0;
        M->G = bG ? 1 : 0;
        M->B = bB ? 1 : 0;
        M->A = bA ? 1 : 0;
        return M;
    };

    // 1. Landscape UV -> 16K IGN BD ORTHO + smooth Landcover RGBA splatmap
    auto* CoordsExpr = AddNode(NewObject<UMaterialExpressionLandscapeLayerCoords>(Mat), -1800, -400);
    CoordsExpr->MappingType = TCMT_Auto;
    CoordsExpr->MappingScale = LandscapeQuads;

    auto* OrthoSample = AddNode(NewObject<UMaterialExpressionTextureSample>(Mat), -1500, -480);
    OrthoSample->Texture = OrthoTex;
    OrthoSample->SamplerType = SAMPLERTYPE_Color;
    OrthoSample->SamplerSource = SSM_Clamp_WorldGroupSettings;
    OrthoSample->Coordinates.Expression = CoordsExpr;

    UMaterialExpressionTextureSample* SplatSample = nullptr;
    if (SplatTex != nullptr)
    {
        SplatSample = AddNode(NewObject<UMaterialExpressionTextureSample>(Mat), -1500, -220);
        SplatSample->Texture = SplatTex;
        SplatSample->SamplerType = SAMPLERTYPE_Masks;
        SplatSample->SamplerSource = SSM_Clamp_WorldGroupSettings;
        SplatSample->Coordinates.Expression = CoordsExpr;
    }

    // 2. World-space coordinates (XY top-down, XZ & YZ biplanar cliff projections) + camera distance fade
    auto* WorldPos = AddNode(NewObject<UMaterialExpressionWorldPosition>(Mat), -2000, 200);
    auto* CamPos = AddNode(NewObject<UMaterialExpressionCameraPositionWS>(Mat), -2000, 40);
    auto* CamDist = AddNode(NewObject<UMaterialExpressionDistance>(Mat), -1760, 80);
    CamDist->A.Expression = CamPos;
    CamDist->B.Expression = WorldPos;

    auto* FadeStart = MakeScalarParam(TEXT("DetailFadeStartCm"), 2500.0f, -1760, -60);
    auto* FadeEnd = MakeScalarParam(TEXT("DetailFadeEndCm"), 26000.0f, -1760, 0);

    auto* DistMinusStart = AddNode(NewObject<UMaterialExpressionSubtract>(Mat), -1520, 40);
    DistMinusStart->A.Expression = CamDist;
    DistMinusStart->B.Expression = FadeStart;

    auto* FadeSpan = AddNode(NewObject<UMaterialExpressionSubtract>(Mat), -1520, 120);
    FadeSpan->A.Expression = FadeEnd;
    FadeSpan->B.Expression = FadeStart;

    auto* FadeRatio = AddNode(NewObject<UMaterialExpressionDivide>(Mat), -1340, 80);
    FadeRatio->A.Expression = DistMinusStart;
    FadeRatio->B.Expression = FadeSpan;

    auto* FarFactor = AddNode(NewObject<UMaterialExpressionSaturate>(Mat), -1180, 80);
    FarFactor->Input.Expression = FadeRatio;

    // NearFactor = 1.0 - FarFactor (1.0 up close at launch/landing/ridge, 0.0 far away)
    auto* NearFactor = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -1000, 80);
    NearFactor->ConstA = 1.0f;
    NearFactor->ConstB = 0.0f;
    NearFactor->Alpha.Expression = FarFactor;

    auto* WorldXY = MakeMask(WorldPos, true, true, false, false, -1760, 240);
    auto* WorldXZ = MakeMask(WorldPos, true, false, true, false, -1760, 340);
    auto* WorldYZ = MakeMask(WorldPos, false, true, true, false, -1760, 440);

    // 3. VertexNormalWS -> CliffSlopeMask (steep >33..52 deg) & WallAxisBlend (XZ vs YZ cliff face)
    auto* VertNorm = AddNode(NewObject<UMaterialExpressionVertexNormalWS>(Mat), -1760, 620);
    auto* NormX = MakeMask(VertNorm, true, false, false, false, -1540, 560);
    auto* NormY = MakeMask(VertNorm, false, true, false, false, -1540, 640);
    auto* NormZ = MakeMask(VertNorm, false, false, true, false, -1540, 720);

    auto* CliffSlopeStart = MakeScalarParam(TEXT("CliffSlopeStart"), 0.84f, -1540, 820);
    auto* CliffSlopeRange = MakeScalarParam(TEXT("CliffSlopeRange"), 0.22f, -1540, 880);

    auto* SlopeDiff = AddNode(NewObject<UMaterialExpressionSubtract>(Mat), -1340, 760);
    SlopeDiff->A.Expression = CliffSlopeStart;
    SlopeDiff->B.Expression = NormZ;

    auto* SlopeDiv = AddNode(NewObject<UMaterialExpressionDivide>(Mat), -1180, 760);
    SlopeDiv->A.Expression = SlopeDiff;
    SlopeDiv->B.Expression = CliffSlopeRange;

    auto* CliffSlopeMask = AddNode(NewObject<UMaterialExpressionSaturate>(Mat), -1020, 760);
    CliffSlopeMask->Input.Expression = SlopeDiv;

    auto* AbsNX = AddNode(NewObject<UMaterialExpressionAbs>(Mat), -1360, 560);
    AbsNX->Input.Expression = NormX;
    auto* AbsNY = AddNode(NewObject<UMaterialExpressionAbs>(Mat), -1360, 640);
    AbsNY->Input.Expression = NormY;

    auto* AxisDiff = AddNode(NewObject<UMaterialExpressionSubtract>(Mat), -1200, 600);
    AxisDiff->A.Expression = AbsNX;
    AxisDiff->B.Expression = AbsNY;

    auto* AxisSharp = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), -1040, 600);
    AxisSharp->A.Expression = AxisDiff;
    AxisSharp->ConstB = 4.0f;

    auto* AxisBias = AddNode(NewObject<UMaterialExpressionAdd>(Mat), -880, 600);
    AxisBias->A.Expression = AxisSharp;
    AxisBias->ConstB = 0.5f;

    auto* WallAxisBlend = AddNode(NewObject<UMaterialExpressionSaturate>(Mat), -720, 600);
    WallAxisBlend->Input.Expression = AxisBias;

    // 4. Sample all 4 top-down PBR ground surfaces (Rock XY, Grass, Garrigue, Forest)
    UMaterialExpression* GroundAlb[4] = {nullptr, nullptr, nullptr, nullptr};
    UMaterialExpression* GroundNrm[4] = {nullptr, nullptr, nullptr, nullptr};
    UMaterialExpression* GroundRgh[4] = {nullptr, nullptr, nullptr, nullptr};
    UMaterialExpressionScalarParameter* RockTileParam = nullptr;

    // Brightness of a scan relative to its own mean. A single ratio, not one per channel: dividing by
    // a low channel mean (blue of dry grass, 0.03) would exceed any clamp and hide the detail.
    auto MakeBrightnessRatio = [&](UMaterialExpression* Color, const FLinearColor& Mean, float Contrast, int32 X,
                                   int32 Y) {
        auto* Ratio = AddNode(NewObject<UMaterialExpressionCustom>(Mat), X, Y);
        Ratio->Description = TEXT("BrightnessRatio");
        Ratio->OutputType = CMOT_Float1;
        const float MeanLum = FMath::Max(0.3f * Mean.R + 0.59f * Mean.G + 0.11f * Mean.B, 0.02f);
        Ratio->Code = FString::Printf(TEXT("return pow(max(dot(c, float3(0.3, 0.59, 0.11)) * %.6f, 0.01), %.3f);"),
                                      1.0f / MeanLum, Contrast);
        Ratio->Inputs.Empty();
        FCustomInput& ColorIn = Ratio->Inputs.AddDefaulted_GetRef();
        ColorIn.InputName = TEXT("c");
        ColorIn.Input.Expression = Color;
        return Ratio;
    };

    for (int32 i = 0; i < 4; ++i)
    {
        const int32 BaseY = -100 + i * 260;
        const FString TileParamName = FString::Printf(TEXT("%sTileCm"), Surfaces[i].Name);
        auto* TileParam = MakeScalarParam(*TileParamName, Surfaces[i].DefaultTileCm, -1420, BaseY);
        if (i == 0)
        {
            RockTileParam = TileParam;
        }

        auto* UvDiv = AddNode(NewObject<UMaterialExpressionDivide>(Mat), -1220, BaseY);
        UvDiv->A.Expression = WorldXY;
        UvDiv->B.Expression = TileParam;

        // Albedo relative to its own mean at two scales. Mip-mapping brings both to 1 with
        // distance, so the detail keeps the aerial photo's colour and needs no fade.
        const FLinearColor Mean = AverageLinearColor(Surfaces[i].Albedo);
        auto* MidUv = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), -1220, BaseY - 80);
        MidUv->A.Expression = UvDiv;
        MidUv->ConstB = 0.137f;
        const FString AlbedoParam = FString::Printf(TEXT("%sAlbedo"), Surfaces[i].Name);
        auto Relative = [&](UMaterialExpression* Uv, int32 X) {
            return MakeBrightnessRatio(
                MakeTexParam(AlbedoParam, Surfaces[i].Albedo, SAMPLERTYPE_Color, Uv, X - 140, BaseY - 60), Mean, 1.0f,
                X, BaseY - 60);
        };
        auto* MidSoft = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -780, BaseY - 110);
        MidSoft->ConstA = 1.0f;
        MidSoft->B.Expression = Relative(MidUv, -900);
        MidSoft->ConstAlpha = 0.65f;
        auto* TwoScale = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), -700, BaseY - 60);
        TwoScale->A.Expression = Relative(UvDiv, -840);
        TwoScale->B.Expression = MidSoft;
        GroundAlb[i] = TwoScale;
        GroundNrm[i] = MakeTexParam(FString::Printf(TEXT("%sNormal"), Surfaces[i].Name), Surfaces[i].Normal,
                                    SAMPLERTYPE_Normal, UvDiv, -980, BaseY + 20);
        GroundRgh[i] = MakeTexParam(FString::Printf(TEXT("%sRoughness"), Surfaces[i].Name), Surfaces[i].Roughness,
                                    ChooseRoughnessSamplerType(Surfaces[i].Roughness), UvDiv, -980, BaseY + 100);
    }

    // Weighted sum of the 4 ground surfaces using LandcoverSplat RGBA (R=Rock, G=Grass, B=Garrigue, A=Forest)
    auto BlendFour = [&](UMaterialExpression* Nodes[4], int32 SrcOutputIdx, int32 X, int32 Y) -> UMaterialExpression* {
        constexpr float FallbackW[4] = {0.15f, 0.35f, 0.35f, 0.15f};
        UMaterialExpression* Acc = nullptr;
        for (int32 i = 0; i < 4; ++i)
        {
            auto* Term = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), X, Y + i * 70);
            Term->A.Connect(SrcOutputIdx, Nodes[i]);
            if (SplatSample != nullptr)
            {
                Term->B.Connect(i + 1, SplatSample); // 1=R, 2=G, 3=B, 4=A
            }
            else
            {
                Term->ConstB = FallbackW[i];
            }

            if (Acc == nullptr)
            {
                Acc = Term;
            }
            else
            {
                auto* Sum = AddNode(NewObject<UMaterialExpressionAdd>(Mat), X + 160, Y + i * 70);
                Sum->A.Expression = Acc;
                Sum->B.Expression = Term;
                Acc = Sum;
            }
        }
        return Acc;
    };

    UMaterialExpression* GroundAlbedoSum = BlendFour(GroundAlb, 0, -640, -140);
    UMaterialExpression* GroundNormalSum = BlendFour(GroundNrm, 0, -640, 180);
    UMaterialExpression* GroundRoughSum = BlendFour(GroundRgh, 1, -640, 500);

    // Stony soil shows between the plants in every biome of this limestone hill, and the photo's
    // 32 cm pixels are blank at standing height. Lay it over all ground at its true scale.
    if (bStonyGround)
    {
        auto* StoneTile = MakeScalarParam(TEXT("StonyGroundTileCm"), 260.0f, -1420, 1500);
        auto* StoneUv = AddNode(NewObject<UMaterialExpressionDivide>(Mat), -1220, 1500);
        StoneUv->A.Expression = WorldXY;
        StoneUv->B.Expression = StoneTile;
        auto* StoneAlb = MakeTexParam(TEXT("GarrigueAlbedo"), Surfaces[2].Albedo, SAMPLERTYPE_Color, StoneUv, -980, 1500);
        auto* StoneNrm = MakeTexParam(TEXT("GarrigueNormal"), Surfaces[2].Normal, SAMPLERTYPE_Normal, StoneUv, -980, 1600);
        auto* Relief = MakeBrightnessRatio(StoneAlb, AverageLinearColor(Surfaces[2].Albedo), 1.4f, -780, 1500);
        auto* Product = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), -460, 1500);
        Product->A.Expression = GroundAlbedoSum;
        Product->B.Expression = Relief;
        GroundAlbedoSum = Product;
        auto* NormalMix = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -460, 1600);
        NormalMix->A.Expression = GroundNormalSum;
        NormalMix->B.Expression = StoneNrm;
        NormalMix->ConstAlpha = 0.65f;
        GroundNormalSum = NormalMix;
    }

    // 5. Biplanar Limestone Cliff projection (XZ & YZ walls) for steep slopes
    auto* RockUvXZ = AddNode(NewObject<UMaterialExpressionDivide>(Mat), -1220, 1020);
    RockUvXZ->A.Expression = WorldXZ;
    RockUvXZ->B.Expression = RockTileParam;

    auto* RockUvYZ = AddNode(NewObject<UMaterialExpressionDivide>(Mat), -1220, 1140);
    RockUvYZ->A.Expression = WorldYZ;
    RockUvYZ->B.Expression = RockTileParam;

    auto* RockXZAlb = MakeTexParam(TEXT("RockAlbedo"), Surfaces[0].Albedo, SAMPLERTYPE_Color, RockUvXZ, -980, 980);
    auto* RockYZAlb = MakeTexParam(TEXT("RockAlbedo"), Surfaces[0].Albedo, SAMPLERTYPE_Color, RockUvYZ, -980, 1080);
    auto* RockXZNrm = MakeTexParam(TEXT("RockNormal"), Surfaces[0].Normal, SAMPLERTYPE_Normal, RockUvXZ, -980, 1180);
    auto* RockYZNrm = MakeTexParam(TEXT("RockNormal"), Surfaces[0].Normal, SAMPLERTYPE_Normal, RockUvYZ, -980, 1280);

    auto* CliffRockAlb = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -640, 1020);
    CliffRockAlb->A.Expression = RockXZAlb;
    CliffRockAlb->B.Expression = RockYZAlb;
    CliffRockAlb->Alpha.Expression = WallAxisBlend;

    auto* CliffRockNrm = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -640, 1220);
    CliffRockNrm->A.Expression = RockXZNrm;
    CliffRockNrm->B.Expression = RockYZNrm;
    CliffRockNrm->Alpha.Expression = WallAxisBlend;

    // 6. Macro variation noise (~40 m) to eliminate any visible tiling across valleys
    auto* MacroNoise = AddNode(NewObject<UMaterialExpressionNoise>(Mat), -640, 1420);
    MacroNoise->Scale = 0.00025f;
    MacroNoise->Quality = 1;
    MacroNoise->NoiseFunction = NOISEFUNCTION_SimplexTex;
    MacroNoise->bTurbulence = false;
    MacroNoise->Levels = 2;
    MacroNoise->OutputMin = 0.0f;
    MacroNoise->OutputMax = 1.0f;

    // 7. BaseColor = aerial photo x relative surface detail. The photo sets hue and brightness,
    //    the scanned surfaces add the centimetre-to-metre structure that 20 cm imagery lacks.
    auto* DetailColorStrength = MakeScalarParam(TEXT("DetailColorStrength"), 0.85f, -400, -320);
    // Tiled detail repeats visibly on far slopes, where the photo alone has enough structure.
    auto* DetailAlpha = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), -300, -320);
    DetailAlpha->A.Expression = DetailColorStrength;
    DetailAlpha->B.Expression = NearFactor;
    auto ApplyDetail = [&](UMaterialExpression* Photo, UMaterialExpression* Ratio, int32 Y) {
        auto* Mix = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -220, Y);
        Mix->ConstA = 1.0f;
        Mix->B.Expression = Ratio;
        Mix->Alpha.Expression = DetailAlpha;
        auto* Bounded = AddNode(NewObject<UMaterialExpressionClamp>(Mat), -60, Y);
        Bounded->Input.Expression = Mix;
        Bounded->MinDefault = 0.25f;
        Bounded->MaxDefault = 1.8f;
        auto* Product = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), 120, Y);
        Product->A.Expression = Photo;
        Product->B.Expression = Bounded;
        return Product;
    };
    auto* FlatDetailedOrtho = ApplyDetail(OrthoSample, GroundAlbedoSum, -200);

    // A top-down photo smears down cliff faces. Keep only its low-frequency hue there and let
    // the side-projected rock carry the structure.
    auto* OrthoHue = AddNode(NewObject<UMaterialExpressionTextureSample>(Mat), -400, 900);
    OrthoHue->Texture = OrthoTex;
    OrthoHue->SamplerType = SAMPLERTYPE_Color;
    OrthoHue->SamplerSource = SSM_Clamp_WorldGroupSettings;
    OrthoHue->Coordinates.Expression = CoordsExpr;
    OrthoHue->MipValueMode = TMVM_MipBias;
    OrthoHue->ConstMipValue = 4;
    auto* RockRatio = MakeBrightnessRatio(CliffRockAlb, AverageLinearColor(Surfaces[0].Albedo), 1.0f, -400, 1020);
    auto* TintedCliffRock = ApplyDetail(OrthoHue, RockRatio, 1000);

    auto* CliffOrthoBlend = MakeScalarParam(TEXT("CliffOrthoBlend"), 1.0f, 120, 880);
    auto* CliffColorAlpha = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), 280, 900);
    CliffColorAlpha->A.Expression = CliffSlopeMask;
    CliffColorAlpha->B.Expression = CliffOrthoBlend;

    auto* FinalBaseColor = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), 480, -120);
    FinalBaseColor->A.Expression = FlatDetailedOrtho;
    FinalBaseColor->B.Expression = TintedCliffRock;
    FinalBaseColor->Alpha.Expression = CliffColorAlpha;

    // The photo already contains sunlight. Scale it back to plausible ground albedo.
    auto* PhotoAlbedoScale = MakeScalarParam(TEXT("PhotoAlbedoScale"), PhotoAlbedoScaleDefault, 480, 0);
    auto* ScaledBaseColor = AddNode(NewObject<UMaterialExpressionMultiply>(Mat), 640, -60);
    ScaledBaseColor->A.Expression = FinalBaseColor;
    ScaledBaseColor->B.Expression = PhotoAlbedoScale;

    // 8. Normal: blend ground normal + triplanar cliff normal, fade intensity gracefully with distance
    auto* CombinedNormal = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -100, 260);
    CombinedNormal->A.Expression = GroundNormalSum;
    CombinedNormal->B.Expression = CliffRockNrm;
    CombinedNormal->Alpha.Expression = CliffSlopeMask;

    auto* DetailNormalStrength = MakeScalarParam(TEXT("DetailNormalStrength"), 1.0f, -100, 400);
    auto* NormalIntensity = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), 120, 360);
    NormalIntensity->ConstA = 0.35f;
    NormalIntensity->B.Expression = DetailNormalStrength;
    NormalIntensity->Alpha.Expression = NearFactor;

    auto* FlatNormal = AddNode(NewObject<UMaterialExpressionConstant3Vector>(Mat), 120, 200);
    FlatNormal->Constant = FLinearColor(0.0f, 0.0f, 1.0f);

    auto* FinalNormal = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), 340, 260);
    FinalNormal->A.Expression = FlatNormal;
    FinalNormal->B.Expression = CombinedNormal;
    FinalNormal->Alpha.Expression = NormalIntensity;

    // 9. Roughness: blend ground roughness + rock roughness on cliffs + subtle macro variation
    auto* CombinedRough = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -100, 560);
    CombinedRough->A.Expression = GroundRoughSum;
    CombinedRough->B.Connect(1, GroundRgh[0]); // Rock roughness R channel
    CombinedRough->Alpha.Expression = CliffSlopeMask;

    auto* MacroRoughOffset = AddNode(NewObject<UMaterialExpressionLinearInterpolate>(Mat), -100, 700);
    MacroRoughOffset->ConstA = -0.05f;
    MacroRoughOffset->ConstB = 0.05f;
    MacroRoughOffset->Alpha.Expression = MacroNoise;

    auto* RoughPlusMacro = AddNode(NewObject<UMaterialExpressionAdd>(Mat), 120, 600);
    RoughPlusMacro->A.Expression = CombinedRough;
    RoughPlusMacro->B.Expression = MacroRoughOffset;

    auto* FinalRoughness = AddNode(NewObject<UMaterialExpressionClamp>(Mat), 320, 600);
    FinalRoughness->Input.Expression = RoughPlusMacro;
    FinalRoughness->MinDefault = 0.55f;
    FinalRoughness->MaxDefault = 0.98f;

    auto* SpecularExpr = AddNode(NewObject<UMaterialExpressionConstant>(Mat), 320, 720);
    SpecularExpr->R = 0.18f;

    UMaterialEditorOnlyData* EditorData = Mat->GetEditorOnlyData();
    if (EditorData != nullptr)
    {
        EditorData->BaseColor.Connect(0, ScaledBaseColor);
        EditorData->Roughness.Connect(0, FinalRoughness);
        EditorData->Specular.Connect(0, SpecularExpr);
        EditorData->Normal.Connect(0, FinalNormal);
    }

    Mat->PreEditChange(nullptr);
    Mat->PostEditChange();

    FAssetRegistryModule::AssetCreated(Mat);
    Package->MarkPackageDirty();

    const FString PackageFileName = FPackageName::LongPackageNameToFilename(
        MatPackagePath, FPackageName::GetAssetPackageExtension());
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    UPackage::SavePackage(Package, Mat, *PackageFileName, SaveArgs);

    UE_LOG(LogWindSimUE, Log,
           TEXT("WindSimEditorLibrary: Created Hybrid Ortho+Landcover+Triplanar PBR material %s "
                "(splat=%s, megascans_dropins=%d/4)"),
           *MatPackagePath, (SplatTex != nullptr) ? TEXT("yes") : TEXT("fallback"), DropInCount);
    return Mat;
#else
    (void)OrthoTextureAssetPath;
    (void)LandscapeQuads;
    (void)LandcoverSplatAssetPath;
    return nullptr;
#endif
}

#if WITH_EDITOR
namespace
{
    /** Card-based plant with explicit normals and UVs, one instance per LOD. */
    struct FLeafMesh
    {
        FMeshDescription Desc;
        FStaticMeshAttributes Attrs;
        FPolygonGroupID Group;

        FLeafMesh() : Attrs(Desc)
        {
            Attrs.Register();
            Attrs.GetVertexInstanceUVs().SetNumChannels(1);
            Group = Desc.CreatePolygonGroup();
            Attrs.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Default");
        }

        // Colour: R = ambient occlusion, G = per-card variation, B = 1 for bark.
        void AddQuad(const FVector3f (&P)[4], const FVector3f (&N)[4], const FVector2f (&Uv)[4], const FVector4f& Color)
        {
            FVertexInstanceID Vi[4];
            for (int32 I = 0; I < 4; ++I)
            {
                const FVertexID V = Desc.CreateVertex();
                Attrs.GetVertexPositions()[V] = P[I];
                Vi[I] = Desc.CreateVertexInstance(V);
                Attrs.GetVertexInstanceNormals()[Vi[I]] = N[I];
                Attrs.GetVertexInstanceTangents()[Vi[I]] = (P[1] - P[0]).GetSafeNormal();
                Attrs.GetVertexInstanceBinormalSigns()[Vi[I]] = 1.0f;
                Attrs.GetVertexInstanceColors()[Vi[I]] = Color;
                Attrs.GetVertexInstanceUVs().Set(Vi[I], 0, Uv[I]);
            }
            Desc.CreatePolygon(Group, {Vi[0], Vi[1], Vi[2]});
            Desc.CreatePolygon(Group, {Vi[0], Vi[2], Vi[3]});
        }

        void AddTrunk(float Height, float Radius, int32 Sides)
        {
            for (int32 I = 0; I < Sides; ++I)
            {
                const float A0 = 2.0f * PI * I / Sides, A1 = 2.0f * PI * (I + 1) / Sides;
                const FVector3f D0(FMath::Cos(A0), FMath::Sin(A0), 0), D1(FMath::Cos(A1), FMath::Sin(A1), 0);
                const FVector3f Top(0, 0, Height);
                AddQuad({D0 * Radius, D1 * Radius, Top + D1 * Radius * 0.45f, Top + D0 * Radius * 0.45f},
                        {D0, D1, D1, D0}, {FVector2f(0, 0), FVector2f(0, 0), FVector2f(0, 0), FVector2f(0, 0)},
                        FVector4f(0.6f, 0.5f, 1.0f, 1.0f));
            }
        }

        /** Fills a crown lobe with cards. bPine selects the needle half of the leaf atlas. */
        void AddLobe(FRandomStream& Rng, const FVector3f& Center, const FVector3f& Radii, int32 Cards,
                     float CardSize, bool bPine, const FVector3f& CrownCenter, float CrownRadius, float CardHeight = 1.0f)
        {
            for (int32 I = 0; I < Cards; ++I)
            {
                FVector3f Dir(Rng.GetUnitVector());
                Dir.Z = Dir.Z < -0.35f ? -Dir.Z : Dir.Z;
                const float Shell = FMath::Pow(Rng.FRand(), 0.30f);
                const FVector3f Pos = Center + Dir * Radii * Shell * 0.92f;
                FVector3f Facing = (Dir + FVector3f(Rng.GetUnitVector()) * 0.75f).GetSafeNormal();
                FVector3f Side = FVector3f::CrossProduct(Facing, FVector3f(Rng.GetUnitVector())).GetSafeNormal();
                if (Side.IsNearlyZero()) Side = FVector3f(1, 0, 0);
                const FVector3f Up = FVector3f::CrossProduct(Side, Facing);
                const float Half = CardSize * Rng.FRandRange(0.38f, 0.62f);
                FVector3f P[4] = {Pos - Side * Half - Up * Half, Pos + Side * Half - Up * Half,
                                  Pos + Side * Half + Up * Half, Pos - Side * Half + Up * Half};
                // A slender tree stretches its unit mesh upwards. Flat cards come out square.
                for (FVector3f& Corner : P) Corner.Z = Pos.Z + (Corner.Z - Pos.Z) * CardHeight;
                // Crown-sphere normals give the soft volume lighting of real foliage.
                FVector3f N[4];
                for (int32 K = 0; K < 4; ++K)
                {
                    N[K] = ((P[K] - CrownCenter) / CrownRadius + FVector3f(0, 0, 0.35f)).GetSafeNormal();
                }
                const float U0 = bPine ? 0.5f : 0.0f;
                const float Height01 = FMath::Clamp((Pos.Z - Center.Z + Radii.Z) / (2.0f * Radii.Z), 0.0f, 1.0f);
                const float Ao = FMath::Clamp(0.30f + 0.45f * Shell * Shell + 0.35f * Height01, 0.25f, 1.0f);
                AddQuad(P, N, {FVector2f(U0, 1), FVector2f(U0 + 0.5f, 1), FVector2f(U0 + 0.5f, 0), FVector2f(U0, 0)},
                        FVector4f(Ao, Rng.FRand(), 0.0f, 1.0f));
            }
        }
    };

    bool SaveLeafMesh(const FString& AssetDir, const TCHAR* Name, TArray<FLeafMesh*> Lods,
                      UMaterialInterface* Material)
    {
        const FString Path = AssetDir / TEXT("Foliage") / Name;
        UPackage* Package = CreatePackage(*Path);
        Package->FullyLoad();
        auto* Mesh = NewObject<UStaticMesh>(Package, Name, RF_Public | RF_Standalone);
        Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, TEXT("Default")));
        TArray<const FMeshDescription*> Descs;
        for (const FLeafMesh* Lod : Lods) Descs.Add(&Lod->Desc);
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bBuildSimpleCollision = false;
        Params.bFastBuild = false;
        if (!Mesh->BuildFromMeshDescriptions(Descs, Params))
        {
            return false;
        }
        const float ScreenSizes[] = {1.0f, 0.10f, 0.035f};
        Mesh->bAutoComputeLODScreenSize = false;
        for (int32 I = 0; I < Lods.Num(); ++I)
        {
            FStaticMeshSourceModel& Model = Mesh->GetSourceModel(I);
            Model.BuildSettings.bRecomputeNormals = false;
            Model.BuildSettings.bRecomputeTangents = false;
            Model.BuildSettings.bGenerateLightmapUVs = false;
            Model.ScreenSize.Default = ScreenSizes[I];
        }
        Mesh->PostEditChange();
        FAssetRegistryModule::AssetCreated(Mesh);
        Package->MarkPackageDirty();
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        return UPackage::SavePackage(Package, Mesh, *FPackageName::LongPackageNameToFilename(
            Path, FPackageName::GetAssetPackageExtension()), SaveArgs);
    }

    /** Leaf atlas: broadleaf sprays on the left half, pine needle tufts on the right half. */
    UTexture2D* GenerateLeafAtlas(const FString& AssetDir)
    {
        constexpr int32 Half = 512, Width = Half * 2;
        TArray<uint8> Px;
        Px.SetNumZeroed(Width * Half * 4);
        for (int32 I = 0; I < Width * Half; ++I) { Px[I * 4] = Px[I * 4 + 1] = Px[I * 4 + 2] = 110; }
        FRandomStream Rng(1875);
        const auto Stroke = [&](int32 X0, FVector2D From, FVector2D Dir, double Length, double Radius, bool bLeaf)
        {
            const double Shade = Rng.FRandRange(0.55f, 1.0f);
            const int32 Steps = FMath::CeilToInt(Length * 2.0);
            for (int32 S = 0; S <= Steps; ++S)
            {
                const double T = static_cast<double>(S) / Steps;
                const double R = bLeaf ? Radius * FMath::Sin(PI * FMath::Clamp(T * 0.92 + 0.06, 0.0, 1.0)) : Radius;
                const FVector2D C = From + Dir * Length * T;
                for (int32 Y = FMath::FloorToInt(C.Y - R); Y <= C.Y + R; ++Y)
                for (int32 X = FMath::FloorToInt(C.X - R); X <= C.X + R; ++X)
                {
                    if (X < 2 || Y < 2 || X >= Half - 2 || Y >= Half - 2 ||
                        FVector2D::DistSquared(FVector2D(X, Y), C) > R * R + 0.25) continue;
                    const int32 I = (Y * Width + X0 + X) * 4;
                    const double Vein = bLeaf && FMath::Abs(FVector2D::CrossProduct(Dir, FVector2D(X, Y) - From)) < 1.0 ? 1.15 : 1.0;
                    const uint8 V = static_cast<uint8>(FMath::Clamp(255.0 * Shade * Vein * (0.78 + 0.22 * T), 0.0, 255.0));
                    Px[I] = Px[I + 1] = Px[I + 2] = V;
                    Px[I + 3] = 255;
                }
            }
        };
        const FVector2D Mid(Half * 0.5, Half * 0.5);
        for (int32 I = 0; I < 210; ++I)
        {
            const double A = Rng.FRandRange(0.0f, 2.0f * PI), D = Half * 0.40 * FMath::Sqrt(Rng.FRand());
            const FVector2D Out(FMath::Cos(A), FMath::Sin(A));
            const double B = A + Rng.FRandRange(-1.1f, 1.1f);
            Stroke(0, Mid + Out * D, FVector2D(FMath::Cos(B), FMath::Sin(B)), Rng.FRandRange(26.0f, 44.0f), Rng.FRandRange(7.0f, 11.0f), true);
        }
        for (int32 T = 0; T < 34; ++T)
        {
            const double A = Rng.FRandRange(0.0f, 2.0f * PI), D = Half * 0.34 * FMath::Sqrt(Rng.FRand());
            const FVector2D Tuft = Mid + FVector2D(FMath::Cos(A), FMath::Sin(A)) * D;
            for (int32 I = 0; I < 30; ++I)
            {
                const double B = Rng.FRandRange(0.0f, 2.0f * PI);
                Stroke(Half, Tuft, FVector2D(FMath::Cos(B), FMath::Sin(B)), Rng.FRandRange(38.0f, 72.0f), 1.9, false);
            }
        }
        const FString Path = AssetDir / TEXT("Foliage/T_LeafAtlas");
        if (!SaveTextureAsset2D(Path, TEXT("T_LeafAtlas"), Width, Half, Px, false, TC_Default, TA_Clamp))
        {
            return nullptr;
        }
        auto* Tex = LoadObject<UTexture2D>(nullptr, *Path);
        // Keep leaf density constant with distance instead of thinning to bare branches.
        Tex->bDoScaleMipsForAlphaCoverage = true;
        Tex->AlphaCoverageThresholds = FVector4(0, 0, 0, 0.4);
        Tex->PostEditChange();
        FSavePackageArgs SaveArgs;
        SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
        UPackage::SavePackage(Tex->GetPackage(), Tex, *FPackageName::LongPackageNameToFilename(
            Path, FPackageName::GetAssetPackageExtension()), SaveArgs);
        return Tex;
    }
}
#endif

bool UWindSimEditorLibrary::GeneratePhotoFoliage(const FString& OrthoTextureAssetPath, const FString& AssetDir,
                                                 double PhotoCenterEastM, double PhotoCenterNorthM,
                                                 double PhotoSpanM, bool bAlpine)
{
#if WITH_EDITOR
    auto* Ortho = LoadObject<UTexture2D>(nullptr, *OrthoTextureAssetPath);
    UTexture2D* Atlas = GenerateLeafAtlas(AssetDir);
    if (Ortho == nullptr || Atlas == nullptr)
    {
        return false;
    }
    const FString MatPath = AssetDir / TEXT("M_ProvenceLeaf");
    UPackage* Package = CreatePackage(*MatPath);
    Package->FullyLoad();
    auto* Mat = NewObject<UMaterial>(Package, TEXT("M_ProvenceLeaf"), RF_Public | RF_Standalone);
    Mat->BlendMode = BLEND_Masked;
    Mat->OpacityMaskClipValue = 0.4f;
    Mat->TwoSided = true;
    Mat->SetShadingModel(MSM_TwoSidedFoliage);
    Mat->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes, true);
    const auto Add = [Mat](auto* Node) { Mat->GetExpressionCollection().AddExpression(Node); return Node; };

    auto* World = Add(NewObject<UMaterialExpressionWorldPosition>(Mat));
    auto* WorldXY = Add(NewObject<UMaterialExpressionComponentMask>(Mat));
    WorldXY->Input.Expression = World;
    WorldXY->R = WorldXY->G = 1;
    auto* Scaled = Add(NewObject<UMaterialExpressionDivide>(Mat));
    Scaled->A.Expression = WorldXY;
    Scaled->ConstB = static_cast<float>(PhotoSpanM * 100.0);
    auto* PhotoUv = Add(NewObject<UMaterialExpressionAdd>(Mat));
    PhotoUv->A.Expression = Scaled;
    auto* PhotoOffset = Add(NewObject<UMaterialExpressionConstant2Vector>(Mat));
    PhotoOffset->R = static_cast<float>(0.5 - PhotoCenterEastM / PhotoSpanM);
    PhotoOffset->G = static_cast<float>(0.5 + PhotoCenterNorthM / PhotoSpanM); // V runs south
    PhotoUv->B.Expression = PhotoOffset;
    auto* Photo = Add(NewObject<UMaterialExpressionTextureSample>(Mat));
    Photo->Texture = Ortho;
    Photo->SamplerType = SAMPLERTYPE_Color;
    Photo->SamplerSource = SSM_Clamp_WorldGroupSettings;
    Photo->Coordinates.Expression = PhotoUv;
    Photo->MipValueMode = TMVM_MipBias;
    const bool bFarPhoto = PhotoSpanM > 5200.0;
    Photo->ConstMipValue = bFarPhoto ? 1 : 2; // The far photo has larger pixels
    auto* Leaf = Add(NewObject<UMaterialExpressionTextureSample>(Mat));
    Leaf->Texture = Atlas;
    Leaf->SamplerType = SAMPLERTYPE_LinearColor;
    auto* Vc = Add(NewObject<UMaterialExpressionVertexColor>(Mat));
    auto* Random = Add(NewObject<UMaterialExpressionPerInstanceRandom>(Mat));

    auto* Shade = Add(NewObject<UMaterialExpressionCustom>(Mat));
    Shade->Description = TEXT("LeafColor");
    Shade->OutputType = CMOT_Float3;
    Shade->Code = FString(bAlpine
        ? TEXT("float3 species = lerp(float3(0.030,0.062,0.020), float3(0.058,0.096,0.030), rnd);\n")
        : TEXT("float3 species = lerp(float3(0.040,0.062,0.022), float3(0.075,0.092,0.034), rnd);\n")) + TEXT(
        "float lum = dot(photo, float3(0.3,0.59,0.11));\n"
        "float3 crown = lerp(species, photo * min(1.0, 0.11 / max(lum, 0.01)), photoShare);\n"
        "float3 leafCol = crown * 0.62 * (0.45 + 0.95 * leaf) * vc.r * (0.8 + 0.4 * vc.g);\n"
        "return lerp(leafCol, float3(0.11,0.085,0.062) * vc.r, vc.b);");
    // Forest photos of north faces are blue with shade. Keep less of their hue there.
    Shade->Code = Shade->Code.Replace(TEXT("photoShare"), bAlpine ? TEXT("0.3") : TEXT("0.6"));
    Shade->Inputs.Empty();
    const auto Input = [&](const TCHAR* InName, UMaterialExpression* Node, int32 Output = 0)
    {
        FCustomInput& In = Shade->Inputs.AddDefaulted_GetRef();
        In.InputName = InName;
        In.Input.Connect(Output, Node);
    };
    Input(TEXT("photo"), Photo);
    Input(TEXT("leaf"), Leaf, 1);
    Input(TEXT("vc"), Vc);
    Input(TEXT("rnd"), Random);

    auto* BarkOpaque = Add(NewObject<UMaterialExpressionAdd>(Mat));
    BarkOpaque->A.Connect(4, Leaf);
    BarkOpaque->B.Connect(3, Vc);
    auto* Through = Add(NewObject<UMaterialExpressionMultiply>(Mat));
    Through->A.Expression = Shade;
    Through->ConstB = 0.55f;
    auto* Rough = Add(NewObject<UMaterialExpressionConstant>(Mat));
    Rough->R = 0.82f;
    auto* Spec = Add(NewObject<UMaterialExpressionConstant>(Mat));
    Spec->R = 0.15f;
    auto* Data = Mat->GetEditorOnlyData();
    Data->BaseColor.Connect(0, Shade);
    Data->SubsurfaceColor.Connect(0, Through);
    Data->OpacityMask.Connect(0, BarkOpaque);
    Data->Roughness.Connect(0, Rough);
    Data->Specular.Connect(0, Spec);
    Mat->PreEditChange(nullptr);
    Mat->PostEditChange();
    FAssetRegistryModule::AssetCreated(Mat);
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    if (!UPackage::SavePackage(Package, Mat, *FPackageName::LongPackageNameToFilename(
            MatPath, FPackageName::GetAssetPackageExtension()), SaveArgs))
    {
        return false;
    }

    // Unit plants: 100 cm tall and about 100 cm across; instances scale them.
    struct FLobe { FVector3f C, R; float Share; };
    const auto Build = [&](const TCHAR* Name, const TArray<FLobe>& Lobes, bool bPine, float TrunkHeight, float TrunkRadius,
                           const int32 (&Cards)[3], const float (&Sizes)[3], const FVector3f& Center, float Radius,
                           float CardHeight = 1.0f)
    {
        FLeafMesh Lods[3];
        for (int32 L = 0; L < 3; ++L)
        {
            FRandomStream Rng(77);
            if (TrunkHeight > 0.0f && L < 2) Lods[L].AddTrunk(TrunkHeight, TrunkRadius, L == 0 ? 6 : 3);
            for (const FLobe& Lobe : Lobes)
            {
                Lods[L].AddLobe(Rng, Lobe.C, Lobe.R, FMath::Max(1, FMath::RoundToInt(Cards[L] * Lobe.Share)),
                                Sizes[L], bPine, Center, Radius, CardHeight);
            }
        }
        return SaveLeafMesh(AssetDir, Name, {&Lods[0], &Lods[1], &Lods[2]}, Mat);
    };
    TArray<FLobe> Spruce; // A cone of overlapping whorls
    for (int32 I = 0; I < 11; ++I)
    {
        const float T = I / 10.0f, Radius = 4.0f + 43.0f * FMath::Pow(1.0f - T, 0.9f);
        Spruce.Add({FVector3f(0, 0, 13.0f + 79.0f * T), FVector3f(Radius, Radius, 7.5f), 0.045f + 0.1f * (1.0f - T)});
    }
    // Forest trees are several times higher than wide. Their cards are flattened to come out square.
    const float ProvenceCard = bFarPhoto ? 0.5f : 1.0f;
    const bool bOk = bAlpine ?
        Build(TEXT("SM_PhotoSpruce"),
              Spruce,
              true, 92.0f, 1.8f, {330, 120, 34}, {21.0f, 32.0f, 52.0f}, FVector3f(0, 0, 40), 55.0f, 0.3f) &&
        Build(TEXT("SM_PhotoBroadleaf"),
              {{FVector3f(0, 0, 60), FVector3f(42, 40, 36), 0.45f}, {FVector3f(18, 14, 48), FVector3f(28, 27, 28), 0.2f},
               {FVector3f(-20, -10, 52), FVector3f(27, 28, 28), 0.2f}, {FVector3f(3, -14, 78), FVector3f(26, 24, 21), 0.15f}},
              false, 52.0f, 2.6f, {230, 80, 24}, {25.0f, 40.0f, 62.0f}, FVector3f(0, 0, 48), 52.0f, 0.5f) &&
        Build(TEXT("SM_PhotoShrub"),
              {{FVector3f(0, 0, 40), FVector3f(40, 37, 40), 0.6f}, {FVector3f(18, -14, 32), FVector3f(26, 26, 30), 0.4f}},
              false, 0.0f, 0.0f, {44, 16, 6}, {38.0f, 56.0f, 80.0f}, FVector3f(0, 0, 15), 55.0f)
        :
        Build(TEXT("SM_PhotoPine"),
              {{FVector3f(0, 0, 66), FVector3f(38, 36, 20), 0.36f}, {FVector3f(20, -12, 78), FVector3f(26, 24, 14), 0.22f},
               {FVector3f(-19, 14, 76), FVector3f(25, 27, 14), 0.22f}, {FVector3f(2, 3, 88), FVector3f(22, 21, 12), 0.20f}},
              true, 78.0f, 3.2f, {150, 52, 16}, {25.0f, 38.0f, 58.0f}, FVector3f(0, 0, 62), 45.0f, ProvenceCard) &&
        Build(TEXT("SM_PhotoOak"),
              {{FVector3f(0, 0, 58), FVector3f(40, 38, 36), 0.5f}, {FVector3f(20, 14, 52), FVector3f(26, 25, 26), 0.25f},
               {FVector3f(-19, -13, 60), FVector3f(26, 27, 28), 0.25f}},
              false, 50.0f, 3.6f, {150, 52, 16}, {24.0f, 38.0f, 58.0f}, FVector3f(0, 0, 45), 50.0f, ProvenceCard) &&
        Build(TEXT("SM_PhotoShrub"),
              {{FVector3f(0, 0, 38), FVector3f(38, 35, 38), 0.6f}, {FVector3f(20, -13, 28), FVector3f(24, 24, 26), 0.4f}},
              false, 0.0f, 0.0f, {44, 16, 6}, {38.0f, 56.0f, 80.0f}, FVector3f(0, 0, 15), 55.0f);
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimEditorLibrary: Photo-tinted foliage %s"), bOk ? TEXT("generated") : TEXT("FAILED"));
    return bOk;
#else
    return false;
#endif
}

ALandscape* UWindSimEditorLibrary::ImportSiteLandscape(
    const FString& HeightmapPngPath,
    const FString& MetaJsonPath,
    UMaterialInterface* LandscapeMaterial,
    const FString& Label)
{
#if WITH_EDITOR
    UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
    if (World == nullptr)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("ImportSiteLandscape: No editor world"));
        return nullptr;
    }

    int32 WidthPx = 4033;
    int32 HeightPx = 4033;
    int32 SectionsPerComp = 2;
    int32 QuadsPerSection = 63;
    FVector LocationCm(-260000.0, -260000.0, 25600.0);
    FVector ScaleCm(128.96825396825398, 128.96825396825398, 100.0);

    FString JsonText;
    if (FPaths::FileExists(MetaJsonPath) && FFileHelper::LoadFileToString(JsonText, *MetaJsonPath))
    {
        TSharedPtr<FJsonObject> RootObj;
        TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
        if (FJsonSerializer::Deserialize(Reader, RootObj) && RootObj.IsValid())
        {
            RootObj->TryGetNumberField(TEXT("width_px"), WidthPx);
            RootObj->TryGetNumberField(TEXT("height_px"), HeightPx);
            RootObj->TryGetNumberField(TEXT("sections_per_component"), SectionsPerComp);
            RootObj->TryGetNumberField(TEXT("quads_per_section"), QuadsPerSection);

            const TSharedPtr<FJsonObject>* UeXfObj = nullptr;
            if (RootObj->TryGetObjectField(TEXT("ue_transform"), UeXfObj) && UeXfObj != nullptr && (*UeXfObj).IsValid())
            {
                const TArray<TSharedPtr<FJsonValue>>* LocArr = nullptr;
                if ((*UeXfObj)->TryGetArrayField(TEXT("location_cm"), LocArr) && LocArr->Num() == 3)
                {
                    LocationCm = FVector((*LocArr)[0]->AsNumber(), (*LocArr)[1]->AsNumber(), (*LocArr)[2]->AsNumber());
                }
                const TArray<TSharedPtr<FJsonValue>>* ScaleArr = nullptr;
                if ((*UeXfObj)->TryGetArrayField(TEXT("scale_cm"), ScaleArr) && ScaleArr->Num() == 3)
                {
                    ScaleCm = FVector((*ScaleArr)[0]->AsNumber(), (*ScaleArr)[1]->AsNumber(), (*ScaleArr)[2]->AsNumber());
                }
            }
        }
    }

    TArray<uint8> CompressedBytes;
    if (!FFileHelper::LoadFileToArray(CompressedBytes, *HeightmapPngPath))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("ImportSiteLandscape: Failed to read PNG %s"), *HeightmapPngPath);
        return nullptr;
    }

    IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
    if (!ImageWrapper.IsValid() || !ImageWrapper->SetCompressed(CompressedBytes.GetData(), CompressedBytes.Num()))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("ImportSiteLandscape: Invalid PNG %s"), *HeightmapPngPath);
        return nullptr;
    }

    const int32 ImgW = ImageWrapper->GetWidth();
    const int32 ImgH = ImageWrapper->GetHeight();
    TArray64<uint8> RawGray16;
    if (!ImageWrapper->GetRaw(ERGBFormat::Gray, 16, RawGray16))
    {
        UE_LOG(LogWindSimUE, Error, TEXT("ImportSiteLandscape: Failed to decode 16-bit grayscale PNG %s"), *HeightmapPngPath);
        return nullptr;
    }

    const int64 ExpectedSamples = static_cast<int64>(ImgW) * static_cast<int64>(ImgH);
    if (RawGray16.Num() != ExpectedSamples * 2)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("ImportSiteLandscape: Unexpected raw byte count (%lld vs %lld)"),
               RawGray16.Num(), ExpectedSamples * 2);
        return nullptr;
    }

    TArray<uint16> HeightData;
    HeightData.SetNumUninitialized(static_cast<int32>(ExpectedSamples));
    FMemory::Memcpy(HeightData.GetData(), RawGray16.GetData(), static_cast<SIZE_T>(ExpectedSamples * 2));

    FActorSpawnParameters SpawnParams;
    SpawnParams.Name = Label == TEXT("P1_SiteLandscape") ? FName(TEXT("SiteLandscape")) : FName(*Label);
    ALandscape* Landscape = World->SpawnActor<ALandscape>(ALandscape::StaticClass(), LocationCm, FRotator::ZeroRotator, SpawnParams);
    if (Landscape == nullptr)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("ImportSiteLandscape: Failed to spawn ALandscape"));
        return nullptr;
    }

    Landscape->SetActorLabel(Label);
    Landscape->SetActorLocation(LocationCm);
    Landscape->SetActorScale3D(ScaleCm);
    if (LandscapeMaterial != nullptr)
    {
        Landscape->LandscapeMaterial = LandscapeMaterial;
    }

    const FGuid LandscapeGuid = FGuid::NewGuid();
    TMap<FGuid, TArray<uint16>> HeightDataPerLayer;
    HeightDataPerLayer.Add(FGuid(), MoveTemp(HeightData));

    TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayersPerLayer;
    MaterialLayersPerLayer.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());

    Landscape->Import(
        LandscapeGuid,
        0, 0, ImgW - 1, ImgH - 1,
        SectionsPerComp,
        QuadsPerSection,
        HeightDataPerLayer,
        *HeightmapPngPath,
        MaterialLayersPerLayer,
        ELandscapeImportAlphamapType::Additive,
        TArrayView<const FLandscapeLayer>());

    Landscape->MaxLODLevel = -1;
    Landscape->LOD0ScreenSize = 0.5f;
    Landscape->LODDistributionSetting = 1.5f;
    Landscape->StaticLightingLOD = 0;
    Landscape->PostEditChange();

    UE_LOG(LogWindSimUE, Log,
           TEXT("WindSimEditorLibrary: Imported %dx%d Landscape at Loc=(%.1f, %.1f, %.1f) Scale=(%.4f, %.4f, %.4f)"),
           ImgW, ImgH, LocationCm.X, LocationCm.Y, LocationCm.Z, ScaleCm.X, ScaleCm.Y, ScaleCm.Z);

    return Landscape;
#else
    (void)HeightmapPngPath;
    (void)MetaJsonPath;
    (void)LandscapeMaterial;
    return nullptr;
#endif
}
