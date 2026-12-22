# Issue planning and execution workflow

## Planning

1. Read the issue, existing implementation, AGENTS.md and relevant tests.
2. Create temporary `log.md` for the issue. Record the plan, decisions,
   assumptions, progress and remaining work. For a substantial issue, keep
   the detailed implementation plan in `plan.md` and link to it from the log.
3. Divide the plan into high-level A, B, C and subsequent milestones. Divide
   each into independently usable checkpoints such as A1, A2 and B1, with
   further subdivisions such as A1.1 when needed.
4. Describe each checkpoint's deliverable, dependencies, verification and
   review milestone. Consider standalone and Godot-related tests, diagnostic
   logging and visual inspection. Estimate
   effort where it helps the user select a manageable range of checkpoints.
5. Discuss significant design decisions before implementation. Keep the plan
   and decisions available for later sessions.

## Execution

1. Implement only the selected checkpoint or range, using routine delegation
   where the user has authorized it. Maintain a usable repository at every
   checkpoint boundary.
2. Answer questions and report progress without interrupting ongoing work.
   Pause when the user explicitly requests it or when blocked on required input.
3. Run relevant verification under AGENTS.md. Record results and any pending
   verification in the log.
4. Update the progress log and commit each completed, verified checkpoint
   automatically, using its identifier in the commit subject (for example,
   `A1: Describe terrain passes`). Continue to the next selected checkpoint
   immediately.
5. When the workflow calls for amending or squashing commits and pushing the
   work branch, perform those operations without a separate confirmation.
   Use `--force-with-lease` when updating a previously pushed rewritten work
   branch. Preserve unrelated work and keep shared main branch history intact.
6. Update progress and the next checkpoint before ending the session. Retain
   the plan and log until the user finishes reviewing the issue work. Once the
   issue is complete and the user has finished reviewing it, remove the
   temporary `plan.md` and `log.md` files from the work branch before merging.
   Preserve relevant decisions and verification results in the permanent
   documentation and pull request description.

## Approval rules

Authorization to execute an agreed workflow includes its Git operations.
Environment-enforced approvals are configured separately through the project's
Codex rules. Configure those rules to auto-approve workflow operations where
the environment permits it. Use the environment's approval process if an
operation is not covered by an active rule.
