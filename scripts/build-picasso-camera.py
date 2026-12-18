#!/usr/bin/env python3
"""Build the Picasso camera/flash kernel objects into the qualified late archive."""
from pathlib import Path


def build(root, platform, record, out):
    root = Path(root)
    sources = [root / 'kits/picasso/PicassoFlash.cpp']
    objects = []
    for source in sources:
        obj = out / (source.stem + '.o')
        cmd = platform.compile_command(record, source, obj, root)
        cmd += ['-I', str(root / 'kits/picasso'), '-mgeneral-regs-only']
        platform.run(cmd, obj.with_suffix('.compile.log'), record['directory'])
        objects.append(obj)
    tracked = sources + [
        root / 'kits/picasso/PicassoFlashCore.h',
        root / 'kits/picasso/PicassoFlash.h',
        root / 'scripts/build-picasso-camera.py',
    ]
    return objects, tracked
