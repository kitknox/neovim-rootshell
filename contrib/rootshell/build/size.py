"""Estimate the per-device IPA contribution before store processing."""

import io
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

out = Path(__file__).resolve().parents[3] / "build/rootshell"


def size(folder):
    files = [p for p in folder.rglob("*") if p.is_file()]
    if not files:
        raise SystemExit(f"Missing build output in {folder}")
    data = io.BytesIO()
    with ZipFile(data, "w", ZIP_DEFLATED) as archive:
        for p in files:
            archive.write(p, p.relative_to(folder.parent))
    raw = sum(p.stat().st_size for p in files)
    compressed = data.tell()
    print(
        f"{folder.relative_to(out)}   {raw / 2**20:.2f} MiB   {compressed / 2**20:.2f} MiB zipped"
    )
    return compressed


runtime = size(out / "NvimRuntime")
for variant in ("ios-arm64", "ios-arm64-simulator"):
    framework = size(out / "nvim.xcframework" / variant / "nvim.framework")
    print(f"  With runtime   {(framework + runtime) / 2**20:.2f} MiB zipped")
