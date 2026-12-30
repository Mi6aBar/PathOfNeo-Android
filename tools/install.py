"""Install/update the local APK and import a user-supplied game directory once."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import uuid

PACKAGE = "com.winlator.neo"
parser = argparse.ArgumentParser(description=__doc__)
base = Path(__file__).resolve().parent
parser.add_argument("apk", nargs="?", type=Path, default=base/"PathOfNeo.apk")
parser.add_argument("--game", type=Path, help="Local game folder with Levels, Movies etc.")
parser.add_argument("--exe", type=Path, help="User's working standalone Matrix3.exe (default: in --game)")
parser.add_argument("--mods", type=Path, help="Directory with dinput8.dll and scripts/ (default: --game)")
parser.add_argument("--bundle", type=Path, help="Private GameData.tar next to its .sha256 checksum")
parser.add_argument("--verify", action="store_true", help="Check distribution files without touching a phone")
parser.add_argument("--apk-only",action="store_true",help="Update without importing data")
parser.add_argument("--serial", help="adb device serial, if more than one device")
args = parser.parse_args()
fallback = Path(os.environ.get("LOCALAPPDATA","."))/"Android/Sdk"
sdk = Path(os.environ.get("ANDROID_HOME",fallback))
adb = [shutil.which("adb") or str(sdk/"platform-tools/adb.exe")]
if args.serial:
    adb += ["-s",args.serial]

def run(*cmd):
    subprocess.run(adb+list(map(str,cmd)),check=True)

def shell(command):
    return subprocess.check_output(adb+["shell",command],text=True).strip()

if not args.apk.is_file():
    parser.error("APK file not found")
if not args.game and not args.apk_only and not args.bundle:
    args.bundle = args.apk.parent/"GameData.tar"
if sum(map(bool,[args.game,args.bundle,args.apk_only]))!=1:
    parser.error("Choose either --game, --bundle or --apk-only")
include = "actors common Levels Movies Particles Shaders sound FileParser.dll eax.dll MatrixConfig.INI".split()
mods = ["dinput8.dll","scripts/TheMatrixPathOfNeo.WidescreenFix.asi"]
if args.game:
    exe = args.exe or args.game/"Matrix3.exe"
    moddir = args.mods or args.game
    if not all((moddir/f).is_file() for f in mods):
        parser.error("Missing widescreen fix files in --mods")
    if not exe.is_file() or any(not (args.game/name).exists() for name in include):
        parser.error("Incomplete game folder or missing EXE")
    if exe.stat().st_size==53248:
        parser.error("Disc launcher needs a Windows driver. Supply an existing standalone game executable.")
def verify(path):
    sha = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda:f.read(4*1024*1024),b""):
            sha.update(block)
    if sha.hexdigest()!=path.with_suffix(".sha256").read_text(encoding="ascii").split()[0]:
        raise SystemExit("File checksum mismatch: "+path.name)
    print("Verified",path.name)

def verify_data(path):
    verify(path)
    names=set()
    with tarfile.open(path,"r:") as archive:
        for item in archive:
            parts=item.name.split("/")
            if (not (item.isfile() or item.isdir()) or parts[0] not in include+["scripts","Matrix3.exe","dinput8.dll"]
                or any(p in ("",".","..") for p in parts) or "\\" in item.name or item.name in names):
                raise SystemExit("Unexpected entry: "+item.name)
            names.add(item.name)
    if not set(include+mods+["Matrix3.exe"]).issubset(names):
        raise SystemExit("Missing game files")
    print("Game archive:",len(names),"entries")

def import_game(bundle):
    ident = uuid.uuid4().hex
    target = "/data/local/tmp/neo-"+ident+".tar"
    staging = "files/games/import-"+ident
    try:
        run("push","-Z",bundle,target)
        run("shell",f"run-as {PACKAGE} mkdir -p {staging}/saved {staging}/SAVES")
        run("shell",f"run-as {PACKAGE} tar -C {staging} -xf - < {target}")
        run("shell",f"run-as {PACKAGE} sh -c 'test ! -e files/games/Neo && mv {staging} files/games/Neo'")
    finally:
        run("shell","rm","-f",target)
        run("shell",f"run-as {PACKAGE} rm -rf {staging}")

if args.apk.with_suffix(".sha256").exists():
    verify(args.apk)
if args.verify:
    if args.bundle: verify_data(args.bundle)
    raise SystemExit(0)
run("install","-r",args.apk)
if not args.apk_only:
    probe = shell(f"run-as {PACKAGE} sh -c 'if [ -e files/games/Neo ]; then echo exists; else echo new; fi'")
    if probe=="exists":
        print("APK updated. Existing game and saves were left intact.")
    elif probe!="new":
        raise SystemExit("Cannot check existing game, no data changed")
    elif args.bundle:
        verify_data(args.bundle)
        import_game(args.bundle)
    else:
        with tempfile.TemporaryDirectory(dir=args.apk.resolve().parent) as tmp:
            bundle = Path(tmp)/"data.tar"
            with tarfile.open(bundle,"w",format=tarfile.USTAR_FORMAT,dereference=True) as tar:
                for name in include:
                    tar.add(args.game/name,arcname=name)
                tar.add(exe,arcname="Matrix3.exe")
                for name in mods:
                    tar.add(moddir/name,arcname=name)
            import_game(bundle)
run("shell","am","start","-n",PACKAGE+"/com.winlator.cmod.MainActivity")
