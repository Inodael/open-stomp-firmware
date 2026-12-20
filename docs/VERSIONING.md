# Versions

The firmware has two numbers, both set in one place: [`firmware/version.mk`](../firmware/version.mk).

| | What | When it changes |
|---|---|---|
| `VERSION` | `MAJOR.MINOR.PATCH` ([semantic versioning](https://semver.org)): what users see and what releases are named after | For every release |
| `BUILD` | A counter: one number for every update file that is flashed or published | For every such file, release or not. Never reused, never reset. |

On the pedal: the start-up screen shows `Open Stomp 0.9.0, build 63` and Settings > Info and Reset > Info >
Firmware shows `0.9.0 build 63`. A crash record stores the build number. Over USB, the `version` command answers
`ok version 0.9.0 build 63 model=2`.

In the update file: the app's vector table carries both numbers in reserved words the CPU never uses: word 10 =
`MAJOR << 16 | MINOR << 8 | PATCH`, word 13 = `BUILD` (`firmware/include/rt.h`). `mkupdate.py solo` refuses an app
without them and prints the release file name, and `stompflash.py check` shows the version of the file it checks. So a
flasher can tell what a file holds before sending it, and check the pedal's `version` reply after.

## Which number to bump

- **MAJOR:** a change that needs the user to act or loses data: a new preset or slot format the old firmware can't
  read, a new install layout, a Manager that no longer works with the old firmware.
- **MINOR:** new features, compatible: presets and settings carry over.
- **PATCH:** fixes only.
- Before the first public release the version is `0.x`; the public release is `1.0.0`.
- **`MIN_MANAGER`** (also in `version.mk`): the oldest Open Stomp Manager that can install this firmware. Raise it
  when the firmware needs something only a newer Manager does (a new install layout, say). Each release publishes
  it in `open-stomp-<version>.json` with the version, build and SHA-256; the Manager reads that to offer the
  release, downloads it into its Firmware folder when the pedal runs an older one, and never installs it by itself.
- **`RECOMMENDED_MANAGER`**: the Manager this firmware was made for, the one that shows all of its features. Older
  Managers (from `MIN_MANAGER` on) install it with a note that some features may not show. Raise it when a release
  adds something the Manager has to know about (a setting, a page). Also in the manifest (`recommendedManager`).

## Betas (pre-releases)

A beta is tagged `v<VERSION>-beta.<N>` (`v1.1.0-beta.1`, then `-beta.2` ...; `-alpha.N` and `-rc.N` work too) on a
commit whose `version.mk` says `VERSION = 1.1.0`. Its files are named after the tag (`open-stomp-1.1.0-beta.1.bin` and
`.json`), its release is a GitHub pre-release, and the file inside carries `1.1.0` and its own build number: the build
number tells betas and the final `1.1.0` apart on the pedal. Every beta bumps `BUILD`, like any published file.

The Manager offers the newest beta beside the stable release (Install page), and mentions new betas in its top bar
only on its Beta update channel. The final release is tagged `v1.1.0` on a later build.

## Making a release

1. Add the version to [CHANGELOG.md](../CHANGELOG.md) (features, changes and fixes, in plain words: it is also the
   site's [Changelog](https://open-stomp.dev/firmware/changelog) page). A beta goes under the coming version, headed
   `## [1.2.2] - in beta` with a line saying which beta has it, and adds its line under **Betas**; the stable release
   then dates the heading (`## [1.2.2] - <date>`). Changes not in any release yet go under `## [Unreleased]`.
2. Set `VERSION`, bump `BUILD`, build into `firmware/build<BUILD>` (`make OUT=build63 build63/v7-ui.bin`), run the tests.
3. `mkupdate.py solo`, named as it prints: `open-stomp-<VERSION>.bin` (one file for every model since build 68;
   builds 63..67 had a `-dual` and a `-tiny` file).
4. Tag the commit `v<VERSION>` (a beta: `v<VERSION>-beta.<N>`) and push the tag: the workflow (`.github/workflows/firmware.yml`) builds the file,
   checks it and makes a draft release with the file, its SHA-256 and the manifest. Compare the SHA-256 with your
   own build or flash the draft's file, fill in the release notes (a beta's start from
   `.github/release-notes-beta.md`, with a "What's new" to write), then publish the release.

## Before build 63

Development builds were named `v32` … `v62d` and showed only a build number (`Open Stomp v62`). Build 63 = version
0.9.0 is the first with a version. Apps before it carry no version in the vector table (`stompflash.py check` says
"none recorded").
