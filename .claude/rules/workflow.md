# Working through a plan

Carry out a multi-step plan one step per session, with the `/plan-step <plan-file> [step]` skill (`.claude/skills/plan-step/SKILL.md`):

- Do only the current step in this session; do not start the next one.
- Follow the skill's stages in order, and stop where it says to wait for the user.
- When the step is done and all its checks have passed (stage 10 of the skill), suggest the next one as a new session. Do not continue in the current session, even if the user agrees to the next step.
