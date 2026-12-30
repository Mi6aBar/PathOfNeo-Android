"""Generate a reversible list of particle settings for the user's PC data."""
import hashlib
import re
import struct
import sys
from pathlib import Path

DEBRIS = re.compile(rb"chunk|debris|shard|walldust|pillardust|lobbydust|rubble|fracture|splinter|destroy.*dust|glass.*break|destr.*dust|brick",re.I)

def patch(raw):
    count, = struct.unpack_from("<I",raw)
    if not 0 < count <= (len(raw)-4)//4:
        return []
    start = 4+4*count
    offsets = {start+x for x in struct.unpack_from(f"<{count}i",raw,4) if x>=0}
    offsets = sorted(offsets | {len(raw)})
    if offsets[-1] > len(raw):
        return []
    for pos,end in zip(offsets,offsets[1:]):
        if end-pos<972 or struct.unpack_from("<I",raw,pos)[0]!=7:
            continue
        name = raw[pos+20:pos+52].split(b"\0")[0]
        if not DEBRIS.search(name):
            continue
        # Version 7. Only reduce constant emission rates, matching the
        # default to the single key of the final curve. Keep pool sizes,
        # collision, level geometry and gameplay objects unchanged.
        rate, = struct.unpack_from("<f",raw,pos+196)
        if not 2 <= rate <= 500 or struct.unpack_from("<Ifi",raw,end-12)!=(1,rate,0):
            continue
        for offset in (pos+196,end-8):
            yield offset, rate, float(max(1, round(rate*.30)))

def sha(b):
    return hashlib.sha256(b).hexdigest()

def generate(folder):
    sets = []
    changes = 0
    for f in sorted(folder.glob("*.wad")):
        if f.stem.lower().endswith("_sw"):
            continue
        raw = f.read_bytes()
        edits = list(patch(raw))
        if not edits:
            continue
        buf = bytearray(raw)
        for off,old,new in edits:
            struct.pack_into("<f",buf,off,new)
        entry = [f.name,sha(raw),sha(buf)]
        for off,old,new in edits:
            struct.pack_into("<f",buf,off,old)
            entry.extend(map(str,(off,old,new)))
        assert buf==raw
        sets.append("|".join(entry))
        changes += len(edits)//2
    if not changes:
        raise ValueError("No matching version 7 emitters in this directory")
    output = Path(__file__).resolve().parents[1]/"app"/"runtime"/"assets"/"neo-effects.txt"
    output.write_text("\n".join(sets)+"\n",encoding="utf-8")
    print(f"{changes} emitters in {len(sets)} files. Reversal verified.")

if __name__=="__main__":
    generate(Path(sys.argv[1])/"common"/"Effects")
