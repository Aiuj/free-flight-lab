#include "WindSimUE.h"

#if WINDSIM_WITH_LIBWINDSIM
#include "windsim/capi/windsim.h"
#endif

DEFINE_LOG_CATEGORY(LogWindSimUE);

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
