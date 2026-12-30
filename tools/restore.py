"""Recreate the ignored build inputs from the matching, verified release APK."""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import shutil
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
CHUNK = 4 << 20
LIBS = {"libSDL2.so", "libopenxr_loader.so", "libwinlator.so", "libevshim.so", "libpatchelf.so"}


def digest(stream):
    h = sha256()
    while block := stream.read(CHUNK):
        h.update(block)
    return h.hexdigest()


def restore(apk, runtime_only):
    expected = {name: h for h, name in (line.split() for line in
                (ROOT / 'SHA256SUMS.txt').read_text(encoding='ascii').splitlines())}
    runtime = ROOT / 'app/runtime'
    timing = ROOT / 'timing/assets/neo-timing.asi'
    data = ROOT / 'Android-port/GameData.tar'
    packed = ROOT / 'work/neo-game.zst'
    targets = [runtime, timing]
    if not runtime_only:
        import zstandard
        targets += [data, packed, data.with_suffix('.sha256')]
    for path in targets:
        if path.exists() or path.is_symlink():
            raise SystemExit(f'Existing build input: {path}. Start with a clean checkout.')
    with apk.open('rb') as raw, tempfile.TemporaryDirectory(dir=ROOT) as folder:
        if digest(raw) != expected['PathOfNeo-Release.apk']:
            raise SystemExit('APK does not match the SHA-256 for this checkout')
        print('APK verified. Recovering build inputs...', flush=True)
        tmp = Path(folder)
        with zipfile.ZipFile(raw) as z:
            for name in z.namelist():
                if name.endswith('/') or name.startswith(('assets/neo-data/', 'assets/dexopt/')):
                    continue
                if name == 'assets/neo-timing.asi':
                    dest = tmp / timing.relative_to(ROOT)
                elif name.startswith('assets/') or (
                        name.startswith('lib/arm64-v8a/') and Path(name).name in LIBS):
                    dest = tmp / runtime.relative_to(ROOT) / name
                else:
                    continue
                if not dest.resolve().is_relative_to(tmp.resolve()):
                    raise ValueError('Unsafe asset path')
                dest.parent.mkdir(parents=True, exist_ok=True)
                with z.open(name) as src, dest.open('xb') as dst:
                    shutil.copyfileobj(src, dst, CHUNK)
            if not runtime_only:
                index = dict(line.split('=', 1) for line in
                             z.read('assets/neo-data/game.properties').decode('ascii').splitlines())
                cache = tmp / packed.relative_to(ROOT)
                cache.parent.mkdir()
                with cache.open('xb') as dst:
                    for i in range(int(index['parts'])):
                        with z.open(f'assets/neo-data/{i}.zst') as src:
                            shutil.copyfileobj(src, dst, CHUNK)
                tar = tmp / data.relative_to(ROOT)
                tar.parent.mkdir()
                h = sha256()
                with cache.open('rb') as src, zstandard.ZstdDecompressor().stream_reader(src) as stream, tar.open('xb') as dst:
                    while block := stream.read(CHUNK):
                        h.update(block)
                        dst.write(block)
                if h.hexdigest() != index['sha256']:
                    raise ValueError('GameData.tar checksum mismatch')
                tar.with_suffix('.sha256').write_text(h.hexdigest()+'  GameData.tar\n', encoding='ascii')
        for path in targets:
            path.parent.mkdir(parents=True, exist_ok=True)
            (tmp / path.relative_to(ROOT)).rename(path)
    print('Build inputs ready.')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('apk', type=Path)
    parser.add_argument('--runtime-only', action='store_true', help='Skip game data and Zstandard cache')
    args = parser.parse_args()
    restore(args.apk, args.runtime_only)
