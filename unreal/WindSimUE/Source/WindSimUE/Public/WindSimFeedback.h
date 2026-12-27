#pragma once

#include "CoreMinimal.h"

/** Short feedback form (P4-B3). It is saved on this machine only. Nothing is sent. */
struct WINDSIMUE_API FWindSimFeedback
{
    static constexpr int32 QuestionCount = 7;
    static constexpr int32 ProblemCount = 7;

    int32 Ratings[QuestionCount] = {}; // 0 = no answer, 1 (bad) to 5 (good)
    int32 Problem = 0;                 // Index of GetProblemLabel, 0 = none
    bool bAttachTrace = true;

    static const TCHAR* GetQuestionId(int32 Index);
    static const TCHAR* GetQuestionLabel(int32 Index);
    static const TCHAR* GetProblemLabel(int32 Index);
    static FString FormatRating(int32 Rating);
    bool IsEmpty() const;

    /** What the flight was, filled by the pawn. */
    struct FContext
    {
        FString SiteId;
        FString Glider;
        FString Day;
        FString Result;
        bool bVr = false;
        FString TracePath;
    };
    /** Writes feedback.json, and trace.jsonl when asked for, in a new folder. Returns it, empty on failure. */
    FString SaveTo(const FString& ParentFolder, const FContext& Context) const;
    static FString GetDefaultFolder();
};
