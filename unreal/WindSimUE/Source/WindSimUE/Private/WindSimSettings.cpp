#include "WindSimSettings.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WindSimUE.h"

namespace
{
    constexpr int32 SettingsVersion = 1;

    int32 ReadInt(const FJsonObject& O, const TCHAR* Key, int32 Default, int32 Min, int32 Max)
    {
        double V = 0.0;
        return O.TryGetNumberField(Key, V) && FMath::IsFinite(V) && V >= Min && V <= Max ? FMath::RoundToInt32(V) : Default;
    }

    float ReadFloat(const FJsonObject& O, const TCHAR* Key, float Default, float Min, float Max)
    {
        double V = 0.0;
        return O.TryGetNumberField(Key, V) && FMath::IsFinite(V) && V >= Min && V <= Max ? static_cast<float>(V) : Default;
    }
}

FString FWindSimSavedSettings::GetDefaultPath()
{
    return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WindSim"), TEXT("settings.json"));
}

FString FWindSimSavedSettings::ToJson() const
{
    const TSharedRef<FJsonObject> Air = MakeShared<FJsonObject>();
    Air->SetNumberField(TEXT("wind_ms"), Aerology.BreezeSpeedMs);
    Air->SetNumberField(TEXT("wind_from_deg"), Aerology.BreezeFromDeg);
    Air->SetNumberField(TEXT("instability"), Aerology.InstabilityLevel);
    Air->SetNumberField(TEXT("month"), Aerology.Month);
    Air->SetNumberField(TEXT("hour"), Aerology.TimeOfDayHours);
    Air->SetNumberField(TEXT("weather"), static_cast<int32>(Aerology.Weather));
    Air->SetNumberField(TEXT("turbulence"), Aerology.TurbulenceMode);
    Air->SetNumberField(TEXT("thermal_mode"), static_cast<int32>(Aerology.ThermalMode));
    Air->SetNumberField(TEXT("day"), Aerology.DaySeed);
    Air->SetBoolField(TEXT("thermals"), Aerology.bThermals);
    Air->SetBoolField(TEXT("gusts"), Aerology.bGusts);
    Air->SetBoolField(TEXT("rough_air"), Aerology.bTurbulence);
    Air->SetBoolField(TEXT("rotors"), Aerology.bRotors);
    Air->SetBoolField(TEXT("lake_breeze"), Aerology.bLakeBreeze);
    Air->SetBoolField(TEXT("realistic_slope_lift"), Aerology.bRealisticSlopeLift);

    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("version"), SettingsVersion);
    Root->SetStringField(TEXT("site"), SiteId);
    Root->SetStringField(TEXT("launch"), LaunchName);
    Root->SetNumberField(TEXT("start"), static_cast<int32>(Start));
    Root->SetStringField(TEXT("wing"), GliderId);
    Root->SetStringField(TEXT("harness"), HarnessId);
    Root->SetBoolField(TEXT("female_pilot"), bFemalePilot);
    Root->SetNumberField(TEXT("vr_brakes"), VrBrakeMode);
    Root->SetBoolField(TEXT("seated"), bSeated);
    Root->SetBoolField(TEXT("headset_lean"), bHeadsetLean);
    Root->SetBoolField(TEXT("start_direct"), bStartDirect);
    Root->SetBoolField(TEXT("rotor_alert"), bRotorAlert);
    Root->SetBoolField(TEXT("guide"), bGuide);
    Root->SetBoolField(TEXT("muted"), bAudioMuted);
    Root->SetBoolField(TEXT("full_screen"), bFullScreen);
    Root->SetStringField(TEXT("language"), FWindSimLanguage::GetCode(Language));
    if (LaunchWindFromDeg >= 0.0f) Root->SetNumberField(TEXT("launch_wind_from_deg"), LaunchWindFromDeg);
    Root->SetObjectField(TEXT("air"), Air);
    FString Text;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
    return Text;
}

bool FWindSimSavedSettings::FromJson(const FString& Text, FWindSimSavedSettings& Out)
{
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid() ||
        ReadInt(*Root, TEXT("version"), 0, 1, SettingsVersion) != SettingsVersion)
    {
        return false;
    }
    FWindSimSavedSettings S;
    Root->TryGetStringField(TEXT("site"), S.SiteId);
    Root->TryGetStringField(TEXT("launch"), S.LaunchName);
    S.Start = static_cast<EWindSimStartKind>(ReadInt(*Root, TEXT("start"), 0, 0, 2));
    Root->TryGetStringField(TEXT("wing"), S.GliderId);
    Root->TryGetStringField(TEXT("harness"), S.HarnessId);
    Root->TryGetBoolField(TEXT("female_pilot"), S.bFemalePilot);
    S.VrBrakeMode = ReadInt(*Root, TEXT("vr_brakes"), S.VrBrakeMode, 0, 3);
    Root->TryGetBoolField(TEXT("seated"), S.bSeated);
    Root->TryGetBoolField(TEXT("headset_lean"), S.bHeadsetLean);
    Root->TryGetBoolField(TEXT("start_direct"), S.bStartDirect);
    Root->TryGetBoolField(TEXT("rotor_alert"), S.bRotorAlert);
    S.bGuide = false; // Files older than P4-B3 belong to someone who already flies
    Root->TryGetBoolField(TEXT("guide"), S.bGuide);
    Root->TryGetBoolField(TEXT("muted"), S.bAudioMuted);
    Root->TryGetBoolField(TEXT("full_screen"), S.bFullScreen);
    FString LanguageCode;
    if (Root->TryGetStringField(TEXT("language"), LanguageCode)) FWindSimLanguage::FromCode(LanguageCode, S.Language);
    S.LaunchWindFromDeg = ReadFloat(*Root, TEXT("launch_wind_from_deg"), S.LaunchWindFromDeg, 0.0f, 360.0f);
    const TSharedPtr<FJsonObject>* Air = nullptr;
    if (Root->TryGetObjectField(TEXT("air"), Air) && Air != nullptr && Air->IsValid())
    {
        const FJsonObject& A = **Air;
        FWindSimAerologySettings& D = S.Aerology;
        D.BreezeSpeedMs = ReadFloat(A, TEXT("wind_ms"), D.BreezeSpeedMs, 0.0f, 12.5f);
        D.BreezeFromDeg = ReadFloat(A, TEXT("wind_from_deg"), D.BreezeFromDeg, 0.0f, 360.0f);
        D.InstabilityLevel = ReadInt(A, TEXT("instability"), D.InstabilityLevel, 0, 4);
        D.Month = ReadInt(A, TEXT("month"), D.Month, 1, 12);
        D.TimeOfDayHours = ReadFloat(A, TEXT("hour"), D.TimeOfDayHours, 7.0f, 20.0f);
        D.Weather = static_cast<EWindSimWeatherCondition>(ReadInt(A, TEXT("weather"), static_cast<int32>(D.Weather), 0, 4));
        D.TurbulenceMode = ReadInt(A, TEXT("turbulence"), D.TurbulenceMode, 0, 2);
        D.ThermalMode = static_cast<EWindSimThermalMode>(ReadInt(A, TEXT("thermal_mode"), static_cast<int32>(D.ThermalMode), 0, 4));
        D.DaySeed = ReadInt(A, TEXT("day"), D.DaySeed, 1, 999);
        A.TryGetBoolField(TEXT("thermals"), D.bThermals);
        A.TryGetBoolField(TEXT("gusts"), D.bGusts);
        A.TryGetBoolField(TEXT("rough_air"), D.bTurbulence);
        A.TryGetBoolField(TEXT("rotors"), D.bRotors);
        A.TryGetBoolField(TEXT("lake_breeze"), D.bLakeBreeze);
        A.TryGetBoolField(TEXT("realistic_slope_lift"), D.bRealisticSlopeLift);
    }
    Out = MoveTemp(S);
    return true;
}

bool FWindSimSavedSettings::Save(const FString& Path) const
{
    // Write beside the file first: a crash never leaves half a file.
    const FString Part = Path + TEXT(".part");
    if (FFileHelper::SaveStringToFile(ToJson(), *Part, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
        IFileManager::Get().Move(*Path, *Part, true))
    {
        return true;
    }
    UE_LOG(LogWindSimUE, Warning, TEXT("Settings not saved in %s"), *Path);
    return false;
}

bool FWindSimSavedSettings::Load(const FString& Path, FWindSimSavedSettings& Out)
{
    FString Text;
    if (!FPaths::FileExists(Path) || !FFileHelper::LoadFileToString(Text, *Path))
    {
        return false;
    }
    if (!FromJson(Text, Out))
    {
        UE_LOG(LogWindSimUE, Warning, TEXT("%s is not a settings file: defaults are used"), *Path);
        return false;
    }
    return true;
}
