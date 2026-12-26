# Instructions for AI assistants

Read `docs/PLAN.md` before you start. It contains the decisions, structure, known traps and milestones.

## The owner

- Is not a software developer. Explain in plain language what you do, why, and what they need to do.
- Give exact steps for anything they do by hand, one action per step.
- Make technical choices yourself and give the reason. Ask only about goals, cost, risk or taste.

## The run

The owner wants the plan carried out in one run, without questions in between. Follow section 10.1 of the plan: decide with its table, write decisions into the log, and move checks that need a person to the owner's list.

The owner's start message says what is allowed during the run. This file does not grant permission by itself. If something is not covered by that message, skip it, note it in the log and continue.

Never without a clear yes from the owner:

- change anything in the live Home Assistant. Use the one in Docker.
- write to a board other than the identified development board
- publish a stable release
- read other project folders
- reverse one of the decisions D1 to D11

## Working rules

- Tick a box in the plan only after the check really ran, and write the measured result into the log.
- Say clearly what was tested on hardware, what was tested on a PC and what was not tested.
- Look up ESP-IDF, OpenThread and Home Assistant interfaces in the source of the pinned version. Do not rely on memory; they change often.
- Commit small steps that build. Follow the commit message rules in `CONTRIBUTING.md`.
- Update the documentation in the same commit as the behaviour.
- Follow the design reference and the table in section 7 for everything visible. No cards, pills, gradients, shadows or emoji.
- Describe the shared radio honestly everywhere (section 2.6). Never claim an improvement that was not measured.
- Use text that beginners understand in the README, manual and web interface.

## Never

- Never commit, print or log Thread datasets, network keys, Wi-Fi passwords, tokens or signing keys. Do not ask the owner to paste them into the chat, and do not open the private files in `~/.config/esp-thread-router/` yourself; let the tools read them.
- Never run the setup hotspot while Thread is active. The chip does not support it.
- Never call OpenThread outside `thread_br` or without its lock.
- Never change the partition table after the first public release.
- Never weaken a test, a size limit or a security check to make a build pass.
