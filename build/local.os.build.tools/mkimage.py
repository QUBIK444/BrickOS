#!/usr/bin/env python3
"""Costruisce disk.img: MBR + stage2 + kernel + albero live in raw.

Il BIOS sa solo leggere settori: stage1 (LBA 0) carica stage2 (LBA 1..7),
stage2 carica il kernel (LBA 8..135). Da LBA 136 in poi c'e' l'immagine
dell'albero che la shell vede: una sequenza di voci `OSIMAGE1`, non un
filesystem con inode. Il kernel la carica all'avvio e `dump` la riscrive.

Cosa mettere nell'immagine lo dice build/local.os.build.files/include.txt: una cartella
per riga viene copiata con gli stessi percorsi dentro l'OS. Una riga che
comincia con @ crea solo le cartelle (serve per /tools/boot-tools, vuoto
finche' non avremo un loader).

Albero in cui lavora questo script:

    BrickOS/
    ├── disk.img                     output
    └── build/
        ├── local.os.build.files/              CONTENT: cosa entra nell'OS
        │   ├── include.txt
        │   ├── kernel/
        │   ├── tools/
        │   ├── files/  docs/  hardware/  config/
        └── local.os.build.tools/          questo script
"""
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]          # .../BrickOS
CONTENT = ROOT / "build" / "local.os.build.files"             # cosa entra nell'OS

SECTOR = 512
IMAGE_SIZE = 8 * 1024 * 1024
DATA_LBA = 136
MAGIC = b"OSIMAGE1"
FILE = 1
DIR = 2
FILE_MAX = 65536

# Limiti del VFS in RAM (kernel/filesystem/fs.h, kernel/filesystem/fs.c). Se li cambi nel kernel,
# aggiornali anche qui: mkimage si ferma invece di produrre un'immagine che
# all'avvio farebbe scattare l'albero minimo di emergenza.
MAX_NODES = 160
ARENA_SIZE = 393216

# Percorsi relativi a CONTENT.
LAYOUT = [
    ("tools/boot-tools/stage1.bin", 0, 1, "MBR"),
    ("tools/boot-tools/stage2.bin", 1, 7, "stage2"),
    ("kernel/kernel.bin", 8, 128, "kernel"),
]


def read_include() -> list[tuple[str, bool]]:
    """Ritorna (cartella relativa, solo_cartelle) nell'ordine del file."""
    path = CONTENT / "include.txt"
    if not path.is_file():
        raise SystemExit("manca build/local.os.build.files/include.txt")
    result = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        dirs_only = line.startswith("@")
        rel = line[1:] if dirs_only else line
        result.append((rel.strip("/"), dirs_only))
    return result


def collect() -> list[tuple[int, str, bytes]]:
    """Costruisce la lista (tipo, percorso nell'OS, contenuto)."""
    entries: list[tuple[int, str, bytes]] = []
    seen_dirs: set[str] = set()

    def add_dir(rel: str) -> None:
        path = "/" + rel
        if path in seen_dirs:
            return
        seen_dirs.add(path)
        entries.append((DIR, path, b""))

    def walk(host: Path, rel: str, dirs_only: bool) -> None:
        # Crea anche i genitori: altrimenti /tools nascebbe solo come effetto
        # collaterale di /tools/shell-tools e `df` conterebbe una voce in piu'.
        parts = rel.split("/")
        for i in range(1, len(parts)):
            add_dir("/".join(parts[:i]))
        add_dir(rel)
        if dirs_only or not host.is_dir():
            return
        for item in sorted(host.iterdir()):
            inner = rel + "/" + item.name if rel else item.name
            if item.is_dir():
                walk(item, inner, False)
            elif item.is_file() and item.suffix not in (".o", ".elf"):
                # Il kernel e' gia' nei settori 8-135: copiarlo anche
                # nell'albero occuperebbe 26 KiB dell'arena in RAM per niente.
                if inner == "kernel/kernel.bin":
                    continue
                # Windows vieta ':' nei nomi: dentro l'OS il disco si chiama
                # hw:disk1.part1, sull'host e' disk1.part1.
                if inner == "hardware/disks/disk1.part1":
                    inner = "hardware/disks/hw:disk1.part1"
                data = item.read_bytes()
                if len(data) > FILE_MAX:
                    raise SystemExit("file troppo grande (%d byte): %s" % (len(data), item))
                entries.append((FILE, "/" + inner, data))

    for rel, dirs_only in read_include():
        walk(CONTENT / rel, rel, dirs_only)
    return entries


def check_ram_limits(entries: list[tuple[int, str, bytes]]) -> None:
    """Verifica i limiti del VFS: nodi totali e arena dei contenuti."""
    nodes = len(entries) + 1                      # + la radice creata da fs_init
    used = sum(len(data) + 1 for kind, _, data in entries if kind == FILE)
    if nodes > MAX_NODES:
        raise SystemExit(
            "troppi nodi: %d (limite %d). Togli cartelle/file o alza MAX_NODES."
            % (nodes, MAX_NODES)
        )
    if used > ARENA_SIZE:
        raise SystemExit(
            "contenuti troppo grandi: %d byte (arena %d). Riduci i file o alza "
            "FS_ARENA_SIZE nel kernel." % (used, ARENA_SIZE)
        )
    print("RAM: %d/%d nodi, %d/%d byte arena (%d liberi)"
          % (nodes, MAX_NODES, used, ARENA_SIZE, ARENA_SIZE - used))


def build_image() -> bytearray:
    image = bytearray(IMAGE_SIZE)

    for rel, lba, sectors, label in LAYOUT:
        path = CONTENT / rel
        if not path.is_file():
            raise SystemExit("manca %s — compila prima" % rel)
        data = path.read_bytes()
        limit = sectors * SECTOR
        if len(data) > limit:
            raise SystemExit("%s: %d byte, supera %d" % (rel, len(data), limit))
        if label == "MBR":
            if len(data) != SECTOR or data[-2:] != b"\x55\xaa":
                raise SystemExit("MBR non valido: serve 512 byte e firma 0xAA55")
        image[lba * SECTOR:lba * SECTOR + len(data)] = data
        print("LBA %3d  %-8s %6d byte  (%s)" % (lba, label, len(data), rel))

    entries = collect()
    blob = bytearray(MAGIC + struct.pack("<II", len(entries), 0))
    for kind, path, data in entries:
        p = path.encode("ascii")
        if len(p) >= 128:
            raise SystemExit("percorso troppo lungo: " + path)
        blob += struct.pack("<BHI", kind, len(p), len(data)) + p + data

    if len(blob) > (IMAGE_SIZE // SECTOR - DATA_LBA) * SECTOR:
        raise SystemExit("immagine troppo grande per il disco")

    check_ram_limits(entries)

    image[DATA_LBA * SECTOR:DATA_LBA * SECTOR + len(blob)] = blob
    print("BrickOS: %d voci, %d byte in LBA %d+" % (len(entries), len(blob), DATA_LBA))
    return image


def main() -> int:
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "disk.img"
    out.write_bytes(build_image())
    print("immagine scritta: %s (%d byte)" % (out, out.stat().st_size))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
