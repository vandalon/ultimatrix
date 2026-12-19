#!/usr/bin/env python3
"""Package current-mode application images and signed manifests for the clock's server."""
import argparse
import glob
import hashlib
import json
import os
import sys
import time
from pathlib import Path
try:
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
except ImportError:
    # The python3 on the PATH may lack (or have a broken) cryptography: run again under one that has it
    here = Path(__file__).resolve().parents[2]
    candidates = sorted(glob.glob(str(here / '.tools/espressif/python_env/idf*_env/bin/python'))) + ['/usr/bin/python3']
    for python in candidates:
        if python != sys.executable and os.access(python, os.X_OK) and os.environ.get('UM_PACKAGE_REEXEC') != python:
            os.environ['UM_PACKAGE_REEXEC'] = python
            os.execv(python, [python] + sys.argv)
    raise SystemExit('Needs a Python with the cryptography package (pip install cryptography)')

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--out', type=Path, default=root / 'dist/firmware')
parser.add_argument('modes', nargs='*', help='only these modes (default: every mode that is built)')
parser.add_argument('--flat', action='store_true', help='GitHub release layout: <mode>-<file> in one directory')
args = parser.parse_args()
key = serialization.load_pem_private_key((root / '.tools/update-signing.pem').read_bytes(), password=None)
public = key.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)
ALL = ('home', 'football', 'f1', 'motogp', 'tetris', 'word', 'mario', 'luigi', 'pacman', 'invaders', 'pong', 'binary', 'beat', 'nba', 'mlb', 'nfl', 'radar')
unknown = [mode for mode in args.modes if mode not in ALL]
if unknown: raise SystemExit('Unknown mode: ' + ', '.join(unknown))
# Release name suffix and chip id in the image header. The classic ESP32 keeps the bare face name, which released clocks read.
# Every face and chip has a 64-row image (build/<mode>[-s3]) and a 64x32 panel image (build/<mode>[-s3]-r32, published as <mode>[-s3]-r32).
CHIPS = (('', 0), ('-s3', 9))
for mode, (suffix, chip), rows in [(m + s, (s, c), r) for m in (args.modes or ALL) for s, c in CHIPS for r in (64, 32)]:
    slug = mode if rows == 64 else mode + '-r32'
    path = root / 'firmware/build' / slug / 'ultimatrix.bin'
    if not path.is_file():
        print(f'{slug}: not built, skipped')
        continue
    image = path.read_bytes()
    if len(image) < 288 or image[0] != 0xE9 or public not in image:
        raise SystemExit(f'{slug}: rebuild with the matching update key before packaging')
    version = image[48:80].split(bytes([0]), 1)[0].decode()
    if int.from_bytes(image[12:14], 'little') != chip: raise SystemExit(f'{slug}: image is built for another chip')
    project = image[80:112].split(bytes([0]), 1)[0].decode()
    if project != 'ultimatrix': raise SystemExit(f'{slug}: not an Ultimatrix application image')
    digest = hashlib.sha256(image).hexdigest()
    name = f'ultimatrix-{digest}.bin'
    manifest = {'schema':1, 'release':int(time.time()), 'mode':mode, 'version':version, 'image':name, 'size':len(image),
                'sha256':digest, 'elfSha256':image[176:208].hex()}
    if rows != 64: manifest['rows'] = rows  # signed: a clock only installs an image for its own panel height
    data = (json.dumps(manifest, separators=(',', ':'), sort_keys=True) + '\n').encode()
    signature = key.sign(data, ec.ECDSA(hashes.SHA256()))
    target = args.out if args.flat else args.out / slug; target.mkdir(parents=True, exist_ok=True)
    prefix = f'{slug}-' if args.flat else ''
    (target / f'{prefix}{name}').write_bytes(image)
    (target / f'{prefix}manifest.json').write_bytes(data)
    (target / f'{prefix}manifest.sig').write_bytes(signature)
    print(f'{slug}: packaged {version}, {len(image)} bytes')
