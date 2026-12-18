#!/usr/bin/env python3
"""Build the Picasso camera/flash kernel objects into the qualified late archive."""
from pathlib import Path
import shutil


def build(root, platform, native, record, out):
    root = Path(root)
    objcopy = shutil.which('llvm-objcopy')
    if not objcopy:
        raise RuntimeError('llvm-objcopy required')

    flash_src = root / 'kits/picasso/PicassoFlash.cpp'
    service_src = root / 'kits/picasso/PicassoCameraService.cpp'
    extra_inc = ['-I', str(root / 'kits/picasso'), '-I', str(root / 'drivers/PicassoCamera'), '-mgeneral-regs-only']

    objects = []
    flash_obj = out / 'PicassoFlash.o'
    platform.run(platform.compile_command(record, flash_src, flash_obj, root) + extra_inc,
                 flash_obj.with_suffix('.compile.log'), record['directory'])
    objects.append(flash_obj)

    svc_obj = out / 'PicassoCameraService.o'
    svc_late = out / 'PicassoCameraService.late.o'
    platform.run(platform.compile_command(record, service_src, svc_obj, root) + extra_inc,
                 svc_obj.with_suffix('.compile.log'), record['directory'])
    platform.make_late(svc_obj, svc_late, native, objcopy, '__GLOBAL__sub_I_' + service_src.name)
    objects.append(svc_late)

    tracked = [
        flash_src,
        service_src,
        root / 'kits/picasso/PicassoFlashCore.h',
        root / 'kits/picasso/PicassoFlash.h',
        root / 'drivers/PicassoCamera/PicassoCameraRegs.h',
        root / 'drivers/PicassoCamera/PicassoCameraTransport.h',
        root / 'scripts/build-picasso-camera.py',
    ]
    return objects, tracked
