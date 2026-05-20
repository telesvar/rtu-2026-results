#include "analysis.h"
#include "router.h"
#include "runner.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static void print_usage(const char *program_name)
{
    fprintf(stderr,
            "usage: %s [--explain] [--analyze-only] <before> <after>\n"
            "\n"
            "  --explain       print the file analysis and selected profile\n"
            "  --analyze-only  stop after the profile decision\n",
            program_name);
}

static void print_file_info(const char *label, const File_Info *info)
{
    fprintf(stderr,
            "%s\n"
            "  path: %s\n"
            "  kind: %s\n"
            "  size_bytes: %zu\n"
            "  sampled_bytes: %zu\n"
            "  sample_segment_count: %zu\n"
            "  nul_bytes: %zu\n"
            "  line_count: %zu\n"
            "  analysis_truncated: %s\n"
            "  second_order_active: %s\n"
            "  printable_ratio: %.3f\n"
            "  average_line_length: %.3f\n"
            "  shape_unique_ratio: %.3f\n"
            "  symbol_density: %.3f\n"
            "  separator_line_ratio: %.3f\n"
            "  separator_consistency: %.3f\n"
            "  bracket_balance: %.3f\n"
            "  container_line_ratio: %.3f\n"
            "  boundary_line_ratio: %.3f\n"
            "  separator_pattern_score: %.3f\n"
            "  container_score: %.3f\n"
            "  first_order_generated_score: %.3f\n"
            "  structural_score: %.3f\n"
            "  dense_score: %.3f\n"
            "  repetitive_score: %.3f\n"
            "  generated_score: %.3f\n",
            label,
            info->path,
            file_kind_name(info->kind),
            info->size_bytes,
            info->sampled_bytes,
            info->sample_segment_count,
            info->nul_bytes,
            info->line_count,
            info->analysis_truncated ? "true" : "false",
            info->second_order_active ? "true" : "false",
            info->printable_ratio,
            info->average_line_length,
            info->shape_unique_ratio,
            info->symbol_density,
            info->separator_line_ratio,
            info->separator_consistency,
            info->bracket_balance,
            info->container_line_ratio,
            info->boundary_line_ratio,
            info->separator_pattern_score,
            info->container_score,
            info->first_order_generated_score,
            info->structural_score,
            info->dense_score,
            info->repetitive_score,
            info->generated_score);
}

int main(int argc, char **argv)
{
    bool explain;
    bool analyze_only;
    const char *before_path;
    const char *after_path;
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;
    int argi;

    explain = false;
    analyze_only = false;
    before_path = NULL;
    after_path = NULL;

    for (argi = 1; argi < argc; ++argi) {
        if (strcmp(argv[argi], "--explain") == 0) {
            explain = true;
        } else if (strcmp(argv[argi], "--analyze-only") == 0) {
            analyze_only = true;
            explain = true;
        } else if (strcmp(argv[argi], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (before_path == NULL) {
            before_path = argv[argi];
        } else if (after_path == NULL) {
            after_path = argv[argi];
        } else {
            print_usage(argv[0]);
            return 2;
        }
    }

    if (before_path == NULL || after_path == NULL) {
        print_usage(argv[0]);
        return 2;
    }

    if (!analyze_file(before_path, &before_info)) {
        return 2;
    }

    if (!analyze_file(after_path, &after_info)) {
        return 2;
    }

    decision = select_diff_profile(&before_info, &after_info);

    if (explain) {
        print_file_info("Before file", &before_info);
        print_file_info("After file", &after_info);
        fprintf(stderr,
                "Selected profile\n"
                "  profile: %s\n"
                "  example_backend: %s\n"
                "  reason: %s\n"
                "  binary_score: %.3f\n"
                "  structured_score: %.3f\n"
                "  generated_score: %.3f\n"
                "  confidence: %.3f\n",
                diff_profile_name(decision.profile),
                example_backend_name(decision.profile),
                decision.reason,
                decision.evidence.binary_score,
                decision.evidence.structured_score,
                decision.evidence.generated_score,
                decision.evidence.confidence);
    }

    if (analyze_only) {
        return 0;
    }

    return run_example_diff_for_profile(decision.profile, before_path, after_path);
}
