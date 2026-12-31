# Copilot token

This is a short operations note for people who maintain the GitHub secret. It is not a firmware design document and not a Copilot coding-instructions file. Do not put a token value in this file.

## Where the secret is stored

The GitHub fine-grained personal access token is stored as the Actions repository secret `COPILOT_TOKEN`.

Location: repository **Settings → Secrets and variables → Actions**.

Main ESP32 repo: `temcocontrols/T3-programmable-controller-on-ESP32`.

The same secret was also updated on:

- `temcocontrols/T3000_Building_Automation_System`
- `temcocontrols/T3_Bootloader`

## Token requirements

`COPILOT_TOKEN` must be a fine-grained personal access token for a user with Copilot Business or Copilot Enterprise.

Repository permissions:

- **Agent tasks**: read and write
- **Pull requests**: read and write

The organization must allow Copilot code review and the Copilot cloud agent. Usage is billed to that user. The default Actions `GITHUB_TOKEN` cannot start Copilot review or the cloud agent.

## This branch

This branch has `.github/workflows/copilot-fix-ci.yml`, which reads `secrets.COPILOT_TOKEN`.

The Copilot review job and the Dispatch Copilot fixes job use that secret. Copilot review asks Copilot to review the pull request. Dispatch Copilot fixes starts the Copilot cloud agent.

`.github/copilot-instructions.md` exists on this branch for Copilot coding rules. It does not store the token.

`.github/workflows/copilot-setup-steps.yml` prepares the Copilot environment. It does not read `COPILOT_TOKEN`.

Lint, unit tests, and firmware build do not use this token.

## Replacing the token

1. Generate a new fine-grained token with the permissions above and access to the repositories that use it.
2. Update the `COPILOT_TOKEN` secret on each repository that stores it.
3. Keep the token out of the repository, chat, firmware, and source files.
