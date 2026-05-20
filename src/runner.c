#include "runner.h"

#include <errno.h>
#include <stdbool.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static int run_process(const char *const argv[])
{
    pid_t pid;
    int spawn_status;
    int wait_status;

    spawn_status = posix_spawnp(&pid, argv[0], NULL, NULL, (char *const *)argv, environ);
    if (spawn_status != 0) {
        fprintf(stderr, "error: failed to run %s: %s\n", argv[0], strerror(spawn_status));
        return 2;
    }

    if (waitpid(pid, &wait_status, 0) < 0) {
        fprintf(stderr, "error: waitpid failed: %s\n", strerror(errno));
        return 2;
    }

    if (WIFEXITED(wait_status)) {
        return WEXITSTATUS(wait_status);
    }

    if (WIFSIGNALED(wait_status)) {
        return 128 + WTERMSIG(wait_status);
    }

    return 2;
}

static bool command_exists(const char *name)
{
    size_t name_len;
    const char *path_env;
    const char *cursor;
    const char *next;

    name_len = strlen(name);
    path_env = getenv("PATH");
    if (path_env == NULL || *path_env == '\0') {
        return false;
    }

    cursor = path_env;
    while (*cursor != '\0') {
        char candidate[4096];
        size_t dir_len;

        next = strchr(cursor, ':');
        dir_len = next == NULL ? strlen(cursor) : (size_t)(next - cursor);
        if (dir_len == 0) {
            dir_len = 1;
            candidate[0] = '.';
        } else if (dir_len >= sizeof(candidate)) {
            goto next_path;
        } else {
            memcpy(candidate, cursor, dir_len);
        }

        if (dir_len + 1 + name_len + 1 < sizeof(candidate)) {
            candidate[dir_len] = '/';
            strcpy(candidate + dir_len + 1, name);
            if (access(candidate, X_OK) == 0) {
                return true;
            }
        }

next_path:
        if (next == NULL) {
            break;
        }
        cursor = next + 1;
    }

    return false;
}

static int run_unified_diff(const char *before_path, const char *after_path)
{
    const char *argv[] = {"diff", "-u", "--", before_path, after_path, NULL};
    return run_process(argv);
}

static int run_histogram_diff(const char *before_path, const char *after_path)
{
    const char *argv[] = {
        "git", "diff", "--no-index", "--diff-algorithm=histogram", "--", before_path, after_path, NULL
    };
    return run_process(argv);
}

static int run_structured_diff(const char *before_path, const char *after_path)
{
    const char *argv[] = {
        "difft",
        "--exit-code",
        "--display=inline",
        before_path,
        after_path,
        NULL
    };
    return run_process(argv);
}

static int run_binary_diff(const char *before_path, const char *after_path)
{
    const char *argv[] = {"cmp", "-l", before_path, after_path, NULL};
    return run_process(argv);
}

static int run_binary_data_diff(const char *before_path, const char *after_path)
{
    const char *argv[] = {"radiff2", "-x", before_path, after_path, NULL};
    return run_process(argv);
}

static int run_binary_delta_diff(const char *before_path, const char *after_path)
{
    const char *argv[] = {
        "git", "diff", "--no-index", "--binary", "--", before_path, after_path, NULL
    };
    return run_process(argv);
}

static int run_plain_backend(const char *before_path, const char *after_path)
{
    if (command_exists("git")) {
        const char *argv[] = {
            "git", "diff", "--no-index", "--diff-algorithm=myers", "--", before_path, after_path, NULL
        };
        return run_process(argv);
    }

    if (command_exists("diff")) {
        return run_unified_diff(before_path, after_path);
    }

    fprintf(stderr, "error: no plain-text diff backend available\n");
    return 2;
}

static int run_generated_backend(const char *before_path, const char *after_path)
{
    if (command_exists("git")) {
        return run_histogram_diff(before_path, after_path);
    }

    if (command_exists("diff")) {
        return run_unified_diff(before_path, after_path);
    }

    fprintf(stderr, "error: no generated-text diff backend available\n");
    return 2;
}

static int run_structural_backend(const char *before_path, const char *after_path)
{
    if (command_exists("difft")) {
        return run_structured_diff(before_path, after_path);
    }

    if (command_exists("diff")) {
        return run_unified_diff(before_path, after_path);
    }

    if (command_exists("git")) {
        const char *argv[] = {
            "git", "diff", "--no-index", "--word-diff=plain", "--", before_path, after_path, NULL
        };
        return run_process(argv);
    }

    fprintf(stderr, "error: no structural-text example backend available\n");
    return 2;
}

static int run_binary_backend(const char *before_path, const char *after_path)
{
    if (command_exists("git")) {
        return run_binary_delta_diff(before_path, after_path);
    }

    if (command_exists("radiff2")) {
        return run_binary_data_diff(before_path, after_path);
    }

    if (command_exists("cmp")) {
        return run_binary_diff(before_path, after_path);
    }

    fprintf(stderr, "error: no binary example backend available\n");
    return 2;
}

const char *example_backend_name(Diff_Profile profile)
{
    switch (profile) {
    case DIFF_PROFILE_TEXT_DELTA:
        if (command_exists("git")) {
            return "git diff --diff-algorithm=myers";
        }
        if (command_exists("diff")) {
            return "diff -u";
        }
        break;
    case DIFF_PROFILE_TEXT_GENERATED:
        if (command_exists("git")) {
            return "git diff --diff-algorithm=histogram";
        }
        if (command_exists("diff")) {
            return "diff -u";
        }
        break;
    case DIFF_PROFILE_TEXT_STRUCTURAL:
        if (command_exists("difft")) {
            return "difft";
        }
        if (command_exists("diff")) {
            return "diff -u";
        }
        if (command_exists("git")) {
            return "git diff --word-diff=plain";
        }
        break;
    case DIFF_PROFILE_BINARY:
        if (command_exists("git")) {
            return "git diff --binary";
        }
        if (command_exists("radiff2")) {
            return "radiff2 -x";
        }
        if (command_exists("cmp")) {
            return "cmp -l";
        }
        break;
    }

    return "unavailable";
}

int run_example_diff_for_profile(Diff_Profile profile, const char *before_path, const char *after_path)
{
    switch (profile) {
    case DIFF_PROFILE_TEXT_DELTA:
        return run_plain_backend(before_path, after_path);
    case DIFF_PROFILE_TEXT_GENERATED:
        return run_generated_backend(before_path, after_path);
    case DIFF_PROFILE_TEXT_STRUCTURAL:
        return run_structural_backend(before_path, after_path);
    case DIFF_PROFILE_BINARY:
        return run_binary_backend(before_path, after_path);
    }

    return 2;
}
