#pragma once

#include "CoreMinimal.h"

/**
 * Coordinate conversions between libwindsim right-handed local ENU (metres)
 * and Unreal Engine left-handed ESU (centimetres), per docs/conventions.md §5:
 *   X_UE = +100 * east_m
 *   Y_UE = -100 * north_m
 *   Z_UE = +100 * up_m
 */
namespace WindSimCoord
{
    inline FVector EnuMetersToUeCm(double EastM, double NorthM, double UpM)
    {
        return FVector(EastM * 100.0, -NorthM * 100.0, UpM * 100.0);
    }

    inline FVector EnuVectorToUe(double East, double North, double Up)
    {
        return FVector(East, -North, Up);
    }

    inline void UeCmToEnuMeters(const FVector& PosUeCm, double& OutEastM, double& OutNorthM, double& OutUpM)
    {
        OutEastM = PosUeCm.X * 0.01;
        OutNorthM = -PosUeCm.Y * 0.01;
        OutUpM = PosUeCm.Z * 0.01;
    }

    /**
     * Converts a libwindsim body-FRD-to-world-ENU unit quaternion (w, x, y, z)
     * into an Unreal Engine actor orientation quaternion (local +X Forward, +Y Right, +Z Up
     * in world ESU).
     */
    inline FQuat AttitudeFrdEnuToUeQuat(double W, double X, double Y, double Z)
    {
        // Rotate unit body axes by q_FRD->ENU to obtain world ENU basis vectors.
        const double WW = W * W;
        const double XX = X * X;
        const double YY = Y * Y;
        const double ZZ = Z * Z;
        const double WX = W * X;
        const double WY = W * Y;
        const double WZ = W * Z;
        const double XY = X * Y;
        const double XZ = X * Z;
        const double YZ = Y * Z;

        // Column 0 of R(q): body +X (Forward) in world ENU
        const double Fx = WW + XX - YY - ZZ;
        const double Fy = 2.0 * (XY + WZ);
        const double Fz = 2.0 * (XZ - WY);

        // Column 1 of R(q): body +Y (Right) in world ENU
        const double Rx = 2.0 * (XY - WZ);
        const double Ry = WW - XX + YY - ZZ;
        const double Rz = 2.0 * (YZ + WX);

        // Map ENU vectors to UE ESU: (e, n, u) -> (e, -n, u).
        // Actor Forward (+X) = Forward_UE, Actor Right (+Y) = Right_UE.
        const FVector UeForward(Fx, -Fy, Fz);
        const FVector UeRight(Rx, -Ry, Rz);

        return FRotationMatrix::MakeFromXY(UeForward, UeRight).ToQuat();
    }

    /**
     * Converts compass heading (degrees clockwise from North, 0=N, 90=E) to UE Yaw (degrees,
     * where +X=East is 0 deg, +Y=South is +90 deg, -Y=North is -90 deg).
     */
    inline float CompassDegToUeYawDeg(double CompassDeg)
    {
        return static_cast<float>(CompassDeg - 90.0);
    }

    /**
     * Resolves the repository root path cleanly in both Editor (unreal/WindSimUE/)
     * and packaged builds (build/packages/Windows/WindSimUE/).
     */
    inline FString GetRepoRootDir()
    {
        const FString EnvRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDSIM_ROOT"));
        if (!EnvRoot.IsEmpty() && FPaths::DirectoryExists(FPaths::Combine(EnvRoot, TEXT("scenarios"))))
        {
            return FPaths::ConvertRelativePathToFull(EnvRoot);
        }

        FString Cur = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
        for (int32 Depth = 0; Depth < 6; ++Depth)
        {
            if (FPaths::DirectoryExists(FPaths::Combine(Cur, TEXT("scenarios"))) &&
                FPaths::DirectoryExists(FPaths::Combine(Cur, TEXT("equipment"))))
            {
                return Cur;
            }
            const FString Parent = FPaths::ConvertRelativePathToFull(FPaths::Combine(Cur, TEXT("..")));
            if (Parent == Cur)
            {
                break;
            }
            Cur = Parent;
        }

        return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("..")));
    }
}
