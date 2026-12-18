#!/usr/bin/env python3
"""Host verification for H13ISPProvider.c (vtables, torch, streaming, still+flash)."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    srcs = [
        str(ROOT / 'package/picasso-camera-plugin/H13ISPProvider.c'),
        str(ROOT / 'package/picasso-camera-plugin/PicassoCameraRaw10.c'),
        str(ROOT / 'scripts/tests/picasso-h13isp-host.c'),
    ]
    inc = [
        '-I', str(ROOT / 'drivers/PicassoCamera'),
        '-I', str(ROOT / 'package/picasso-camera-plugin'),
        '-I', str(ROOT / 'scripts/tests'),
    ]
    with tempfile.TemporaryDirectory() as td:
        for san in (False, True):
            exe = os.path.join(td, 'picasso-h13isp-host' + ('-asan' if san else ''))
            cmd = [
                'clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2',
                '-DPICASSO_H13ISP_HOST_TEST', '-pthread',
                *inc, *srcs, '-o', exe,
            ]
            if san:
                cmd.insert(1, '-fsanitize=address,undefined')
                cmd.insert(2, '-fno-omit-frame-pointer')
            comp = subprocess.run(cmd, capture_output=True, text=True)
            if comp.returncode != 0:
                raise RuntimeError(comp.stdout + comp.stderr)
            run = subprocess.run([exe], capture_output=True, text=True)
            if run.returncode != 0 or 'PASS: H13ISPProvider host tests' not in run.stdout:
                raise RuntimeError(run.stdout + run.stderr)
            if not san:
                print(run.stdout.strip())


if __name__ == '__main__':
    main()
