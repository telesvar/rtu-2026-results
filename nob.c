#define NOB_IMPLEMENTATION
#include "third_party/nob.h"

static bool build_smart_diff(void)
{
    Nob_Cmd cmd = {0};

    if (!nob_mkdir_if_not_exists("build")) {
        return false;
    }

    nob_cc(&cmd);
    nob_cc_flags(&cmd);
    nob_cmd_append(&cmd,
                   "-std=c11",
                   "-pedantic",
                   "-I.",
                   "-Isrc");
    nob_cc_output(&cmd, "build/smart-diff");
    nob_cc_inputs(&cmd,
                  "src/main.c",
                  "src/analysis.c",
                  "src/router.c",
                  "src/runner.c");
    nob_cmd_append(&cmd, "-lm");

    return nob_cmd_run(&cmd);
}

static bool build_smart_diff_tests(void)
{
    Nob_Cmd cmd = {0};

    if (!nob_mkdir_if_not_exists("build")) {
        return false;
    }

    nob_cc(&cmd);
    nob_cc_flags(&cmd);
    nob_cmd_append(&cmd,
                   "-std=c11",
                   "-pedantic",
                   "-I.",
                   "-Isrc");
    nob_cc_output(&cmd, "build/smart-diff-test");
    nob_cc_inputs(&cmd,
                  "tests/test_smart_diff.c",
                  "src/analysis.c",
                  "src/router.c",
                  "src/runner.c");
    nob_cmd_append(&cmd, "-lm");

    return nob_cmd_run(&cmd);
}

int main(int argc, char **argv)
{
    NOB_GO_REBUILD_URSELF(argc, argv);

    if (!build_smart_diff()) {
        return 1;
    }

    if (argc > 1 && strcmp(argv[1], "test") == 0) {
        Nob_Cmd cmd = {0};

        if (!build_smart_diff_tests()) {
            return 1;
        }

        nob_cmd_append(&cmd, "./build/smart-diff-test");
        return nob_cmd_run(&cmd) ? 0 : 1;
    }

    if (argc > 1 && strcmp(argv[1], "eval") == 0) {
        Nob_Cmd generate_cmd = {0};
        Nob_Cmd tune_cmd = {0};
        Nob_Cmd rebuild_cmd = {0};
        Nob_Cmd eval_cmd = {0};

        nob_cmd_append(&generate_cmd, "python3", "scripts/generate_corpus.py");
        if (!nob_cmd_run(&generate_cmd)) {
            return 1;
        }

        nob_cmd_append(&tune_cmd, "python3", "scripts/tune_policy.py");
        if (!nob_cmd_run(&tune_cmd)) {
            return 1;
        }

        nob_cmd_append(&rebuild_cmd,
                       "cc", "-Wall", "-Wextra", "-std=c11", "-pedantic", "-I.", "-Isrc",
                       "-o", "build/smart-diff",
                       "src/main.c", "src/analysis.c", "src/router.c", "src/runner.c", "-lm");
        if (!nob_cmd_run(&rebuild_cmd)) {
            return 1;
        }

        nob_cmd_append(&eval_cmd, "python3", "scripts/eval_corpus.py");
        return nob_cmd_run(&eval_cmd) ? 0 : 1;
    }

    if (argc > 1 && strcmp(argv[1], "tune") == 0) {
        Nob_Cmd generate_cmd = {0};
        Nob_Cmd tune_cmd = {0};

        nob_cmd_append(&generate_cmd, "python3", "scripts/generate_corpus.py");
        if (!nob_cmd_run(&generate_cmd)) {
            return 1;
        }

        nob_cmd_append(&tune_cmd, "python3", "scripts/tune_policy.py");
        if (!nob_cmd_run(&tune_cmd)) {
            return 1;
        }

        return build_smart_diff() ? 0 : 1;
    }

    if (argc > 1 && strcmp(argv[1], "real-eval") == 0) {
        Nob_Cmd generate_cmd = {0};
        Nob_Cmd eval_cmd = {0};

        nob_cmd_append(&generate_cmd, "python3", "scripts/generate_real_world_corpus.py");
        if (!nob_cmd_run(&generate_cmd)) {
            return 1;
        }

        if (!build_smart_diff()) {
            return 1;
        }

        nob_cmd_append(&eval_cmd, "python3", "scripts/eval_real_world_corpus.py");
        return nob_cmd_run(&eval_cmd) ? 0 : 1;
    }

    return 0;
}
