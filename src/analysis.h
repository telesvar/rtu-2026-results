#ifndef ANALYSIS_H
#define ANALYSIS_H

#include <stdbool.h>
#include <stddef.h>

typedef enum File_Kind {
    FILE_KIND_TEXT,
    FILE_KIND_BINARY
} File_Kind;

typedef struct File_Info {
    const char *path;
    File_Kind kind;
    size_t size_bytes;
    size_t sampled_bytes;
    size_t sample_segment_count;
    size_t nul_bytes;
    size_t line_count;
    bool analysis_truncated;
    bool second_order_active;
    double printable_ratio;
    double average_line_length;
    double shape_unique_ratio;
    double symbol_density;
    double separator_line_ratio;
    double separator_consistency;
    double bracket_balance;
    double container_line_ratio;
    double boundary_line_ratio;
    double separator_pattern_score;
    double container_score;
    double first_order_generated_score;
    double structural_score;
    double dense_score;
    double repetitive_score;
    double generated_score;
} File_Info;

bool analyze_file(const char *path, File_Info *out_info);
const char *file_kind_name(File_Kind kind);

#endif
