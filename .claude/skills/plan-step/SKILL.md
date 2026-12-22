---
name: plan-step
description: Carry out one step of a multi-step plan in this session through fixed stages (scope, implement, verify, review, rules, commit, plan, report, issue, next session). Use when asked to do a step of a plan file.
argument-hint: <plan-file> [step]
---

# One plan step

Arguments: `$ARGUMENTS`: the plan file, then optionally the step (a number such as `3` or `1а`). Without a step, take the first step the plan does not mark as done; if every step is marked done, report that the plan is complete and stop. Take the tracking issue number and the working branch from the plan.

Go through the stages in order. **STOP** marks a point where you wait for the user's answer. Do not skip a stage: if one does not apply, say so in the report.

## 1. Read and scope
- Read `CLAUDE.md`, every `.claude/rules/*.md` file, `.claude/agents/` and the whole plan, including "do not change", decisions and verification.
- Check the branch and `git status`. Work on the branch the plan names, and do not touch changes that are not yours.
- **STOP:** state the step's scope in a few lines: what you will change, which plan items you leave out, and any open decisions or contradictions between the plan and the code. Wait for the user's go-ahead.

## 2. Implement
- Do only this step and do not start the next one. Keep to the plan's "do not change" list.
- **STOP whenever** you find a bug outside the step, need to depart from the plan, or a decision is not covered by it. Describe the problem and ask. Do not fix it quietly.

## 3. Verify
Run every check in the "Checking a change" section of `.claude/rules/build.md` as it stands on the working branch; do not replace it with your own list. If the step changes `.github/workflows/`, also run `actionlint`. Fix what fails in this step's code. A failure outside the step stops you as in stage 2. If the step affects a platform this session cannot run (for example Windows from Linux), say in the report that it was not checked.

## 4. Review
Run the project's review agent for the changed modules (`.claude/agents/`, at present `jpeg-recompress-reviewer` for the library and its callers) on this step's diff. Fix confirmed problems that are within the step and verify again. Problems outside the step stop you as in stage 2. If no agent covers the change, say so.

## 5. Rules
Update `CLAUDE.md` and the `.claude/rules/*.md` file of every module the step changed, so that they describe the code as it now is. Update the review agent if its target moved. Do not leave this for a later step.

## 6. Commit
- **STOP:** show the list of changed files and the commit message, and wait for the user's approval. If the plan file is tracked in git, say that stage 7 will commit its update too.
- Make one or more commits. Each one must build, and each message ends with `Part of #<issue>`. Do not push or open a PR unless the user asks.

## 7. Mark the step in the plan
In the plan file, mark the step as done with the commit hashes and note anything it moved to a later step. If the plan file is tracked in git, commit this change on its own, with a message ending in `Part of #<issue>`.

## 8. Report
Report briefly: what was done, the commits, the verification results (with failures and skipped checks), the review findings, which bugs were fixed and anything left open.

## 9. Issue
**STOP:** show what you would mark in the tracking issue (the step and the fixed bugs). Only with the user's consent, read the issue body again with `gh issue view <issue> --json body` right before editing, change only those lines in that fresh copy, and write it with `gh issue edit <issue> --body-file …`.

## 10. Next session
Do not suggest the next session until every check of this step has passed: the stage 3 checks and, if the branch was pushed, every check on its pull request (CI and automated review). Wait for checks that are still running. A failure is handled as in stage 3, and a new review finding as in stage 4.

If this was the plan's last step, report that the plan is complete and suggest no next session. Otherwise suggest the next step as a new session (suggest-session tool; otherwise a ready-to-paste prompt). Do not start it here, even if the user agrees. The prompt must stand on its own and begin with `/plan-step <plan-file> <next step>`. It must name the repository and branch, the step to do and the next one not to start, what must not change, the done criteria, and what to propose at the end.
