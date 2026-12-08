# Copilot instructions

When Lint, Firmware Unit Tests, or Build Firmware fails on a pull request, fix the failure in the source. A review comment is fine. The change that matters is the one that makes the failing check pass.

When a Copilot code review leaves comments on a pull request, fix those comments in the source and push the change to the existing pull request branch. Do not open a new pull request.

Do not make a check pass by deleting it, skipping it, or adding a new cppcheck suppression. Change a workflow only when the workflow itself is wrong.

## Checks

- Lint runs cppcheck. The flags and the directories are in `.github/workflows/lint.yml`.
- Firmware Unit Tests build and run `Unit_Test`. On Ubuntu the CI command is `make run_tests` with AddressSanitizer and UBSan. On Windows it is `mingw32-make run_tests.exe`. Both must pass. The gate job is All Tests Passed.
- Build Firmware runs `idf.py build` in the `espressif/idf:v5.5.3` container, after copying `temco_bacnet` and `temco_IO_control` into the ESP-IDF components directory, with submodules checked out. See `.github/workflows/build.yml`.

## Before pushing a fix

Reproduce the failing check where this environment allows it.

Lint:

```bash
cppcheck --enable=warning,style,performance,portability --inconclusive --error-exitcode=1 --quiet --max-configs=1 --suppress=missingIncludeSystem -I main -I temco_bacnet -I temco_IO_control -I Unit_Test/mocks -I Unit_Test/mocks/freertos main/ temco_bacnet/ temco_IO_control/
```

Use the full suppression list from `.github/workflows/lint.yml` so a local run matches CI.

Unit tests:

```bash
cd Unit_Test
make run_tests -j$(nproc) EXTRA_CFLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g -O1" EXTRA_LDFLAGS="-fsanitize=address,undefined"
ASAN_OPTIONS="halt_on_error=1:print_stats=1:detect_stack_use_after_return=1:detect_odr_violation=0" \
UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" ./run_tests
```

Read the Actions log for a Build Firmware failure. This setup environment does not contain ESP-IDF. Fix the source the log names, and let the existing Build Firmware workflow verify it.
