#ifndef ROUTER_H
#define ROUTER_H

#include "analysis.h"

typedef enum Diff_Profile {
    DIFF_PROFILE_TEXT_DELTA,
    DIFF_PROFILE_TEXT_GENERATED,
    DIFF_PROFILE_TEXT_STRUCTURAL,
    DIFF_PROFILE_BINARY
} Diff_Profile;

typedef struct Route_Evidence {
    double binary_score;
    double structured_score;
    double generated_score;
    double confidence;
} Route_Evidence;

typedef struct Route_Decision {
    Diff_Profile profile;
    const char *reason;
    Route_Evidence evidence;
} Route_Decision;

Route_Decision select_diff_profile(const File_Info *before, const File_Info *after);
const char *diff_profile_name(Diff_Profile profile);

#endif
