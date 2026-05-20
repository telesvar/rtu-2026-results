#include "router.h"
#include "policy_params.h"

static double clamp01(double value)
{
    if (value < 0.0) {
        return 0.0;
    }
    if (value > 1.0) {
        return 1.0;
    }
    return value;
}

static double max_double(double left, double right)
{
    return left > right ? left : right;
}

static double average_double(double left, double right)
{
    return (left + right) * 0.5;
}

static Route_Evidence compute_route_evidence(const File_Info *before, const File_Info *after)
{
    Route_Evidence evidence;
    bool generated_mode_dominates;
 
    evidence.binary_score =
        before->kind == FILE_KIND_BINARY || after->kind == FILE_KIND_BINARY ? 1.0 : 0.0;
    evidence.structured_score = average_double(before->structural_score, after->structural_score);
    evidence.generated_score = max_double(before->generated_score, after->generated_score);
    generated_mode_dominates =
        before->dense_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD ||
        after->dense_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD ||
        before->repetitive_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD ||
        after->repetitive_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD;

    if (evidence.binary_score > 0.0) {
        evidence.confidence = evidence.binary_score;
    } else if (evidence.generated_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD &&
               (evidence.generated_score >= evidence.structured_score || generated_mode_dominates)) {
        evidence.confidence = evidence.generated_score;
    } else if (evidence.structured_score >= SD_POLICY_STRUCTURED_ROUTE_THRESHOLD) {
        evidence.confidence = evidence.structured_score;
    } else {
        evidence.confidence = clamp01(1.0 - max_double(evidence.binary_score,
                                                       max_double(evidence.structured_score,
                                                                  evidence.generated_score)));
    }

    return evidence;
}

Route_Decision select_diff_profile(const File_Info *before, const File_Info *after)
{
    Route_Decision decision;

    decision.evidence = compute_route_evidence(before, after);

    if (decision.evidence.binary_score > 0.0) {
        decision.profile = DIFF_PROFILE_BINARY;
        decision.reason = "First-order analysis found decisive binary evidence. It fits the binary-safe profile.";
        return decision;
    }

    if (decision.evidence.generated_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD &&
        (decision.evidence.generated_score >= decision.evidence.structured_score ||
         before->dense_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD ||
         after->dense_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD ||
         before->repetitive_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD ||
         after->repetitive_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD)) {
        decision.profile = DIFF_PROFILE_TEXT_GENERATED;
        decision.reason = "The staged analysis found dense or repetitive machine-like text. It fits a generated-text delta profile.";
        return decision;
    }

    if (decision.evidence.structured_score >= SD_POLICY_STRUCTURED_ROUTE_THRESHOLD) {
        decision.profile = DIFF_PROFILE_TEXT_STRUCTURAL;
        decision.reason = "Second-order analysis found stable structural shape. It fits a structural-text profile.";
        return decision;
    }

    decision.profile = DIFF_PROFILE_TEXT_DELTA;
    decision.reason = "No decisive machine-like or structural evidence remained after staged analysis. It fits a conservative text-delta profile.";
    return decision;
}

const char *diff_profile_name(Diff_Profile profile)
{
    switch (profile) {
    case DIFF_PROFILE_TEXT_DELTA:
        return "text-delta";
    case DIFF_PROFILE_TEXT_GENERATED:
        return "text-generated";
    case DIFF_PROFILE_TEXT_STRUCTURAL:
        return "text-structural";
    case DIFF_PROFILE_BINARY:
        return "binary";
    }

    return "unknown";
}
