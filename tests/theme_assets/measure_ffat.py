"""Measure signed factory data clusters, isolated from fixed FFat/WL overhead.

Use ESP-IDF's Python, with --idf-path or IDF_PATH. All inputs are generated
in a temporary directory, including the ephemeral local signing key. The
unpacked comparison is a storage control only, not a deployable factory.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_assets as assets  # noqa: E402
import theme_bundle as bundle  # noqa: E402


def data_clusters(fs: bytes) -> tuple[int, int, int]:
    """Count FAT12 data entries directly, excluding reserved entries 0 and 1."""
    sector, span, reserved, copies, entries, sectors = struct.unpack_from("<HBHBHH", fs, 11)
    fat_sectors = struct.unpack_from("<H", fs, 22)[0]
    if not sectors:
        sectors = struct.unpack_from("<I", fs, 32)[0]
    if sector * sectors != len(fs) or copies != 2 or not span:
        raise ValueError("Unexpected FAT boot record")
    start = sector * reserved
    length = sector * fat_sectors
    fat = fs[start:start + length]
    if fs[start + length:start + 2 * length] != fat:
        raise ValueError("The two FAT copies disagree")
    roots = (32 * entries + sector - 1) // sector
    available = (sectors - reserved - copies * fat_sectors - roots) // span
    if not 0 < available < 4085:
        raise ValueError("Expected FAT12 in the factory volume")
    used = 0
    for number in range(2, available + 2):
        word = struct.unpack_from("<H", fat, number * 3 // 2)[0]
        value = (word >> (4 * (number & 1))) & 0xfff
        if value:
            used += 1
    return used, available, sector * span


def allocated(root: Path, unit: int) -> int:
    # One cluster per short directory. The raw assets/ control has only
    # 40 short filenames and fits in a single 4 KiB directory as well.
    return sum(unit if path.is_dir() else ((path.stat().st_size + unit - 1) // unit) * unit
               for path in root.rglob("*"))


def control_image(tools: Path, root: Path, image: Path) -> None:
    subprocess.run([sys.executable, "-B", str(tools / "wl_fatfsgen.py"), str(root),
                    "--partition_size", str(assets.FFAT_SIZE), "--sector_size", "4096",
                    "--fat_count", "2", "--long_name_support", "--use_default_datetime",
                    "--output_file", str(image)], cwd=image.parent, check=True)


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--idf-path", type=Path, default=os.getenv("IDF_PATH"),
                        required=not os.getenv("IDF_PATH"))
    args = parser.parse_args()
    tools = args.idf_path.resolve() / "components/fatfs"
    sys.path.insert(0, str(tools))
    from wl_fatfsgen import remove_wl

    def measure(root, image):
        used, count, unit = data_clusters(remove_wl(image.read_bytes()))
        if allocated(root, unit) != used * unit:
            raise ValueError(f"Allocated clusters disagree with file and directory sizes in {root}")
        logical = sum(p.stat().st_size for p in root.rglob("*") if p.is_file())
        print(f"{root.parent.name},{logical},{used},{unit},{used * unit},"
              f"{(count - used) * unit},{allocated(root, 16384)}")
        return count, unit

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        image = work / "test.bin"
        print("tree,logical_bytes,used_clusters,cluster_bytes,allocated_bytes,free_bytes,projected_at_16KiB")
        empty = work / "empty" / "ffat"
        empty.mkdir(parents=True)
        control_image(tools, empty, image)
        geometry = measure(empty, image)
        key = Ed25519PrivateKey.generate()
        for profile in bundle.PROFILES:
            bundle._assemble(work, profile, key)
            root = work / profile / "ffat"
            assets.build_ffat_image(root, image, args.idf_path)
            if measure(root, image) != geometry:
                raise ValueError("Changed filesystem capacity or geometry")
        # Retain the same signed metadata, indexed raw assets and all 40
        # logical filenames to isolate per-file allocation from the codec.
        root = work / bundle.PROFILES[0] / "ffat"
        control = work / "unpacked-control" / "ffat"
        for source in root.rglob("*"):
            target = control / source.relative_to(root)
            if source.is_dir():
                target.mkdir(parents=True, exist_ok=True)
            elif source.name != "assets.bin":
                target.write_bytes(source.read_bytes())
            else:
                files = target.parent / "assets"
                files.mkdir()
                for n, raw in enumerate(assets.unpack_factory(source.read_bytes()), 1):
                    (files / f"{n}.bin").write_bytes(raw)
        control_image(tools, control, image)
        if measure(control, image) != geometry:
            raise ValueError("Changed unpacked control geometry")


if __name__ == "__main__":
    run()
