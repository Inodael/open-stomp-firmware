# Security policy

## Reporting a problem

Please **don't open a public issue** for a security problem. Report it privately instead: on this repository's
**Security** tab, choose **Report a vulnerability** (GitHub's private reporting). Only the maintainer sees it.

Include what you found, how to reproduce it, and which version you used. Open Stomp is maintained by one person, so
replies can take a few days, but every report is read. Once it's fixed, the fix is released and the report can be made
public, crediting you if you'd like.

## What counts

- An update file that gets past the safety check and could leave a pedal that won't start.
- An effect module (`.osfx`) that can escape its sandbox: read or write memory outside its own, or stop the pedal.
- Anything a USB, MIDI or Bluetooth message can do to the pedal that it shouldn't: crash it, write to its flash
  outside presets, settings, effect modules and the NAM/IR slots, or change its firmware.

Not sure whether something counts? Report it privately anyway.

## Supported versions

Fixes go into the newest release, and into the newest beta when there is one. Please check that the problem is still
there in the newest version before reporting it.
