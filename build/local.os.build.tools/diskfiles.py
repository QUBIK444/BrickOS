#!/usr/bin/env python3
"""Legge la cartella /files dentro disk.img e la confronta con l'host.

Serve a brickos.ps1 per non perdere i file creati dentro l'OS quando si
ricostruisce disk.img.

Uso:
    python diskfiles.py list   <disk.img>
    python diskfiles.py diff   <disk.img> <cartella_host>
    python diskfiles.py export <disk.img> <cartella_host> [--mirror]

- list    elenca i file sotto /files presenti nell'immagine
- diff    mostra le differenze tra /files dell'immagine e la cartella host
- export  copia /files dall'immagine nella cartella host
          --mirror cancella anche i file host che non esistono nell'immagine
          (senza --mirror i file host in piu' restano)
"""
from pathlib import Path
import struct
import sys

SECTOR = 512
DATA_LBA = 136
MAGIC = b"OSIMAGE1"
FILE = 1


def read_entries(image_path: Path):
    """Restituisce [(percorso, dati)] per i soli file, leggendo OSIMAGE1."""
    raw = image_path.read_bytes()
    off = DATA_LBA * SECTOR
    if raw[off:off + 8] != MAGIC:
        raise SystemExit("disk.img non contiene OSIMAGE1 a LBA %d" % DATA_LBA)

    count = struct.unpack_from("<I", raw, off + 8)[0]
    off += 16
    result = []
    for _ in range(count):
        kind = raw[off]
        plen = struct.unpack_from("<H", raw, off + 1)[0]
        dlen = struct.unpack_from("<I", raw, off + 3)[0]
        path = raw[off + 7:off + 7 + plen].decode("ascii")
        start = off + 7 + plen
        data = raw[start:start + dlen]
        off = start + dlen
        if kind == FILE:
            result.append((path, data))
    return result


def under_files(entries):
    """Tiene solo /files/... e toglie il prefisso; scarta cartelle."""
    out = {}
    for path, data in entries:
        if not path.startswith("/files/"):
            continue
        name = path[len("/files/"):]
        if not name:
            continue
        out[name] = data
    return out


def host_files(tree: Path):
    out = {}
    if not tree.is_dir():
        return out
    for item in tree.rglob("*"):
        if item.is_file():
            out[item.relative_to(tree).as_posix()] = item.read_bytes()
    return out


def cmd_list(image: Path):
    files = under_files(read_entries(image))
    if not files:
        print("(nessun file in /files)")
        return
    for name in sorted(files):
        print("%-40s %6d byte" % (name, len(files[name])))


def cmd_diff(image: Path, tree: Path):
    img = under_files(read_entries(image))
    host = host_files(tree)

    only_img = sorted(set(img) - set(host))
    only_host = sorted(set(host) - set(img))
    changed = sorted(n for n in set(img) & set(host) if img[n] != host[n])

    print("Confronto /files:")
    print("  solo dentro disk.img : %d" % len(only_img))
    for n in only_img:
        print("    + %s (%d byte)" % (n, len(img[n])))
    print("  solo sull'host       : %d" % len(only_host))
    for n in only_host:
        print("    - %s (%d byte)" % (n, len(host[n])))
    print("  diversi              : %d" % len(changed))
    for n in changed:
        print("    ~ %s (immagine %d byte, host %d byte)" % (n, len(img[n]), len(host[n])))
    if not (only_img or only_host or changed):
        print("  Nessuna differenza.")


def cmd_export(image: Path, tree: Path, mirror: bool):
    img = under_files(read_entries(image))
    tree.mkdir(parents=True, exist_ok=True)

    for name, data in img.items():
        dest = tree / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)

    removed = 0
    if mirror:
        wanted = set(img)
        for item in sorted(tree.rglob("*"), reverse=True):
            rel = item.relative_to(tree).as_posix()
            if item.is_file() and rel not in wanted:
                item.unlink()
                removed += 1
        # rimuove le cartelle rimaste vuote
        for item in sorted(tree.rglob("*"), reverse=True):
            if item.is_dir() and not any(item.iterdir()):
                item.rmdir()

    print("/files esportati: %d file%s" % (len(img), ", %d host rimossi" % removed if mirror else ""))


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    cmd = argv[1]
    image = Path(argv[2])
    if cmd == "list":
        cmd_list(image)
    elif cmd == "diff":
        cmd_diff(image, Path(argv[3]))
    elif cmd == "export":
        cmd_export(image, Path(argv[3]), "--mirror" in argv[4:])
    else:
        raise SystemExit("comando sconosciuto: " + cmd)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
