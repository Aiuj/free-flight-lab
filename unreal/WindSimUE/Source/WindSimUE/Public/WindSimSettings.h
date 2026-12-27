#pragma once

#include "CoreMinimal.h"
#include "WindSimLanguage.h"
#include "WindSimSessionAdapter.h"
#include "WindSimVrControls.h"


/** Where a flight starts. */
enum class EWindSimStartKind : uint8
{
    Launch,
    InFlight,
    High
};

/**
 * The choices of the start page, kept between two runs in `Saved/WindSim/settings.json`.
 * Equipment and places are stored by name, so that a list that changes never selects something else.
 */
struct WINDSIMUE_API FWindSimSavedSettings
{
    FString SiteId;
    FString LaunchName;
    EWindSimStartKind Start = EWindSimStartKind::Launch;
    FString GliderId;
    FString HarnessId;
    bool bFemalePilot = false;
    int32 VrBrakeMode = static_cast<int32>(FWindSimComfortSettings().VrBrakeMode);
    bool bSeated = true;
    bool bHeadsetLean = false; // Leaning the body shifts the weight
    FWindSimAerologySettings Aerology;
    float LaunchWindFromDeg = -1.0f; // Of the launch when saved. Negative in files older than P4-A14

    bool bStartDirect = false; // Skip the start page and go to the saved launch
    bool bRotorAlert = true;
    bool bGuide = true; // Guided flight, on until the first one is complete
    bool bAudioMuted = false;
    bool bFullScreen = true;
    EWindSimLanguage Language = EWindSimLanguage::French; // Files older than P4-A17 come from the French menus

    static FString GetDefaultPath();
    FString ToJson() const;
    /** Unknown or damaged values keep their default. False when the text is not a settings file. */
    static bool FromJson(const FString& Text, FWindSimSavedSettings& Out);
    bool Save(const FString& Path) const;
    static bool Load(const FString& Path, FWindSimSavedSettings& Out);
};
