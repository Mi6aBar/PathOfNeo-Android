"""Import the compatible ARM64 runtime. No game files are packaged."""
import hashlib
from pathlib import Path
import sys
import zipfile

VERSION = "https://github.com/coffincolors/winlator/releases/download/cmod_v13.1/Winlator-Cmod-v13.1.1.apk"
SHA256 = "a106e46f3da92263df269fcd1e2b4712b3a35f89e0aaa202e2b6821ab64a1fda"
LIBS = {"libSDL2.so","libopenxr_loader.so","libwinlator.so","libevshim.so","libpatchelf.so"}
SELECT = {
    "graphics_driver": {"extra_libs.tzst", "wrapper-v2.tzst", "wrapper.tzst"},
    "dxwrapper": {"dxvk-2.4.1.tzst","dxvk-1.10.3.tzst","d8vk-1.0.tzst"},
    "contents": set(),
    "ddrawrapper": {"nglide.tzst"},
    "box86_64": {"rcfiles"},
    "fexcore": {"fexcore-2507.tzst"},
    "wowbox64": {"wowbox64-0.3.7.tzst"},
}
dest = Path(__file__).resolve().parents[1] / "app" / "runtime"
if len(sys.argv)!=2:
    raise SystemExit("Pass the local path of the original APK from " + VERSION)
apk = Path(sys.argv[1])
with apk.open("rb") as f:
    h = hashlib.sha256()
    for b in iter(lambda: f.read(1024*1024),b""):
        h.update(b)
    if h.hexdigest()!=SHA256:
        raise SystemExit("Wrong runtime file or version. Expected "+SHA256)
with zipfile.ZipFile(apk) as z:
    for info in z.infolist():
        parts = info.filename.split("/")
        if info.is_dir(): continue
        if parts[0]=="assets":
            if parts[1]=="dexopt" or info.filename.endswith(".mp3") or parts[1].startswith("proton-9.0-x86_64"): continue
            if parts[1] in SELECT and parts[2] not in SELECT[parts[1]]: continue
        elif parts[:2]!=["lib","arm64-v8a"] or parts[-1] not in LIBS: continue
        z.extract(info,dest)
print("Runtime verified and imported into",dest)
