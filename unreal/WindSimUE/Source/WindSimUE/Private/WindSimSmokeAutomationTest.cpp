#include "WindSimUE.h"
#include "WindSimOpenXR.h"

#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"

#if WITH_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimToolkitTest,
    "WindSim.VR.OpenXRToolkit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimToolkitTest::RunTest(const FString&)
{
    using WindSimOpenXR::ShouldBypassToolkit;
    TestTrue(TEXT("Default launch"), ShouldBypassToolkit(TEXT("")));
    TestTrue(TEXT("Steam VR launch"), ShouldBypassToolkit(TEXT("-vr")));
    TestFalse(TEXT("Explicit opt-in"), ShouldBypassToolkit(TEXT("-vr -AllowOpenXRToolkit -log")));
    TestTrue(TEXT("Require the full switch"), ShouldBypassToolkit(TEXT("-AllowOpenXRToolkitExtra")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FWindSimP0SmokeTest,
    "WindSim.P0.SmokeTest",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
        EAutomationTestFlags::ProductFilter)

bool FWindSimP0SmokeTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    // Verify VR rendering constraints from design §3.1: no Lumen GI and no Ray Tracing
    if (IConsoleVariable* GiVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod")))
    {
        TestEqual(TEXT("Lumen GI must be disabled (0) for VR"), GiVar->GetInt(), 0);
    }

    if (IConsoleVariable* ReflVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionMethod")))
    {
        TestEqual(TEXT("Lumen Reflections must be disabled (0) for VR"), ReflVar->GetInt(), 0);
    }

    // Check whether the generated P0 smoke test map exists (created by Scripts/generate_p0_level.py)
    const FString MapPackage = TEXT("/Game/Maps/P0_SmokeTest");
    if (FPackageName::DoesPackageExist(MapPackage))
    {
        AddInfo(FString::Printf(TEXT("Found P0 smoke test map: %s"), *MapPackage));
    }
    else
    {
        AddWarning(TEXT("P0_SmokeTest map not yet generated; run Scripts/generate_p0_level.py via UnrealEditor-Cmd.exe"));
    }

    return true;
}

#endif
