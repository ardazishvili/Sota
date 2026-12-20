# Sota agent instructions

## Build approval

Local builds may run without asking for approval when the number of updated
files is 30 or fewer. If more than 30 files have been updated, ask the user
for explicit approval before starting a local build and wait for their answer.
State the exact command you want to run. This applies to full and incremental
builds and to test scripts or other commands that compile code as part of
their execution.

When build approval is required, a request to implement, fix, or verify an
issue does not authorize a build. Continue with code inspection and static
checks while waiting for approval.

## Planning issue work

When planning work on an issue, consider whether to update:

- Tests, including both standalone and Godot-related tests.
- Logging, including diagnostics for the affected behavior.

## River implementation

Use the native river code introduced in commit
`b0e79401aee191f3db6a77045c8e059cd7b6ba7d` to implement and render rivers.
Reuse and extend the existing native river paths, routing, and mesh generation
for authored and procedurally generated rivers, including demo scenes.

## GitHub issues and pull requests

When creating a branch to work on an issue, include a short description in the
branch name, for example `issue/175-hot-reload`.

Before opening a pull request, ask which issue it should link to if the user
has not already provided one.

When opening an issue, apply the relevant repository labels.
