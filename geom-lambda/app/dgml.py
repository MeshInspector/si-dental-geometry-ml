from __future__ import annotations

import json
import logging
import subprocess
from pathlib import Path
from typing import Any

from .config import settings
from .inputs import Jaw
from .schemas import ROLE_LOWER, ROLE_UPPER

logger = logging.getLogger(__name__)

MAX_LOGGED_OUTPUT = 4000

# Asks for no network at all. Omitting the field instead would point the task at its local default port.
NO_NETWORK = "none"


class DgmlFailed(RuntimeError):
    def __init__(self, message: str, error_type: str = "DgmlError") -> None:
        super().__init__(message)
        self.error_type = error_type


def write_segmentation_task(
    task_path: Path,
    scan: Path,
    ply_url: str,
    bin_url: str,
    status_path: Path,
    occlusal_ai_url: str | None,
    cylindrical_ai_url: str | None,
    method: str | None = None,
    metadata: dict[str, Any] | None = None,
) -> list[str]:
    """
    DgmlService takes every setting either from flags or from one task.json; we write the json, so
    argv stays a pointer at it and presigned urls never reach a command line. `metadata` goes in
    inline and as it arrived: the binary lays it over the fields above.
    """
    task = {
        "scan": str(scan),
        "output_ply": ply_url,
        "output_bin": bin_url,
        "output_status": str(status_path),
        "method": method or settings.method,
    }
    if metadata is not None:
        task["metadata"] = metadata
    if occlusal_ai_url:
        task["occlusalAiUrl"] = occlusal_ai_url
    if cylindrical_ai_url:
        task["cylindricalAiUrl"] = cylindrical_ai_url

    task_path.write_text(json.dumps(task, indent=2), encoding="utf-8")
    return [str(settings.dgml_binary), "-segmentation", str(task_path)]


def write_articulation_task(
    task_path: Path,
    jaws: dict[str, Jaw],
    status_path: Path,
    image_url: str,
    ply_urls: dict[str, str],
    bin_urls: dict[str, str],
    occlusal_ai_url: str | None,
    articulation_ai_url: str | None,
    case_name: str | None = None,
    metadata: dict[str, Any] | None = None,
) -> list[str]:
    """
    `output_image` takes the presigned url directly - nothing here reads the picture, so the binary PUTs
    it itself; `output_status` stays local because the outcome is read out of it. `ply_urls` and
    `bin_urls` are keyed by jaw: the segmentation of each, which the binary PUTs the same way.

    `metadata` goes in inline and as it arrived; the binary lays it over the fields above, so a
    `caseName` in it replaces the job uid written here.
    """
    upper, lower = jaws[ROLE_UPPER], jaws[ROLE_LOWER]

    task = {
        "scan_upper": str(upper.scan),
        "scan_lower": str(lower.scan),
        "output_status": str(status_path),
        "output_image": image_url,
        "articulationAiUrl": articulation_ai_url or NO_NETWORK,
    }
    for role, url in ply_urls.items():
        task[f"output_ply_{role}"] = url
    for role, url in bin_urls.items():
        task[f"output_bin_{role}"] = url
    if occlusal_ai_url:
        task["occlusalAiUrl"] = occlusal_ai_url
    # The invocation keeps each direction with its scan; the task.json names the pair.
    if upper.occlusal_direction:
        task["occlusal_upper"] = upper.occlusal_direction
    if lower.occlusal_direction:
        task["occlusal_lower"] = lower.occlusal_direction
    if case_name:
        task["caseName"] = case_name
    if metadata is not None:
        task["metadata"] = metadata

    task_path.write_text(json.dumps(task, indent=2), encoding="utf-8")
    return [str(settings.dgml_binary), "-articulation", str(task_path)]


def run(argv: list[str]) -> None:
    logger.info("Running %s", " ".join(argv))

    try:
        finished = subprocess.run(
            argv,
            capture_output=True,
            text=True,
            timeout=settings.run_timeout_seconds,
            check=False,
        )
    except subprocess.TimeoutExpired as exception:
        raise DgmlFailed(
            f"DgmlService did not finish within {settings.run_timeout_seconds}s", "Timeout"
        ) from exception
    except OSError as exception:
        raise DgmlFailed(f"Could not start DgmlService: {exception}", "StartupError") from exception

    if finished.stdout:
        logger.info("DgmlService stdout: %s", finished.stdout[-MAX_LOGGED_OUTPUT:])
    if finished.stderr:
        logger.warning("DgmlService stderr: %s", finished.stderr[-MAX_LOGGED_OUTPUT:])

    if finished.returncode != 0:
        tail = (finished.stderr or finished.stdout or "").strip()[-500:]
        raise DgmlFailed(f"DgmlService exited with {finished.returncode}: {tail}", "NonZeroExit")


def read_status(path: Path) -> dict:
    """
    The report DgmlService writes for every run, successful or not. A zero exit code alone is not
    enough: the binary reports a failed pipeline in here as `status: error`.
    """
    if not path.exists():
        raise DgmlFailed("DgmlService wrote no status json", "MissingStatus")

    try:
        report = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exception:
        raise DgmlFailed(f"Could not read the status json: {exception}", "UnreadableStatus") from exception

    if not isinstance(report, dict):
        raise DgmlFailed("The status json is not an object", "UnreadableStatus")

    return report
