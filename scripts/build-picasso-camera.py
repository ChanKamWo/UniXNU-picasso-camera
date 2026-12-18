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
    camss_src = root / 'kits/picasso/PicassoCameraCamss.cpp'
    extra_inc = [
        '-I', str(root / 'kits/picasso'),
        '-I', str(root / 'drivers/PicassoCamera'),
        '-I', str(root / 'drivers/NativeAdrenoPicasso'),
        '-mgeneral-regs-only',
    ]

    objects = []
    for src in (flash_src, camss_src):
        obj = out / (src.stem + '.o')
        platform.run(platform.compile_command(record, src, obj, root) + extra_inc,
                     obj.with_suffix('.compile.log'), record['directory'])
        objects.append(obj)

    svc_obj = out / 'PicassoCameraService.o'
    svc_late = out / 'PicassoCameraService.late.o'
    platform.run(platform.compile_command(record, service_src, svc_obj, root) + extra_inc,
                 svc_obj.with_suffix('.compile.log'), record['directory'])
    platform.make_late(svc_obj, svc_late, native, objcopy, '__GLOBAL__sub_I_' + service_src.name)
    objects.append(svc_late)

    cam_headers = [
        root / 'drivers/PicassoCamera' / name for name in (
            'PicassoCameraRegs.h',
            'PicassoCameraSmmu.h',
            'PicassoCameraTlmmCore.h',
            'PicassoCameraClocksCore.h',
            'PicassoCameraCciCore.h',
            'PicassoCameraTransport.h',
            'PicassoCameraPower.h',
            'PicassoCameraCsiphy.h',
            'PicassoCameraVfe.h',
            'PicassoCameraSensors.h',
        )
    ]
    tracked = [
        flash_src,
        service_src,
        camss_src,
        root / 'kits/picasso/PicassoFlashCore.h',
        root / 'kits/picasso/PicassoFlash.h',
        root / 'kits/picasso/PicassoCameraBackend.h',
        root / 'scripts/build-picasso-camera.py',
    ] + cam_headers
    return objects, tracked
