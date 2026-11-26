#!/usr/bin/env python3
"""
Extract ALL resources (textures, block/item models, blockstates, sounds, music,
fonts, shaders, languages, recipes, loot tables, tags, worldgen data) from a
local Minecraft Java Edition installation into ./resources/.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import shutil
import sys
import time
import zipfile
from pathlib import Path


DEFAULT_MC_DIR = Path.home() / "Library" / "Application Support" / "minecraft"


def find_best_version(mc_dir: Path, requested: str | None) -> tuple[str, Path, Path]:
    versions_dir = mc_dir / "versions"
    if not versions_dir.is_dir():
        raise FileNotFoundError(f"Minecraft versions directory not found: {versions_dir}")

    candidates: list[str] = []
    if requested:
        candidates = [requested]
    else:
        candidates = [
            "26.4-snapshot-7",
            "26.3",
            "26.2",
            "26.1.1",
            "1.20.1",
        ]
        for entry in sorted(versions_dir.iterdir(), reverse=True):
            if entry.is_dir() and entry.name not in candidates:
                candidates.append(entry.name)

    for ver in candidates:
        vdir = versions_dir / ver
        jar_path = vdir / f"{ver}.jar"
        json_path = vdir / f"{ver}.json"
        if jar_path.is_file() and json_path.is_file():
            return ver, jar_path, json_path

    raise FileNotFoundError(f"No valid Minecraft version (.jar + .json) found in {versions_dir}")


def extract_jar_resources(jar_path: Path, out_dir: Path) -> dict[str, int]:
    prefixes = ("assets/", "data/")
    exact_files = {"pack.mcmeta", "version.json"}
    extracted = 0
    skipped = 0
    total_bytes = 0

    with zipfile.ZipFile(jar_path, "r") as zf:
        infos = [
            info
            for info in zf.infolist()
            if not info.is_dir()
            and (info.filename.startswith(prefixes) or info.filename in exact_files)
        ]
        for info in infos:
            target = out_dir / info.filename
            target.parent.mkdir(parents=True, exist_ok=True)
            if target.is_file() and target.stat().st_size == info.file_size:
                skipped += 1
                total_bytes += info.file_size
                continue
            with zf.open(info, "r") as src, open(target, "wb") as dst:
                shutil.copyfileobj(src, dst, length=65536)
            extracted += 1
            total_bytes += info.file_size

    return {"extracted": extracted, "skipped": skipped, "bytes": total_bytes, "total": extracted + skipped}


def _copy_object_task(task: tuple[Path, Path, int]) -> tuple[str, int]:
    src_path, dst_path, expected_size = task
    if not src_path.is_file():
        return ("missing", 0)
    if dst_path.is_file() and dst_path.stat().st_size == expected_size:
        return ("skipped", expected_size)
    dst_path.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src_path, dst_path)
    return ("extracted", expected_size)


def extract_indexed_assets(mc_dir: Path, version_json: Path, out_dir: Path) -> dict[str, int]:
    with open(version_json, "r", encoding="utf-8") as f:
        vmeta = json.load(f)

    asset_index_id = vmeta.get("assetIndex", {}).get("id")
    if not asset_index_id:
        raise ValueError(f"No assetIndex.id found in {version_json}")

    index_path = mc_dir / "assets" / "indexes" / f"{asset_index_id}.json"
    if not index_path.is_file():
        raise FileNotFoundError(f"Asset index file not found: {index_path}")

    with open(index_path, "r", encoding="utf-8") as f:
        index_data = json.load(f)

    objects: dict[str, dict] = index_data.get("objects", {})
    objects_dir = mc_dir / "assets" / "objects"

    tasks: list[tuple[Path, Path, int]] = []
    for rel_key, meta in objects.items():
        h = meta["hash"]
        size = int(meta.get("size", 0))
        src = objects_dir / h[:2] / h
        if rel_key in {"pack.mcmeta"}:
            dst = out_dir / rel_key
        else:
            dst = out_dir / "assets" / rel_key
        tasks.append((src, dst, size))

    extracted = 0
    skipped = 0
    missing = 0
    total_bytes = 0

    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        for status, sz in pool.map(_copy_object_task, tasks, chunksize=64):
            if status == "extracted":
                extracted += 1
                total_bytes += sz
            elif status == "skipped":
                skipped += 1
                total_bytes += sz
            else:
                missing += 1

    return {
        "index_id": asset_index_id,
        "extracted": extracted,
        "skipped": skipped,
        "missing": missing,
        "bytes": total_bytes,
        "total": len(tasks),
    }


def summarize_resources(out_dir: Path) -> dict[str, int]:
    assets_mc = out_dir / "assets" / "minecraft"
    data_mc = out_dir / "data" / "minecraft"

    def count_files(root: Path, suffix: str | None = None) -> int:
        if not root.is_dir():
            return 0
        c = 0
        for p in root.rglob("*"):
            if p.is_file() and (suffix is None or p.name.endswith(suffix)):
                c += 1
        return c

    return {
        "textures_png": count_files(assets_mc / "textures", ".png"),
        "textures_mcmeta": count_files(assets_mc / "textures", ".mcmeta"),
        "models_json": count_files(assets_mc / "models", ".json"),
        "blockstates_json": count_files(assets_mc / "blockstates", ".json"),
        "items_json": count_files(assets_mc / "items", ".json"),
        "sounds_ogg": count_files(assets_mc / "sounds", ".ogg"),
        "music_ogg": count_files(assets_mc / "sounds" / "music", ".ogg"),
        "records_ogg": count_files(assets_mc / "sounds" / "records", ".ogg"),
        "lang_json": count_files(assets_mc / "lang", ".json"),
        "shaders": count_files(assets_mc / "shaders"),
        "fonts": count_files(assets_mc / "font"),
        "recipes_json": count_files(data_mc / "recipe", ".json"),
        "loot_tables_json": count_files(data_mc / "loot_table", ".json"),
        "tags_json": count_files(data_mc / "tags", ".json"),
        "worldgen_json": count_files(data_mc / "worldgen", ".json"),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Extract all real Minecraft Java Edition assets.")
    parser.add_argument("--mc-dir", type=Path, default=DEFAULT_MC_DIR, help="Path to .minecraft directory")
    parser.add_argument("--version", type=str, default=None, help="Specific Minecraft version folder name")
    parser.add_argument(
        "--out",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "resources",
        help="Output resources directory",
    )
    args = parser.parse_args()

    t0 = time.time()
    ver, jar_path, json_path = find_best_version(args.mc_dir, args.version)
    print(f"[extract] Source version: {ver}")
    print(f"[extract] JAR: {jar_path}")
    print(f"[extract] Output: {args.out}")
    args.out.mkdir(parents=True, exist_ok=True)

    jar_stats = extract_jar_resources(jar_path, args.out)
    print(
        f"[extract] JAR files: {jar_stats['total']} total "
        f"({jar_stats['extracted']} extracted, {jar_stats['skipped']} cached, "
        f"{jar_stats['bytes'] / (1024 * 1024):.1f} MB)"
    )

    idx_stats = extract_indexed_assets(args.mc_dir, json_path, args.out)
    print(
        f"[extract] Index {idx_stats['index_id']} files: {idx_stats['total']} total "
        f"({idx_stats['extracted']} extracted, {idx_stats['skipped']} cached, "
        f"{idx_stats['missing']} missing, {idx_stats['bytes'] / (1024 * 1024):.1f} MB)"
    )

    summary = summarize_resources(args.out)
    manifest = {
        "source_version": ver,
        "asset_index": idx_stats["index_id"],
        "jar_stats": jar_stats,
        "index_stats": idx_stats,
        "summary": summary,
    }
    manifest_path = args.out / "extraction_manifest.json"
    with open(manifest_path, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)

    elapsed = time.time() - t0
    print(f"[extract] Done in {elapsed:.2f}s! Summary:")
    for k, v in summary.items():
        print(f"  - {k}: {v}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
