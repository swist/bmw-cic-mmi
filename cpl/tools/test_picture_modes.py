#!/usr/bin/env python3
"""Host test of the picture modes (cpl/src/common/cpl_picture.h): the DSP's widening against its definition, tvofree's pace,
the plan by DSP image and by picture.txt, and the video route with the stretch, its fallbacks and the default mode (test_picture_modes.c).

Usage:  python3 cpl/tools/test_picture_modes.py            (needs a C compiler: CC, else cc)
        python3 cpl/tools/test_picture_modes.py render W H IN OUT
            IN: a packed Cb Y Cr Y 4:2:2 picture of 1280x480, 840x320 or 640x240; OUT: 1280x480, as the screen shows it
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HERE = ROOT / 'tools'

CASES = [('hup',), ('vwait',), ('plan',), ('choice',), ('default',), ('stretch', '1'), ('stretch', '2'),
         *((('small', m, why)) for m in '12' for why in '01234'), ('mirror',)]


def main():
    with tempfile.TemporaryDirectory() as d:
        exe = Path(d) / 'test'
        subprocess.run([os.environ.get('CC', 'cc'), '-O1', '-g', '-w', '-D_GNU_SOURCE', '-I' + str(ROOT / 'src'),
                        '-I' + str(ROOT / 'src/cic'), '-I' + str(ROOT / 'src/common'), '-I' + str(ROOT.parent / 'com/c64avc'),
                        str(HERE / 'test_picture_modes.c'), str(ROOT / 'src/cic/statbox.c'), '-o', str(exe), '-lpthread', '-lm', '-ldl'], check=True)
        if sys.argv[1:2] == ['render']:
            args = sys.argv[2:4] + [os.path.abspath(p) for p in sys.argv[4:]]
            raise SystemExit(subprocess.run([exe, 'render', *args], cwd=d).returncode)

        def run(*case):
            r = subprocess.run([exe, *case], cwd=d, capture_output=True, text=True)
            print(('ok    ' if r.returncode == 0 else 'FAILED') + ' ' + ' '.join(case), r.stdout.strip(), flush=True)
            return r.returncode == 0

        def fresh():                       # a restart of the CIC: its RAM is gone, its disk is not
            (Path(d) / 'quad.state').unlink(missing_ok=True)

        good = []
        for case in CASES:
            fresh()
            (Path(d) / 'dsp.img').unlink(missing_ok=True)
            good.append(run(*case))
        fresh()
        good.append(run('hang_early'))
        (Path(d) / 'quad.mark').unlink(missing_ok=True)
        for case in (('hang',), ('after_hang', '1'), ('after_hang', '2')):
            fresh()
            good.append(run(*case))
    raise SystemExit(0 if all(good) else 1)


if __name__ == '__main__':
    main()
