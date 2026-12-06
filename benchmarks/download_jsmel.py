#!/usr/bin/env python3
"""Download and verify the public-domain JSMel v2 melody subset.

The source archives are fetched from the pinned Zenodo record. Only public-domain
melody encodings are downloaded. The archives are extracted into a caller-provided
temporary directory; no dataset material is copied into the Git repository.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath

RECORD_ID = "20078158"
EXPECTED_MELODIES = 547
ARCHIVES = {
    "A": "3bed46bc29210f971be0329ba298aff0",
    "B": "4b67c7de9dc9a7797596b8194065deb4",
    "C": "ac79e1f6d7066749ee5312b0b6ac3305",
    "D": "46ec794af46a14e4b1cd97b81086367d",
    "E": "352612be867a614f916ea17cf440040c",
    "F": "a2c75ff06c9f7750c25fb522b694d197",
    "G": "c4fa73036f36fa7e47cd597906261f42",
    "H": "a7b41c609b22dcaa7ccabce3f750ec7e",
    "J": "040a8d2b9f32f4ac6aac7916942b9a86",
    "K": "06a15c0536cdcbe5681ce87452786f32",
    "L": "e1309aa7d1523be6c6111d058b551404",
    "M": "13f0e94296ceb9485a47302e4df041f3",
    "N": "eab634f572a00ccd809d03fb0d0783eb",
    "O": "6a252022e92551488471e65bbe3c5dca",
    "P": "a3acefe49ace7d7acd157d1a1c71bf09",
    "Q": "8499a439d131890dfa2327ee1963d6e1",
    "R": "873468b8974bbb63a457bdeb33bd5847",
}


def md5_file(path: Path) -> str:
    digest = hashlib.md5()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def download_archive(letter: str, expected_md5: str, destination: Path) -> None:
    url = (
        f"https://zenodo.org/records/{RECORD_ID}/files/"
        f"{letter}.zip?download=1"
    )
    request = urllib.request.Request(
        url,
        headers={
            "User-Agent": "DrFoxi14-prediction-benchmark/1.0",
            "Accept": "application/octet-stream,*/*",
        },
    )
    last_error: Exception | None = None

    for attempt in range(1, 4):
        try:
            with urllib.request.urlopen(request, timeout=90) as response:
                with destination.open("wb") as output:
                    shutil.copyfileobj(response, output)
            actual_md5 = md5_file(destination)
            if actual_md5 != expected_md5:
                raise RuntimeError(
                    f"{letter}.zip checksum mismatch: "
                    f"expected {expected_md5}, got {actual_md5}"
                )
            with zipfile.ZipFile(destination) as archive:
                bad_member = archive.testzip()
                if bad_member is not None:
                    raise RuntimeError(
                        f"{letter}.zip contains a corrupt member: {bad_member}"
                    )
            print(f"verified {letter}.zip ({destination.stat().st_size} bytes)")
            return
        except (OSError, urllib.error.URLError, zipfile.BadZipFile, RuntimeError) as error:
            last_error = error
            if attempt < 3:
                time.sleep(attempt * 2)
            else:
                break

    raise RuntimeError(f"Unable to download verified {letter}.zip: {last_error}")


def safe_extract(archive_path: Path, destination: Path) -> None:
    root = destination.resolve()
    with zipfile.ZipFile(archive_path) as archive:
        for member in archive.infolist():
            if member.is_dir():
                continue
            relative = PurePosixPath(member.filename)
            if relative.is_absolute() or any(
                part in ("", ".", "..") for part in relative.parts
            ):
                raise RuntimeError(
                    f"Unsafe path in source archive: {member.filename}"
                )
            target = (root / Path(*relative.parts)).resolve()
            if root not in target.parents:
                raise RuntimeError(
                    f"Archive member escapes extraction directory: {member.filename}"
                )
            target.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(member, "r") as source, target.open("wb") as output:
                shutil.copyfileobj(source, output)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--output-dir",
        type=Path,
        required=True,
        help="Temporary directory for extracted melody text files",
    )
    args = parser.parse_args()

    output_dir = args.output_dir.resolve()
    download_dir = output_dir.parent / (output_dir.name + "-archives")
    output_dir.mkdir(parents=True, exist_ok=True)
    download_dir.mkdir(parents=True, exist_ok=True)

    for letter, expected_md5 in ARCHIVES.items():
        archive_path = download_dir / f"{letter}.zip"
        download_archive(letter, expected_md5, archive_path)
        safe_extract(archive_path, output_dir)

    text_files = sorted(
        path for path in output_dir.rglob("*")
        if path.is_file() and path.suffix.casefold() == ".txt"
    )
    pitch_files = {
        path.name[2:-4].casefold(): path
        for path in text_files
        if path.stem[:2].casefold() == "p_"
    }
    duration_files = {
        path.name[2:-4].casefold(): path
        for path in text_files
        if path.stem[:2].casefold() == "d_"
    }
    matched_ids = sorted(set(pitch_files) & set(duration_files))
    missing_pitch = sorted(set(duration_files) - set(pitch_files))
    missing_duration = sorted(set(pitch_files) - set(duration_files))
    summary = {
        "dataset": "JSMel public-domain melody subset v2",
        "record_id": RECORD_ID,
        "doi": f"10.5281/zenodo.{RECORD_ID}",
        "record_describes_melodies": EXPECTED_MELODIES,
        "pitch_files_found": len(pitch_files),
        "duration_files_found": len(duration_files),
        "complete_pitch_duration_pairs": len(matched_ids),
        "missing_pitch_pairs": len(missing_pitch),
        "missing_duration_pairs": len(missing_duration),
        "archives_verified": len(ARCHIVES),
        "license": "CC BY-NC 4.0",
    }
    summary_path = output_dir / "jsmel-ingest-summary.json"
    summary_path.write_text(
        json.dumps(summary, indent=2) + "\\n",
        encoding="utf-8",
    )
    print(json.dumps(summary, indent=2))
    print(f"Wrote ingest inventory to {summary_path}")
    if len(matched_ids) < 500:
        raise RuntimeError(
            "Too few complete pitch/duration pairs in the verified archives"
        )
    if len(matched_ids) != EXPECTED_MELODIES:
        print(
            "Warning: the record describes 547 public-domain melodies, "
            f"but the deposited archives contain {len(matched_ids)} complete pairs. "
            "The benchmark will use only complete pairs actually present."
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
