#include "WindSimEquipmentLibrary.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WindSimCoord.h"
#include "WindSimUE.h"

namespace
{
    FColor ParseRgbArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, const FColor& Fallback)
    {
        if (!Obj.IsValid())
        {
            return Fallback;
        }
        const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
        if (!Obj->TryGetArrayField(FieldName, Arr) || Arr == nullptr || Arr->Num() < 3)
        {
            return Fallback;
        }
        const uint8 R = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((*Arr)[0]->AsNumber()), 0, 255));
        const uint8 G = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((*Arr)[1]->AsNumber()), 0, 255));
        const uint8 B = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt((*Arr)[2]->AsNumber()), 0, 255));
        return FColor(R, G, B, 255);
    }

    float ReadFloat(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, float Fallback)
    {
        if (!Obj.IsValid())
        {
            return Fallback;
        }
        double Val = 0.0;
        if (Obj->TryGetNumberField(FieldName, Val))
        {
            return static_cast<float>(Val);
        }
        return Fallback;
    }

    int32 ReadInt(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, int32 Fallback)
    {
        if (!Obj.IsValid())
        {
            return Fallback;
        }
        int32 Val = 0;
        if (Obj->TryGetNumberField(FieldName, Val))
        {
            return Val;
        }
        return Fallback;
    }

    FString ReadString(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, const FString& Fallback)
    {
        if (!Obj.IsValid())
        {
            return Fallback;
        }
        FString Val;
        if (Obj->TryGetStringField(FieldName, Val) && !Val.IsEmpty())
        {
            return Val;
        }
        return Fallback;
    }

    FString ResolveRepoPath(const FString& RelativeOrAbsPath)
    {
        if (FPaths::IsRelative(RelativeOrAbsPath))
        {
            return FPaths::ConvertRelativePathToFull(FPaths::Combine(WindSimCoord::GetRepoRootDir(), RelativeOrAbsPath));
        }
        return RelativeOrAbsPath;
    }
}

FWindSimGliderVisualSpec FWindSimGliderVisualSpec::MakeEnB24Default()
{
    FWindSimGliderVisualSpec Spec;
    Spec.EquipmentFilePath = ResolveRepoPath(TEXT("equipment/paragliding/generic-en-b-24.json"));
    return Spec;
}

FWindSimGliderVisualSpec FWindSimGliderVisualSpec::MakeGenericEnBP0Default()
{
    FWindSimGliderVisualSpec Spec;
    Spec.Id = TEXT("generic-en-b-p0");
    Spec.DisplayName = TEXT("Generic EN-B P0 — Provence");
    Spec.Manufacturer = TEXT("Generic");
    Spec.Model = TEXT("EN-B P0");
    Spec.Size = TEXT("M");
    Spec.ColorScheme = TEXT("Provence");
    Spec.WingClass = TEXT("EN-B");
    Spec.LiveryPattern = TEXT("banded_classic");
    Spec.EquipmentFilePath = ResolveRepoPath(TEXT("equipment/paragliding/generic-en-b-p0.json"));

    Spec.Cells = 54;
    Spec.ProjectedSpanM = 9.20f;
    Spec.CenterChordM = 2.50f;
    Spec.TipChordM = 0.82f;
    Spec.CanopyHeightM = 6.80f;

    Spec.UpperBaseColor = FColor(244, 247, 251, 255);
    Spec.LowerBaseColor = FColor(238, 242, 248, 255);
    Spec.LeadingEdgeColor = FColor(234, 92, 28, 255);
    Spec.AccentPrimaryColor = FColor(234, 92, 28, 255);
    Spec.AccentSecondaryColor = FColor(28, 92, 198, 255);
    Spec.TipColor = FColor(28, 92, 198, 255);
    Spec.IntakeInteriorColor = FColor(62, 26, 14, 255);
    Spec.ToggleColor = FColor(234, 92, 28, 255);
    Spec.SubsurfaceStrength = 0.52f;
    return Spec;
}

FWindSimHarnessSpec FWindSimHarnessSpec::MakeLightPodXcDefault()
{
    FWindSimHarnessSpec Spec;
    Spec.HarnessFilePath = ResolveRepoPath(TEXT("equipment/paragliding/harnesses/light-pod-xc.json"));
    return Spec;
}

FWindSimHarnessSpec FWindSimHarnessSpec::MakeOpenProgressionDefault()
{
    FWindSimHarnessSpec Spec;
    Spec.Id = TEXT("open-progression");
    Spec.DisplayName = TEXT("Open Progression");
    Spec.Style = TEXT("open");
    Spec.HarnessFilePath = ResolveRepoPath(TEXT("equipment/paragliding/harnesses/open-progression.json"));
    Spec.PodLengthM = 0.52f;
    Spec.PodWidthM = 0.46f;
    Spec.BackFairingLengthM = 0.24f;
    Spec.CockpitForwardM = 0.40f;
    Spec.CockpitBelowEyeM = 0.45f;
    Spec.ShellPrimaryColor = FColor(34, 38, 46, 255);
    Spec.ShellSecondaryColor = FColor(62, 68, 78, 255);
    Spec.AccentStripeColor = FColor(232, 46, 114, 255);
    Spec.AccentPipingColor = FColor(244, 184, 12, 255);
    return Spec;
}

bool FWindSimEquipmentLibrary::LoadGliderSpecFromFile(const FString& FilePath, FWindSimGliderVisualSpec& OutSpec)
{
    FString JsonText;
    if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
    {
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return false;
    }

    const FString Id = ReadString(Root, TEXT("id"), TEXT(""));
    OutSpec = (Id == TEXT("generic-en-b-p0"))
        ? FWindSimGliderVisualSpec::MakeGenericEnBP0Default()
        : FWindSimGliderVisualSpec::MakeEnB24Default();

    OutSpec.Id = Id.IsEmpty() ? OutSpec.Id : Id;
    OutSpec.WingClass = ReadString(Root, TEXT("class"), OutSpec.WingClass);
    OutSpec.EquipmentFilePath = FilePath;

    // Pull baseline physics geometry if present
    const TSharedPtr<FJsonObject>* PhysGeom = nullptr;
    if (Root->TryGetObjectField(TEXT("geometry"), PhysGeom) && PhysGeom != nullptr && PhysGeom->IsValid())
    {
        OutSpec.Cells = FMath::Clamp(ReadInt(*PhysGeom, TEXT("cells"), OutSpec.Cells), 18, 95);
        OutSpec.ProjectedSpanM = ReadFloat(*PhysGeom, TEXT("projected_span_m"), OutSpec.ProjectedSpanM);
        OutSpec.CenterChordM = ReadFloat(*PhysGeom, TEXT("max_chord_m"), OutSpec.CenterChordM);
        OutSpec.CanopyHeightM = ReadFloat(*PhysGeom, TEXT("canopy_height_above_pilot_m_estimate"), OutSpec.CanopyHeightM);
    }

    // Pull optional rich "visual" specification block
    const TSharedPtr<FJsonObject>* VisualObj = nullptr;
    if (Root->TryGetObjectField(TEXT("visual"), VisualObj) && VisualObj != nullptr && VisualObj->IsValid())
    {
        OutSpec.DisplayName = ReadString(*VisualObj, TEXT("display_name"), OutSpec.DisplayName);
        OutSpec.Manufacturer = ReadString(*VisualObj, TEXT("manufacturer"), OutSpec.Manufacturer);
        OutSpec.Model = ReadString(*VisualObj, TEXT("model"), OutSpec.Model);
        OutSpec.Size = ReadString(*VisualObj, TEXT("size"), OutSpec.Size);
        OutSpec.ColorScheme = ReadString(*VisualObj, TEXT("color_scheme"), OutSpec.ColorScheme);
        OutSpec.LiveryPattern = ReadString(*VisualObj, TEXT("livery_pattern"), OutSpec.LiveryPattern);

        const TSharedPtr<FJsonObject>* GeomObj = nullptr;
        if ((*VisualObj)->TryGetObjectField(TEXT("geometry"), GeomObj) && GeomObj != nullptr && GeomObj->IsValid())
        {
            OutSpec.Cells = FMath::Clamp(ReadInt(*GeomObj, TEXT("cells"), OutSpec.Cells), 18, 95);
            OutSpec.OpenCellsRatio = FMath::Clamp(ReadFloat(*GeomObj, TEXT("open_cells_ratio"), OutSpec.OpenCellsRatio), 0.5f, 0.96f);
            OutSpec.ProjectedSpanM = ReadFloat(*GeomObj, TEXT("projected_span_m"), OutSpec.ProjectedSpanM);
            OutSpec.CenterChordM = ReadFloat(*GeomObj, TEXT("center_chord_m"), OutSpec.CenterChordM);
            OutSpec.TipChordM = ReadFloat(*GeomObj, TEXT("tip_chord_m"), OutSpec.TipChordM);
            OutSpec.MeanAnhedralDeg = ReadFloat(*GeomObj, TEXT("mean_anhedral_deg_estimate"), OutSpec.MeanAnhedralDeg);
            OutSpec.TipAnhedralDeg = ReadFloat(*GeomObj, TEXT("tip_anhedral_deg_estimate"), OutSpec.TipAnhedralDeg);
            OutSpec.ChordAlignmentFraction = FMath::Clamp(ReadFloat(*GeomObj, TEXT("chord_alignment_fraction_estimate"), OutSpec.ChordAlignmentFraction), 0.0f, 1.0f);
            OutSpec.TipWashinDeg = ReadFloat(*GeomObj, TEXT("tip_washin_deg_estimate"), OutSpec.TipWashinDeg);
            OutSpec.CanopyHeightM = ReadFloat(*GeomObj, TEXT("canopy_height_m"), OutSpec.CanopyHeightM);
            OutSpec.MaxThicknessRatio = ReadFloat(*GeomObj, TEXT("max_thickness_ratio"), OutSpec.MaxThicknessRatio);
            OutSpec.CamberRatio = ReadFloat(*GeomObj, TEXT("camber_ratio"), OutSpec.CamberRatio);
            OutSpec.CellBallooningM = ReadFloat(*GeomObj, TEXT("cell_ballooning_m"), OutSpec.CellBallooningM);
            OutSpec.SharknoseIntakeStart = FMath::Clamp(ReadFloat(*GeomObj, TEXT("sharknose_intake_start"), OutSpec.SharknoseIntakeStart), 0.018f, 0.060f);
            OutSpec.SharknoseIntakeEnd = FMath::Clamp(ReadFloat(*GeomObj, TEXT("sharknose_intake_end"), OutSpec.SharknoseIntakeEnd), OutSpec.SharknoseIntakeStart + 0.01f, 0.100f);
        }

        const TSharedPtr<FJsonObject>* LinesObj = nullptr;
        if ((*VisualObj)->TryGetObjectField(TEXT("lines"), LinesObj) && LinesObj != nullptr && LinesObj->IsValid())
        {
            OutSpec.RiserLengthM = ReadFloat(*LinesObj, TEXT("riser_length_m"), OutSpec.RiserLengthM);
            OutSpec.MidCascadeFraction = ReadFloat(*LinesObj, TEXT("mid_cascade_fraction"), OutSpec.MidCascadeFraction);
            OutSpec.UpperCascadeFraction = ReadFloat(*LinesObj, TEXT("upper_cascade_fraction"), OutSpec.UpperCascadeFraction);
            OutSpec.ARiserColor = ParseRgbArray(*LinesObj, TEXT("a_riser_rgb"), OutSpec.ARiserColor);
            OutSpec.BRiserColor = ParseRgbArray(*LinesObj, TEXT("b_riser_rgb"), OutSpec.BRiserColor);
            OutSpec.CRiserColor = ParseRgbArray(*LinesObj, TEXT("c_riser_rgb"), OutSpec.CRiserColor);
            OutSpec.MainALineColor = ParseRgbArray(*LinesObj, TEXT("main_a_line_rgb"), OutSpec.MainALineColor);
            OutSpec.MainBCLineColor = ParseRgbArray(*LinesObj, TEXT("main_bc_line_rgb"), OutSpec.MainBCLineColor);
            OutSpec.UpperGalleryColor = ParseRgbArray(*LinesObj, TEXT("upper_gallery_rgb"), OutSpec.UpperGalleryColor);
            OutSpec.BrakeLineColor = ParseRgbArray(*LinesObj, TEXT("brake_line_rgb"), OutSpec.BrakeLineColor);
            OutSpec.ToggleColor = ParseRgbArray(*LinesObj, TEXT("toggle_rgb"), OutSpec.ToggleColor);
        }

        const TSharedPtr<FJsonObject>* PalObj = nullptr;
        if ((*VisualObj)->TryGetObjectField(TEXT("palette"), PalObj) && PalObj != nullptr && PalObj->IsValid())
        {
            OutSpec.UpperBaseColor = ParseRgbArray(*PalObj, TEXT("upper_base_rgb"), OutSpec.UpperBaseColor);
            OutSpec.LowerBaseColor = ParseRgbArray(*PalObj, TEXT("lower_base_rgb"), OutSpec.LowerBaseColor);
            OutSpec.AccentPrimaryColor = ParseRgbArray(*PalObj, TEXT("accent_primary_rgb"), OutSpec.AccentPrimaryColor);
            OutSpec.AccentSecondaryColor = ParseRgbArray(*PalObj, TEXT("accent_secondary_rgb"), OutSpec.AccentSecondaryColor);
            OutSpec.LeadingEdgeColor = ParseRgbArray(*PalObj, TEXT("leading_edge_rgb"), OutSpec.LeadingEdgeColor);
            OutSpec.TipColor = ParseRgbArray(*PalObj, TEXT("tip_rgb"), OutSpec.TipColor);
            OutSpec.IntakeInteriorColor = ParseRgbArray(*PalObj, TEXT("intake_interior_rgb"), OutSpec.IntakeInteriorColor);
            OutSpec.RibSeamDarken = ReadFloat(*PalObj, TEXT("rib_seam_darken"), OutSpec.RibSeamDarken);
            OutSpec.SubsurfaceStrength = ReadFloat(*PalObj, TEXT("subsurface_strength"), OutSpec.SubsurfaceStrength);
            OutSpec.Roughness = ReadFloat(*PalObj, TEXT("roughness"), OutSpec.Roughness);
        }
    }

    return true;
}

bool FWindSimEquipmentLibrary::LoadHarnessSpecFromFile(const FString& FilePath, FWindSimHarnessSpec& OutSpec)
{
    FString JsonText;
    if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
    {
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return false;
    }

    const FString Style = ReadString(Root, TEXT("style"), TEXT("pod"));
    OutSpec = (Style == TEXT("open"))
        ? FWindSimHarnessSpec::MakeOpenProgressionDefault()
        : FWindSimHarnessSpec::MakeLightPodXcDefault();

    OutSpec.Id = ReadString(Root, TEXT("id"), OutSpec.Id);
    OutSpec.DisplayName = ReadString(Root, TEXT("display_name"), OutSpec.DisplayName);
    OutSpec.Style = Style;
    OutSpec.HarnessFilePath = FilePath;

    const TSharedPtr<FJsonObject>* GeomObj = nullptr;
    if (Root->TryGetObjectField(TEXT("geometry"), GeomObj) && GeomObj != nullptr && GeomObj->IsValid())
    {
        OutSpec.PodLengthM = ReadFloat(*GeomObj, TEXT("pod_length_m"), OutSpec.PodLengthM);
        OutSpec.PodWidthM = ReadFloat(*GeomObj, TEXT("pod_width_m"), OutSpec.PodWidthM);
        OutSpec.BackFairingLengthM = ReadFloat(*GeomObj, TEXT("back_fairing_length_m"), OutSpec.BackFairingLengthM);
        OutSpec.SeatDepthBelowEyeM = ReadFloat(*GeomObj, TEXT("seat_depth_below_eye_m"), OutSpec.SeatDepthBelowEyeM);
        OutSpec.CockpitForwardM = ReadFloat(*GeomObj, TEXT("cockpit_forward_m"), OutSpec.CockpitForwardM);
        OutSpec.CockpitBelowEyeM = ReadFloat(*GeomObj, TEXT("cockpit_below_eye_m"), OutSpec.CockpitBelowEyeM);
        OutSpec.CarabinerWidthM = ReadFloat(*GeomObj, TEXT("carabiner_width_m"), OutSpec.CarabinerWidthM);
    }

    const TSharedPtr<FJsonObject>* PalObj = nullptr;
    if (Root->TryGetObjectField(TEXT("palette"), PalObj) && PalObj != nullptr && PalObj->IsValid())
    {
        OutSpec.ShellPrimaryColor = ParseRgbArray(*PalObj, TEXT("shell_primary_rgb"), OutSpec.ShellPrimaryColor);
        OutSpec.ShellSecondaryColor = ParseRgbArray(*PalObj, TEXT("shell_secondary_rgb"), OutSpec.ShellSecondaryColor);
        OutSpec.AccentStripeColor = ParseRgbArray(*PalObj, TEXT("accent_stripe_rgb"), OutSpec.AccentStripeColor);
        OutSpec.AccentPipingColor = ParseRgbArray(*PalObj, TEXT("accent_piping_rgb"), OutSpec.AccentPipingColor);
        OutSpec.WebbingColor = ParseRgbArray(*PalObj, TEXT("webbing_rgb"), OutSpec.WebbingColor);
        OutSpec.ReserveHandleColor = ParseRgbArray(*PalObj, TEXT("reserve_handle_rgb"), OutSpec.ReserveHandleColor);
        OutSpec.CarbonColor = ParseRgbArray(*PalObj, TEXT("carbon_rgb"), OutSpec.CarbonColor);
        OutSpec.HardwareColor = ParseRgbArray(*PalObj, TEXT("hardware_rgb"), OutSpec.HardwareColor);
        OutSpec.InstrumentBezelColor = ParseRgbArray(*PalObj, TEXT("instrument_bezel_rgb"), OutSpec.InstrumentBezelColor);
        OutSpec.InstrumentScreenColor = ParseRgbArray(*PalObj, TEXT("instrument_screen_rgb"), OutSpec.InstrumentScreenColor);
    }

    return true;
}

bool FWindSimEquipmentLibrary::LoadFromDisk()
{
    Gliders.Reset();
    Harnesses.Reset();
    DefaultGliderIndex = 0;
    DefaultHarnessIndex = 0;

    const FString CatalogPath = ResolveRepoPath(TEXT("equipment/paragliding/catalog.json"));
    FString JsonText;
    TSharedPtr<FJsonObject> Root;
    if (FFileHelper::LoadFileToString(JsonText, *CatalogPath) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Root) &&
        Root.IsValid())
    {
        const FString DefaultGliderId = ReadString(Root, TEXT("default_glider_id"), TEXT("generic-en-b-24"));
        const FString DefaultHarnessId = ReadString(Root, TEXT("default_harness_id"), TEXT("light-pod-xc"));

        const TArray<TSharedPtr<FJsonValue>>* GliderArr = nullptr;
        if (Root->TryGetArrayField(TEXT("gliders"), GliderArr) && GliderArr != nullptr)
        {
            for (const TSharedPtr<FJsonValue>& Val : *GliderArr)
            {
                const TSharedPtr<FJsonObject> Entry = Val.IsValid() ? Val->AsObject() : nullptr;
                if (!Entry.IsValid())
                {
                    continue;
                }
                const FString FileRel = ReadString(Entry, TEXT("file"), TEXT(""));
                if (FileRel.IsEmpty())
                {
                    continue;
                }
                const FString FullPath = ResolveRepoPath(FileRel);
                FWindSimGliderVisualSpec Spec;
                if (LoadGliderSpecFromFile(FullPath, Spec))
                {
                    Spec.DisplayName = ReadString(Entry, TEXT("display_name"), Spec.DisplayName);
                    if (Spec.Id == DefaultGliderId)
                    {
                        DefaultGliderIndex = Gliders.Num();
                    }
                    Gliders.Add(MoveTemp(Spec));
                }
            }
        }

        const TArray<TSharedPtr<FJsonValue>>* HarnessArr = nullptr;
        if (Root->TryGetArrayField(TEXT("harnesses"), HarnessArr) && HarnessArr != nullptr)
        {
            for (const TSharedPtr<FJsonValue>& Val : *HarnessArr)
            {
                const TSharedPtr<FJsonObject> Entry = Val.IsValid() ? Val->AsObject() : nullptr;
                if (!Entry.IsValid())
                {
                    continue;
                }
                const FString FileRel = ReadString(Entry, TEXT("file"), TEXT(""));
                if (FileRel.IsEmpty())
                {
                    continue;
                }
                const FString FullPath = ResolveRepoPath(FileRel);
                FWindSimHarnessSpec Spec;
                if (LoadHarnessSpecFromFile(FullPath, Spec))
                {
                    Spec.DisplayName = ReadString(Entry, TEXT("display_name"), Spec.DisplayName);
                    if (Spec.Id == DefaultHarnessId)
                    {
                        DefaultHarnessIndex = Harnesses.Num();
                    }
                    Harnesses.Add(MoveTemp(Spec));
                }
            }
        }
    }

    if (Gliders.Num() == 0)
    {
        Gliders.Add(FWindSimGliderVisualSpec::MakeEnB24Default());
        Gliders.Add(FWindSimGliderVisualSpec::MakeGenericEnBP0Default());
        DefaultGliderIndex = 0;
    }
    if (Harnesses.Num() == 0)
    {
        Harnesses.Add(FWindSimHarnessSpec::MakeLightPodXcDefault());
        Harnesses.Add(FWindSimHarnessSpec::MakeOpenProgressionDefault());
        DefaultHarnessIndex = 0;
    }

    UE_LOG(LogWindSimUE, Log, TEXT("WindSimEquipmentLibrary: Loaded %d glider(s) [default=%s], %d harness(es) [default=%s]"),
           Gliders.Num(), *Gliders[DefaultGliderIndex].DisplayName,
           Harnesses.Num(), *Harnesses[DefaultHarnessIndex].DisplayName);
    return true;
}

const FWindSimGliderVisualSpec* FWindSimEquipmentLibrary::FindGliderById(const FString& GliderId) const
{
    for (const FWindSimGliderVisualSpec& Spec : Gliders)
    {
        if (Spec.Id == GliderId)
        {
            return &Spec;
        }
    }
    return nullptr;
}

const FWindSimHarnessSpec* FWindSimEquipmentLibrary::FindHarnessById(const FString& HarnessId) const
{
    for (const FWindSimHarnessSpec& Spec : Harnesses)
    {
        if (Spec.Id == HarnessId)
        {
            return &Spec;
        }
    }
    return nullptr;
}
