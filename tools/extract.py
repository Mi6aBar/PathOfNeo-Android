"""Read the supplied Russian PC DVD (2048-byte Joliet sectors, InstallShield 6).
No external unpackers or installer execution. Python 3.10+.
"""
import argparse
import hashlib
from pathlib import Path
import struct
import zlib


def extract(disc, folder):
    def read(offset, length):
        disc.seek(offset)
        data = disc.read(length)
        if len(data) != length:
            raise ValueError(f"Truncated DVD at {offset}")
        return data

    def extent(r):
        return struct.unpack_from("<I", r, 2)[0] * 2048, struct.unpack_from("<I", r, 10)[0]

    def entries(record, prefix=""):
        data = read(*extent(record))
        i = 0
        while i < len(data):
            if not data[i]:
                i = (i // 2048 + 1) * 2048
                continue
            r = data[i:i+data[i]]
            i += len(r)
            if r[32] < 2:
                continue
            name = prefix + r[33:33+r[32]].decode("utf-16be").split(";")[0]
            if r[25] & 2:
                yield from entries(r, name + "/")
            else:
                yield name, extent(r)

    def target(name):
        path = (folder / name.replace("\\", "/")).resolve()
        if not path.is_relative_to(folder):
            raise ValueError(name)
        path.parent.mkdir(parents=True, exist_ok=True)
        return path

    descriptor = read(17*2048, 2048)
    if descriptor[:6] != b"\x02CD001":
        raise ValueError("This utility needs the original 2048-byte Joliet DVD")
    files = dict(entries(descriptor[156:190]))
    hdr = read(*files["data1.hdr"])
    if hdr[:8] != bytes.fromhex("495363280c600001") or len(hdr) != 485771:
        raise ValueError("Different disc edition. Use an existing Windows installation.")
    for name, location in files.items():
        if name.startswith("exe/") and (name.lower().startswith("exe/common/") or
                name.lower().endswith((".dll", ".ini", ".bin", "matrix3.exe"))):
            output = target(name[4:])
            if not output.exists():
                output.write_bytes(read(*location))

    def uint(offset):
        return struct.unpack_from("<I", hdr, offset)[0]

    base = 512 + uint(512+12)
    table = base + uint(512+36)

    def string(index):
        return hdr[base+index:hdr.index(b"\0", base+index)].decode("cp1251")

    def blocks(volume, start, size):
        while size:
            offset, length = files[f"data{volume}.cab"]
            count = min(size, length-start)
            if count <= 0:
                raise ValueError("Invalid archive extent")
            yield read(offset+start, count)
            size -= count
            volume += 1
            start = 512

    def unpack(data):
        offset = 0
        while offset < len(data):
            length, = struct.unpack_from("<H", data, offset)
            offset += 2
            yield zlib.decompressobj(-15).decompress(data[offset:offset+length])
            offset += length

    # App Executables, from the file group table of this edition only.
    total = 0
    for i in range(21, 4413):
        at = table + 87*i
        flags, length, packed, start, checksum = struct.unpack_from("<HQQQ16s", hdr, at)
        name, directory = struct.unpack_from("<IH", hdr, at+58)
        volume, = struct.unpack_from("<H", hdr, at+85)
        path = target(string(uint(base+directory*4)) + "/" + string(name))
        if flags & 8:
            continue
        if not (path.exists() and path.stat().st_size == length and
                hashlib.md5(path.read_bytes()).digest() == checksum):
            tmp = path.with_suffix(path.suffix+".partial")
            digest = hashlib.md5()
            data = b"".join(blocks(volume, start, packed))
            with tmp.open("wb") as stream:
                for block in (unpack(data) if flags & 4 else [data]):
                    stream.write(block)
                    digest.update(block)
            if tmp.stat().st_size != length or digest.digest() != checksum:
                raise ValueError(f"Archive verification failed: {path.name}")
            tmp.replace(path)
        total += 1
    print(f"Verified {total} cabinet files against the DVD manifest.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("disc", type=Path)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    with args.disc.open("rb") as source:
        extract(source, args.folder.resolve())
