#include "WindSimLanguage.h"

#include "HAL/PlatformMisc.h"

namespace
{
    EWindSimLanguage GLanguage = EWindSimLanguage::French;
}

EWindSimLanguage FWindSimLanguage::Get() { return GLanguage; }
void FWindSimLanguage::Set(EWindSimLanguage Language) { GLanguage = Language; }

EWindSimLanguage FWindSimLanguage::FromCulture(const FString& Culture)
{
    return Culture.Equals(TEXT("fr"), ESearchCase::IgnoreCase) || Culture.StartsWith(TEXT("fr-"), ESearchCase::IgnoreCase)
        ? EWindSimLanguage::French : EWindSimLanguage::English;
}

EWindSimLanguage FWindSimLanguage::OfSystem() { return FromCulture(FPlatformMisc::GetDefaultLanguage()); }

const TCHAR* FWindSimLanguage::GetCode(EWindSimLanguage Language)
{
    return Language == EWindSimLanguage::English ? TEXT("en") : TEXT("fr");
}

bool FWindSimLanguage::FromCode(const FString& Code, EWindSimLanguage& Out)
{
    for (const EWindSimLanguage L : {EWindSimLanguage::French, EWindSimLanguage::English})
    {
        if (Code.Equals(GetCode(L), ESearchCase::IgnoreCase))
        {
            Out = L;
            return true;
        }
    }
    return false;
}

const TCHAR* FWindSimLanguage::GetName(EWindSimLanguage Language)
{
    return Language == EWindSimLanguage::English ? TEXT("English") : TEXT("Francais");
}

FString WsName(const FString& French)
{
    if (!FWindSimLanguage::IsEnglish()) return French;
    static const TMap<FString, FString> Names = {
        {TEXT("La pente et retour"), TEXT("The slope and back")},
        {TEXT("Le thermique du coin"), TEXT("The local thermal")},
        {TEXT("Le petit triangle"), TEXT("The small triangle")},
        {TEXT("Le tour des Opies"), TEXT("Opies circuit")},
        {TEXT("Epaule ouest"), TEXT("West shoulder")},
        {TEXT("Barre rocheuse"), TEXT("Rock band")},
        {TEXT("Sommet des Opies"), TEXT("Opies summit")},
        {TEXT("Crete ouest"), TEXT("West ridge")},
        {TEXT("Bout de crete"), TEXT("End of the ridge")},
        {TEXT("Plaine"), TEXT("Plain")},
        {TEXT("Retour au relief"), TEXT("Back to the ridge")},
        {TEXT("Petit tour du lac"), TEXT("Small lake tour")},
        {TEXT("Grand tour du lac"), TEXT("Grand lake tour")},
        {TEXT("L'entree des gorges"), TEXT("The gorge entrance")},
        {TEXT("Le grand canyon"), TEXT("The grand canyon")},
        {TEXT("D'Aiguines a Moustiers"), TEXT("Aiguines to Moustiers")},
        {TEXT("Tour du bocal de Moustiers"), TEXT("Round the Moustiers bowl")},
        {TEXT("De Moustiers aux gorges"), TEXT("Moustiers to the gorge")},
        {TEXT("Les cretes du Chiran"), TEXT("The Chiran ridges")},
        {TEXT("Tour du lac de Castillon"), TEXT("Round Lake Castillon")},
        {TEXT("Vers le Cheval Blanc"), TEXT("To Cheval Blanc")},
        {TEXT("Triangle du Haut-Verdon"), TEXT("Upper Verdon triangle")},
        {TEXT("De Saint-Vincent a Dormillouse"), TEXT("Saint-Vincent to Dormillouse")},
        {TEXT("Le Grand Morgon"), TEXT("The Grand Morgon")},
        {TEXT("Tour de Serre-Poncon"), TEXT("Round Serre-Poncon")},
        {TEXT("De Dormillouse a Serre-Poncon"), TEXT("Dormillouse to Serre-Poncon")},
        {TEXT("Les cretes de la Blanche"), TEXT("The Blanche ridges")},
        {TEXT("Dormillouse et Grand Morgon"), TEXT("Dormillouse and Grand Morgon")},
        {TEXT("Face du Chalvet"), TEXT("Chalvet face")},
        {TEXT("Face de Saint-Vincent"), TEXT("Saint-Vincent face")},
        {TEXT("Dormillouse ouest"), TEXT("Dormillouse west")},
        {TEXT("Cheval Blanc sud"), TEXT("Cheval Blanc south")},
        {TEXT("Decollage"), TEXT("Launch")},
        {TEXT("Atterrissage"), TEXT("Landing")},
        {TEXT("Pente nord"), TEXT("North slope")},
        {TEXT("Pente sud"), TEXT("South slope")},
        {TEXT("Pente est"), TEXT("East slope")},
        {TEXT("Pente ouest"), TEXT("West slope")},
        {TEXT("Semnoz est"), TEXT("Semnoz east")},
        {TEXT("Semnoz nord"), TEXT("Semnoz north")},
        {TEXT("Versant de la Forclaz"), TEXT("Forclaz slope")},
        {TEXT("Falaises d'Illoire"), TEXT("Illoire cliffs")},
        {TEXT("Falaises de Courchon"), TEXT("Courchon cliffs")},
    };
    if (const FString* Found = Names.Find(French)) return *Found;
    FString Rest = French;
    if (Rest.RemoveFromStart(TEXT("Balise "))) return TEXT("Beacon ") + Rest;
    if (Rest.RemoveFromStart(TEXT("Voile plume "))) return TEXT("Light wing ") + Rest;
    if (Rest.RemoveFromStart(TEXT("Voile ecole "))) return TEXT("School wing ") + Rest;
    if (Rest.RemoveFromStart(TEXT("Voile cross "))) return TEXT("Cross-country wing ") + Rest;
    if (Rest.RemoveFromStart(TEXT("Voile "))) return TEXT("Wing ") + Rest;
    return French;
}
