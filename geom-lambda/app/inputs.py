from __future__ import annotations

import logging
from dataclasses import dataclass
from pathlib import Path
from urllib.parse import unquote, urlparse

import httpx

from .schemas import InputFile
from .workflow_api import download

logger = logging.getLogger(__name__)

SCAN_SUFFIXES = {".ctm", ".stl", ".ply", ".obj", ".off", ".mrmesh", ".gltf", ".glb"}


@dataclass(frozen=True)
class Jaw:
    scan: Path
    occlusal_direction: list[float] | None


def name_of(url: str) -> str:
    return unquote(Path(urlparse(url).path).name)


async def download_all(client: httpx.AsyncClient, urls: list[str], into: Path) -> list[Path]:
    into.mkdir(parents=True, exist_ok=True)

    downloaded: list[Path] = []
    for index, url in enumerate(urls):
        name = name_of(url) or f"input-{index}"
        target = into / f"{index}-{name}"
        downloaded.append(await download(client, url, target))
        logger.info("Downloaded %s (%d bytes)", name, target.stat().st_size)

    return downloaded


async def download_by_role(
    client: httpx.AsyncClient, files: list[InputFile], into: Path
) -> dict[str, Jaw]:
    """The job said which input is which, so a repeated role is a failure rather than a quiet winner."""
    into.mkdir(parents=True, exist_ok=True)

    jaws: dict[str, Jaw] = {}
    for index, file in enumerate(files):
        if not file.role:
            raise ValueError(f"Input {index} carries no role")

        role = file.role.strip().lower()
        if role in jaws:
            raise ValueError(f"Two inputs claim the role '{role}'")

        name = name_of(file.download_url) or f"input-{index}"
        target = into / f"{role}-{name}"
        jaws[role] = Jaw(await download(client, file.download_url, target), file.occlusal_direction)
        logger.info("Downloaded the %s jaw from %s (%d bytes)", role, name, target.stat().st_size)

    return jaws


def pick_scan(paths: list[Path]) -> Path:
    """
    A segmentation job carries one scan, and its case parameters come in the invocation's `metadata`,
    not as a file. The scan is the mesh among the inputs; a name is only a tie-breaker, because a client
    is free to call its file anything.
    """
    scan = next((path for path in paths if path.suffix.lower() in SCAN_SUFFIXES), None)
    if scan is None:
        scan = next(iter(paths), None)
    if scan is None:
        raise ValueError("No scan among the inputs")

    logger.info("Using %s as the scan", scan.name)
    return scan
