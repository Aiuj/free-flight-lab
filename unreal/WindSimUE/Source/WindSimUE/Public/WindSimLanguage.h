#pragma once

#include "CoreMinimal.h"

/** Language of the texts of the game. */
enum class EWindSimLanguage : uint8
{
    French,
    English,
    Count
};

/**
 * Both versions of a text stand side by side in the code: WsTr for a plain text, WS_PRINTF for a format.
 * The choice only changes what is drawn. Never store a translated text, or compare with one (ADR-0029).
 */
struct WINDSIMUE_API FWindSimLanguage
{
    static EWindSimLanguage Get();
    static void Set(EWindSimLanguage Language);
    static bool IsEnglish() { return Get() == EWindSimLanguage::English; }

    /** French for a computer in French, English for any other. For the first start. */
    static EWindSimLanguage FromCulture(const FString& Culture);
    static EWindSimLanguage OfSystem();
    /** `fr` or `en`, for the settings file. */
    static const TCHAR* GetCode(EWindSimLanguage Language);
    static bool FromCode(const FString& Code, EWindSimLanguage& Out);
    /** Its name in the language itself. */
    static const TCHAR* GetName(EWindSimLanguage Language);
};

/** A language for the time of a block: stored texts and tests. */
struct FWindSimLanguageScope
{
    explicit FWindSimLanguageScope(EWindSimLanguage Language) : Before(FWindSimLanguage::Get()) { FWindSimLanguage::Set(Language); }
    ~FWindSimLanguageScope() { FWindSimLanguage::Set(Before); }
    FWindSimLanguageScope(const FWindSimLanguageScope&) = delete;
    FWindSimLanguageScope& operator=(const FWindSimLanguageScope&) = delete;

private:
    EWindSimLanguage Before;
};

inline const TCHAR* WsTr(const TCHAR* French, const TCHAR* English)
{
    return FWindSimLanguage::IsEnglish() ? English : French;
}

/** Common names of the data files, which are in French: routes, beacons, the generic wing. Place names stay. */
WINDSIMUE_API FString WsName(const FString& French);

/** FString::Printf with a format for each language. Both take the same values in the same order. */
#define WS_PRINTF(French, English, ...) \
    (FWindSimLanguage::IsEnglish() ? FString::Printf(English, __VA_ARGS__) : FString::Printf(French, __VA_ARGS__))
