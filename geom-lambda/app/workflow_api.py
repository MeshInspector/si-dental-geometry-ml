from __future__ import annotations

import logging
import threading
from pathlib import Path

import boto3
import httpx

from .config import settings
from .schemas import JobError, JobOutcome

logger = logging.getLogger(__name__)

INTERNAL_API_KEY_HEADER = "X-Authorization"

_key_lock = threading.Lock()
_cached_key: str | None = None


def internal_api_key() -> str:
    """Read once per container: the parameter is a SecureString and rarely changes."""
    global _cached_key

    with _key_lock:
        if _cached_key is None:
            client = boto3.client("ssm", region_name=settings.aws_region)
            answer = client.get_parameter(
                Name=settings.internal_api_key_parameter, WithDecryption=True
            )
            _cached_key = answer["Parameter"]["Value"]
        return _cached_key


async def download(client: httpx.AsyncClient, url: str, target: Path) -> Path:
    async with client.stream("GET", url) as answer:
        answer.raise_for_status()
        with target.open("wb") as file:
            async for chunk in answer.aiter_bytes():
                file.write(chunk)
    return target


async def reserve_output_urls(
    client: httpx.AsyncClient, url: str, file_paths: list[str]
) -> dict[str, str]:
    answer = await client.post(
        url,
        json={"filePaths": file_paths},
        headers={INTERNAL_API_KEY_HEADER: internal_api_key()},
    )
    answer.raise_for_status()

    files = answer.json().get("files", [])
    reserved = {entry["name"]: entry["uploadUrl"] for entry in files}

    missing = [path for path in file_paths if path not in reserved]
    if missing:
        raise RuntimeError(f"No upload URL came back for {', '.join(missing)}")

    return reserved


async def upload(client: httpx.AsyncClient, url: str, source: Path) -> None:
    answer = await client.put(url, content=source.read_bytes())
    answer.raise_for_status()


async def complete(
    client: httpx.AsyncClient, callback_url: str, status: str, error: JobError | None = None
) -> None:
    outcome = JobOutcome(status=status, error=error)
    answer = await client.post(
        callback_url,
        json=outcome.model_dump(exclude_none=True),
        headers={INTERNAL_API_KEY_HEADER: internal_api_key()},
    )
    answer.raise_for_status()
    logger.info("Reported %s for the job", status)
