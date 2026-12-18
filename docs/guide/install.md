# Install

Installing Open Stomp takes about ten minutes, most of it a backup of the pedal. You need the pedal, its USB cable and
a computer with [Open Stomp Manager](https://open-stomp.dev/manager/install) **0.11 or newer** (Linux, macOS or
Windows).

## Before you start: the risks

**Open Stomp is an unofficial project. It is not made, endorsed or supported by SORAN, by Ji You Technology Co., Ltd
(the pedal's maker), or by anyone connected with them.** All product names belong to their owners.

Installing it replaces the software that came with your pedal:

- **You can brick your pedal.** The install has safety checks (see [How it installs](#how-it-installs)), and the
  pedal's own update mode is never touched, so a bad install can normally be undone. "Normally" is not "always": a
  power cut at the wrong moment, a bug in the tools, or a unit that differs from ours could leave it unusable, and
  bringing it back may then need opening it and a flash programmer.
- **Your warranty is probably void** once you install anything that isn't official.
- **Loud noise is possible.** A bug in audio code can produce full-scale noise or feedback. Start at low volume, and
  never test with headphones on your ears or through a PA at gig volume.
- **Battery charging** is controlled by the firmware. It has been tested on few units. Don't leave the pedal charging
  unattended until you trust it.
- **Your presets, NAM models and IRs** are not kept in the stock format. Back up anything you care about with SORAN's
  own app before installing.
- It has been tested on **one** of each pedal: a Dual Stomp Lite, a Dual Stomp and a Tiny Stomp. Other units and
  hardware revisions are untested.

The software is provided "as is", without warranty of any kind. In no event shall the authors or contributors be
liable for any claim, damages or other liability, including damage to your pedal, your equipment or your hearing,
arising from its use. If you are not comfortable with that, don't install it.

## Installing with Open Stomp Manager

1. **Back up your presets** in SORAN's app, if you want to keep them.
2. **Get the firmware.** The Manager downloads the newest release into its Firmware folder (`Documents/Open
   Stomp/Firmware`) when you open **Install**, and checks it against the release's SHA-256. You can also download
   `open-stomp-<version>.bin` from the [releases page](https://github.com/JackMechem/open-stomp-firmware/releases)
   yourself. Each release file is built from its tagged commit by GitHub Actions.
3. **Connect the pedal** over USB, still running its stock firmware: SORAN's **V1.1.1** is tested; on another (the
   Strich Master Tone's V1.1.0, say) the Manager first looks for where to read, and stops if the pedal doesn't
   answer. Open **Install** in the Manager (Settings > Firmware). It walks you through:
   - **a full backup of the pedal's flash** (16 MB, read-only, a few minutes). It is your way back to stock, and the
     safety check is made against it. Keep it private: it holds your unit's identifiers.
   - **the safety check**: the install only goes ahead if it passes;
   - **update mode:** see [Entering update mode](#entering-update-mode) just below;
   - **the install** itself (a few seconds), then a power-cycle.

### Entering update mode

1. Connect the pedal to the computer with the USB cable, and switch it off.
2. **Hold both footswitches**, and switch the pedal on.
3. Keep holding them for a second or two after it is on.

The screen shows the update screen, not Open Stomp. **The USB cable must be plugged in at power-on**: on the Dual
Stomp and the Tiny Stomp, switching on from the battery with both footswitches held starts Open Stomp as usual (the
pedal's own boot program, from SORAN, only enters update mode with USB power). It reads the footswitches only for a
moment right at power-on: hold them before switching on, and let go only once the pedal is on. If it starts Open Stomp
anyway, switch off and try again.

The pedal starts with **Open Stomp** and the version on the screen. Next: [the controls](controls.md), and
[your own amp models and IRs](amp-models-and-irs.md).

## Updating

When a new release is out, the Manager says so next to the firmware version in its top bar and downloads it. It
never installs anything by itself: install it from **Install** as above, with the pedal in update mode. An update
keeps your presets, settings, NAM models and IRs.

### Betas

New features come out first as **betas**: pre-releases with versions like `1.2.1-beta.1`, marked *Pre-release* on
[Releases](https://github.com/JackMechem/open-stomp-firmware/releases). They're for trying new features early and
reporting problems; they may have bugs.

A **stable** release brings together what has been in the betas for a while with no new problems reported. It is
tested on the developer's own pedals, not by a long test programme, so please report anything you find there too.

- The Manager's **Install** page shows the newest beta, when there is one newer than the stable release, in its own
  box: **Download the Beta**, then install it like any other file.
- The top bar mentions new betas only if you choose **Settings > About > Updates > Update Channel: Beta** in the
  Manager. That channel also gets you the Manager's own betas, which a firmware beta may need to show all of its
  features.
- On the pedal a beta shows its version without "beta" and its build number (`1.2.1 build 160`).
- To go back, install the stable release the same way. Presets, NAM models and IRs stay; settings and effects only the
  beta knows are ignored.

The Manager's side of this: [Update channel](https://open-stomp.dev/manager/updates#update-channel-stable-or-beta) and
[Betas](https://open-stomp.dev/manager/open-stomp#betas) in its guide.

open-stomp.dev has two sets of these pages: the stable docs, for the newest stable release, and the beta docs, for the
newest beta, with what isn't in a stable release yet. The **Stable** / **Beta** menu at the top of each page switches
between them.

## Going back to stock

In the Manager's **Install** page, **Restore the Original Firmware** puts back everything the stock firmware uses,
exactly as it is in your backup, the pedal's original NAM and IR slots included. Or install SORAN's official update
file, with the Manager or with SORAN's own Device Firmware Updater.

The stock firmware overwrites part of Open Stomp's storage (NAM and IR slots 11 to 100, presets 21 to 100), so the
Manager first asks you to **Back Up Data** (into `Documents/Open Stomp/Data`), and offers to put it back when you
return to Open Stomp.

## USB access on Linux

The Manager's .deb and .rpm packages set this up; for the AppImage it offers a **Set up USB access** button. By hand,
as `/etc/udev/rules.d/70-open-stomp.rules`:

```
# update mode (installing firmware)
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="9527", ATTRS{idProduct}=="c157", TAG+="uaccess"
# Open Stomp's USB serial port; ModemManager must not probe it
SUBSYSTEM=="tty", ATTRS{idVendor}=="3962", ATTRS{idProduct}=="2000", TAG+="uaccess", ENV{ID_MM_DEVICE_IGNORE}="1"
```

then `sudo udevadm control --reload && sudo udevadm trigger`, and plug the pedal in again. On NixOS, put the rules in a
package (`services.udev.packages`), not `services.udev.extraRules`: those come after `uaccess` is applied.

## If something goes wrong

- **The pedal doesn't start Open Stomp, or crashes:** update mode still works. Install a known-good Open Stomp
  release, or go back to stock.
- **The screen says "Update incomplete. Power on holding both footswitches, then flash again."** The install didn't
  finish (the app and its fonts don't match). [Enter update mode](#entering-update-mode) and install again with the
  Manager.
- **A CRASH or HANG screen** (red title, numbers below): see
  [The pedal shows a CRASH or HANG screen](faq.md#the-pedal-shows-a-crash-or-hang-screen).
- **The Manager doesn't find the pedal on Windows after an install:** Windows may still use what it remembered about
  the pedal from SORAN's firmware. In Device Manager, uninstall the pedal's device, then unplug it and plug it in
  again.
- **Update mode doesn't start either** (not expected; it would mean the boot region was damaged): the flash chip has
  to be written directly with your backup, using a SOIC-8 clip and a programmer (`flashrom`). Don't attempt it unless
  you know what you are doing.

More in [FAQ and Troubleshooting](faq.md). Something else?
[Open an issue](https://github.com/JackMechem/open-stomp-firmware/issues) with what you saw.

## How it installs

The pedal has a boot program and an update loader that Open Stomp never changes. The boot program copies the app
into fast RAM and runs it; holding **both footswitches** at power-on enters SORAN's update mode instead, before any
app runs. Open Stomp's update file replaces only the app and its fonts; everything below it stays as it was. So:

- **Update mode keeps working** whatever the app does, and you can always go back.
- **Every update file is checked before it is sent:** the Manager replays the exact update through a model of the
  update loader against the backup of your pedal's flash, and refuses anything that would touch the boot program,
  the update loader or its staged copy.

Installing from the command line instead (Linux, for developers): see
[the README](https://github.com/JackMechem/open-stomp-firmware#from-the-command-line-linux-advanced).
