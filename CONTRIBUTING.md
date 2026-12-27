# Contributing

Thank you for helping. You do not need to be a developer: a clear bug report or a test on a new board is just as useful as code.

## Report a problem

Open an issue in English or German and include:

- your board and the firmware version
- what you did, what you expected and what happened
- the diagnostic file from the web interface, once that exists

> [!CAUTION]
> Never post your **Thread dataset**, network key, Wi-Fi password or access tokens. The dataset is the long line of letters and numbers that Home Assistant shows for your Thread network. Anyone nearby who has it can join your network.

Security problems do not belong in public issues. See [SECURITY.md](SECURITY.md).

## Test a board

Tell us the exact model, the flash size, what worked and for how long it ran, with the [board report form](https://github.com/ctandi/esp32-c6-thread-router/issues/new?template=board_report.yml). A board is only listed as tested if someone really tested that release on it.

## Add a board

All boards are listed in [shared/boards.yaml](shared/boards.yaml). Add yours at the end with the next free number, then run `tools/generate_boards.py`. It updates the firmware table, the web pages, the installer's list and the documentation.

Link the maker's schematic or pin table under `sources`. Without that, or two independent sources that agree, leave the light out: a wrong pin can damage a board.

## Build it yourself

You need [Docker](https://docs.docker.com/get-docker/) and a PC with Linux (or Windows with WSL).

```bash
git clone https://github.com/ctandi/esp32-c6-thread-router.git
cd esp32-c6-thread-router
tools/build.sh --no-sign     # builds the firmware
firmware/test/run.sh         # tests that need no board (needs gcc)
```

You can also try the web interface without a board. This starts a pretend router with made-up values at http://127.0.0.1:8080, with the password `test-password`:

```bash
tools/mock_device.py --password test-password
```

`tools/build.sh` without `--no-sign` also signs the firmware with your own key, which it creates on first use. A board with your build only accepts updates signed with your key.

To write it to a board over USB, install [esptool](https://docs.espressif.com/projects/esptool/) and run `tools/flash.sh --erase --board xiao_esp32c6`, with your board's ID from [shared/boards.yaml](shared/boards.yaml). This erases the board.

## Change code or documentation

1. For anything larger than a small fix, open an issue first, so nobody works for nothing.
2. Read the [project plan](docs/PLAN.md). It explains the structure and the reasons behind it.
3. Keep each pull request to one topic.
4. Add or update tests and documentation.
5. Say what you tested and on which hardware. "Not tested on hardware" is a fine answer. A wrong claim is not.

### Rules for code

- Every new source file starts with `SPDX-License-Identifier: MPL-2.0`. Files copied from other projects keep their original header and licence.
- No passwords, keys or personal data in code, logs or tests.
- New dependencies need a reason, a compatible licence and a fixed version.
- Only the `thread_br` component calls OpenThread.
- Firmware must stay below the size limit in the plan.

### Commit messages

Write them so that a non-developer understands what changed:

```text
Reconnect to Wi-Fi after the home router restarts

The board gave up after five attempts and needed a manual restart.
It now keeps trying, with longer pauses between attempts.
```

The first line says what the change does, in at most 72 characters. The text below explains why.

## AI-assisted contributions

They are welcome, since this project is made that way itself. The same rules apply to everyone:

- Say in the pull request that you used AI, and for what.
- Understand and test what you submit. You are responsible for it.
- Do not submit unchecked AI output as a bug report or a security report.

## Licence of your contribution

By contributing you agree that your work is published under the [Mozilla Public License 2.0](LICENSE), and you confirm that you have the right to submit it. You keep your copyright. There is no separate agreement to sign.

## How decisions are made

The project owner, [ctandi](https://github.com/ctandi), decides what is merged and released. This is a hobby project, so answers can take a while.

Be friendly and patient, especially with beginners. Insults and harassment lead to removal.
