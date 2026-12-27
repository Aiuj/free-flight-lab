// Editor builders for the country around a site: the mountains to the horizon and the lake.
#include "WindSimEditorLibrary.h"

#include "WindSimUE.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "WindSimCoord.h"
#include "WindSimRegionMap.h"

namespace
{
    bool SaveAsset(UPackage* Package, UObject* Asset, const FString& Path)
    {
        FAssetRegistryModule::AssetCreated(Asset);
        Package->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        return UPackage::SavePackage(Package, Asset, *FPackageName::LongPackageNameToFilename(
            Path, FPackageName::GetAssetPackageExtension()), Args);
    }

    /** Triangles over shared points. Unreal shows the side from which they turn counterclockwise (x east, y south). */
    struct FSceneryMesh
    {
        FMeshDescription Desc;
        FStaticMeshAttributes Attrs;
        FPolygonGroupID Group;

        FSceneryMesh() : Attrs(Desc)
        {
            Attrs.Register();
            Attrs.GetVertexInstanceUVs().SetNumChannels(1);
            Group = Desc.CreatePolygonGroup();
            Attrs.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Default");
        }

        FVertexInstanceID Add(const FVector& EnuM, const FVector3f& Normal, const FVector2f& Uv)
        {
            const FVertexID V = Desc.CreateVertex();
            Attrs.GetVertexPositions()[V] = FVector3f(WindSimCoord::EnuMetersToUeCm(EnuM.X, EnuM.Y, EnuM.Z));
            const FVertexInstanceID I = Desc.CreateVertexInstance(V);
            Attrs.GetVertexInstanceNormals()[I] = Normal;
            Attrs.GetVertexInstanceTangents()[I] = FVector3f(1.0f, 0.0f, 0.0f);
            Attrs.GetVertexInstanceBinormalSigns()[I] = 1.0f;
            Attrs.GetVertexInstanceUVs().Set(I, 0, Uv);
            return I;
        }

        /** South-west, south-east, north-east, north-west */
        void Quad(FVertexInstanceID Sw, FVertexInstanceID Se, FVertexInstanceID Ne, FVertexInstanceID Nw)
        {
            Desc.CreatePolygon(Group, {Sw, Se, Ne});
            Desc.CreatePolygon(Group, {Sw, Ne, Nw});
        }

        /** A flat coloured polygon. Its corners (east, north, up) turn counterclockwise seen from the visible side. */
        void Face(const TArray<FVector>& Corners, const FLinearColor& Color)
        {
            const FVector N = FVector::CrossProduct(Corners[1] - Corners[0], Corners[2] - Corners[0]).GetSafeNormal();
            TArray<FVertexInstanceID> Ids;
            for (const FVector& Corner : Corners)
            {
                Ids.Add(Add(Corner, FVector3f(N.X, -N.Y, N.Z), FVector2f::ZeroVector)); // Unreal's y runs south
                Attrs.GetVertexInstanceColors()[Ids.Last()] = FVector4f(Color.R, Color.G, Color.B, 1.0f);
            }
            for (int32 I = 2; I < Ids.Num(); ++I)
            {
                Desc.CreatePolygon(Group, {Ids[0], Ids[I - 1], Ids[I]});
            }
        }

        /** Upright prism between two copies of an outline, which turns counterclockwise seen from above. */
        void Prism(const TArray<FVector>& Base, double Height, const FLinearColor& Side, const FLinearColor& Top)
        {
            TArray<FVector> Roof, Floor;
            const FVector Up(0.0, 0.0, Height);
            for (int32 I = 0; I < Base.Num(); ++I)
            {
                const FVector& A = Base[I];
                const FVector& B = Base[(I + 1) % Base.Num()];
                Face({A, B, B + Up, A + Up}, Side);
                Roof.Add(A + Up);
                Floor.Insert(A, 0);
            }
            Face(Roof, Top);
            Face(Floor, Side);
        }

        UStaticMesh* Save(const FString& Path, UMaterialInterface* Material)
        {
            UPackage* Package = CreatePackage(*Path);
            Package->FullyLoad();
            auto* Mesh = NewObject<UStaticMesh>(Package, *FPackageName::GetShortName(Path), RF_Public | RF_Standalone);
            Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, TEXT("Default")));
            UStaticMesh::FBuildMeshDescriptionsParams Params;
            Params.bBuildSimpleCollision = false;
            Params.bFastBuild = false;
            if (!Mesh->BuildFromMeshDescriptions({&Desc}, Params))
            {
                return nullptr;
            }
            FMeshBuildSettings& Settings = Mesh->GetSourceModel(0).BuildSettings;
            Settings.bRecomputeNormals = false;
            Settings.bRecomputeTangents = false;
            Settings.bGenerateLightmapUVs = false;
            Settings.bUseFullPrecisionUVs = true;
            Mesh->PostEditChange();
            return SaveAsset(Package, Mesh, Path) ? Mesh : nullptr;
        }
    };

    TSharedPtr<FJsonObject> LoadJson(const FString& Path)
    {
        FString Text;
        TSharedPtr<FJsonObject> Root;
        if (FFileHelper::LoadFileToString(Text, *Path))
        {
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root);
        }
        return Root;
    }

    template <typename T>
    T* AddNode(UMaterial* Mat)
    {
        T* Node = NewObject<T>(Mat);
        Mat->GetExpressionCollection().AddExpression(Node);
        return Node;
    }

    UMaterialExpressionTextureSample* AddPhoto(UMaterial* Mat, UTexture2D* Photo)
    {
        auto* Sample = AddNode<UMaterialExpressionTextureSample>(Mat);
        Sample->Texture = Photo;
        Sample->SamplerType = SAMPLERTYPE_Color;
        Sample->SamplerSource = SSM_Clamp_WorldGroupSettings;
        Sample->Coordinates.Expression = AddNode<UMaterialExpressionTextureCoordinate>(Mat);
        return Sample;
    }

    UMaterialExpressionCustom* AddCode(UMaterial* Mat, ECustomMaterialOutputType Type, const TCHAR* Code,
                                       const TArray<TPair<FName, UMaterialExpression*>>& Inputs)
    {
        auto* Node = AddNode<UMaterialExpressionCustom>(Mat);
        Node->OutputType = Type;
        Node->Code = Code;
        Node->Inputs.Empty();
        for (const auto& Input : Inputs)
        {
            FCustomInput& In = Node->Inputs.AddDefaulted_GetRef();
            In.InputName = Input.Key;
            In.Input.Expression = Input.Value;
        }
        return Node;
    }

    UMaterialExpressionConstant* AddValue(UMaterial* Mat, float Value)
    {
        auto* Node = AddNode<UMaterialExpressionConstant>(Mat);
        Node->R = Value;
        return Node;
    }
}
#endif

TArray<UStaticMesh*> UWindSimEditorLibrary::BuildHorizonMeshes(const FString& FarMetaPath, const FString& PhotoAssetPath,
                                                               const FString& AssetDir)
{
    TArray<UStaticMesh*> Out;
#if WITH_EDITOR
    const TSharedPtr<FJsonObject> Root = LoadJson(FarMetaPath);
    auto* Photo = LoadObject<UTexture2D>(nullptr, *PhotoAssetPath);
    if (!Root.IsValid() || Photo == nullptr)
    {
        return Out;
    }
    const TSharedPtr<FJsonObject> H = Root->GetObjectField(TEXT("horizon"));
    const TSharedPtr<FJsonObject> B = Root->GetObjectField(TEXT("bounds_enu_m"));
    const int32 Nx = H->GetIntegerField(TEXT("nx")), Ny = H->GetIntegerField(TEXT("ny"));
    const double Cell = H->GetNumberField(TEXT("cell_m")), X0 = H->GetNumberField(TEXT("x_min")),
                 Y1 = H->GetNumberField(TEXT("y_max")), Scale = H->GetNumberField(TEXT("height_scale_m"));
    const FString Path = FPaths::Combine(FPaths::GetPath(FarMetaPath), FPaths::GetCleanFilename(H->GetStringField(TEXT("height_file"))));
    TArray<uint8> Raw;
    if (!FFileHelper::LoadFileToArray(Raw, *Path) || Raw.Num() != Nx * Ny * 2)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("BuildHorizonMeshes: wrong size of %s"), *Path);
        return Out;
    }
    const uint16* Z16 = reinterpret_cast<const uint16*>(Raw.GetData());
    const auto Z = [&](int32 R, int32 C) { return Z16[FMath::Clamp(R, 0, Ny - 1) * Nx + FMath::Clamp(C, 0, Nx - 1)] * Scale; };

    const FString MatPath = AssetDir / TEXT("M_Horizon");
    UPackage* Package = CreatePackage(*MatPath);
    Package->FullyLoad();
    auto* Mat = NewObject<UMaterial>(Package, TEXT("M_Horizon"), RF_Public | RF_Standalone);
    UMaterialEditorOnlyData* Data = Mat->GetEditorOnlyData();
    Data->BaseColor.Connect(0, AddCode(Mat, CMOT_Float3, TEXT("return photo.rgb * 0.62;"), {{TEXT("photo"), AddPhoto(Mat, Photo)}}));
    Data->Roughness.Connect(0, AddValue(Mat, 0.95f));
    Data->Specular.Connect(0, AddValue(Mat, 0.1f));
    Mat->PreEditChange(nullptr);
    Mat->PostEditChange();
    if (!SaveAsset(Package, Mat, MatPath))
    {
        return Out;
    }

    // Tiles, so that those behind the camera cost nothing. The far landscape needs none under it.
    const double FarX0 = B->GetNumberField(TEXT("x_min")), FarX1 = B->GetNumberField(TEXT("x_max")),
                 FarY0 = B->GetNumberField(TEXT("y_min")), FarY1 = B->GetNumberField(TEXT("y_max"));
    constexpr int32 TileCells = 91;
    for (int32 TileR = 0; TileR < Ny - 1; TileR += TileCells)
    {
        for (int32 TileC = 0; TileC < Nx - 1; TileC += TileCells)
        {
            FSceneryMesh Mesh;
            const int32 Rows = FMath::Min(TileCells, Ny - 1 - TileR), Cols = FMath::Min(TileCells, Nx - 1 - TileC);
            TArray<FVertexInstanceID> Points;
            for (int32 R = TileR; R <= TileR + Rows; ++R)
            {
                for (int32 C = TileC; C <= TileC + Cols; ++C)
                {
                    const double DzDe = (Z(R, C + 1) - Z(R, C - 1)) / (2.0 * Cell), DzDn = (Z(R - 1, C) - Z(R + 1, C)) / (2.0 * Cell);
                    const FVector3f Normal = FVector3f(-DzDe, DzDn, 1.0).GetSafeNormal(); // Unreal's y runs south
                    Points.Add(Mesh.Add(FVector(X0 + C * Cell, Y1 - R * Cell, Z(R, C)), Normal,
                                        FVector2f(static_cast<float>(C) / (Nx - 1), static_cast<float>(R) / (Ny - 1))));
                }
            }
            int32 Quads = 0;
            for (int32 R = 0; R < Rows; ++R)
            {
                for (int32 C = 0; C < Cols; ++C)
                {
                    const double E = X0 + (TileC + C) * Cell, N = Y1 - (TileR + R) * Cell;
                    if (E > FarX0 + Cell && E + Cell < FarX1 - Cell && N - Cell > FarY0 + Cell && N < FarY1 - Cell) continue;
                    const int32 Nw = R * (Cols + 1) + C, Sw = Nw + Cols + 1;
                    Mesh.Quad(Points[Sw], Points[Sw + 1], Points[Nw + 1], Points[Nw]);
                    ++Quads;
                }
            }
            if (Quads == 0) continue;
            UStaticMesh* Saved = Mesh.Save(FString::Printf(TEXT("%s/Far/SM_Horizon_%d_%d"), *AssetDir, TileR / TileCells, TileC / TileCells), Mat);
            if (Saved == nullptr)
            {
                return {};
            }
            Out.Add(Saved);
        }
    }
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimEditorLibrary: %d horizon tiles"), Out.Num());
#endif
    return Out;
}

UStaticMesh* UWindSimEditorLibrary::BuildRegionMap(const FString& RegionJsonPath, const FString& PhotoAssetPath,
                                                   const FString& MeshAssetPath)
{
#if WITH_EDITOR
    const TSharedPtr<FJsonObject> Root = LoadJson(RegionJsonPath);
    auto* Photo = LoadObject<UTexture2D>(nullptr, *PhotoAssetPath);
    if (!Root.IsValid() || Photo == nullptr)
    {
        return nullptr;
    }
    const TSharedPtr<FJsonObject> B = Root->GetObjectField(TEXT("bounds_l93_m"));
    using FMap = AWindSimRegionMap;
    if (B->GetNumberField(TEXT("e_min")) != FMap::WestM || B->GetNumberField(TEXT("n_min")) != FMap::SouthM ||
        B->GetNumberField(TEXT("e_max")) != FMap::WestM + FMap::SpanM || B->GetNumberField(TEXT("n_max")) != FMap::SouthM + FMap::SpanM)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("BuildRegionMap: %s does not cover the square of AWindSimRegionMap"), *RegionJsonPath);
        return nullptr;
    }
    const int32 N = Root->GetIntegerField(TEXT("n"));
    const double Scale = Root->GetNumberField(TEXT("height_scale_m")), Offset = Root->GetNumberField(TEXT("height_offset_m"));
    const FString Path = FPaths::Combine(FPaths::GetPath(RegionJsonPath), FPaths::GetCleanFilename(Root->GetStringField(TEXT("height_file"))));
    TArray<uint8> Raw;
    if (!FFileHelper::LoadFileToArray(Raw, *Path) || Raw.Num() != N * N * 2)
    {
        UE_LOG(LogWindSimUE, Error, TEXT("BuildRegionMap: wrong size of %s"), *Path);
        return nullptr;
    }
    const uint16* Z16 = reinterpret_cast<const uint16*>(Raw.GetData());
    // Metres of the mesh, which is MapSizeCm wide.
    const double Size = FMap::MapSizeCm / 100.0, Cell = Size / (N - 1), ZScale = Size / FMap::SpanM * FMap::ReliefFactor;
    const auto Z = [&](int32 R, int32 C)
    {
        return (Z16[FMath::Clamp(R, 0, N - 1) * N + FMath::Clamp(C, 0, N - 1)] * Scale + Offset) * ZScale;
    };

    const FString MatPath = FPaths::GetPath(MeshAssetPath) / TEXT("M_Region");
    UPackage* Package = CreatePackage(*MatPath);
    Package->FullyLoad();
    auto* Mat = NewObject<UMaterial>(Package, TEXT("M_Region"), RF_Public | RF_Standalone);
    UMaterialEditorOnlyData* Data = Mat->GetEditorOnlyData();
    Data->BaseColor.Connect(0, AddCode(Mat, CMOT_Float3, TEXT("return photo.rgb * 0.9;"), {{TEXT("photo"), AddPhoto(Mat, Photo)}}));
    Data->Roughness.Connect(0, AddValue(Mat, 0.95f));
    Data->Specular.Connect(0, AddValue(Mat, 0.05f));
    Mat->PreEditChange(nullptr);
    Mat->PostEditChange();
    if (!SaveAsset(Package, Mat, MatPath))
    {
        return nullptr;
    }

    FSceneryMesh Mesh;
    TArray<FVertexInstanceID> Points;
    Points.Reserve(N * N);
    for (int32 R = 0; R < N; ++R)
    {
        for (int32 C = 0; C < N; ++C)
        {
            const double DzDe = (Z(R, C + 1) - Z(R, C - 1)) / (2.0 * Cell), DzDn = (Z(R - 1, C) - Z(R + 1, C)) / (2.0 * Cell);
            Points.Add(Mesh.Add(FVector(C * Cell - 0.5 * Size, 0.5 * Size - R * Cell, Z(R, C)),
                                FVector3f(-DzDe, DzDn, 1.0).GetSafeNormal(),
                                FVector2f(static_cast<float>(C) / (N - 1), static_cast<float>(R) / (N - 1))));
        }
    }
    for (int32 R = 0; R + 1 < N; ++R)
    {
        for (int32 C = 0; C + 1 < N; ++C)
        {
            const int32 Nw = R * N + C, Sw = Nw + N;
            Mesh.Quad(Points[Sw], Points[Sw + 1], Points[Nw + 1], Points[Nw]);
        }
    }
    // The faded border goes on to the horizon.
    const double In = 0.5 * Size, Out = 40.0 * Size;
    const auto Corner = [&](double E, double Nn)
    {
        return Mesh.Add(FVector(E, Nn, 0.0), FVector3f(0.0f, 0.0f, 1.0f), FVector2f(0.0f, 0.0f));
    };
    const auto Plate = [&](double E0, double N0, double E1, double N1)
    {
        Mesh.Quad(Corner(E0, N0), Corner(E1, N0), Corner(E1, N1), Corner(E0, N1));
    };
    Plate(-Out, In, Out, Out);
    Plate(-Out, -Out, Out, -In);
    Plate(-Out, -In, -In, In);
    Plate(In, -In, Out, In);
    return Mesh.Save(MeshAssetPath, Mat);
#else
    return nullptr;
#endif
}

UStaticMesh* UWindSimEditorLibrary::BuildLakeMesh(const FString& FarMetaPath, const FString& PhotoAssetPath, const FString& AssetDir)
{
#if WITH_EDITOR
    const TSharedPtr<FJsonObject> Root = LoadJson(FarMetaPath);
    const TSharedPtr<FJsonObject> Lake = LoadJson(FPaths::Combine(FPaths::GetPath(FarMetaPath), TEXT("lake.json")));
    auto* Photo = LoadObject<UTexture2D>(nullptr, *PhotoAssetPath);
    if (!Root.IsValid() || !Lake.IsValid() || Photo == nullptr)
    {
        return nullptr;
    }
    const TSharedPtr<FJsonObject> B = Root->GetObjectField(TEXT("bounds_enu_m"));
    const double X0 = B->GetNumberField(TEXT("x_min")), X1 = B->GetNumberField(TEXT("x_max")),
                 Y0 = B->GetNumberField(TEXT("y_min")), Y1 = B->GetNumberField(TEXT("y_max"));
    const double Up = Lake->GetNumberField(TEXT("surface_m"));

    const FString MatPath = AssetDir / TEXT("M_Lake");
    UPackage* Package = CreatePackage(*MatPath);
    Package->FullyLoad();
    auto* Mat = NewObject<UMaterial>(Package, TEXT("M_Lake"), RF_Public | RF_Standalone);
    auto* World = AddNode<UMaterialExpressionWorldPosition>(Mat);
    auto* Eye = AddNode<UMaterialExpressionCameraPositionWS>(Mat);
    auto* Time = AddNode<UMaterialExpressionTime>(Mat);
    // Always at about 20 m per pixel: up close, dark water would show the compression blocks of the photo.
    auto* WaterPhoto = AddPhoto(Mat, Photo);
    WaterPhoto->MipValueMode = TMVM_MipLevel;
    WaterPhoto->ConstMipValue = 4;
    // The photo keeps the pale shallows near the shore. The open water is a deep blue-green.
    auto* Color = AddCode(Mat, CMOT_Float3,
        TEXT("float lum = dot(photo.rgb, float3(0.3, 0.59, 0.11));\n"
             "float shallow = saturate((lum - 0.05) * 6.0);\n"
             "return lerp(float3(0.006, 0.030, 0.042), photo.rgb * float3(0.45, 0.62, 0.62), 0.25 + 0.6 * shallow);"),
        {{TEXT("photo"), WaterPhoto}});
    // Slopes of a few travelling waves. Each fades out before it becomes smaller than a pixel.
    auto* Normal = AddCode(Mat, CMOT_Float3,
        TEXT("float d = length(p - eye) * 0.01;\n"
             "float2 q = p.xy * 0.01, s = 0;\n"
             "for (int i = 0; i < 9; ++i) {\n"
             "  float len = 1.7 * pow(1.62, i), a = 1.3 + 1.1 * frac(i * 0.618), k = 6.2832 / len;\n"
             "  float2 dir = float2(cos(a), sin(a));\n"
             "  float phase = k * dot(q, dir) - sqrt(9.81 * k) * t + 1.7 * i + 1.6 * sin(dot(q, float2(-dir.y, dir.x)) * k * 0.23 + i);\n"
             "  float patch = 0.55 + 0.45 * sin(dot(q, float2(0.83, -0.56)) * k * 0.11 + 2.3 * i) * sin(dot(q, float2(0.37, 0.93)) * k * 0.07 + i);\n"
             "  s += dir * cos(phase) * 0.036 * patch * saturate(1.5 - d / (len * 22.0));\n"
             "}\n"
             "return normalize(float3(-s, 1.0));"),
        {{TEXT("p"), World}, {TEXT("eye"), Eye}, {TEXT("t"), Time}});
    // Waves too small to draw still blur the reflection.
    auto* Rough = AddCode(Mat, CMOT_Float1, TEXT("return lerp(0.09, 0.24, saturate(length(p - eye) * 0.01 / 3000.0));"),
                          {{TEXT("p"), World}, {TEXT("eye"), Eye}});
    UMaterialEditorOnlyData* Data = Mat->GetEditorOnlyData();
    Data->BaseColor.Connect(0, Color);
    Data->Normal.Connect(0, Normal);
    Data->Roughness.Connect(0, Rough);
    Data->Specular.Connect(0, AddValue(Mat, 0.255f)); // Water reflects 2 % head-on
    Mat->bTangentSpaceNormal = false;
    Mat->PreEditChange(nullptr);
    Mat->PostEditChange();
    if (!SaveAsset(Package, Mat, MatPath))
    {
        return nullptr;
    }

    FSceneryMesh Mesh;
    const FVector3f Top(0.0f, 0.0f, 1.0f);
    for (const TSharedPtr<FJsonValue>& Value : Lake->GetArrayField(TEXT("squares_east_north_size_m")))
    {
        const TArray<TSharedPtr<FJsonValue>>& S = Value->AsArray();
        const double E = S[0]->AsNumber(), N = S[1]->AsNumber(), Size = S[2]->AsNumber();
        const auto Point = [&](double Pe, double Pn)
        {
            return Mesh.Add(FVector(Pe, Pn, Up), Top, FVector2f((Pe - X0) / (X1 - X0), (Y1 - Pn) / (Y1 - Y0)));
        };
        Mesh.Quad(Point(E, N), Point(E + Size, N), Point(E + Size, N + Size), Point(E, N + Size));
    }
    return Mesh.Save(AssetDir / TEXT("Far/SM_Lake"), Mat);
#else
    return nullptr;
#endif
}

UStaticMesh* UWindSimEditorLibrary::BuildLandmarksMesh(const FString& FarMetaPath, const FString& AssetDir)
{
#if WITH_EDITOR
    const TSharedPtr<FJsonObject> Root = LoadJson(FPaths::Combine(FPaths::GetPath(FarMetaPath), TEXT("landmarks.json")));
    if (!Root.IsValid())
    {
        return nullptr;
    }
    const FString MatPath = AssetDir / TEXT("M_Landmarks");
    UPackage* Package = CreatePackage(*MatPath);
    Package->FullyLoad();
    auto* Mat = NewObject<UMaterial>(Package, TEXT("M_Landmarks"), RF_Public | RF_Standalone);
    UMaterialEditorOnlyData* Data = Mat->GetEditorOnlyData();
    Data->BaseColor.Connect(0, AddNode<UMaterialExpressionVertexColor>(Mat));
    Data->Roughness.Connect(0, AddValue(Mat, 0.8f));
    Data->Specular.Connect(0, AddValue(Mat, 0.2f));
    Mat->PreEditChange(nullptr);
    Mat->PostEditChange();
    if (!SaveAsset(Package, Mat, MatPath))
    {
        return nullptr;
    }

    FSceneryMesh Mesh;
    const auto Point = [](const TSharedPtr<FJsonValue>& Value)
    {
        const TArray<TSharedPtr<FJsonValue>>& P = Value->AsArray();
        return FVector(P[0]->AsNumber(), P[1]->AsNumber(), P[2]->AsNumber());
    };
    const FLinearColor Concrete(0.24f, 0.23f, 0.21f), Asphalt(0.06f, 0.06f, 0.063f), White(0.40f, 0.40f, 0.38f);
    for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("bridges")))
    {
        const TSharedPtr<FJsonObject> Bridge = Value->AsObject();
        const TArray<TSharedPtr<FJsonValue>>& Line = Bridge->GetArrayField(TEXT("line"));
        const double Half = 0.5 * Bridge->GetNumberField(TEXT("width_m"));
        for (int32 I = 0; I + 1 < Line.Num(); ++I)
        {
            const FVector A = Point(Line[I]), B = Point(Line[I + 1]);
            const FVector Along = (B - A).GetSafeNormal2D(), Right(Along.Y, -Along.X, 0.0);
            // A long box between two offsets from the middle line and two heights above the road.
            const auto Beam = [&](double From, double To, double Low, double High, const FLinearColor& Side, const FLinearColor& Top)
            {
                const FVector Down(0.0, 0.0, Low);
                Mesh.Prism({A + Right * From + Down, A + Right * To + Down, B + Right * To + Down, B + Right * From + Down},
                           High - Low, Side, Top);
            };
            Beam(-Half, Half, -1.6, 0.15, Concrete, Asphalt);
            for (const double Side : {-1.0, 1.0})
            {
                const double Edge = Side * (Half - 0.15);
                Beam(Edge - 0.15, Edge + 0.15, 0.15, 1.15, Concrete, Concrete);
            }
        }
        // Two piers, down to below the water.
        const FVector First = Point(Line[0]), Last = Point(Line.Last());
        const FVector Along = (Last - First).GetSafeNormal2D(), Right(Along.Y, -Along.X, 0.0);
        for (const double T : {0.36, 0.68})
        {
            const FVector Foot = FMath::Lerp(First, Last, T) - FVector(0.0, 0.0, 20.0);
            const FVector U = Along * 0.9, V = Right * (Half - 1.2);
            Mesh.Prism({Foot - U - V, Foot - U + V, Foot + U + V, Foot + U - V}, 18.6, Concrete, Concrete);
        }
    }
    static const FLinearColor Canvas[] = {FLinearColor(0.05f, 0.16f, 0.42f), FLinearColor(0.55f, 0.17f, 0.04f),
                                          FLinearColor(0.10f, 0.26f, 0.10f), FLinearColor(0.36f, 0.31f, 0.21f)};
    int32 Index = 0;
    for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("campsites")))
    {
        for (const TSharedPtr<FJsonValue>& Pitch : Value->AsObject()->GetArrayField(TEXT("pitches_east_north_up_yaw_kind")))
        {
            const TArray<TSharedPtr<FJsonValue>>& P = Pitch->AsArray();
            const double Yaw = FMath::DegreesToRadians(P[3]->AsNumber());
            const int32 Kind = static_cast<int32>(P[4]->AsNumber());
            const FVector At = Point(Pitch), U(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0), V(-U.Y, U.X, 0.0);
            // Half length, half width, wall and ridge of a tent, a caravan and a mobile home.
            static const double Sizes[3][4] = {{2.2, 1.5, 0.3, 1.9}, {2.8, 1.1, 2.3, 2.45}, {4.0, 2.0, 2.3, 3.2}};
            const double* S = Sizes[FMath::Clamp(Kind, 0, 2)];
            const FLinearColor Wall = Kind == 0 ? Canvas[Index++ % UE_ARRAY_COUNT(Canvas)] : White;
            const FLinearColor Roof = Kind == 2 ? FLinearColor(0.30f, 0.13f, 0.08f) : Wall;
            const FVector L = U * S[0], W = V * S[1], High(0.0, 0.0, S[2]), Ridge(0.0, 0.0, S[3]);
            // The walls start in the ground, which may slope.
            const FVector Low(0.0, 0.0, -1.2);
            const FVector C[4] = {At - L - W, At + L - W, At + L + W, At - L + W};
            for (int32 I = 0; I < 4; ++I)
            {
                Mesh.Face({C[I] + Low, C[(I + 1) % 4] + Low, C[(I + 1) % 4] + High, C[I] + High}, Wall);
            }
            const FVector West = At - L + Ridge, East = At + L + Ridge;
            Mesh.Face({C[0] + High, C[1] + High, East, West}, Roof);
            Mesh.Face({C[2] + High, C[3] + High, West, East}, Roof);
            Mesh.Face({C[1] + High, C[2] + High, East}, Wall);
            Mesh.Face({C[3] + High, C[0] + High, West}, Wall);
        }
    }
    return Mesh.Save(AssetDir / TEXT("Far/SM_Landmarks"), Mat);
#else
    return nullptr;
#endif
}
