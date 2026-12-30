"""Join this release's temporary transport chunks within GitHub Actions.

This maintainer workflow never publishes a draft or uses an APK signing key.
Only remove matching staged chunks after verifying both final assets on GitHub.
"""
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

REPO = 'Mi6aBar/PathOfNeo-Android'
TAG = 'v1.0.1'
API = f'repos/{REPO}/releases'
VOLUMES = {'PathOfNeo-1.0.1.7z.001': (1, 60), 'PathOfNeo-1.0.1.7z.002': (2, 56)}
APK = 'PathOfNeo-Release.apk'


def gh(*args, file=None):
    for attempt in range(5):
        if file:
            file.seek(0)
            file.truncate()
        result = subprocess.run(['gh', *args], stdout=file or subprocess.PIPE)
        if not result.returncode:
            return result.stdout
        if attempt == 4:
            result.check_returncode()
        time.sleep(3 * (attempt + 1))


def checksum(path):
    with open(path, 'rb') as src:
        sha = hashlib.sha256()
        while block := src.read(4 << 20):
            sha.update(block)
    return sha.hexdigest()


def assets(draft):
    info = json.loads(gh('api', f'{API}/{draft}'))
    if not info['draft'] or info['tag_name'] != TAG:
        raise RuntimeError('Expected the matching unpublished draft')
    pages = json.loads(gh('api', '--paginate', '--slurp', f'{API}/{draft}/assets?per_page=100'))
    return {entry['name']: entry for page in pages for entry in page}


def fetch(entry):
    name = entry['name']
    if Path(name).name != name or entry['state'] != 'uploaded':
        raise ValueError('Invalid staging entry')
    with open(name, 'xb') as f:
        gh('api', f"{API}/assets/{entry['id']}", '-H', 'Accept: application/octet-stream', file=f)
    if 'sha256:' + checksum(name) != entry['digest']:
        raise ValueError('Download checksum mismatch: ' + name)
    return name


def verified(entry, expected):
    return entry and entry['state'] == 'uploaded' and entry.get('digest') == 'sha256:' + expected


def main():
    if os.environ.get('GITHUB_REPOSITORY') != REPO or os.environ.get('GITHUB_ACTIONS') != 'true':
        raise SystemExit('Use the manual GitHub workflow')
    draft = json.loads(gh('release', 'view', TAG, '-R', REPO, '--json', 'databaseId'))['databaseId']
    sums = {name: h for h, name in (line.split() for line in Path('SHA256SUMS.txt').read_text().splitlines())}
    existing = assets(draft)
    staged = {}
    for volume, (number, count) in VOLUMES.items():
        names = [f'v101-{number}-{i:03}.part' for i in range(count)]
        staged.update({n: existing[n] for n in names if n in existing})
        if verified(existing.get(volume), sums[volume]):
            fetch(existing[volume])
        else:
            if volume in existing:
                raise RuntimeError('An unexpected file already exists: ' + volume)
            inputs = [existing[n] for n in names]
            with concurrent.futures.ThreadPoolExecutor(5) as pool, open(volume, 'xb') as out:
                for part in pool.map(fetch, inputs):
                    with open(part, 'rb') as src:
                        shutil.copyfileobj(src, out, length=4 << 20)
        if checksum(volume) != sums[volume]:
            raise RuntimeError('Volume checksum mismatch: ' + volume)
        print('Verified', volume, flush=True)
    subprocess.run([shutil.which('7zz') or '7z', 'x', '-y', next(iter(VOLUMES)), APK], check=True)
    if checksum(APK) != sums[APK]:
        raise RuntimeError('APK checksum mismatch')
    print('APK verified', sums[APK], flush=True)
    for name in VOLUMES:
        if name not in existing:
            subprocess.run(['gh', 'release', 'upload', TAG, name, '-R', REPO], check=True)
    live = assets(draft)
    if not all(verified(live.get(n), sums[n]) for n in VOLUMES):
        raise RuntimeError('Remote verification failed. Preserving staging files.')
    for name, entry in staged.items():
        if live.get(name, {}).get('id') == entry['id'] and verified(live[name], checksum(name) if Path(name).exists() else entry['digest'].split(':')[-1]):
            gh('api', '-X', 'DELETE', f"{API}/assets/{entry['id']}")
            time.sleep(1)
    print('Both volumes verified and ready for publication.')


if __name__ == '__main__':
    main()
