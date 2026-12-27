#pragma once

#include "CoreMinimal.h"

/** One finished route. Saved on this PC only. */
struct WINDSIMUE_API FWindSimRouteResult
{
    FString RouteId;
    FString Day;   // FWindSimAerologySettings::DescribeDay, with the mode and the number of the day
    FString Start; // Kind of start and wing
    double TimeS = 0.0;

    /** Add the result to a file with one JSON object per line. */
    bool AppendTo(const FString& FilePath) const;
    /** Best earlier time on the same route, day, start and wing. Negative when there is none. */
    double FindBestS(const FString& FilePath) const;

    static FString GetDefaultPath();
    static FString FormatTime(double Seconds);
};
