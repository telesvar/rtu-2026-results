#include "analysis.h"
#include "policy_params.h"
#include "router.h"
#include "runner.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct Test_Context {
    char temp_dir[512];
    int failures;
} Test_Context;

static void fail(Test_Context *ctx, const char *test_name, const char *message)
{
    fprintf(stderr, "FAIL %s: %s\n", test_name, message);
    ctx->failures += 1;
}

static int ensure_directory(const char *path)
{
    if (mkdir(path, 0700) == 0) {
        return 1;
    }
    if (errno == EEXIST) {
        return 1;
    }
    perror(path);
    return 0;
}

static int init_context(Test_Context *ctx)
{
    snprintf(ctx->temp_dir, sizeof(ctx->temp_dir), "/tmp/smart-diff-tests-%ld", (long)getpid());
    ctx->failures = 0;
    return ensure_directory(ctx->temp_dir);
}

static int make_path(char *buffer, size_t buffer_size, const char *dir, const char *name)
{
    int written;

    written = snprintf(buffer, buffer_size, "%s/%s", dir, name);
    return written > 0 && (size_t)written < buffer_size;
}

static int write_text_file(const char *path, const char *content)
{
    FILE *file;

    file = fopen(path, "wb");
    if (file == NULL) {
        perror(path);
        return 0;
    }

    if (fputs(content, file) == EOF) {
        perror(path);
        fclose(file);
        return 0;
    }

    fclose(file);
    return 1;
}

static int write_binary_file(const char *path, const unsigned char *data, size_t size)
{
    FILE *file;

    file = fopen(path, "wb");
    if (file == NULL) {
        perror(path);
        return 0;
    }

    if (fwrite(data, 1, size, file) != size) {
        perror(path);
        fclose(file);
        return 0;
    }

    fclose(file);
    return 1;
}

static int write_generated_lines_file(const char *path, const char *status, int count)
{
    FILE *file;
    int i;

    file = fopen(path, "wb");
    if (file == NULL) {
        perror(path);
        return 0;
    }

    for (i = 0; i < count; ++i) {
        if (fprintf(file, "tick=%d;stream=0;status=%s;value=%s\n",
                    i,
                    status,
                    strcmp(status, "old") == 0 ? "000000" : "111111") < 0) {
            perror(path);
            fclose(file);
            return 0;
        }
    }

    fclose(file);
    return 1;
}

static int write_human_lines_file(const char *path, const char *variant, int count)
{
    FILE *file;
    int i;

    file = fopen(path, "wb");
    if (file == NULL) {
        perror(path);
        return 0;
    }

    for (i = 0; i < count; ++i) {
        if (fprintf(file,
                    "Human paragraph %d explains the %s thesis argument in ordinary prose without machine markers.\n",
                    i,
                    variant) < 0) {
            perror(path);
            fclose(file);
            return 0;
        }
    }

    fclose(file);
    return 1;
}

static int analyze_pair(const char *before_path,
                        const char *after_path,
                        File_Info *before_info,
                        File_Info *after_info,
                        Route_Decision *decision)
{
    if (!analyze_file(before_path, before_info)) {
        return 0;
    }
    if (!analyze_file(after_path, after_info)) {
        return 0;
    }
    *decision = select_diff_profile(before_info, after_info);
    return 1;
}

static int run_example_diff_quietly(Diff_Profile profile, const char *before_path, const char *after_path)
{
    int null_fd;
    int saved_stdout;
    int saved_stderr;
    int status;

    null_fd = open("/dev/null", O_WRONLY);
    if (null_fd < 0) {
        return run_example_diff_for_profile(profile, before_path, after_path);
    }

    saved_stdout = dup(STDOUT_FILENO);
    saved_stderr = dup(STDERR_FILENO);
    if (saved_stdout < 0 || saved_stderr < 0) {
        if (saved_stdout >= 0) {
            close(saved_stdout);
        }
        if (saved_stderr >= 0) {
            close(saved_stderr);
        }
        close(null_fd);
        return run_example_diff_for_profile(profile, before_path, after_path);
    }

    dup2(null_fd, STDOUT_FILENO);
    dup2(null_fd, STDERR_FILENO);
    close(null_fd);

    status = run_example_diff_for_profile(profile, before_path, after_path);

    dup2(saved_stdout, STDOUT_FILENO);
    dup2(saved_stderr, STDERR_FILENO);
    close(saved_stdout);
    close(saved_stderr);

    return status;
}

static void test_plain_text_routes_to_myers(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "plain_text_routes_to_myers";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "plain_old.txt") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "plain_new.txt")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "The router should stay conservative on ordinary prose.\nIt should not invent structure where there is none.\n") ||
        !write_text_file(after_path, "The router should stay conservative on ordinary prose.\nIt should not invent structure where there is still none.\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.profile != DIFF_PROFILE_TEXT_DELTA) {
        fail(ctx, test_name, "expected text-delta profile");
    }
    if (before_info.kind != FILE_KIND_TEXT || after_info.kind != FILE_KIND_TEXT) {
        fail(ctx, test_name, "plain text should remain plain text");
    }
    if (!before_info.second_order_active || !after_info.second_order_active) {
        fail(ctx, test_name, "ordinary prose should require second-order refinement");
    }
}

static void test_generic_brace_structure_routes_to_code_analysis(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "generic_brace_structure_routes_to_code_analysis";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "shape_old.dat") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "shape_new.dat")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "{\n  key: alpha,\n  value: 10,\n  status: active,\n  retries: 2\n}\n") ||
        !write_text_file(after_path, "{\n  key: beta,\n  value: 12,\n  status: active,\n  retries: 3\n}\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.evidence.structured_score < SD_POLICY_STRUCTURED_ROUTE_THRESHOLD) {
        fail(ctx, test_name, "generic structured text should have a strong structural score");
    }
    if (decision.profile != DIFF_PROFILE_TEXT_STRUCTURAL) {
        fail(ctx, test_name, "expected text-structural profile");
    }
    if (!before_info.second_order_active || !after_info.second_order_active) {
        fail(ctx, test_name, "structured routing should come from second-order analysis");
    }
}

static void test_tabular_structure_routes_to_code_analysis_without_format_knowledge(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "tabular_structure_routes_to_code_analysis_without_format_knowledge";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "table_old.data") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "table_new.data")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "id|mode|threshold\n1|baseline|0.40\n2|baseline|0.41\n") ||
        !write_text_file(after_path, "id|mode|threshold\n1|hybrid|0.35\n2|hybrid|0.36\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.profile != DIFF_PROFILE_TEXT_STRUCTURAL) {
        fail(ctx, test_name, "expected text-structural profile for regular tabular text");
    }
    if (!before_info.second_order_active || !after_info.second_order_active) {
        fail(ctx, test_name, "tabular structure should activate second-order analysis");
    }
}

static void test_separator_noise_does_not_route_to_structured(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "separator_noise_does_not_route_to_structured";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "noise_old.txt") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "noise_new.txt")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "This, text, uses, commas, but not in a regular structure.\nAnother sentence appears here.\n") ||
        !write_text_file(after_path, "This, text, uses, commas, but still not in a regular structure.\nAnother sentence appears here.\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.profile == DIFF_PROFILE_TEXT_STRUCTURAL) {
        fail(ctx, test_name, "separator noise must not be treated as structure");
    }
}

static void test_minified_javascript_routes_to_histogram(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "minified_javascript_routes_to_histogram";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "bundle_old.txt") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "bundle_new.txt")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "function render(){var state={mode:\"old\",items:[1,2,3]};return state.items.map(function(x){return x*x;}).join(\",\");}\n") ||
        !write_text_file(after_path, "function render(){var state={mode:\"new\",items:[1,2,3,4]};return state.items.map(function(x){return x*x;}).join(\",\");}\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.evidence.generated_score < SD_POLICY_GENERATED_ROUTE_THRESHOLD) {
        fail(ctx, test_name, "minified content should have a strong generated score");
    }
    if (decision.profile != DIFF_PROFILE_TEXT_GENERATED) {
        fail(ctx, test_name, "expected text-generated profile");
    }
    if (before_info.second_order_active || after_info.second_order_active) {
        fail(ctx, test_name, "obvious dense generated text should stop at first-order analysis");
    }
}

static void test_readable_javascript_stays_plain_text(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "readable_javascript_stays_plain_text";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "readable_old.txt") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "readable_new.txt")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "function render() {\n  const items = [1, 2, 3];\n  return items.join(',');\n}\n") ||
        !write_text_file(after_path, "function render() {\n  const items = [1, 2, 3, 4];\n  return items.join(',');\n}\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.evidence.generated_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD) {
        fail(ctx, test_name, "readable JavaScript should not be classified as generated");
    }
    if (decision.profile != DIFF_PROFILE_TEXT_DELTA) {
        fail(ctx, test_name, "readable JavaScript should remain on the text-delta profile");
    }
}

static void test_small_binary_routes_to_binary(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    unsigned char before_bytes[] = {0x00, 0x01, 0x02, 0x03};
    unsigned char after_bytes[] = {0x00, 0x01, 0x09, 0x03};
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "small_binary_routes_to_binary";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "blob_old.bin") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "blob_new.bin")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_binary_file(before_path, before_bytes, sizeof(before_bytes)) ||
        !write_binary_file(after_path, after_bytes, sizeof(after_bytes))) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (before_info.kind != FILE_KIND_BINARY || after_info.kind != FILE_KIND_BINARY) {
        fail(ctx, test_name, "binary files should be detected as binary");
    }
    if (decision.profile != DIFF_PROFILE_BINARY) {
        fail(ctx, test_name, "small binary content should use the binary profile");
    }
    if (before_info.second_order_active || after_info.second_order_active) {
        fail(ctx, test_name, "binary detection must not trigger second-order analysis");
    }
}

static void test_medium_binary_routes_to_binary(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    unsigned char *before_bytes;
    unsigned char *after_bytes;
    size_t size;
    size_t i;
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "medium_binary_routes_to_binary";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "binary_medium_old.bin") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "binary_medium_new.bin")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    size = 8192U;
    before_bytes = calloc(size, 1);
    after_bytes = calloc(size, 1);
    if (before_bytes == NULL || after_bytes == NULL) {
        free(before_bytes);
        free(after_bytes);
        fail(ctx, test_name, "failed to allocate fixture");
        return;
    }

    before_bytes[0] = 0x00;
    after_bytes[0] = 0x00;
    for (i = 1; i < size; i += 16) {
        before_bytes[i] = (unsigned char)(i & 0xff);
        after_bytes[i] = (unsigned char)(i & 0xff);
        before_bytes[i + 1] = 0x10;
        after_bytes[i + 1] = 0x20;
    }

    if (!write_binary_file(before_path, before_bytes, size) ||
        !write_binary_file(after_path, after_bytes, size)) {
        free(before_bytes);
        free(after_bytes);
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    free(before_bytes);
    free(after_bytes);

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.profile != DIFF_PROFILE_BINARY) {
        fail(ctx, test_name, "medium binary data should use the binary profile");
    }
    if (before_info.second_order_active || after_info.second_order_active) {
        fail(ctx, test_name, "binary detection must not trigger second-order analysis");
    }
}

static void test_large_binary_routes_to_binary(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    unsigned char *before_bytes;
    unsigned char *after_bytes;
    size_t size;
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "large_binary_routes_to_binary";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "large_blob_old.bin") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "large_blob_new.bin")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    size = 262144U;
    before_bytes = calloc(size, 1);
    after_bytes = calloc(size, 1);
    if (before_bytes == NULL || after_bytes == NULL) {
        free(before_bytes);
        free(after_bytes);
        fail(ctx, test_name, "failed to allocate fixture");
        return;
    }

    before_bytes[0] = 0x00;
    after_bytes[0] = 0x00;
    before_bytes[size - 1] = 0x11;
    after_bytes[size - 1] = 0x22;

    if (!write_binary_file(before_path, before_bytes, size) ||
        !write_binary_file(after_path, after_bytes, size)) {
        free(before_bytes);
        free(after_bytes);
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    free(before_bytes);
    free(after_bytes);

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (decision.profile != DIFF_PROFILE_BINARY) {
        fail(ctx, test_name, "large binary content should use the binary profile");
    }
    if (before_info.second_order_active || after_info.second_order_active) {
        fail(ctx, test_name, "large binary detection must not trigger second-order analysis");
    }
}

static void test_huge_machine_text_truncates_and_routes_to_histogram(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "huge_machine_text_truncates_and_routes_to_histogram";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "huge_machine_old.txt") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "huge_machine_new.txt")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_generated_lines_file(before_path, "old", 12000) ||
        !write_generated_lines_file(after_path, "new", 12000)) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (!before_info.analysis_truncated || !after_info.analysis_truncated) {
        fail(ctx, test_name, "huge generated text should hit the bounded analysis budget");
    }
    if (before_info.sampled_bytes >= before_info.size_bytes || after_info.sampled_bytes >= after_info.size_bytes) {
        fail(ctx, test_name, "huge generated text should be sampled, not fully scanned");
    }
    if (before_info.sample_segment_count < 2 || after_info.sample_segment_count < 2) {
        fail(ctx, test_name, "huge generated text should use multi-window sampling");
    }
    if (decision.profile != DIFF_PROFILE_TEXT_GENERATED) {
        fail(ctx, test_name, "huge generated text should route to the text-generated profile");
    }
    if (!before_info.second_order_active || !after_info.second_order_active) {
        fail(ctx, test_name, "multi-line generated text should require second-order refinement");
    }
}

static void test_huge_human_text_truncates_and_routes_to_myers(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    File_Info before_info;
    File_Info after_info;
    Route_Decision decision;

    test_name = "huge_human_text_truncates_and_routes_to_myers";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "huge_human_old.txt") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "huge_human_new.txt")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_human_lines_file(before_path, "original", 12000) ||
        !write_human_lines_file(after_path, "revised", 12000)) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    if (!analyze_pair(before_path, after_path, &before_info, &after_info, &decision)) {
        fail(ctx, test_name, "analysis failed");
        return;
    }

    if (!before_info.analysis_truncated || !after_info.analysis_truncated) {
        fail(ctx, test_name, "huge human text should hit the bounded analysis budget");
    }
    if (before_info.sampled_bytes >= before_info.size_bytes || after_info.sampled_bytes >= after_info.size_bytes) {
        fail(ctx, test_name, "huge human text should be sampled, not fully scanned");
    }
    if (before_info.sample_segment_count < 2 || after_info.sample_segment_count < 2) {
        fail(ctx, test_name, "huge human text should use multi-window sampling");
    }
    if (decision.profile != DIFF_PROFILE_TEXT_DELTA) {
        fail(ctx, test_name, "huge human text should remain on the text-delta profile");
    }
    if (!before_info.second_order_active || !after_info.second_order_active) {
        fail(ctx, test_name, "huge human text should still use second-order refinement");
    }
}

static void test_runner_returns_diff_exit_code(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    int status;

    test_name = "runner_returns_diff_exit_code";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "runner_old.c") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "runner_new.c")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "int main(void) { return 0; }\n") ||
        !write_text_file(after_path, "int main(void) { return 1; }\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    status = run_example_diff_quietly(DIFF_PROFILE_TEXT_DELTA, before_path, after_path);
    if (status != 1) {
        fail(ctx, test_name, "plain-text backend should return exit code 1 for differing files");
    }
}

static void test_structured_runner_returns_diff_exit_code(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    int status;

    test_name = "structured_runner_returns_diff_exit_code";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "runner_structured_old.txt") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "runner_structured_new.txt")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_text_file(before_path, "{\n  key: alpha,\n  value: 10\n}\n") ||
        !write_text_file(after_path, "{\n  key: beta,\n  value: 11\n}\n")) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    status = run_example_diff_quietly(DIFF_PROFILE_TEXT_STRUCTURAL, before_path, after_path);
    if (status != 1) {
        fail(ctx, test_name, "structured backend should return exit code 1 for differing files");
    }
}

static void test_binary_runner_returns_diff_exit_code(Test_Context *ctx)
{
    const char *test_name;
    char before_path[640];
    char after_path[640];
    unsigned char before_bytes[] = {0x00, 0x01, 0x02, 0x03};
    unsigned char after_bytes[] = {0x00, 0x01, 0x04, 0x03};
    int status;

    test_name = "binary_runner_returns_diff_exit_code";
    if (!make_path(before_path, sizeof(before_path), ctx->temp_dir, "runner_binary_old.bin") ||
        !make_path(after_path, sizeof(after_path), ctx->temp_dir, "runner_binary_new.bin")) {
        fail(ctx, test_name, "path construction failed");
        return;
    }

    if (!write_binary_file(before_path, before_bytes, sizeof(before_bytes)) ||
        !write_binary_file(after_path, after_bytes, sizeof(after_bytes))) {
        fail(ctx, test_name, "failed to write fixture");
        return;
    }

    status = run_example_diff_quietly(DIFF_PROFILE_BINARY, before_path, after_path);
    if (status != 0 && status != 1) {
        fail(ctx, test_name, "binary backend should return a non-error difference status");
    }
}

int main(void)
{
    Test_Context ctx;

    if (!init_context(&ctx)) {
        return 2;
    }

    test_plain_text_routes_to_myers(&ctx);
    test_generic_brace_structure_routes_to_code_analysis(&ctx);
    test_tabular_structure_routes_to_code_analysis_without_format_knowledge(&ctx);
    test_separator_noise_does_not_route_to_structured(&ctx);
    test_minified_javascript_routes_to_histogram(&ctx);
    test_readable_javascript_stays_plain_text(&ctx);
    test_small_binary_routes_to_binary(&ctx);
    test_medium_binary_routes_to_binary(&ctx);
    test_large_binary_routes_to_binary(&ctx);
    test_huge_machine_text_truncates_and_routes_to_histogram(&ctx);
    test_huge_human_text_truncates_and_routes_to_myers(&ctx);
    test_runner_returns_diff_exit_code(&ctx);
    test_structured_runner_returns_diff_exit_code(&ctx);
    test_binary_runner_returns_diff_exit_code(&ctx);

    if (ctx.failures != 0) {
        fprintf(stderr, "TESTS FAILED: %d\n", ctx.failures);
        return 1;
    }

    fprintf(stderr, "ALL TESTS PASSED\n");
    return 0;
}
