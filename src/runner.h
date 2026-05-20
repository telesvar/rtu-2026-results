#ifndef RUNNER_H
#define RUNNER_H

#include "router.h"

int run_example_diff_for_profile(Diff_Profile profile, const char *before_path, const char *after_path);
const char *example_backend_name(Diff_Profile profile);

#endif
