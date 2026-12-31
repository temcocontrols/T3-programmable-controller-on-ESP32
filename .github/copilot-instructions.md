# Copilot instructions

When Lint, Firmware Unit Tests, or Build Firmware fails on a pull request, fix the failure in the source. A review comment is fine. The change that matters is the one that makes the failing check pass.

When a Copilot code review leaves comments on a pull request, fix those comments in the source and push the change to the existing pull request branch. Do not open a new pull request.

Do not make a check pass by deleting it, skipping it, or adding a new cppcheck suppression. Change a workflow only when the workflow itself is wrong.

## Checks

- Lint runs cppcheck. The flags and the directories are in `.github/workflows/lint.yml`.
- Firmware Unit Tests run the LoRa host tests in `test/lora`. This branch has no `Unit_Test` project. On Ubuntu the CI command is `python3 test/lora/run_tests.py --cc gcc`. On Windows it is `python test/lora/run_tests.py --cc gcc`. Both must pass. The gate job is All Tests Passed.
- Build Firmware runs `idf.py build` in the `espressif/idf:v5.5.3` container, after copying `temco_bacnet` and `temco_IO_control` into the ESP-IDF components directory, with submodules checked out. See `.github/workflows/build.yml`.

## Before pushing a fix

Reproduce the failing check where this environment allows it.

Lint:

```bash
cppcheck --enable=warning,style,performance,portability --inconclusive --error-exitcode=1 --quiet --max-configs=1 --suppress=missingIncludeSystem -I main -I temco_bacnet -I temco_IO_control main/ temco_bacnet/ temco_IO_control/
```

Use the full suppression list from `.github/workflows/lint.yml` so a local run matches CI.

Unit tests:

```bash
python3 test/lora/run_tests.py --cc gcc
```

Read the Actions log for a Build Firmware failure. This setup environment does not contain ESP-IDF. Fix the source the log names, and let the existing Build Firmware workflow verify it.
