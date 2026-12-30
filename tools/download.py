"""Download and verify the two public volumes, or use local copies. Python 3.10+."""
import argparse
import hashlib
import os
from pathlib import Path
import tempfile
import urllib.request

VERSION = '1.0.1'
BASE = f'https://github.com/Mi6aBar/PathOfNeo-Android/releases/download/v{VERSION}/'
APK = 'PathOfNeo-Release.apk'
APK_SIZE = 3862708488
# This release contains exactly one uncompressed file in a 7-Zip Copy stream.
# Other archives need a general 7z reader, not this fixed-layout downloader.
HEADER_SIZE = 32
PARTS = [
    ('PathOfNeo-1.0.1.7z.001', 1992294400, '3961688e13346bfaf8ecd1eeb9ef605c10e708cca9d4f03471bbb36bcb4f8e99'),
    ('PathOfNeo-1.0.1.7z.002', 1870414226, '9e0d4fe0c79596ae85e67cabeb61354154cec716e2050acf854fa3f8ff651cd1'),
]
APK_SHA256 = '24737785b93e3fe9c08f0ad69df306453e29d7dece86558024b6b6bcecd82e28'


def get_apk(dest, parts):
    dest.mkdir(parents=True, exist_ok=True)
    target = dest / APK
    if target.exists() or target.is_symlink():
        raise SystemExit(f'{target} already exists. Choose a different --out directory.')
    result = hashlib.sha256()
    offset = 0
    with tempfile.TemporaryDirectory(dir=dest) as folder:
        temporary = Path(folder) / APK
        with temporary.open('xb') as out:
            for name, size, expected in PARTS:
                print(f'Reading {name} ...', flush=True)
                h = hashlib.sha256()
                count = 0
                with ((parts / name).open('rb') if parts else urllib.request.urlopen(BASE + name, timeout=120)) as src:
                    while block := src.read(4 << 20):
                        count += len(block)
                        if count > size:
                            raise SystemExit(f'Unexpected file size for {name}')
                        h.update(block)
                        begin = max(0, HEADER_SIZE - offset)
                        end = max(0, HEADER_SIZE + APK_SIZE - offset)
                        payload = block[begin:end]
                        out.write(payload)
                        result.update(payload)
                        offset += len(block)
                        print(f'\r{count * 100 // size:3d}%', end='', flush=True)
                print()
                if count != size or h.hexdigest() != expected:
                    raise SystemExit(f'Incomplete or corrupted volume: {name}')
        if temporary.stat().st_size != APK_SIZE or result.hexdigest() != APK_SHA256:
            raise SystemExit('APK verification failed')
        if target.exists() or target.is_symlink():
            raise SystemExit('Target appeared while writing. Nothing replaced.')
        os.rename(temporary, target)
    print(f'Verified {target}  SHA-256 {APK_SHA256}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--parts', type=Path, help='Read both volumes from this folder instead of downloading')
    parser.add_argument('--out', type=Path, default=Path.cwd(), help='Output directory')
    args = parser.parse_args()
    try:
        get_apk(args.out, args.parts)
    except OSError as error:
        raise SystemExit(f'Download failed: {error}') from error
