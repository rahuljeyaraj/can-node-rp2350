<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Contributing to can-node-rp2350

Thank you for helping. This file covers how code is written, how commits
look, and how changes get merged. Please read it before opening a pull
request.

## Issues

- **Bugs:** open an issue with the bug form. It asks for the firmware
  version, the hardware, the settings you changed, the steps to
  reproduce and the log.
- **Features and larger design changes:** open an issue first, so the
  design can be discussed before code is written. A change to a frame
  in [docs/frames.md](docs/frames.md) also changes the other nodes on
  the bus.
- **Security problems:** never in a public issue. See
  [SECURITY.md](SECURITY.md).
- **Problems in Arduino-Pico or in the libraries:** report them to their
  projects. An issue here may describe our workaround and link to that
  report.
- A bug in released code gets an issue before the fix, so users can find
  it and the changelog can link it.

## What may go in the repository

- **Code you wrote, or code under a licence compatible with Apache-2.0.**
  Ported code keeps every upstream copyright line and states that it was
  changed (see "Licence headers" below).
- **No code copied or paraphrased from GPL drivers** (such as the Linux
  `mcp251xfd` driver) or from vendor code that is not open source.
- **Use the data sheets and the family reference manual as the reference
  and cite the section or table.** State facts in your own words. Do not
  copy text, tables or figures from vendor documents, and do not add the
  documents themselves.
- Libraries are listed in `platformio.ini`, pinned to a release, and
  downloaded at build time. They are not copied into the repository.

## Code layout

- `src/node.c` holds the node's logic: the light, the button, the lanes
  and the frames. It uses no Arduino or hardware calls, so the host tests
  in `tests/` run it as it is.
- `src/grid.c` maps grid pixels to their place in the chain.
- `src/main.cpp` connects the logic to the hardware: the CAN controller,
  the pixels, the button and the serial log.

## Code style

C and C++ code follows FreeBSD [style(9)](https://man.freebsd.org/cgi/man.cgi?query=style&sektion=9).
[.clang-format](.clang-format) is taken from `freebsd-src`, and CI checks
it with clang-format 18.1.8. Use exactly that release. Others within
18.1, such as the one Ubuntu 24.04 packages, format some code
differently.

```sh
pip install clang-format==18.1.8
clang-format -i src/file.c
```

The points that matter most:

- Tabs 8 wide, 80 columns. Return type on its own line. Function opening
  brace on its own line. `return (x);`.
- `/* */` comments only.
- `snake_case` names. Non-static symbols start with the name of their
  module (`node_`, `grid_`). Everything else is `static`. Macros and enum
  values are `UPPER_CASE`.
- Settings are macros in `src/config.h` that a build flag can override.
  Other values are named constants with a reference. No magic numbers in
  code.
- C++ only where a library needs it, in `src/main.cpp`.
- Compare pointers with `NULL` and integers with `0` explicitly.
- Use `bool` and the fixed-width integer types. No typedefs for structs.
- No commented-out code and no `#if 0`.

Formatting-only changes go in their own commit, and that commit is added
to [.git-blame-ignore-revs](.git-blame-ignore-revs).

## Tests

Logic goes in `src/node.c` or another file without hardware calls, with
host tests in `tests/`. Run them before you push:

```sh
make -C tests
```

They build with the address and undefined behaviour sanitizers.

## Comments

Comments describe the code as it is now. History belongs in commit
messages.

- Explain **why**, not what the next line does.
- Each non-static function and each major routine gets a comment above
  it. It says what the function does and what it returns.
- Data sheet and specification references name the document and the
  section or table, so a reader can check them.
- Workarounds cite the bug or erratum ID and the issue tracking it.
- Every `TODO(#n)` names an open issue.
- Full sentences in plain English. No names or dates in comments.
- No Doxygen.

## Licence headers

Every file starts with an SPDX header:

```c
/*
 * SPDX-FileCopyrightText: 2026 Your Name
 * SPDX-License-Identifier: Apache-2.0
 */
```

Files that cannot hold a comment are listed in [REUSE.toml](REUSE.toml).
Check with `reuse lint` before you push.

Ported files keep every upstream copyright line, add yours, and say where
the code came from:

```c
/*
 * SPDX-FileCopyrightText: <year> <upstream copyright holder>
 * SPDX-FileCopyrightText: 2026 Your Name
 * SPDX-License-Identifier: Apache-2.0
 *
 * Ported from <project> <path> (commit <sha>).
 * Changed for this firmware; see git history for details.
 */
```

Ported code arrives in two commits. The first adds the upstream files
unchanged (`import: add <project> <file> at <sha>`, with the origin,
licence, URL and commit in the body). The second is the port. The second
diff shows exactly what changed.

## Commits

Commit messages use the `area: summary` form used by FreeBSD, Linux and
Zephyr:

```
can: turn the INT interrupt off after stopping the controller

ACAN2517FD's end() leaves the INT pin in SPI's list of interrupts to
mask, so the next SPI transaction turned the level-low interrupt back on
with no handler, and the node hung when INT went low.

Take the pin out of the list and turn its interrupt off after end().

Tested on XIAO RP2350 + Soldered 333020: unplugged and replugged the
CAN board five times; the controller started again each time.

Assisted-by: Claude:claude-opus-5-5
Signed-off-by: Your Name <you@example.com>
```

- **Areas:** `node` (the light, the button and the lanes), `can` (the
  CAN controller and the frames), `pixels` (the WS2812 chain and the
  grid layout), `build`, `docs`, `ci`, `tests`, `tools`, `import`.
- **Subject:** imperative mood, 72 characters or fewer, no full stop.
- **Body:** wrapped at 72 columns. It says what was wrong, why this is
  the fix, and how it was tested: on hardware (which parts), host tests,
  or build only.
- **One logical change per commit, and every commit builds.** Squash
  `fixup!` and work-in-progress commits before opening the pull request.
- **Trailers, in this order:**
  1. `Fixes: <12-char sha> ("subject")` when fixing an earlier commit
  2. `Closes: #n` or `Link: <url>`
  3. `Assisted-by:` when an AI tool helped
  4. `Signed-off-by:`

### Developer Certificate of Origin

Every commit is signed off under the
[Developer Certificate of Origin 1.1](https://developercertificate.org/).
The sign-off states that you have the right to submit the change under
the project's licence. Add it with `git commit -s`, or for a whole
branch:

```sh
git rebase --signoff main
```

The `Signed-off-by:` name and email must match the commit author. CI
rejects commits without it.

### AI assistance

AI coding tools may be used. A commit they helped with carries an
`Assisted-by:` trailer naming the tool and model, in the form
`AGENT:MODEL`, for example `Assisted-by: Claude:claude-opus-5-5`. This
follows the
[Linux kernel](https://docs.kernel.org/next/process/coding-assistants.html)
and [Zephyr](https://docs.zephyrproject.org/latest/contribute/guidelines.html)
conventions. Ordinary tools such as compilers, git and editors are not
listed. `Co-authored-by:` is not used for AI tools.

An AI tool adds a `Signed-off-by:` only on the instruction of the person
it names. Only a person can certify the DCO, and the person named makes
that statement for the change, whoever or whatever typed it. The
maintainer's own AI-assisted commits follow the same rule.

## Branches and pull requests

- `main` always builds and passes CI. It is never force-pushed and its
  history is linear.
- Work on a short-lived topic branch with one topic, such as
  `fix/int-after-end`, `feat/lane-speed` or `docs/wiring`.
- Every change goes through a pull request, the maintainer's included.
  CI must pass before merging.
- Rebase on `main` to pick up new changes. Do not merge `main` into your
  branch.
- Pull requests are merged with "Rebase and merge", so each commit lands
  on `main` as written. Keep commits clean before review.
- Fill in the pull request template: what and why, how it was tested,
  and the checklist.
- User-visible changes get an entry under `Unreleased` in
  [CHANGELOG.md](CHANGELOG.md).

## Continuous integration

CI runs on every pull request and every push to `main`:

| Check | What it does |
|---|---|
| build | `pio run` with PlatformIO Core |
| tests | `make -C tests`, the host tests with sanitizers |
| format | clang-format 18.1.8 `--dry-run --Werror` on changed C and C++ files, or on all of them when `.clang-format` or the clang-format release changes |
| licence | `reuse lint` |
| commits | subject format, body present, `Signed-off-by:` present, no `fixup!` or `WIP` |
| spelling | `codespell`, outside the licence texts |

CI cannot test on hardware. The maintainer runs the bus check in the
README before every release, and the release notes say what was tested.
