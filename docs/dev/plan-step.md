# One plan step

Arguments: the plan file, then optionally the step (a number such as `3` or `1а`). Without a step, take the first step the plan does not mark as done; if every step is marked done, report that the plan is complete and stop. Take the tracking issue number and the working branch from the plan.

Go through the stages in order. **STOP** marks a point where you wait for the user's answer. Do not skip a stage: if one does not apply, say so in the report.

## Roles

The main session is the **orchestrator**. It hands the heavy work to subagents and keeps its own context small, so that the whole step fits in one session.

- **Orchestrator** (the main session). Owns every STOP and every exchange with the user, the scope, the decisions, the plan's "do not change" list, the commit, the plan file, the tracking issue, the report and the next session. It does not write code. It does not read build or test logs or whole source files: it works from the subagents' reports, `git diff --stat`, the diff of a single file, and the specific lines a decision needs.
- **Implementer**. Writes the code, the tests and the stage 5 rule updates. One implementer works through the whole step: for a fix, the orchestrator resumes it with a message instead of starting a new one, so it keeps its context. It never asks the user anything: when it needs a decision it stops and returns the question to the orchestrator.
- **Verifier**. Runs `scripts/check.sh` (and `actionlint` if the step changed `.github/workflows/`). It changes nothing and returns pass or fail with the failing lines only.
- **Reviewer**. Gets the step's diff, the step's text from the plan and the review checklist, but not the implementer's report or conclusions, so its review is not anchored on them. A new reviewer each round.

Models: the implementer gets a mid-tier model by default; for a step that changes the recompression algorithm or the similarity metric, the orchestrator may give it the strongest model and says so at the stage 1 STOP. The verifier gets the cheapest model, the reviewer the strongest.

In Claude Code the roles are the subagents in `.claude/agents/`: `implementer` (sonnet; pass `model: opus` for an algorithm step), `verifier` (haiku) and `jpeg-recompress-reviewer` (opus). Resume the implementer with `SendMessage` to its id.

### Briefing the implementer

The implementer knows only what the brief says. Give it: the repository, branch and working directory; the step's text from the plan and the approved scope; the "do not change" list; every decision already made, with the user's answers; the files and `AGENTS.md` to read; and what to return. Ask it to return, in at most 30 lines:

- the changed files, one line each on what changed;
- the tests it added and which bug or behaviour each covers;
- anything it left out or did differently from the brief, and why;
- open questions, each with the options it sees.

It must not commit, push, change the plan file or touch files outside the scope. It registers every file it creates with `git add -N <file>`, so that `git diff <base>` shows new files to the verifier and the reviewer. It may build and run single tests while working, but the full check is the verifier's.

### Questions from the implementer

When the implementer returns a question, answer it from the plan, the approved scope and the user's earlier answers. If they do not cover it (a bug outside the step, a departure from the plan, an uncovered decision), **STOP**: put the question to the user, then resume the implementer with the answer. Never fix such a problem quietly.

## 1. Read and scope
- Read every `AGENTS.md` file, every file in `docs/dev/` and the whole plan, including "do not change", decisions and verification.
- Name the session `Шаг <N>: <short step title> (#<issue>)`, for example `Шаг 4: batch-слой (#2)`, if the tool can rename its session (in Claude Code for VS Code: `renameSession`); otherwise skip this.
- Check the branch and `git status`. Work on the branch the plan names, and do not touch changes that are not yours.
- To find contradictions between the plan and the code, search the code (`grep`, a few lines around a match) instead of reading whole files; for a wide question, send an exploring subagent and keep only its conclusion.
- **STOP:** state the step's scope in a few lines: what will change, which plan items you leave out, the implementer's model, and any open decisions or contradictions between the plan and the code. Wait for the user's go-ahead.

## 2–4. Implement, verify, review

These stages run as one loop of at most **6 rounds**. Before the first round, note the commit the step starts from (`git rev-parse HEAD`): it is the base of the step's diff.

Each round:

1. **Implement.** Round 1: start the implementer with the brief. Later rounds: resume it with the verifier's failing lines or the confirmed review findings, nothing more. Check its report and `git diff --stat <base>` against the scope and the "do not change" list, and answer its questions as above. If `git status --short` shows untracked files (`??`) that belong to the step, resume the implementer to register them.
2. **Verify.** Start the verifier with the working directory and the base commit. It runs every check of the "Checking a change" section of `docs/dev/build.md`: `scripts/check.sh`, and any check that section lists besides the script (such as a manual CLI run); do not replace them with your own list. If the step changes `.github/workflows/`, tell it to run `actionlint` as well. If verification fails, the round ends here and the failing lines go to the implementer in the next round. A failure outside the step stops you as an implementer question does. If the step affects a platform this session cannot run (for example Windows from Linux), say in the report that it was not checked.
3. **Review.** Start a new reviewer with the base commit, the step's text and the review checklist for the changed modules (`docs/dev/review-*.md`; at present `review-jpeg-recompress.md` for the library and its callers). For each finding, decide whether it is real and within the step, reading only the lines it names. Real findings within the step go to the implementer in the next round. Findings outside the step stop you as an implementer question does. If no checklist covers the change, say so and skip the review.

The loop ends with a round that passes verification and whose review has no real findings within the step. If it has not ended after round 6, **STOP**: report what still fails or which findings remain, and ask the user how to go on. Do not start a seventh round without the user's answer.

## 5. Rules
The root `AGENTS.md`, `docs/dev/` and the `AGENTS.md` of every module the step changed must describe the code as it now is (a new module's `AGENTS.md` needs the `CLAUDE.md` wrapper the root `AGENTS.md` describes); update the review checklist if its target moved. The implementer makes these changes: put them in the brief, or resume it for them. Read the diff of these files yourself, because they are short and they are the instructions for later steps. If this happens after the loop and touches anything but documentation, run the verifier again. Do not leave this for a later step.

## 6. Commit
- **STOP:** show the list of changed files and the commit message, and wait for the user's approval. If the plan file is tracked in git, say that stage 7 will commit its update too.
- Make one or more commits yourself. Each one must build, and each message ends with `Part of #<issue>`. Do not push or open a PR unless the user asks.

## 7. Mark the step in the plan
In the plan file, mark the step as done with the commit hashes and note anything it moved to a later step. If the plan file is tracked in git, commit this change on its own, with a message ending in `Part of #<issue>`.

## 8. Report
Report briefly: what was done, the commits, the number of loop rounds, the verification results (with failures and skipped checks), the review findings, which bugs were fixed and anything left open.

## 9. Checks
The step is done only when every check of it has passed: the verification of stages 2–4 and, if the branch was pushed, every check on its pull request (CI and automated review). Wait for checks that are still running. If the branch was not pushed, this stage only confirms the result of stages 2–4.

A failure there goes back to the implementer as a verification failure, and a new review finding as a review finding; these rounds count towards the limit of 6. The fixes are committed through stage 6, with its STOP. Then update the step's mark in the plan (stage 7) with the new commit hashes, and report the extra rounds.

## 10. Issue
Only after stage 9 has passed. **STOP:** show what you would mark in the tracking issue (the step and the fixed bugs). Only with the user's consent, read the issue body again with `gh issue view <issue> --json body` right before editing, change only those lines in that fresh copy, and write it with `gh issue edit <issue> --body-file …`.

## 11. Next session
Only after stage 9 has passed. If this was the plan's last step, report that the plan is complete and suggest no next session. Otherwise suggest the next step as a new session (suggest-session tool, with the title in the stage 1 format for the next step; otherwise a ready-to-paste prompt). Do not start it here, even if the user agrees. The prompt must stand on its own and begin with `/plan-step <plan-file> <next step>` (in Claude Code; for another tool, a request to follow `docs/dev/plan-step.md` for that step). It must name the repository and branch, the step to do and the next one not to start, what must not change, the done criteria, and what to propose at the end.
