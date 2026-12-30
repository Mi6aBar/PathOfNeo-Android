"""Read actual game SurfaceView presentation timestamps via Android SurfaceFlinger."""
import os, re, statistics, subprocess, sys, time, shutil
from pathlib import Path
sdk = Path(os.environ.get("ANDROID_HOME",Path(os.environ.get("LOCALAPPDATA","."))/"Android/Sdk"))
adb=[shutil.which("adb") or str(sdk/"platform-tools/adb.exe")]
if len(sys.argv)>2: adb+=["-s",sys.argv[2]]

def device(cmd):
    return subprocess.check_output(adb+["shell",cmd],text=True,encoding="utf-8",errors="replace")

layers=device("dumpsys SurfaceFlinger --list")
layer=re.findall(r"([a-fA-F0-9]+ SurfaceView\[com\.winlator\.neo(?:\.release)?/com\.winlator\.cmod\.XServerDisplayActivity\]\(BLAST\)#\d+)",layers)
if not layer: raise SystemExit("Game surface not found")
layer=layer[-1]
def read():
    result=device('dumpsys SurfaceFlinger --latency "'+layer+'"')
    return {int(a[1]) for row in result.splitlines() if len(a:=row.split())==3 and a[1].isdigit() and 0<int(a[1])<2**62}

start=max(read(),default=0)
frames=set()
until=time.monotonic()+float(sys.argv[1] if len(sys.argv)>1 else 10)
while time.monotonic()<until:
    time.sleep(.42)
    frames.update(t for t in read() if t>start)
frames=sorted(frames)
if len(frames)<3: raise SystemExit("Not enough frames")
times=sorted((b-a)/1e6 for a,b in zip(frames,frames[1:]))
print("SurfaceView: %.1f FPS, %d intervals over %.2f sec, median %.2f ms, p95 %.2f ms, max %.2f ms"
      %(1000/statistics.mean(times),len(times),sum(times)/1000,statistics.median(times),times[int(.95*len(times))],max(times)))
