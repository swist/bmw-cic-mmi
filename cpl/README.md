# cpl: CarPlay for the BMW CIC

CPPlugin and libcicplay: wired and wireless Apple CarPlay on the CIC HIGH head unit (QNX 6.3.2, SH4), with its
installer and the stick's settings. It is installed by its own USB stick and leaves Android Auto (`../aa/`) alone.

## Getting the sources

```
git clone --recurse-submodules <this repo>      # or, after a plain clone: git submodule update --init --recursive
```

The build uses mbed TLS from `aa/third_party/mbedtls`, FAAD2, lwIP and Monocypher from `cpl/third_party/` (all git
submodules), the c64avc decoder from `com/c64avc/` and the RTL8821CU firmware from `com/wireless/realtek/`.

## What you need

- **QNX Momentics 6.3.0 SP3**, its SH4 GNU tools (`ntosh-gcc-3.3.5` ...): `QNX_HOST` / `QNX_TARGET` point at it.
- **TI C6000 code generation tools 7.4.24** (the last release for the plain C64x): `TI_CGT` points at it.
- Python 3.9+, and Pillow for `cpl/tools/make_oem_icon.py`.
- An **MFi identity** (`certificate.p7b`, `identity.pk8`) in a directory of your own, outside the repo: `MFI_DIR`.
  Without it the stick is built without `MFI/`.

## Building the stick

From the repository's root:

```bash
python3 cpl/tools/make_oem_icon.py --out /path/to/icons      # once: the CarPlay OEM exit icons
QNX_HOST=... QNX_TARGET=... TI_CGT=... DSP_BUILD=/path/to/dsp-build \
MFI_DIR=/path/to/mfi ICONS_DIR=/path/to/icons \
    python3 cpl/tools/build.py --out /path/to/out
```

The stick is `out/usb/` (copy its contents to the root of a FAT32 stick); `out/cic_cpl-<version>.zip` is the same
without the MFi identity, and `out/cic_cpl-recovery.zip` is a stick that uninstalls CarPlay. `--no-blob` builds
without the DSP decoder blobs (the TI tools are then not needed).

### With GCC 13 instead of the QNX SDK (optional)

With `QNX6_SH4` set to its directory, the build uses the public [ubis/qnx6-sh4-toolchain](https://github.com/ubis/qnx6-sh4-toolchain)
(GCC 13), which needs no QNX licence. It needs release 13.5.0-2 or newer: older ones lack declarations our sources use.
Without `QNX6_SH4` the build uses QNX's gcc 3.3.5 as before.
The DSP decoder still needs the TI tools. `--blobs DIR` takes finished `h264blob*.bin` files from DIR instead (from a
build of the same `com/c64avc` sources); `--no-blob`, as here, builds a stick without the decoder, in `cpl/out/usb/`:

```bash
docker run --rm --platform linux/amd64 -v "$PWD:/cic-repo" -v /path/to/icons:/icons:ro -w /cic-repo \
    -e QNX6_SH4=/opt/qnx6-sh4 -e ICONS_DIR=/icons \
    ghcr.io/ubis/qnx6-sh4-toolchain:13.5.0-2 \
    python3 cpl/tools/build.py --no-blob
```

Don't install a stick built with `--no-blob`: the installer removes the decoder from the CIC when the stick has none, and CarPlay then has no picture.

Experimental: a build from this repository with GCC 13 has run in one car so far, for a short time. `build.py` refuses a stick whose files
name the repository's directory, so mount it under a name that is in no source file (`/src` is).

## Supported HmiMain builds

| HmiMain build                             | Date       | DSP image | Status |
| ----------------------------------------- | ---------- | --------- | ------ |
| `CIC_L6_Release B1008-515-0831B` Build 5  | 2008/07/31 | 2021504   | ❌     |
| `CIC_L6_Release B1108-520-0835C` Build 5  | 2008/08/25 | 2021600   | ❌     |
| `CIC_L6_Release B0903-500-0846A` Build 43 | 2008/11/10 | 2021600   | ❌     |
| `CIC_L6_Release B0909-500-0920E` Build 84 | 2009/05/27 | 2026684   | 🟡     |
| `CIC_L6_Release B1003-500-0947B` Build 51 | 2009/11/13 | 2026684   | 🟡     |
| `CIC_L6_Release B1003-500-0947D` Build 53 | 2010/03/25 | 2026684   | 🟡     |
| `CIC_L6_1009 B1009-500-1019C` Build 91    | 2010/05/06 | 2356132   | 🟡     |
| `CIC_L6_1009 B1009-500-1023AJ` Build 100  | 2010/06/09 | 2356132   | 🟡     |
| `CIC_L6_1009 B1009-500-1023B` Build 103   | 2010/06/14 | 2362232   | 🟡     |
| `CIC_L6_1009 B1009-500-1023BJ` Build 106  | 2010/07/01 | 2356132   | 🟡     |
| `CIC_L6_1009 B1009-500-1023C` Build 107   | 2010/07/01 | 2362340   | 🟡     |
| `CIC_L6_1103 B1103-500-1048A` Build 43    | 2010/11/26 | 2363004   | 🟡     |
| `CIC_L6_1103 B1103-500-1049A` Build 44    | 2010/12/03 | 2363004   | 🟡     |
| `CIC_L6_1107 B1107-501-1121A` Build 11    | 2011/05/20 | 2363004   | ✅     |
| `CIC_L6_1107 B1107-501-1123B` Build 14    | 2011/06/06 | 2363004   | ✅     |
| `CIC_L6_1107 B1107-501-1123C` Build 15    | 2011/07/12 | 2363004   | 🟢     |
| `CIC_L6_1107 B1107-501-1123I` Build 23    | 2011/08/31 | 2363004   | ✅     |
| `CIC_L6_1107 B1107-501-1123L` Build 32    | 2011/10/21 | 2363004   | ✅     |
| `CIC_L6_1107 B1107-501-1123O` Build 38    | 2011/11/25 | 2363004   | ✅     |
| `CIC_L6_1107 B1107-501-1123Q` Build 41    | 2012/01/12 | 2363004   | ✅     |
| `CIC_L6_1107 B1107-501-1123S` Build 46    | 2012/04/05 | 2363004   | ✅     |
| `CIC_L6_1203 B1203-490-1135A` Build 68    | 2011/08/31 | 2363004   | 🟢     |
| `CIC_L6_1203 B1203-490-1143A` Build 72    | 2011/10/21 | 2363004   | 🟢     |
| `CIC_L6_1203 B1203-490-1203A` Build 100   | 2012/01/12 | 2363004   | 🟢     |
| `CIC_L6_1203 B1203-490-1215A` Build 105   | 2012/04/05 | 2363004   | 🟢     |
| `CIC_L5_1107 B1107-501-1121A` Build 12    | 2011/05/20 | 2363004   | 🟢     |
| `CIC_L5_1203 B1203-490-1207A` Build 77    | 2012/02/09 | 2363004   | 🟢     |

✅ supported, tested in a car · 🟢 supported, not tested in a car · 🟡 supported, not recommended · ❌ not supported:
update the CIC's software to a supported build first

🟡 builds (up to B1103) have the older USB host driver, which cannot reset the USB controller itself. When the USB
link to the iPhone hangs, CarPlay can stay down until the CIC is restarted (hold the volume knob until it restarts).
From B1107 on, the driver resets the controller and CarPlay comes back after the hang. On a 🟡 build, update the CIC's
software to a B1107 or later build if you can.

If your HmiMain or DSP image is not listed:

1. Plug the install stick (`com/instmenu`) into the running CIC and choose **Extract FS0** (on the main menu when
   the HmiMain build is not supported, else under **Config**). It changes nothing on the CIC and writes
   `CICVER/fs0.img` (raw copy of `/dev/fs0`) and the CIC's version files to `CICVER/` on the stick.
2. On a PC, extract `HmiMain` and `dvd_dm642.bin` from the dump:

   ```bash
   python3 cpl/tools/extract_fs0.py CICVER/fs0.img
   ```

3. Open an issue with `HmiMain`, `dvd_dm642.bin`, `CICVER/L6Version.txt`, `INSTMENU.TXT`, and your `plugin.log`. Do not share `fs0.img` itself:
   it contains private vehicle and owner data.

## Wireless

Wireless CarPlay needs a USB Wi-Fi + Bluetooth dongle with the Realtek **RTL8821CU** chip. Tested: TP-Link Archer
T2UB Nano. Other RTL8821CU Wi-Fi + Bluetooth dongles should work but are untested. Dongles with other Realtek chips
(RTL8811CU, RTL8812BU, RTL8188 and so on) are not supported.

## Button remapping (`CPLSET/buttons.txt`)

See [`CPLSET/buttons.txt`](stick/CPLSET/buttons.txt) on the USB stick. Defaults:

- **iDrive controller** (active while CarPlay is on screen and not under camera/PDC): `menu` (default `home`), `option` (`cic_home`), `media` / `cd` (`now_playing`), `radio` (`stock`), `tel` (`phone`), `nav` (`maps`), `back` (`back`), `knob` (turned: `knob`), `knob_press` (`select`), `tilt_up` / `tilt_down` (`pan`), `tilt_left` / `tilt_right` (`split`: `pan`, except beside the open split screen).
- **Steering wheel / center stack**: `mfl_voice` / `ptt` (`siri`), `mfl_tel` (`call`), `mfl_skip` (`skip`), `panel_skip` (`skip`), and on F-series wheels `mfl_wheel` / `wheel` (scroll wheel turned: `skip`, one track a flick), `mfl_wheel_press` / `wheel_press` (short push: `play_pause`), `mfl_wheel_hold` / `wheel_hold` (held 0.7 s or longer, sent on the release: `stock`, nothing).
- **Two-way inputs** (`mfl_skip`, `panel_skip`, `mfl_wheel`, `knob`) take `skip`, `knob` (CarPlay's knob, to scroll through lists and icons) or `stock`. `mfl_wheel_inverted=1` (default `0`) turns the scroll wheel the other way round (`skip`: up = next, down = previous; `knob`: the knob turns the other way); `mfl_wheel_up` / `mfl_wheel_down` set on their own are not swapped. Each direction can also have a single action of its own: `mfl_skip_next`, `mfl_skip_prev`, `panel_skip_next`, `panel_skip_prev`, `mfl_wheel_up`, `mfl_wheel_down`, `knob_left`, `knob_right`.
- **Single actions**: `stock` (pass through to CIC; nothing at all for `back`, `knob`, `knob_press`, `tilt_*`, `mfl_wheel_hold` and for one direction of an input CarPlay uses), `home`, `back`, `select` (the knob's push), `knob_left` / `knob_right` (one step), `pan` (`tilt_*` only), `split` (`tilt_*` only, see [The split screen beside CarPlay](#the-split-screen-beside-carplay)), `cic_home` (leave CarPlay to CIC Main Menu), `maps`, `now_playing`, `phone`, `music`, `siri`, `play_pause`, `play`, `pause`, `next`, `prev`, `call` (answer/end active call even when hidden, else CarPlay Phone), `call_only` (answer/end calls, else stock CIC), `call_accept`, `call_end`, `mute`.

The skip keys and the scroll wheel are CarPlay's alone while it can act on their actions (the car does not react to them then), and the car's otherwise: `skip` and the other media actions need CarPlay audio to be the source, `knob` and most others need CarPlay on screen.

The scroll wheel as the iDrive knob: `mfl_wheel=knob`, `mfl_wheel_press=select`, `mfl_wheel_hold=back`.

If `CHmiApplicationManager` cannot be resolved at runtime, `menu` and any `cic_home` binding stay stock CIC so you cannot be stranded without a CIC Main Menu button.

## Dark mode

**Apple CarPlay > Settings > Dark mode** sets when CarPlay is dark. The row shows the choice ("Dark mode: Never") and
opens a page of four BMW radio buttons, the chosen one marked. A choice applies at once; only in a session that began
with "Never" it applies from the next Connect. It is kept in `/mnt/hbdebug/cpl/dark.txt`, which the installer never
touches; if it cannot be written, the mark stays on the choice before.

- **Never** (default): CarPlay looks as it did without this setting.
- **With lights on**: while the dipped beam is on, also in daylight when it rains.
- **At night**: by the car's own day / night signal, which the CIC's map follows when its colours are automatic. A car that does not send it gets "With lights on".
- **Always**.

"With lights on" and "At night" need the car's signals. The line under the choices shows what the car says now.
They are read on every CIC version CarPlay supports; in a car they have been tested on `B1107-501-1123B`.

## Picture

**Apple CarPlay > Settings > Picture** trades sharpness for a smoother picture. The two smaller ones are stretched to the
full screen. A choice is taken at the next Connect and kept in `/mnt/hbdebug/cpl/picture.txt` (`sharp`, `balanced` or
`smooth`), which the installer never changes; if it cannot be saved the line under the choices says "Not saved".

| Choice | From the iPhone | Pictures a second offered |
| --- | --- | --- |
| Sharp (default) | 1280x480 | `maxfps.txt`, else 10 |
| Balanced | 840x320 | 30 with the DSP image of 2,363,004 bytes, else 25 |
| Smooth | 640x240 | as Balanced |

The two smaller modes need the decoder (`h264blob*.bin`) of the same sources: an older one shows them small, in the middle.
If the stretch cannot be had, the picture is shown small, in the middle. If the graphics chip hangs, the screen can stay as it
is until the CIC restarts; the stretch then stays off for that start (`stretch.hang` in `/mnt/hbdebug/cpl`). Host test:
`python3 cpl/tools/test_picture_modes.py`.

## Settings on the CIC (Settings button)

The CarPlay page has four buttons, Connect, Disconnect, Phones and **Settings**, then a blank line and the status line
("Waiting" while there is nothing else to say). Settings opens a page with five rows, each with BMW's own checkbox, the
**Speech volume** row (see [below](#speech-volume)), and the **Dark mode** and **Picture** rows, which open a page (see
[Dark mode](#dark-mode) and [Picture](#picture)): pushing a checkbox row switches it on or off, and the page stays
open. Back goes to the CarPlay page:

| Row | File in `/mnt/hbdebug/cpl` | Takes effect |
| --- | --- | --- |
| Logging | `logs.on` (on) | `plugin.log` at once, the session's logs (`cicplay.log` and the rest) from the next Connect |
| Auto-open | `autostart.off` (off) | at once |
| Radio with CarPlay | `keeppic.on` (on) | at once (see [Radio with CarPlay](#radio-with-carplay)) |
| CIC messages | `popups.on` (on) | the next time CarPlay is shown (see [below](#cic-messages-over-carplay)) |
| Speech volume | `voicegain.txt` (dB) | the next time a voice speaks |
| Volume bar | `volbar.off` (off) | at once (see [below](#volume-bar)) |

The tick is how the setting really is: if its file cannot be written or removed, the setting and its tick stay as they
were and the line under the rows says "Not saved". If auto-open cannot run, its row says why: "Auto-open (crash)",
"(noHMI)", "(noUSB)" or "(pause)"; after a crash and while paused its tick is off. Auto-open is the
same switch as **Auto-open** in the install menu's **Config**. Everything else is set from the stick (the install menu or
[`CPLSET/`](#settings-on-the-stick-cplset)). A stick installed later also sets these: `autostart.off` and `keeppic.on`
as the stick has them, `logs.on`, `popups.on`, `volbar.off` and `voicegain.txt` only when the stick has them.

The page is a plain RHMI state. Its rows are `checkbox` components: `model` is a `raBoolModel` (the tick, sent with
`PluginApp::updateModel(unsigned, bool)`), `textModel` the text. HmiMain does not move the tick when a row is pushed, it
only shows the model. The blank line and the "Not saved" line are labels with property 2 (selectable) off, as in BMW's own
pages, so the knob passes over them. The page's title is its hmiState's `textModel`, so it can be translated, with the English title in
`text`. The texts and ticks come from libcicplay.so, which the Settings button loads as Connect does; should HmiMain lack
that `updateModel`, a row that is on has a `*` before its name.

## Speech volume

Makes CarPlay's navigation prompts and Siri louder than the iPhone sends them: +0, +3, +6 (the default) or +9 dB. Each
press on the row goes one step up, after +9 back to +0. A limiter keeps loud speech from clipping, so quiet speech gains
the most. Calls stay as they are, because louder calls would also be a louder echo for the other side. From the stick: the
number in `CPLSET/voicegain.txt`. With logging on, `cicplay.log` says `level:` after each phrase, with the level the iPhone sent.

The CIC has volumes of its own for speech: turn the volume knob while a prompt is speaking. If music is loud and speech
is not, check the fader too: set to the rear, it makes speech quiet.

## Settings on the stick (`CPLSET/`)

When CarPlay is installed or updated, from its own stick or from the install menu, the installer copies the files below
from the stick's `CPLSET/` to the CIC (`/mnt/hbdebug/cpl`). Any other file there is ignored unless `switches.list` names
it, and `switches.list` itself stays on the stick. `CPLINSTALL.TXT` lists each file copied as `SWITCH_SET` and each one
removed as `SWITCH_REMOVED`.

Most files are only ever copied: a stick without one leaves the CIC's copy as it is. `nosvs.on` and the files named in
`switches.list` (see that file on the stick) follow the stick both ways: one the stick does not
have is removed from the CIC, but not `nosvs.on` on a CIC without the voice control FSC (see its row).

| File | What it sets | No file on the CIC |
| --- | --- | --- |
| `buttons.txt` | the button mappings, see [Button remapping](#button-remapping-cplsetbuttonstxt) | the defaults there |
| `drive.txt` | `0` left-hand drive, `1` right-hand drive: the iPhone puts CarPlay's dock on the driver's side. The stick has `0`, so a right-hand drive car needs `1` there before installing | `0` |
| `name.txt` | the car's name as the iPhone shows it, and for wireless the dongle's Wi-Fi and Bluetooth name: the first line, 1 to 31 printable ASCII characters. The stick has `BMW` | `BMW CIC` |
| `maxfps.txt` | the most pictures per second the iPhone may send, 5 to 60. The stick has `25`; a lower number takes load off the CIC | `10` |
| `offdelay.txt` | the seconds from the car switched off to CarPlay's disconnect, 0 to 30, rounded down to a step of 5 | `5` |
| `logs.on` | **Logging**, see [Settings](#settings-on-the-cic-settings-button). The stick has one. Past 4 MB a log becomes `<name>.old`, in place of the one before, and a new one begins | off |
| `autostart.off` | **Auto-open** off, see [Settings](#settings-on-the-cic-settings-button). A stick without it turns Auto-open on | Auto-open on |
| `popups.on` | [CIC messages over CarPlay](#cic-messages-over-carplay) | off |
| `apnnav.on` | the experimental navigation prompts on Asian CICs, see [Troubleshooting](#troubleshooting) | off |
| `nosvs.on` | makes the CIC act as if its voice control FSC (`00170001.swt`) were there; the `SVS` coding is still needed. The installer creates it by itself on a CIC without that file (`CPLINSTALL.TXT`: `SVS_FSC_MISSING`, then `SWITCH_AUTO nosvs.on`, or `SWITCH_KEEP nosvs.on` when an empty one is there already) | off |
| `switches.list` | file names, one per line, that follow the stick both ways as above. Without it `maxfps.txt` and `autostart.off` are not copied at all | (stays on the stick) |

The install menu's **Config** also sets Auto-open, `drive.txt`, `offdelay.txt` and `apnnav.on`, on the CIC and on the
stick ([install menu](../com/instmenu/README.md)). `name.txt`, `drive.txt`, `maxfps.txt`, `offdelay.txt` and
`buttons.txt` are read at each Connect. A value the code does not take (outside its range, or a name with other
characters) counts as no file on the CIC; the installer copies it anyway. `dark.txt` ([Dark mode](#dark-mode)) is set on
the CIC only; the installer never touches it.

## CIC messages over CarPlay

Shows the CIC's own popups (Check Control messages, "Ignition switched on!", an incoming call) over CarPlay, which then
fills the whole screen. The CIC's split screen closes while CarPlay is shown and comes back afterwards. Off by default.

To turn it on, tick **CIC messages** in CarPlay's [Settings](#settings-on-the-cic-settings-button), or put an empty file
`popups.on` in `CPLSET/` on the stick before installing.

Where the plugin cannot take the CIC's own side panels away (an untried HmiMain build), the switch does nothing: CarPlay
runs as without it, and `plugin.log` says `no popups over CarPlay`.

## The split screen beside CarPlay

With an empty file `split.on` in `CPLSET/` on the stick, the CIC's own split screen can stay open beside CarPlay:
CarPlay on the left, the pane (map, trip computer, entertainment details...) on the right. Off by default; a stick
without the file turns it off again. It includes the CIC messages above, whatever their tick in Settings says. The CIC
opens and closes the pane itself, with OPTION > **Split screen** on any page of its own, or on the CarPlay page and in
CarPlay with `option=stock` in `buttons.txt`. OPTION over CarPlay opens the CIC's Options without leaving CarPlay.

`tilt_right=split` and `tilt_left=split` in `buttons.txt` move the knob's focus as on the CIC's own pages: right goes
into the pane, left comes back to CarPlay, and CarPlay stays in view meanwhile. While the split screen is closed they
do what `pan` does.

While it is open, CarPlay is told to lay itself out in the 760 pixels left of the pane, as a second view area of the
same display, and gets the whole display back when it is closed. `CPLSET/split_width.txt` sets that width: `760` (the
default) ends where the pane's arc begins and leaves a black strip beside it, `800` or `840` go on under the arc. It
takes effect at the next Connect. That second view area is there only in the picture mode Sharp ([Picture](#picture)): in the
other two CarPlay keeps the whole display, and the pane covers its right part.

An empty file `split_arc.off` in `CPLSET/`, beside `split.on`, takes away the arc at the pane's left edge while the
focus is in CarPlay. A black line is left between the two, as beside the Main Menu, and CarPlay goes on up to it: 838
pixels, unless `split_width.txt` says otherwise. With the focus in the pane the arc is there, as it belongs to the
pane's menu.

On a CIC whose software is not as expected, `split.on` shows the CIC's messages only (`popups only` in `plugin.log`). The
split screen was tried in a car on B1107-501-1121A; HmiMain is laid out the same in B1107-501-1123C, B1107-501-1123S,
B1203-490-1135A and B1203-490-1215A.

## Swiping with the knob

Experimental, off by default, not tried in a car yet. With an empty file `touch.on` in `CPLSET/` on the stick, the iPhone
is offered a touchscreen beside the iDrive knob, and a tilt to the left or right (`pan`, or `split` while the split screen
is closed) is sent as one finger swipe across the picture: right for the next page, left for the one before. The knob
stays the primary input; up and down tilts, turning and pushing are sent as before. A stick without the file turns it off
again; it takes effect at the next Connect.

What to know before trying it:

- the swipe goes to whatever CarPlay shows: on a map it moves the map once per tilt, instead of panning while held;
- iOS may lay CarPlay out differently, or treat the knob differently, once a touchscreen is offered.

`cicplay.log` says `touch.on: display offered with knob (primary) and touchscreen` at the Connect and `tilt right: swipe`
for each swipe.

## Volume bar

The CIC shows the volume for 3 seconds after it changes: over CarPlay, the iDrive menus and films, but not over a camera or
PDC. Muted, it shows a crossed loudspeaker; not in a call, Siri or a navigation prompt: they are heard all the same. On by
default; to turn it off, untick **Volume bar** in CarPlay's [Settings](#settings-on-the-cic-settings-button), or put an empty
file `volbar.off` in `CPLSET/` on the stick before installing.

A handset next to the bar means a call or Siri, an arrow a navigation prompt, the loudspeaker everything else. The car does
not tell the prompts' volume, only the steps of the knob and of the steering wheel's volume buttons, so the bar counts those
made while a prompt plays. It starts, after each start of the CIC, where the car starts the calls' volume. That is an
estimate until the volume has been turned as far as it goes during prompts once.

How far the volume goes differs between cars, and between music and voice (Siri, calls). The bar starts with 0 to 60 and 9 to
48, goes further when the volume does, and learns a scale's end when the knob is turned two more steps there. The top is a
full bar; at the bottom of voice's scale a part stays filled (9 of 48), as it is still heard. The car does not tell
navigation's ends, so voice's are taken for it: an assumption. They are kept in `/mnt/hbdebug/cpl/volbar.json`: `source`,
`channel` (the audio connection; `other` is all but the two named), `max` and `min`, and navigation's `start`: where its
volume starts, in percent of the way from `min` to `max`. That is 54 until the volume is turned in the first call after a
start of the CIC, which tells it. To start over, delete that file and restart the CIC.

`libcicplay.so` is told of each change by HmiMain; it is loaded at the CIC's start for this also with Auto-open off. The
picture is drawn by a small program of its own, `volbar`, on a hardware layer nobody uses. Over CarPlay it is dark
while [Dark mode](#dark-mode) has CarPlay dark, otherwise light: also with **Never**, when the iPhone's own look is not
known. If the CIC does not get through its start twice in a row with it, the setting is switched off.
In a HmiMain that is not in the [table](#supported-hmimain-builds) and in `B0909-500-0920E` nothing is hooked, and the row says
"Volume bar (noHMI)".

## Statistics over CarPlay

Hold **OPTION** for 1.5 seconds or longer over CarPlay and let go: a small box in CarPlay's top right corner shows, once a
second, the video's bitrate, pictures per second, the average and longest time between two pictures, the average and longest
time from a picture's arrival to the screen, how many pictures wait for the decoder at most, and how many never came on screen
since the box was opened. The same again closes it. A shorter press is OPTION as ever. Only with `option=cic_home`, the default.

The iPhone sends a picture only when something changes: with a still screen, a low bitrate and a long gap are not a stutter.
The box is drawn by a program of its own, `statbox`, which only runs while the box is open, on a hardware layer nobody uses.
It goes while CarPlay is not on screen, also under a camera or PDC. It is off after the CIC's start.

## Languages

The CarPlay page follows the language set on the CIC: the button labels, the status line and the Settings, "Dark mode"
and "Phones" pages with their titles are shown in English, German, French, Italian, Spanish, Dutch, Portuguese, Polish, Russian,
Simplified Chinese (mmi.language 11; any other language, including Traditional Chinese: English).
CPPlugin.so looks once a second, and when the page opens, at which language HmiMain shows its own menus in, so a
language that is known late or changed shows up while the page is open. It finds this through HmiMain's exported symbols
(`TextDatabaseSubsystem::m_pInstance` and the vtables of the objects behind it), not by address, and checks the objects'
classes before reading; the layout behind them was checked on B1107-501-1123S only. If it is not found,
CPPlugin.so uses the RHMI data model `mmi.language`, read like `vehicle.location` and asked for when the page opens, on
Connect and on Settings and its rows until the CIC has sent it once. Texts go to the CIC as UTF-16, so accents,
Polish letters and Chinese characters come out right (should HmiMain lack the functions for that, as Latin-1, with the Polish letters written without their accents).

The English texts are in `src/cic/cpl_messages.h`, their translations in `src/cic/cpl_i18n.h`. CPPlugin.so (NOR flash)
holds only the button labels and the idle status "Waiting"; every other text is translated by libcicplay.so, so a status
shown before libcicplay.so is loaded (for example "Corrupt Install") stays English. `plugin.log` is always English and
records both language numbers and every request, answer and page update.

## Phones

**Apple CarPlay > Phones** lists the phones paired for wireless CarPlay, in the order they are called: the main phone (if one is chosen), then the one used last, then the rest. Press a phone to connect it now, make it the main phone or remove it; "Add a phone" calls nobody until a new one has paired. A phone that is removed must also forget the car before it can pair again. The list is `/mnt/hbdebug/cpl/state/bt_bonds.txt`. By cable the phone that is plugged in is used.

## Android Auto on the same CIC

CarPlay and Android Auto (`../aa/`, installed by its own stick) can be used one after the other without a CIC reboot.
Only CarPlay does anything for this; Android Auto is used as it is. Each plugin links its own patched DSP image over
the car's `dvd_dm642.bin` (a link in RAM, `dspload on`), and both hook the same steering-wheel keys.

- **DSP image.** CarPlay's `dspload on` removes Android Auto's link before it links its own image (the DSP is then
  rebooted, as in the first session of a boot). When Android Auto is installed (`/mnt/hbdebug/aap/dvd_dm642_aa.bin`
  exists), every CarPlay session removes its own link when it ends (`dspload release`, no DSP reboot), because
  Android Auto's `dspload on` links only over the stock image. So with both installed, each CarPlay session starts
  with a DSP reboot; with CarPlay alone the link stays for the whole boot, as before.
- **Steering-wheel keys.** CarPlay hooks its keys when a session starts and gives them back when it ends; Android
  Auto hooks the skip keys and the voice key at its first Connect of a boot and keeps them. A CarPlay session that
  finds Android Auto's hook goes in front of it: what CarPlay does not take goes on to Android Auto's hook (which
  gives it to the CIC), and at the end of the session the key goes back to Android Auto's hook. For the voice key
  CarPlay needs the CIC's own handler, which it remembers in `/mnt/hbdebug/cpl/ptt_stock.bin`: CPPlugin.so reads it
  when it is loaded at boot (before Android Auto's autoconnect can hook the key) and any session that finds it free
  writes it too.
- **Video and the stop file.** CarPlay has its own ring `/cpl_live` and stop file `/dev/shmem/cpl.live.stop`; Android
  Auto's `/cicaa_live` is only looked at. CarPlay does not start its `cicaalive` or relink the DSP while Android Auto's
  `cicaalive` reads `/cicaa_live`.

Known limitations (Android Auto itself does not check for CarPlay):

- Do not start Android Auto while a CarPlay session runs (e.g. wireless CarPlay and an Android phone plugged in):
  Android Auto would find CarPlay's DSP link and the video route in use. End the CarPlay session first (Disconnect, or
  the phone gone).
- If Android Auto's first Connect of a boot falls inside a CarPlay session, Android Auto has no steering-wheel keys
  until the next CIC reboot (it tries to hook them only once).
- The voice key goes to Siri while Android Auto's hook is in the entry only if the CIC's handler is remembered
  (normally from the boot itself, see above; `plugin.log`: `voice key: HmiMain's handler remembered`). If it is not,
  the voice key starts BMW voice control during CarPlay in that boot. The skip keys do not need this.

## Radio with CarPlay

Off by default. Picking another audio source on the CIC (RADIO, ...) while CarPlay plays normally ends CarPlay's
picture and sound, and CarPlay takes the sound whenever it connects. With **Apple CarPlay > Settings > Radio with
CarPlay** ticked:

- Another source that is playing keeps playing, when CarPlay connects and when you go back to its page. The page shows
  CarPlay's picture (the map, say) over it, and navigation prompts still play (the other source is muted for each one).
- CarPlay takes the sound when you start playback there: with the knob on CarPlay's screen, or through Siri. MEDIA opens
  Now Playing without changing the sound.
- Picking the other source again pauses the phone's media. Playback that the phone starts by itself, or that is started
  on the phone, is paused while another source plays.
- If CarPlay was the CIC's last source, it gets the sound when it connects, as without this setting.

The row writes `keeppic.on`. An empty file of that name in `CPLSET/` on the USB stick turns it on at the install; a
stick without it turns it off.

## Troubleshooting

- **No call or Siri audio (voice connection refused):** open an issue with `CPLINSTALL.TXT` from the stick.
- **No CarPlay navigation prompts on an Asian CIC:** turn on **ASN nav prompts** in the install menu's **Config**, or put
  an empty file `apnnav.on` in `CPLSET/` on the stick before installing, then restart the CIC. This is experimental and off
  by default. It changes the CIC's navigation program in RAM only, so turning it off and restarting undoes it.

## Licence

GPL-3.0 (`LICENSE`), except `src/dsp/` (cicaalive and dspload, AAPlugin's code with our changes: PolyForm
Noncommercial 1.0.0, `src/dsp/LICENSE.md`). The third-party components are in `../NOTICE`.

## References

- [DiPlay](https://github.com/shihabal3amri/DiPlay) (GPL-3.0): CarPlay for BYD Android head units. The AirPlay
  pairing (`src/airplay/ap_pairing.c`, `ap_crypto.c`), the timing channel (`ap_ntp.c`), the audio streams
  (`ap_audio.c`), the receiver identity (`ap_identity.c`) and the local MFi authentication (`src/mfi/mfi_local.c`)
  follow its implementation.
