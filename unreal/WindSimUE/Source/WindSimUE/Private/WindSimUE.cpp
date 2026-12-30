#include "WindSimUE.h"

#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "WindSimOpenXR.h"

#if WINDSIM_WITH_LIBWINDSIM
#include "windsim/capi/windsim.h"
#endif

DEFINE_LOG_CATEGORY(LogWindSimUE);

#if PLATFORM_WINDOWS && UE_GAME && IS_MONOLITHIC
// OpenXRHMD loads at PostConfigInit, before StartupModule. The packaged game
// links this registration into the executable, including when started by Steam.
static FDelayedAutoRegisterHelper WindSimConfigureOpenXR(
    EDelayedRegisterRunPhase::EarliestPossiblePluginsLoaded, []()
    {
        if (!WindSimOpenXR::ShouldBypassToolkit(FCommandLine::Get()))
        {
            UE_LOG(LogWindSimUE, Log, TEXT("OpenXR Toolkit: keeping system settings (-AllowOpenXRToolkit)"));
            return;
        }

        // Implicit layer manifest disable_environment. Leave other OpenXR layers alone.
        constexpr const TCHAR* DisableToolkit = TEXT("DISABLE_XR_APILAYER_MBUCCHIA_toolkit");
        FPlatformMisc::SetEnvironmentVar(DisableToolkit, TEXT("1"));
        if (FPlatformMisc::GetEnvironmentVariable(DisableToolkit) == TEXT("1"))
        {
            UE_LOG(LogWindSimUE, Log, TEXT("OpenXR Toolkit: bypass requested for this process"));
        }
        else
        {
            UE_LOG(LogWindSimUE, Warning, TEXT("OpenXR Toolkit: failed to set the bypass variable"));
        }
    });
#endif

void FWindSimUEModule::StartupModule()
{
#if WINDSIM_WITH_LIBWINDSIM
    uint32_t Major = 0;
    uint32_t Minor = 0;
    uint32_t Patch = 0;
    ws_api_version(&Major, &Minor, &Patch);
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimUE started with libwindsim C API v%u.%u.%u"), Major, Minor, Patch);
#else
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimUE started (standalone P0 smoke build, libwindsim not linked)"));
#endif
}

void FWindSimUEModule::ShutdownModule()
{
    UE_LOG(LogWindSimUE, Log, TEXT("WindSimUE shutting down"));
}

IMPLEMENT_PRIMARY_GAME_MODULE(FWindSimUEModule, WindSimUE, "WindSimUE");
