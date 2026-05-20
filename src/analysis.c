#include "analysis.h"
#include "hash_set.h"
#include "policy_params.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

typedef struct Separator_Stats {
    size_t present_lines;
    size_t count_sum;
    size_t count_sum_sq;
} Separator_Stats;

typedef struct Line_State {
    unsigned long long shape_hash;
    size_t length;
    size_t separator_counts[5];
    unsigned char first_visible;
    unsigned char last_visible;
    bool has_visible_text;
    bool non_empty;
} Line_State;

typedef struct First_Order_State {
    size_t printable_bytes;
    size_t total_line_bytes;
    size_t symbol_count;
    size_t current_line_length;
    size_t actual_line_count;
    size_t actual_total_line_bytes;
    size_t actual_current_line_length;
    size_t segment_sampled_bytes;
    size_t segment_line_count;
    size_t segment_total_line_bytes;
    size_t segment_symbol_count;
    double best_segment_dense_score;
} First_Order_State;

typedef struct Second_Order_State {
    Hash_Set unique_shapes;
    Separator_Stats separator_stats[5];
    size_t sampled_line_count;
    size_t non_empty_line_count;
    size_t unique_shape_count;
    size_t container_line_count;
    size_t boundary_line_count;
    size_t open_curly;
    size_t close_curly;
    size_t open_square;
    size_t close_square;
    size_t open_angle;
    size_t close_angle;
    Line_State line;
} Second_Order_State;

typedef struct Sample_Window {
    size_t offset;
    size_t length;
} Sample_Window;

typedef struct Sampling_Plan {
    Sample_Window windows[8];
    size_t count;
} Sampling_Plan;

typedef enum Consume_Result {
    CONSUME_RESULT_OK,
    CONSUME_RESULT_STOP,
    CONSUME_RESULT_BINARY
} Consume_Result;

static const unsigned long long DJB2_OFFSET_BASIS = 5381ULL;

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

static void line_state_reset(Line_State *line)
{
    memset(line, 0, sizeof(*line));
    line->shape_hash = DJB2_OFFSET_BASIS;
}

static unsigned long long hash_byte(unsigned long long hash, unsigned char ch)
{
    return ((hash << 5) + hash) + ch;
}

static unsigned char normalize_shape_byte(unsigned char ch)
{
    if (isdigit(ch)) {
        return '0';
    }
    if (isalpha(ch)) {
        return 'a';
    }
    if (isspace(ch)) {
        return ' ';
    }
    return ch;
}

static int separator_index(unsigned char ch)
{
    switch (ch) {
    case ',':
        return 0;
    case ':':
        return 1;
    case '=':
        return 2;
    case '|':
        return 3;
    case '\t':
        return 4;
    default:
        return -1;
    }
}

static bool is_shape_symbol(unsigned char ch)
{
    switch (ch) {
    case '{':
    case '}':
    case '[':
    case ']':
    case '<':
    case '>':
    case ',':
    case ':':
    case '=':
    case '|':
        return true;
    default:
        return false;
    }
}

static double separator_consistency_score(const Separator_Stats *stats, size_t non_empty_line_count)
{
    double best;
    size_t i;

    best = 0.0;
    for (i = 0; i < 5; ++i) {
        double presence_ratio;
        double mean;
        double variance;
        double normalized_variance;
        double consistency;
        double score;

        if (stats[i].present_lines == 0 || non_empty_line_count == 0) {
            continue;
        }

        presence_ratio = (double)stats[i].present_lines / (double)non_empty_line_count;
        mean = (double)stats[i].count_sum / (double)stats[i].present_lines;
        variance = (double)stats[i].count_sum_sq / (double)stats[i].present_lines - mean * mean;
        if (variance < 0.0) {
            variance = 0.0;
        }

        normalized_variance = mean <= 0.0 ? 1.0 : variance / (mean * mean + 1.0);
        consistency = clamp01(1.0 - normalized_variance);
        score = presence_ratio * consistency;
        if (score > best) {
            best = score;
        }
    }

    return best;
}

static void try_populate_file_size(const char *path, File_Info *out_info)
{
    struct stat st;

    if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0) {
        out_info->size_bytes = (size_t)st.st_size;
    }
}

static size_t policy_window_count(void)
{
    size_t count;

    count = SD_POLICY_ANALYSIS_WINDOW_COUNT;
    if (count == 0) {
        count = 1;
    }
    if (count > 8) {
        count = 8;
    }
    return count;
}

static size_t sample_capacity_bytes(void)
{
    size_t capacity;

    capacity = SD_POLICY_ANALYSIS_MAX_BYTES;
    if (capacity == 0) {
        capacity = 1;
    }
    capacity += policy_window_count();
    return capacity;
}

static size_t compute_regular_sample_target(size_t size_bytes)
{
    size_t target;

    if (size_bytes == 0) {
        return 0;
    }

    target = (size_t)((double)size_bytes * SD_POLICY_ANALYSIS_SAMPLE_FRACTION);
    if (target == 0) {
        target = 1;
    }
    if (target > SD_POLICY_ANALYSIS_MAX_BYTES) {
        target = SD_POLICY_ANALYSIS_MAX_BYTES;
    }
    if (target > size_bytes) {
        target = size_bytes;
    }
    if (size_bytes > 1 && target >= size_bytes) {
        target = size_bytes - 1;
    }
    return target;
}

static void build_sampling_plan(size_t size_bytes, Sampling_Plan *plan)
{
    size_t target;
    size_t count;
    size_t base_length;
    size_t extra;
    size_t total_gap;
    size_t prefix_length;
    size_t i;

    memset(plan, 0, sizeof(*plan));
    target = compute_regular_sample_target(size_bytes);
    if (target == 0) {
        return;
    }

    count = policy_window_count();
    if (count > target) {
        count = target;
    }
    if (count == 0) {
        count = 1;
    }

    base_length = target / count;
    extra = target % count;
    total_gap = size_bytes - target;
    prefix_length = 0;
    plan->count = count;

    for (i = 0; i < count; ++i) {
        size_t length;
        size_t gap_before;

        length = base_length + (i < extra ? 1 : 0);
        if (count == 1) {
            gap_before = 0;
        } else {
            gap_before = (total_gap * i) / (count - 1);
        }
        plan->windows[i].offset = prefix_length + gap_before;
        plan->windows[i].length = length;
        prefix_length += length;
    }
}

static double compute_dense_score(size_t sampled_bytes,
                                  size_t total_line_bytes,
                                  size_t line_count,
                                  size_t current_line_length,
                                  size_t symbol_count)
{
    size_t logical_lines;
    double average_line_length;
    double symbol_density;

    logical_lines = line_count;
    if (current_line_length > 0) {
        logical_lines += 1;
    }

    if (logical_lines == 0 || logical_lines > 2 || sampled_bytes == 0) {
        return 0.0;
    }

    average_line_length = (double)(total_line_bytes + current_line_length) / (double)logical_lines;
    symbol_density = (double)symbol_count / (double)sampled_bytes;
    return clamp01((average_line_length * symbol_density) /
                   SD_POLICY_GENERATED_DENSE_PRODUCT_SCALE);
}

static double current_sample_dense_score(const First_Order_State *state, const File_Info *out_info)
{
    return compute_dense_score(out_info->sampled_bytes,
                               state->actual_total_line_bytes,
                               state->actual_line_count,
                               state->actual_current_line_length,
                               state->symbol_count);
}

static void reset_segment_state(First_Order_State *state)
{
    state->segment_sampled_bytes = 0;
    state->segment_line_count = 0;
    state->segment_total_line_bytes = 0;
    state->segment_symbol_count = 0;
}

static void commit_segment_score(First_Order_State *state)
{
    double dense_score;

    dense_score = compute_dense_score(state->segment_sampled_bytes,
                                      state->segment_total_line_bytes,
                                      state->segment_line_count,
                                      state->current_line_length,
                                      state->segment_symbol_count);
    if (dense_score > state->best_segment_dense_score) {
        state->best_segment_dense_score = dense_score;
    }
}

static bool first_order_generated_decisive(const First_Order_State *state)
{
    if (state->actual_line_count + (state->actual_current_line_length > 0 ? 1 : 0) > 2) {
        return false;
    }

    if (state->segment_sampled_bytes < SD_POLICY_ANALYSIS_SINGLE_LINE_PROBE_BYTES &&
        state->best_segment_dense_score < SD_POLICY_GENERATED_ROUTE_THRESHOLD) {
        return false;
    }

    return state->best_segment_dense_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD;
}

static bool should_stop_first_order(const First_Order_State *state, const File_Info *out_info)
{
    if (out_info->sampled_bytes >= SD_POLICY_ANALYSIS_MAX_BYTES) {
        return true;
    }

    if (out_info->line_count >= SD_POLICY_ANALYSIS_MAX_LINES) {
        return true;
    }

    return first_order_generated_decisive(state);
}

static bool append_sample_byte(unsigned char *sample,
                               size_t *sample_size,
                               size_t sample_capacity,
                               unsigned char ch)
{
    if (*sample_size >= sample_capacity) {
        return false;
    }
    sample[*sample_size] = ch;
    *sample_size += 1;
    return true;
}

static bool append_segment_break(unsigned char *sample,
                                 size_t *sample_size,
                                 size_t sample_capacity,
                                 First_Order_State *state,
                                 File_Info *out_info)
{
    if (state->segment_sampled_bytes == 0) {
        return true;
    }

    if (state->current_line_length > 0) {
        out_info->line_count += 1;
        state->total_line_bytes += state->current_line_length;
        state->segment_line_count += 1;
        state->segment_total_line_bytes += state->current_line_length;
        state->current_line_length = 0;
    }

    commit_segment_score(state);
    reset_segment_state(state);

    if (*sample_size == 0 || sample[*sample_size - 1] == '\n') {
        return true;
    }

    return append_sample_byte(sample, sample_size, sample_capacity, '\n');
}

static Consume_Result consume_byte(unsigned char ch,
                                   unsigned char *sample,
                                   size_t *sample_size,
                                   size_t sample_capacity,
                                   First_Order_State *state,
                                   File_Info *out_info)
{
    out_info->sampled_bytes += 1;
    if (!append_sample_byte(sample, sample_size, sample_capacity, ch)) {
        return CONSUME_RESULT_STOP;
    }

    if (ch == '\0') {
        out_info->nul_bytes += 1;
        out_info->kind = FILE_KIND_BINARY;
        out_info->printable_ratio = 0.0;
        return CONSUME_RESULT_BINARY;
    }

    state->segment_sampled_bytes += 1;

    if (isprint(ch) || isspace(ch)) {
        state->printable_bytes += 1;
    }

    if (is_shape_symbol(ch)) {
        state->symbol_count += 1;
        state->segment_symbol_count += 1;
    }

    if (ch == '\n') {
        out_info->line_count += 1;
        state->total_line_bytes += state->current_line_length;
        state->segment_line_count += 1;
        state->segment_total_line_bytes += state->current_line_length;
        state->actual_line_count += 1;
        state->actual_total_line_bytes += state->actual_current_line_length;
        state->current_line_length = 0;
        state->actual_current_line_length = 0;
    } else {
        state->current_line_length += 1;
        state->actual_current_line_length += 1;
    }

    if (should_stop_first_order(state, out_info)) {
        return CONSUME_RESULT_STOP;
    }

    return CONSUME_RESULT_OK;
}

static void finalize_first_order(const First_Order_State *state, File_Info *out_info)
{
    size_t final_line_count;
    size_t total_line_bytes;
    double dense_score;

    final_line_count = out_info->line_count;
    total_line_bytes = state->total_line_bytes;

    if (state->current_line_length > 0) {
        final_line_count += 1;
        total_line_bytes += state->current_line_length;
    }

    out_info->line_count = final_line_count;
    out_info->printable_ratio =
        out_info->sampled_bytes == 0 ? 1.0 : (double)state->printable_bytes / (double)out_info->sampled_bytes;
    out_info->average_line_length =
        final_line_count == 0 ? 0.0 : (double)total_line_bytes / (double)final_line_count;
    out_info->symbol_density =
        out_info->sampled_bytes == 0 ? 0.0 : (double)state->symbol_count / (double)out_info->sampled_bytes;
    dense_score = current_sample_dense_score(state, out_info);
    out_info->dense_score = dense_score;
    out_info->first_order_generated_score = dense_score;
    out_info->generated_score = dense_score;

    if (out_info->nul_bytes > 0 || out_info->printable_ratio < SD_POLICY_BINARY_PRINTABLE_THRESHOLD) {
        out_info->kind = FILE_KIND_BINARY;
    } else {
        out_info->kind = FILE_KIND_TEXT;
    }
}

static bool second_order_finalize_line(Second_Order_State *state)
{
    bool shape_inserted;
    size_t i;

    if (!hash_set_insert(&state->unique_shapes, state->line.shape_hash, &shape_inserted)) {
        return false;
    }

    if (shape_inserted) {
        state->unique_shape_count += 1;
    }

    state->sampled_line_count += 1;

    if (state->line.non_empty) {
        state->non_empty_line_count += 1;

        if ((state->line.first_visible == '{' && state->line.last_visible == '}') ||
            (state->line.first_visible == '[' && state->line.last_visible == ']') ||
            (state->line.first_visible == '<' && state->line.last_visible == '>')) {
            state->container_line_count += 1;
        }

        if (state->line.has_visible_text &&
            state->line.first_visible == state->line.last_visible &&
            (state->line.first_visible == '{' || state->line.first_visible == '}' ||
             state->line.first_visible == '[' || state->line.first_visible == ']')) {
            state->boundary_line_count += 1;
        }
    }

    for (i = 0; i < 5; ++i) {
        if (state->line.separator_counts[i] > 0) {
            state->separator_stats[i].present_lines += 1;
            state->separator_stats[i].count_sum += state->line.separator_counts[i];
            state->separator_stats[i].count_sum_sq +=
                state->line.separator_counts[i] * state->line.separator_counts[i];
        }
    }

    line_state_reset(&state->line);
    return true;
}

static void finalize_second_order(Second_Order_State *state, File_Info *out_info)
{
    size_t best_present_lines;
    size_t total_brackets;
    size_t total_imbalance;

    out_info->shape_unique_ratio =
        state->sampled_line_count == 0 ? 1.0 : (double)state->unique_shape_count / (double)state->sampled_line_count;

    best_present_lines = 0;
    if (state->non_empty_line_count > 0) {
        size_t i;
        for (i = 0; i < 5; ++i) {
            if (state->separator_stats[i].present_lines > best_present_lines) {
                best_present_lines = state->separator_stats[i].present_lines;
            }
        }
        out_info->separator_line_ratio =
            (double)best_present_lines / (double)state->non_empty_line_count;
        out_info->separator_consistency =
            separator_consistency_score(state->separator_stats, state->non_empty_line_count);
        out_info->container_line_ratio =
            (double)state->container_line_count / (double)state->non_empty_line_count;
        out_info->boundary_line_ratio =
            (double)state->boundary_line_count / (double)state->non_empty_line_count;
    } else {
        out_info->separator_line_ratio = 0.0;
        out_info->separator_consistency = 0.0;
        out_info->container_line_ratio = 0.0;
        out_info->boundary_line_ratio = 0.0;
    }

    total_brackets = state->open_curly + state->close_curly +
                     state->open_square + state->close_square +
                     state->open_angle + state->close_angle;
    total_imbalance =
        (state->open_curly > state->close_curly ? state->open_curly - state->close_curly : state->close_curly - state->open_curly) +
        (state->open_square > state->close_square ? state->open_square - state->close_square : state->close_square - state->open_square) +
        (state->open_angle > state->close_angle ? state->open_angle - state->close_angle : state->close_angle - state->open_angle);

    out_info->bracket_balance =
        total_brackets == 0 ? 0.0 : clamp01(1.0 - (double)total_imbalance / (double)total_brackets);
    out_info->separator_pattern_score =
        best_present_lines < 2 ? 0.0 :
            clamp01(out_info->separator_consistency * out_info->separator_line_ratio);
    out_info->container_score =
        clamp01(max_double(out_info->container_line_ratio, out_info->boundary_line_ratio) *
                out_info->bracket_balance);
    out_info->structural_score =
        clamp01(1.0 - (1.0 - out_info->separator_pattern_score) *
                      (1.0 - out_info->container_score));
    out_info->repetitive_score =
        clamp01((1.0 - out_info->shape_unique_ratio) *
                max_double(out_info->separator_line_ratio, out_info->symbol_density));
    out_info->generated_score =
        max_double(out_info->first_order_generated_score, out_info->repetitive_score);
}

static bool run_second_order(const unsigned char *sample, size_t sample_size, File_Info *out_info)
{
    Second_Order_State state;
    size_t i;

    memset(&state, 0, sizeof(state));
    line_state_reset(&state.line);

    if (!hash_set_reserve(&state.unique_shapes, 128U)) {
        return false;
    }

    for (i = 0; i < sample_size; ++i) {
        unsigned char ch;
        int idx;

        ch = sample[i];
        switch (ch) {
        case '{':
            state.open_curly += 1;
            break;
        case '}':
            state.close_curly += 1;
            break;
        case '[':
            state.open_square += 1;
            break;
        case ']':
            state.close_square += 1;
            break;
        case '<':
            state.open_angle += 1;
            break;
        case '>':
            state.close_angle += 1;
            break;
        default:
            break;
        }

        if (ch == '\n') {
            if (!second_order_finalize_line(&state)) {
                hash_set_free(&state.unique_shapes);
                return false;
            }
            continue;
        }

        state.line.length += 1;
        state.line.shape_hash = hash_byte(state.line.shape_hash, normalize_shape_byte(ch));

        if (!isspace(ch)) {
            state.line.non_empty = true;
            if (!state.line.has_visible_text) {
                state.line.first_visible = ch;
                state.line.has_visible_text = true;
            }
            state.line.last_visible = ch;
        }

        idx = separator_index(ch);
        if (idx >= 0) {
            state.line.separator_counts[(size_t)idx] += 1;
        }
    }

    if (state.line.length > 0 || state.line.non_empty) {
        if (!second_order_finalize_line(&state)) {
            hash_set_free(&state.unique_shapes);
            return false;
        }
    }

    finalize_second_order(&state, out_info);
    hash_set_free(&state.unique_shapes);
    return true;
}

static Consume_Result consume_bytes(FILE *file,
                                    size_t limit_bytes,
                                    unsigned char *sample,
                                    size_t *sample_size,
                                    size_t sample_capacity,
                                    First_Order_State *state,
                                    File_Info *out_info)
{
    unsigned char buffer[65536];
    size_t remaining;

    remaining = limit_bytes;
    while (remaining > 0) {
        size_t chunk_size;
        size_t bytes_read;
        size_t i;

        chunk_size = sizeof(buffer);
        if (chunk_size > remaining) {
            chunk_size = remaining;
        }

        bytes_read = fread(buffer, 1, chunk_size, file);
        if (bytes_read == 0) {
            if (ferror(file)) {
                perror(out_info->path);
            }
            return CONSUME_RESULT_STOP;
        }

        remaining -= bytes_read;
        for (i = 0; i < bytes_read; ++i) {
            Consume_Result result;

            result = consume_byte(buffer[i], sample, sample_size, sample_capacity, state, out_info);
            if (result != CONSUME_RESULT_OK) {
                return result;
            }
        }
    }

    return CONSUME_RESULT_OK;
}

static bool sample_regular_file(FILE *file,
                                unsigned char *sample,
                                size_t *sample_size,
                                size_t sample_capacity,
                                First_Order_State *state,
                                File_Info *out_info)
{
    Sampling_Plan plan;
    size_t i;

    build_sampling_plan(out_info->size_bytes, &plan);
    out_info->sample_segment_count = 0;

    for (i = 0; i < plan.count; ++i) {
        Consume_Result result;

        if (fseek(file, (long)plan.windows[i].offset, SEEK_SET) != 0) {
            return false;
        }

        out_info->sample_segment_count += 1;
        result = consume_bytes(file,
                               plan.windows[i].length,
                               sample,
                               sample_size,
                               sample_capacity,
                               state,
                               out_info);
        if (result == CONSUME_RESULT_BINARY) {
            if (out_info->sampled_bytes < out_info->size_bytes) {
                out_info->analysis_truncated = true;
            }
            return true;
        }
        if (result == CONSUME_RESULT_STOP) {
            out_info->analysis_truncated = true;
            return !ferror(file);
        }

        if (i + 1 < plan.count &&
            !append_segment_break(sample, sample_size, sample_capacity, state, out_info)) {
            out_info->analysis_truncated = true;
            return true;
        }
        if (first_order_generated_decisive(state)) {
            out_info->analysis_truncated = true;
            return true;
        }
    }

    if (out_info->sampled_bytes < out_info->size_bytes) {
        out_info->analysis_truncated = true;
    }
    return true;
}

static bool sample_stream_prefix(FILE *file,
                                 unsigned char *sample,
                                 size_t *sample_size,
                                 size_t sample_capacity,
                                 First_Order_State *state,
                                 File_Info *out_info)
{
    unsigned char buffer[65536];
    bool has_bytes;

    has_bytes = false;
    out_info->sample_segment_count = 0;

    while (out_info->sampled_bytes < SD_POLICY_ANALYSIS_MAX_BYTES) {
        size_t remaining;
        size_t chunk_size;
        size_t bytes_read;
        size_t i;

        remaining = SD_POLICY_ANALYSIS_MAX_BYTES - out_info->sampled_bytes;
        chunk_size = sizeof(buffer);
        if (chunk_size > remaining) {
            chunk_size = remaining;
        }

        bytes_read = fread(buffer, 1, chunk_size, file);
        if (bytes_read == 0) {
            if (ferror(file)) {
                perror(out_info->path);
                return false;
            }
            break;
        }

        has_bytes = true;
        out_info->sample_segment_count = 1;
        for (i = 0; i < bytes_read; ++i) {
            Consume_Result result;

            result = consume_byte(buffer[i], sample, sample_size, sample_capacity, state, out_info);
            if (result == CONSUME_RESULT_BINARY) {
                return true;
            }
            if (result == CONSUME_RESULT_STOP) {
                out_info->analysis_truncated = true;
                return true;
            }
        }
    }

    if (has_bytes &&
        (out_info->sampled_bytes >= SD_POLICY_ANALYSIS_MAX_BYTES ||
         out_info->line_count >= SD_POLICY_ANALYSIS_MAX_LINES)) {
        out_info->analysis_truncated = true;
    }

    return true;
}

bool analyze_file(const char *path, File_Info *out_info)
{
    FILE *file;
    First_Order_State first_order;
    unsigned char *sample;
    size_t sample_capacity;
    size_t sample_size;

    memset(out_info, 0, sizeof(*out_info));
    memset(&first_order, 0, sizeof(first_order));
    out_info->path = path;

    file = fopen(path, "rb");
    if (file == NULL) {
        perror(path);
        return false;
    }

    try_populate_file_size(path, out_info);
    sample_capacity = sample_capacity_bytes();
    sample = (unsigned char *)malloc(sample_capacity);
    if (sample == NULL) {
        fclose(file);
        fprintf(stderr, "error: out of memory while analysing %s\n", path);
        return false;
    }

    sample_size = 0;
    if (out_info->size_bytes > 0) {
        if (!sample_regular_file(file,
                                 sample,
                                 &sample_size,
                                 sample_capacity,
                                 &first_order,
                                 out_info)) {
            free(sample);
            fclose(file);
            fprintf(stderr, "error: failed to sample %s\n", path);
            return false;
        }
    } else {
        if (!sample_stream_prefix(file,
                                  sample,
                                  &sample_size,
                                  sample_capacity,
                                  &first_order,
                                  out_info)) {
            free(sample);
            fclose(file);
            return false;
        }
    }

    finalize_first_order(&first_order, out_info);
    if (out_info->size_bytes == 0) {
        out_info->size_bytes = out_info->sampled_bytes;
    }

    if (out_info->kind == FILE_KIND_BINARY) {
        free(sample);
        fclose(file);
        return true;
    }

    if (out_info->first_order_generated_score >= SD_POLICY_GENERATED_ROUTE_THRESHOLD) {
        free(sample);
        fclose(file);
        return true;
    }

    out_info->second_order_active = true;
    if (!run_second_order(sample, sample_size, out_info)) {
        free(sample);
        fclose(file);
        fprintf(stderr, "error: out of memory while analysing %s\n", path);
        return false;
    }

    free(sample);
    fclose(file);
    return true;
}

const char *file_kind_name(File_Kind kind)
{
    switch (kind) {
    case FILE_KIND_TEXT:
        return "text";
    case FILE_KIND_BINARY:
        return "binary";
    }

    return "unknown";
}
