#!/usr/bin/env python3
"""Build and 4K-sign H13ISP.mediacapture and picasso-cam-cli on macOS CI."""
import argparse
import hashlib
import inspect
import json
from pathlib import Path
import struct
import subprocess
import zlib

ROOT = Path(__file__).resolve().parents[1]


def xcrun(*args):
    return subprocess.check_output(['xcrun', '--sdk', 'iphoneos', *args], text=True).strip()


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def verify_4k_macho(data, expected_filetype):
    from picasso_ui_trust import library_identity
    if len(data) < 32 or struct.unpack_from('<I', data, 12)[0] != expected_filetype:
        raise ValueError(f'Unexpected Mach-O filetype (expected {expected_filetype})')
    body = inspect.getsource(library_identity).replace('kind != 6', f'kind != {expected_filetype}')
    ns = dict(library_identity.__globals__)
    exec(body, ns)
    ident = ns['library_identity'](data)
    if ident['code_page_bytes'] != 4096:
        raise RuntimeError(f'Expected 4K code slots, got {ident["code_page_bytes"]}')
    return ident


def pack_ngpuadd2(entries):
    def pad(b):
        return b + bytes(-len(b) % 8)

    body = b''
    for name, mode, data in entries:
        encoded = name.encode('utf-8') + b'\0'
        if len(encoded) > 160:
            raise ValueError(f'Addon path too long: {name}')
        compressed = zlib.compress(data, 9)
        body += struct.pack('<IIQQ', len(encoded), mode, len(data), len(compressed)) + pad(encoded) + pad(compressed)
    return b'NGPUADD2' + struct.pack('<IIQ', len(entries), 0, 24 + len(body)) + body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()

    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    sdk = xcrun('--show-sdk-path')
    clang = xcrun('-find', 'clang')

    plugin_dir = ROOT / 'package/picasso-camera-plugin'
    inc = ['-I', str(ROOT / 'drivers/PicassoCamera'), '-I', str(plugin_dir)]

    dylib_path = out / 'H13ISP.mediacapture'
    cli_path = out / 'picasso-cam-cli'

    dylib_cmd = [
        clang, '-arch', 'arm64', '-isysroot', sdk, '-miphoneos-version-min=16.0',
        '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        '-dynamiclib', '-Wl,-install_name,/System/Library/MediaCapture/H13ISP.mediacapture',
        '-Wl,-undefined,dynamic_lookup',
        *inc,
        str(plugin_dir / 'H13ISPProvider.c'),
        str(plugin_dir / 'PicassoCameraRaw10.c'),
        str(plugin_dir / 'PicassoCameraClient.c'),
        '-framework', 'CoreFoundation',
        '-framework', 'CoreMedia',
        '-framework', 'CoreVideo',
        '-framework', 'IOSurface',
        '-o', str(dylib_path),
    ]
    subprocess.run(dylib_cmd, check=True)
    subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', str(dylib_path)], check=True)

    cli_cmd = [
        clang, '-arch', 'arm64', '-isysroot', sdk, '-miphoneos-version-min=16.0',
        '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        *inc,
        str(plugin_dir / 'picasso-cam-cli.c'),
        str(plugin_dir / 'PicassoCameraRaw10.c'),
        str(plugin_dir / 'PicassoCameraClient.c'),
        '-framework', 'CoreFoundation',
        '-o', str(cli_path),
    ]
    subprocess.run(cli_cmd, check=True)
    subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', str(cli_path)], check=True)

    exports = subprocess.check_output(['nm', '-gU', str(dylib_path)], text=True)
    if '_H13ISPCaptureDeviceCreate' not in exports:
        raise RuntimeError('Missing exported _H13ISPCaptureDeviceCreate in H13ISP.mediacapture')

    dylib_bytes = dylib_path.read_bytes()
    cli_bytes = cli_path.read_bytes()
    dylib_id = verify_4k_macho(dylib_bytes, 6)
    cli_id = verify_4k_macho(cli_bytes, 2)

    entries = [
        ('mediacapture/H13ISP.mediacapture', 0o755, dylib_bytes),
        ('mediacapture/picasso-cam-cli', 0o755, cli_bytes),
    ]
    addon_path = out / 'camera.addon'
    addon_bytes = pack_ngpuadd2(entries)
    addon_path.write_bytes(addon_bytes)

    report = {
        'passed': True,
        'target': 'arm64-apple-ios16.0',
        'h13isp_mediacapture': {
            'bytes': len(dylib_bytes),
            'sha256': sha256_bytes(dylib_bytes),
            'identity': dylib_id,
        },
        'picasso_cam_cli': {
            'bytes': len(cli_bytes),
            'sha256': sha256_bytes(cli_bytes),
            'identity': cli_id,
        },
        'camera_addon': {
            'bytes': len(addon_bytes),
            'sha256': sha256_bytes(addon_bytes),
        },
    }
    (out / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(f'picasso: built H13ISP.mediacapture ({len(dylib_bytes)}B) + picasso-cam-cli ({len(cli_bytes)}B) + camera.addon ({len(addon_bytes)}B)')


if __name__ == '__main__':
    main()
