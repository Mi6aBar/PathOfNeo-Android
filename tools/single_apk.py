"""Build the personal, offline APK from the Gradle app and GameData.tar."""
import argparse
import hashlib
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tarfile
import tempfile
import zipfile

import zstandard

PART = 256 << 20
BLOCK = 4 << 20


def digest(stream):
    sha = hashlib.sha256()
    while block := stream.read(BLOCK):
        sha.update(block)
    return sha.hexdigest()


def check_payload(path, archive, expected):
    if not path.exists():
        codec = zstandard.ZstdCompressor(level=10, threads=5, write_checksum=True)
        with archive.open('rb') as raw, path.open('xb') as packed:
            codec.copy_stream(raw, packed, size=archive.stat().st_size)
    with path.open('rb') as source, zstandard.ZstdDecompressor().stream_reader(source) as stream:
        if digest(stream) != expected:
            raise ValueError("Compressed stream does not match the game checksum")
    print("Verified compressed data:", path.stat().st_size, flush=True)


def put(z, name, size, source):
    info = zipfile.ZipInfo('assets/neo-data/'+name)
    info.file_size = size
    # Keep stored Android assets aligned without changing the Gradle ZIP entries.
    padding = -(z.start_dir+30+len(info.filename)) % 4
    if padding:
        info.extra = struct.pack('<HH', 0xcafe, padding) + bytes(padding)
    with z.open(info, 'w') as asset:
        while size:
            block = source.read(min(size, BLOCK))
            if not block:
                raise EOFError(name)
            asset.write(block)
            size -= len(block)


def bundle(base, output, payload, metadata, *, release=False):
    import io
    # Standard ZIP has unsigned 32-bit offsets. Python defaults to signed 31-bit.
    # Keep every entry small, and never emit ZIP64 records in an APK.
    if base.stat().st_size + payload.stat().st_size + (4 << 20) >= 0xffffffff:
        raise ValueError("Payload does not fit in a classic ZIP")
    shutil.copyfile(base, output)
    old_limit = zipfile.ZIP64_LIMIT
    zipfile.ZIP64_LIMIT = 0xfffffffe
    try:
        with zipfile.ZipFile(output, 'a', allowZip64=False) as z:
            if any(name.startswith('assets/neo-data/') or name.endswith(('.RSA', '.DSA', '.SF'))
                   for name in z.namelist()):
                raise ValueError("Expected the plain Gradle APK without game data or v1 signatures")
            # Release is unsigned. Debug and packCheck have a v2 signing block to strip.
            z.fp.seek(z.start_dir-24)
            length, magic = struct.unpack('<Q16s', z.fp.read(24))
            if release:
                if magic == b'APK Sig Block 42':
                    raise ValueError("Expected unsigned release APK")
            else:
                if magic != b'APK Sig Block 42' or length+8 > z.start_dir:
                    raise ValueError("Missing APK signing block")
                z.start_dir -= length+8
                z.fp.seek(z.start_dir)
                if struct.unpack('<Q', z.fp.read(8))[0] != length:
                    raise ValueError("Incorrect APK signing block")
            put(z, 'game.properties', len(metadata), io.BytesIO(metadata))
            size = payload.stat().st_size
            with payload.open('rb') as source:
                for i, offset in enumerate(range(0, size, PART)):
                    put(z, str(i)+'.zst', min(PART, size-offset), source)
    finally:
        zipfile.ZIP64_LIMIT = old_limit


def signing_config(args):
    if not args.release:
        return Path.home()/'.android/debug.keystore', 'androiddebugkey', 'android', 'android'
    # Read a local UTF-8 key.properties (one key=value per line, absolute storeFile).
    # Never copy the file or place passwords in argv, Gradle or the APK.
    props = {}
    for line in args.signing_properties.read_text(encoding='utf-8-sig').splitlines():
        key, sep, value = line.partition('=')
        if sep:
            props[key.strip()] = value.strip()
    if not all(props.get(k) for k in ('storeFile','keyAlias','storePassword','keyPassword')):
        raise ValueError('Incomplete signing properties')
    if not args.keystore.samefile(Path(props['storeFile'])):
        raise ValueError('Signing properties refer to another keystore')
    return args.keystore, props['keyAlias'], props['storePassword'], props['keyPassword']


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--check-build', action='store_true', help='Build the isolated instrumentation variant')
    modes.add_argument('--release', action='store_true', help='Use the unsigned optimized Gradle release')
    parser.add_argument('--signing-properties', type=Path)
    parser.add_argument('--keystore', type=Path)
    parser.add_argument('--cache', type=Path, default=root/'work/neo-game.zst')
    parser.add_argument('--data', type=Path, default=root/'Android-port/GameData.tar')
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    sdk = Path(os.environ.get('ANDROID_HOME', Path(os.environ.get('LOCALAPPDATA', '.'))/'Android/Sdk'))
    build = sdk/'build-tools/36.0.0'
    base = root/'app/build/outputs/apk'
    if args.release:
        if not (args.signing_properties and args.keystore):
            parser.error('--release requires --signing-properties and --keystore')
        base /= 'release/app-release-unsigned.apk'
        output = root/'Android-port/PathOfNeo-Release.apk'
    elif args.signing_properties or args.keystore:
        parser.error('Custom signing is only available for --release')
    elif args.check_build:
        base /= 'packCheck/app-packCheck.apk'
        output = root/'work/Neo-PackCheck.apk'
    else:
        base /= 'debug/app-debug.apk'
        output = root/'Android-port/PathOfNeo-Full.apk'
    output = args.out or output
    output.parent.mkdir(exist_ok=True, parents=True)
    args.cache.parent.mkdir(exist_ok=True, parents=True)
    if not base.is_file():
        parser.error('Assemble the base APK first: '+str(base))
    ks, alias, store_pass, key_pass = signing_config(args)
    signing_env = dict(os.environ, NEO_STORE_PASS=store_pass, NEO_KEY_PASS=key_pass)
    cert = subprocess.run(['keytool','-exportcert','-keystore',ks,'-alias',alias,
                           '-storepass:env','NEO_STORE_PASS'], env=signing_env,
                          stdout=subprocess.PIPE, check=True).stdout
    expected_cert = hashlib.sha256(cert).hexdigest()
    if args.release:
        aapt = build/('aapt2.exe' if os.name == 'nt' else 'aapt2')
        badge = subprocess.check_output([aapt,'dump','badging',base])
        if (b"package: name='com.winlator.neo.release'" not in badge or
                b'application-debuggable' in badge or b'application-testOnly' in badge or
                expected_cert == '36c1cb0754ae37e07e69581e0e8ced624e50463ca8da39765a1d7bb746d0f3d3'):
            raise ValueError('Unexpected release manifest or debug certificate')
    expected = args.data.with_suffix('.sha256').read_text(encoding='ascii').split()[0]
    with tarfile.open(args.data, 'r:') as tar:
        entries = tar.getmembers()
        if any(not (m.isfile() or m.isdir()) or m.name.startswith('/') or '..' in m.name.split('/')
               or '\\' in m.name or m.name.split('/')[0].lower() in ('saved', 'saves') for m in entries):
            raise ValueError("Unexpected game archive contents")
        total = sum(m.size for m in entries)
    check_payload(args.cache, args.data, expected)
    parts = math.ceil(args.cache.stat().st_size/PART)
    metadata = f'bytes={total}\nentries={len(entries)}\nparts={parts}\nsha256={expected}\n'.encode('ascii')
    signer = ['java','-Xmx768m','-jar',str(build/'lib/apksigner.jar')]
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        unsigned = Path(tmp)/'unsigned.apk'
        signed = Path(tmp)/'signed.apk'
        bundle(base, unsigned, args.cache, metadata, release=args.release)
        print("Signing", unsigned.stat().st_size, "bytes", flush=True)
        subprocess.run(signer+['sign','--ks',ks,
                       '--ks-key-alias',alias,'--ks-pass','env:NEO_STORE_PASS','--key-pass','env:NEO_KEY_PASS',
                       '--v1-signing-enabled','false','--v2-signing-enabled','true',
                       '--v3-signing-enabled',str(args.release).lower(),'--v4-signing-enabled','false',
                       '--out',signed,unsigned], check=True, env=signing_env)
        verification = subprocess.check_output(signer+['verify','--verbose','--print-certs',signed])
        if b'certificate SHA-256 digest: '+expected_cert.encode() not in verification:
            raise ValueError('The signer does not match the selected certificate')
        print('Verified signing certificate SHA-256:', expected_cert, flush=True)
        align = build/('zipalign.exe' if os.name == 'nt' else 'zipalign')
        subprocess.run([align,'-c','4',signed],check=True)
        with signed.open('rb') as f:
            sha = digest(f)
        signed.replace(output)
    output.with_suffix('.sha256').write_text(sha+'  '+output.name+'\n',encoding='ascii')
    print(output,output.stat().st_size,sha,flush=True)


if __name__ == '__main__':
    main()
