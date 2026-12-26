# Instructions for AI assistants

Read `docs/PLAN.md` before you start. It contains the decisions, structure, known traps and milestones.

## The owner

- Is not a software developer. Explain in plain language what you do, why, and what they need to do.
- Give exact steps for anything they do by hand, one action per step.
- Make technical choices yourself and give the reason. Ask only about goals, cost, risk or taste.

## Ask first

Describe what you want to do and why, then wait for a yes before you:

- flash or erase a board
- change anything in the live Home Assistant
- publish a release, change repository settings or make something public
- read other project folders outside this repository
- move away from a decision in the plan

Committing and pushing normal work to this repository is already approved.

## Working rules

- Work on one milestone at a time, in order. Tick its boxes in the plan only after the check really ran, and note the measured result there.
- Say clearly what was tested on hardware, what was tested on a PC and what was not tested.
- Look up ESP-IDF, OpenThread and Home Assistant interfaces in the source of the pinned version. Do not rely on memory; they change often.
- Commit small steps that build. Follow the commit message rules in `CONTRIBUTING.md`.
- Update the documentation in the same commit as the behaviour.
- Use text that beginners understand in the README, manual and web interface.

## Never

- Never commit, print or log Thread datasets, network keys, Wi-Fi passwords, tokens or signing keys. Do not ask the owner to paste them into the chat.
- Never run the setup hotspot while Thread is active. The chip does not support it.
- Never call OpenThread outside `thread_br` or without its lock.
- Never change the partition table after the first public release.
- Never weaken a test, a size limit or a security check to make a build pass.
