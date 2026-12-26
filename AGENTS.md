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

## Planning and executing issue work

Read and follow [PLANS.MD](PLANS.MD) when planning or executing issue work.

A request to work on an issue or checkpoint means implement the requested scope,
verify it and complete the applicable workflow. Continue through completion
unless the user requests a pause or required approval or a blocker prevents
further progress.

Obtain explicit user approval for recommended design decisions before
implementing them.

## Game development skills

Use `$router` for game development tasks to identify and apply relevant installed
skills automatically.

## Graphify

When `graphify-out/graph.json` exists, consult the existing graph using
Graphify for architectural questions and during issue planning, implementation,
and code review. Use it to identify relevant components, dependencies, callers,
and affected tests before inspecting source files. Verify important findings
against the source code, especially inferred relationships.

Refresh the graph only after completing a major milestone (for example, D1–D6
as a whole). Obtain explicit user approval before refreshing it with
`$graphify . --update`. Keep the graph scoped to Sota, excluding `godot-cpp/`.

## River implementation

Use the native river code introduced in commit
`b0e79401aee191f3db6a77045c8e059cd7b6ba7d` to implement and render rivers.
Reuse and extend the existing native river paths, routing, and mesh generation
for authored and procedurally generated rivers, including demo scenes.

## GitHub issues and pull requests

Before finalizing every PR, explicitly inspect the affected `.gd` files for
stale code, including unused helpers, abandoned prototypes and logic superseded
by native code or scene resources. Check script references in scenes, resources,
imports and tests before removal. Remove obsolete scripts and their orphaned
`.uid` files, and record the review outcome in the PR.

When creating a branch to work on an issue, include a short description in the
branch name, for example `issue/175-hot-reload`.

Before opening a pull request, ask which issue it should link to if the user
has not already provided one.

When opening an issue, apply the relevant repository labels.
