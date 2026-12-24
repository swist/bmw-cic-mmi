# com/c64avc: the H.264 decoder blob for the CIC's DM642 DSP

c64avc is an H.264 High-profile decoder (CABAC, no B slices) for the TI DM642's plain C64x core: the
per-macroblock stages are hand-scheduled C64x assembly, the rest C89. The shim wraps it in BMW's vdd -> CAL
XDAIS/IVIDDEC decoder table, writes the pictures to the head unit's video output over PCI, and is linked with the
decoder into a position-fixed blob that dspload (cpl/src/dsp/dspload) puts into the car's DSP image.

| Path | What |
|---|---|
| `src/` | the decoder: C (the reference, cold paths, and the PC build) |
| `src/c64x/` | the decoder's hand-written C64x assembly (`.asm`), used on the DSP |
| `shim/` | the XDAIS/IVIDDEC + IDMA2 shim (`shim.c`), the video output (`rgbout.c`, `pcim.c`), the DSP clock block (`clkpub.c`), the decoder interface (`avcd.h`, `avcd_c64avc.c`), the car images' addresses (`shim_image*.h`) |
| `shim/c64x/` | 4:2:0 -> 4:2:2 packing (`yuvpack`), the Wide-mode horizontal scaler (`hscale`), the few libc functions the blob needs, the C64x intrinsics modelled in C for the PC (`c6x_host.h`) |
| `shim/blob/` | the blob's header and init, its link (`blob_c64avc.cmd`) and hex6x command files |
| `scripts/` | the blob's build (`dsp_build.sh`, below), its big-endian copy (`wordswap.py`) and the facts dspload's image patch needs (`blob_patch.py`) |

## Building the blob

Needs the TI C6000 code generation tools **7.4.24** (the last release that targets the plain C64x) and Python 3.

```
TI_CGT=<c6000_7.4.24> IMAGE=2356132 scripts/dsp_build.sh
TI_CGT=<c6000_7.4.24> IMAGE=2363004 scripts/dsp_build.sh
TI_CGT=<c6000_7.4.24> IMAGE=2362340 scripts/dsp_build.sh
TI_CGT=<c6000_7.4.24> IMAGE=2362232 scripts/dsp_build.sh
TI_CGT=<c6000_7.4.24> IMAGE=2026684 scripts/dsp_build.sh
```

- `BUILD`: the output directory, default `build/` here (ignored by git).
- `IMAGE`: the car's DSP image the blob is linked for: 2356132 (output `$BUILD/dsp-c64avc/`), 2363004 (output
  `$BUILD/dsp-2363004-c64avc/`), 2362340 (CIC 1023C's DSP 4.01, output `$BUILD/dsp-2362340-c64avc/`), 2362232
  (CIC 1023B's DSP 3.92, output `$BUILD/dsp-2362232-c64avc/`) or 2026684 (CIC 0947B's DSP of Sep 4 2009, output
  `$BUILD/dsp-2026684-c64avc/`). Each gives `blob.bin` (what the stick carries), `blob.map`, `blob_be.bin`,
  `blob_patch.json`.
- The blob links no TI run-time library beyond the compiler's helpers: `rts_helpers.lib` is made in `$BUILD` from
  the CGT's `lib/rts6400.lib` (or give one with `RTS_HELPERS=`).
- `STOCK_IMAGE_<IMAGE>=` (or `STOCK_IMAGE=`): that image's stock `dvd_dm642.bin`, if at hand: `blob_patch.py` checks
  its facts against it.

The stick's build runs this for every image (`DSP_BUILD`, `TI_CGT`, `STOCK_IMAGE_<image>` from its environment).

## Timing the decoder in the car

`EXTRA_CFLAGS=-DC64AVC_PROF` builds a blob that also logs where the time of a picture goes, as `avc: prof` lines next
to the `avc: dk` ones (cicaalive.log, with `logs.on`), one per size class (0: < 3 KB, 1: 3-8, 2: 8-30, 3: >= 30 KB):

```
avc: prof3 n 235 kb 45 parse P rec R dbk D conv C flush F
```

Averages in microseconds per picture: `parse` CABAC and motion vectors (what the others leave of the call), `rec` motion
compensation, intra prediction and transforms, `dbk` deblocking, `conv` the 4:2:2 conversion of the rows, `flush` writing
them to SDRAM. Without the define the decoder's code is unchanged.

`-DC64AVC_PROF=2` also splits `rec` (`avc: rec` lines: waiting for the reference pixels, motion compensation, inverse
transforms, intra macroblocks) and counts the macroblocks (`avc: mb` lines: average QP x 10, intra, skipped, 16x16,
split, 8x8 transform, weighted prediction). Its extra clock reads slow the reconstruction down a little.
