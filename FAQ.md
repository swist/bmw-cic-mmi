# FAQ

- [Before you start](#before-you-start)
  - [Which head units work?](#which-head-units-work)
  - [Which iPhones work?](#which-iphones-work)
  - [What coding does the car need?](#what-coding-does-the-car-need)
  - [Which USB port do I use?](#which-usb-port-do-i-use)
- [Installing](#installing)
  - [What if my HmiMain build or DSP image is not supported?](#what-if-my-hmimain-build-or-dsp-image-is-not-supported)
  - [Why does the stick do nothing?](#why-does-the-stick-do-nothing)
  - [How do I update to a new release?](#how-do-i-update-to-a-new-release)
- [CarPlay](#carplay)
  - [Where do I get the CarPlay MFi files?](#where-do-i-get-the-carplay-mfi-files)
  - [Which Wi-Fi adapter do I need for wireless?](#which-wi-fi-adapter-do-i-need-for-wireless)
  - [Why does the phone charge but wired CarPlay never start?](#why-does-the-phone-charge-but-wired-carplay-never-start)
  - [Why is there no microphone in Siri or calls?](#why-is-there-no-microphone-in-siri-or-calls)
  - [Why does the music stop while navigation speaks?](#why-does-the-music-stop-while-navigation-speaks)
- [Other](#other)
  - [Can I use Android Auto and CarPlay on the same CIC?](#can-i-use-android-auto-and-carplay-on-the-same-cic)
  - [What do I put in an issue?](#what-do-i-put-in-an-issue)

## Before you start

### Which head units work?

Only **CIC HIGH** (Navigation Professional). CIC MID (Navigation Business, MOTION maps) has no video decoder, so it
cannot run Android Auto or CarPlay; use a third-party box.

How to tell which one you have:

- **Option code:** `609` (Navigation Professional) is CIC HIGH; `606` (Navigation Business) is not. It is in the car's
  order list (FA), which BimmerCode, E-Sys or a VIN decoder shows.
- **Screen:** CIC HIGH has a wide 8.8" or 10.2" screen. Business has a smaller 6.5" one.
- **Installer:** `CICINFO.TXT` on the stick names the project, e.g. `CicHighEceUsaRoot` on CIC HIGH.

Support depends on the **HmiMain build**, not the car model or the head unit's part number. The install menu names it
in `INSTMENU.TXT` on the stick (`build: HmiMain CIC_L6_..._Release B....-...-.... Build N ...`), on a supported build
followed by `build: CarPlay's HmiMain profile ...`. On any other build it offers only Extract FS0, or copies FS0 to the
stick by itself after a 10 s countdown if it cannot read the iDrive knob. If the log says `build name not found`,
`cpl/tools/extract_fs0.py` prints the build from that copy. Compare it with the list in
[`cpl/README.md`](cpl/README.md#supported-hmimain-builds).

### Which iPhones work?

Wired CarPlay needs **iOS 16 or later**.

### What coding does the car need?

`REMOTE_HMI = aktiv` and `SVS = aktiv`, see [`README.md`](README.md#required-cic-coding). Without `REMOTE_HMI` the
plugin installs but never appears under CD/Multimedia, and the install menu says "Coding: REMOTE_HMI not aktiv". Cars
that came without BMW Apps may also need `A4A`, `A4A_REMOTE_APPS`, `TERMINAL_UI` and `CONNECTED_DRIVE` set active.

### Which USB port do I use?

The **glovebox** port, for the install stick, the phone cable and the Wi-Fi dongle. On cars with a Combox, the armrest
port goes to the Combox and the CIC never sees the stick.

## Installing

### What if my HmiMain build or DSP image is not supported?

The installer stops with `DSP_PATCH_FAILED_UNKNOWN_DSP_IMAGE`, or Connect shows "Unsupported Version".
Dump and extract `HmiMain` and `dvd_dm642.bin` as described in
[`cpl/README.md`](cpl/README.md#supported-hmimain-builds), and open an issue with them. Never upload `fs0.img`: it holds
your VIN and other private data. Search the open issues first, because your build may already have been reported.

### Why does the stick do nothing?

No menu on the screen and no `INSTALL.TXT` on the stick afterwards? Check the port, then that the stick is FAT32 and the
zip's contents are at its root, not in a folder. The stick also has to be partitioned as MBR: the CIC runs none of its
scripts from a GPT stick, which Windows may create. It doesn't need to be under 8 GB: 64 GB sticks work too. Plug it in
once the CIC has fully started.

### How do I update to a new release?

Put the new release on the stick the same way and plug it in again. The CarPlay installer replaces only what changed,
and you can leave `MFI/` out: the identity installed the first time is kept.

## CarPlay

### Where do I get the CarPlay MFi files?

`certificate.p7b` and `identity.pk8` are not in the release, and the maintainers do not hand them out, so please do
not open an issue asking for them. Please see the
[Spoolstreet thread](https://spoolstreet.com/threads/apple-carplay-running-on-cic-native.11739/) for more information
on obtaining them.

### Which Wi-Fi adapter do I need for wireless?

One with the Realtek **RTL8821CU** chip, such as the TP-Link Archer T2UB Nano. Other chips, including newer Wi-Fi 6
ones such as the RTL8851BU in the TP-Link Archer TX10UB Nano, do not work: Connect shows "Wi-Fi dongle failed".

### Why does the phone charge but wired CarPlay never start?

Almost always the cable. Use a real data cable, preferably a short USB 2.0 one, and try a few. Keep the phone unlocked
and give the "Trust This Computer" prompt a minute or two. If the log says `CarPlay mode request failed` on every try,
check the iOS version first: see [Which iPhones work?](#which-iphones-work).

### Why is there no microphone in Siri or calls?

Open an issue with `CPLINSTALL.TXT` from the stick.

### Why does the music stop while navigation speaks?

The music is turned down to the car's navigation prompt volume. Turn the volume up while a prompt is playing.

## Other

### Can I use Android Auto and CarPlay on the same CIC?

Yes, one after the other without a reboot. See [`cpl/README.md`](cpl/README.md#android-auto-on-the-same-cic).

### What do I put in an issue?

- Car, year, HmiMain build (from `INSTMENU.TXT`), DSP image (the `IMAGE` line in `CPLINSTALL.TXT`), and the release
  you installed.
- Phone model and OS version, wired or wireless, and which adapter.
- With `logs.on` in `CPLSET/`: `CICINFO.TXT`, `CPLINSTALL.TXT` and the `CPLOGS/` folder from the stick.

Do not attach `fs0.img` or your `MFI/` files.
