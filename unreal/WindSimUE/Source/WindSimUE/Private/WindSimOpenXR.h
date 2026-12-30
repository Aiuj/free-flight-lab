#pragma once

#include "Misc/Parse.h"

namespace WindSimOpenXR
{
    inline bool ShouldBypassToolkit(const TCHAR* CommandLine)
    {
        return !FParse::Param(CommandLine, TEXT("AllowOpenXRToolkit"));
    }
}
