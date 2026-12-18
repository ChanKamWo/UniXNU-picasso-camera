#!/usr/bin/env python3
"""Compile and run host unit tests for drivers/PicassoCamera/* core headers."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--cc', default=shutil.which('clang++') or shutil.which('g++') or shutil.which('clang'))
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    if not args.cc:
        raise SystemExit('No host C++ compiler found')
    source = ROOT / 'scripts/tests/picasso-camera-core-host.cpp'
    runs = []
    for sanitized in (False, True):
        name = 'picasso-camera-core-host' + ('-sanitized' if sanitized else '')
        exe = out / (name + ('.exe' if os.name == 'nt' else ''))
        cmd = [args.cc, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1',
               '-I', str(ROOT / 'drivers/PicassoCamera'), str(source), '-o', str(exe)]
        if sanitized:
            cmd += ['-fsanitize=address' if os.name == 'nt' else '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
        comp = subprocess.run(cmd, capture_output=True, text=True)
        (out / (name + '.compile.log')).write_text(comp.stdout + comp.stderr)
        if comp.returncode:
            raise RuntimeError(comp.stdout + comp.stderr)
        run = subprocess.run([str(exe)], capture_output=True, text=True)
        (out / (name + '.run.log')).write_text(run.stdout + run.stderr)
        if run.returncode:
            raise RuntimeError(run.stdout + run.stderr)
        runs.append(dict(name=name, passed=True, output=run.stdout.strip()))
    inputs = [ROOT / 'drivers/PicassoCamera' / n for n in (
        'PicassoCameraRegs.h', 'PicassoCameraSmmu.h', 'PicassoCameraTlmmCore.h',
        'PicassoCameraClocksCore.h', 'PicassoCameraCciCore.h', 'PicassoCameraTransport.h',
        'PicassoCameraPower.h', 'PicassoCameraCsiphy.h', 'PicassoCameraVfe.h',
        'PicassoCameraSensors.h')] + [source, Path(__file__)]
    (out / 'results.json').write_text(json.dumps(dict(
        passed=True, scope=__doc__, hardware_tested=False, runs=runs,
        inputs={str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs},
    ), indent=2) + '\n')
    print(runs[-1]['output'])


if __name__ == '__main__':
    main()
