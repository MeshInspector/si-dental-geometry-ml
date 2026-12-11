from __future__ import annotations

import asyncio
import json
import logging
import tempfile
from collections.abc import Awaitable, Callable
from contextlib import ExitStack
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import anyio
import httpx

from . import dgml, workflow_api
from .config import settings
from .inputs import download_all, download_by_role, pick_scan
from .model_proxy import ModelProxy
from .schemas import (
    ARTICULATION,
    COMPLETED,
    FAILED,
    GeomInvocation,
    JobError,
    OUTPUT_IMAGE,
    OUTPUT_JSON,
    ROLE_LOWER,
    ROLE_UPPER,
    SEGMENTATION,
)

logger = logging.getLogger(__name__)

OCCLUSAL = "occlusal"
CYLINDRICAL = "cylindrical"
SINGLE_SCAN = "output"

Outcome = tuple[str, JobError | None]


@dataclass(frozen=True)
class Scan:
    path: Path
    metadata: dict[str, Any] | None


async def run_job(invocation: GeomInvocation) -> dict:
    """
    Reports the outcome to `callback_url` whatever happens - a job left without a callback is one the
    client polls until it times out.
    """
    logger.info(
        json.dumps(
            {
                "event": "job_start",
                "job_type": invocation.job_type,
                "job_uid": invocation.job_uid,
                "case_id": invocation.case_id,
            }
        )
    )

    async with httpx.AsyncClient(timeout=settings.http_timeout_seconds, follow_redirects=True) as client:
        status, error = FAILED, JobError(type="UnknownError", message="the job did not run")

        try:
            with tempfile.TemporaryDirectory(dir=settings.work_dir) as work:
                status, error = await task_of(invocation)(client, invocation, Path(work))
        except dgml.DgmlFailed as exception:
            logger.exception(
                json.dumps({"event": "job_failed", "job_uid": invocation.job_uid, "case_id": invocation.case_id})
            )
            error = JobError(type=exception.error_type, message=str(exception))
        except Exception as exception:  # noqa: BLE001 - the callback must go out for any failure
            logger.exception(
                json.dumps({"event": "job_failed", "job_uid": invocation.job_uid, "case_id": invocation.case_id})
            )
            error = JobError(type=type(exception).__name__, message=str(exception))

        await _report(client, invocation, status, error)
        return {"job_uid": invocation.job_uid, "status": status}


def task_of(
    invocation: GeomInvocation,
) -> Callable[[httpx.AsyncClient, GeomInvocation, Path], Awaitable[Outcome]]:
    """An unknown `job_type` is refused rather than segmented: only its absence means segmentation."""
    tasks = {SEGMENTATION: _segment, ARTICULATION: _articulate}

    task = tasks.get(invocation.job_type.strip().lower())
    if task is None:
        raise ValueError(f"Unknown job_type '{invocation.job_type}'")

    return task


async def _segment(client: httpx.AsyncClient, invocation: GeomInvocation, work: Path) -> Outcome:
    """
    One DgmlService run per scan, each answering with `<name>.ply`, `<name>.bin`, `<name>.json`. The
    runs go in parallel - the model call dominates and the proxies serve both - and the job fails when
    any of them does.
    """
    scans = await segmentation_scans(client, invocation, work / "input")
    upload_urls = await workflow_api.reserve_output_urls(
        client,
        invocation.output_presigned_urls_url,
        [f"{name}{suffix}" for name in scans for suffix in (".ply", ".bin", ".json")],
    )

    with ExitStack() as stack:
        proxies = _proxies(stack, invocation, (OCCLUSAL, CYLINDRICAL))
        # Waits for every run before the proxies close: a failed jaw must not cut the other one off.
        outcomes = await asyncio.gather(
            *(
                _segment_scan(client, invocation, work, name, scan, upload_urls, proxies)
                for name, scan in scans.items()
            ),
            return_exceptions=True,
        )

    for name, outcome in zip(scans, outcomes):
        prefix = f"{name} jaw: " if len(scans) > 1 else ""
        if isinstance(outcome, dgml.DgmlFailed):
            raise dgml.DgmlFailed(prefix + str(outcome), outcome.error_type) from outcome
        if isinstance(outcome, BaseException):
            raise outcome
        status, error = outcome
        if status == FAILED:
            return FAILED, JobError(type=error.type, message=prefix + (error.message or ""))
    return COMPLETED, None


async def segmentation_scans(
    client: httpx.AsyncClient, invocation: GeomInvocation, into: Path
) -> dict[str, Scan]:
    """
    Inputs without a role are one scan, named `output`. Inputs with roles are jaws, named by their role,
    which is also the jaw type the teeth are numbered as; a scan's own occlusal direction beats the
    job's `metadata`.
    """
    if not any(file.role for file in invocation.input_files):
        downloaded = await download_all(client, [file.download_url for file in invocation.input_files], into)
        return {SINGLE_SCAN: Scan(pick_scan(downloaded), invocation.metadata)}

    jaws = await download_by_role(client, invocation.input_files, into)
    unknown = [role for role in jaws if role not in (ROLE_UPPER, ROLE_LOWER)]
    if unknown:
        raise ValueError(f"Unknown jaw role '{unknown[0]}'")

    scans = {}
    for role, jaw in jaws.items():
        metadata = {**(invocation.metadata or {}), "jawType": role}
        if jaw.occlusal_direction:
            metadata["occlusal"] = jaw.occlusal_direction
        scans[role] = Scan(jaw.scan, metadata)
    return scans


async def _segment_scan(
    client: httpx.AsyncClient,
    invocation: GeomInvocation,
    work: Path,
    name: str,
    scan: Scan,
    upload_urls: dict[str, str],
    proxies: dict[str, ModelProxy],
) -> Outcome:
    status_path = work / f"{name}.json"
    argv = dgml.write_segmentation_task(
        task_path=work / f"{name}-task.json",
        scan=scan.path,
        ply_url=upload_urls[f"{name}.ply"],
        bin_url=upload_urls[f"{name}.bin"],
        status_path=status_path,
        occlusal_ai_url=_url_of(proxies, OCCLUSAL),
        cylindrical_ai_url=_url_of(proxies, CYLINDRICAL),
        method=invocation.segmentation_method,
        metadata=scan.metadata,
    )
    await _run(argv, proxies)

    report = dgml.read_status(status_path)
    await workflow_api.upload(client, upload_urls[status_path.name], status_path)

    return _outcome(report, "SegmentationError")


async def _articulate(client: httpx.AsyncClient, invocation: GeomInvocation, work: Path) -> Outcome:
    """
    `output.json` is the answer, so it is uploaded whenever it was written. The segmentation of each jaw
    comes with it as `<role>.ply` and `<role>.bin`, the files a segmentation job answers with.
    """
    roles = (ROLE_UPPER, ROLE_LOWER)
    jaws = await download_by_role(client, invocation.input_files, work / "input")
    missing = [role for role in roles if role not in jaws]
    if missing:
        raise ValueError(f"No scan for the {' and '.join(missing)} jaw")

    ply_names = {role: f"{role}.ply" for role in roles}
    bin_names = {role: f"{role}.bin" for role in roles}
    upload_urls = await workflow_api.reserve_output_urls(
        client,
        invocation.output_presigned_urls_url,
        [OUTPUT_JSON, OUTPUT_IMAGE, *ply_names.values(), *bin_names.values()],
    )

    status_path = work / OUTPUT_JSON

    with ExitStack() as stack:
        proxies = _proxies(stack, invocation, (OCCLUSAL, ARTICULATION))
        argv = dgml.write_articulation_task(
            task_path=work / "task.json",
            jaws=jaws,
            status_path=status_path,
            image_url=upload_urls[OUTPUT_IMAGE],
            ply_urls={role: upload_urls[name] for role, name in ply_names.items()},
            bin_urls={role: upload_urls[name] for role, name in bin_names.items()},
            occlusal_ai_url=_url_of(proxies, OCCLUSAL),
            articulation_ai_url=_url_of(proxies, ARTICULATION),
            case_name=invocation.job_uid,
            metadata=invocation.metadata,
        )
        await _run(argv, proxies)

    report = dgml.read_status(status_path)
    await workflow_api.upload(client, upload_urls[OUTPUT_JSON], status_path)

    return _outcome(report, "ArticulationError")


def _proxies(stack: ExitStack, invocation: GeomInvocation, names: tuple[str, ...]) -> dict[str, ModelProxy]:
    return {
        name: stack.enter_context(ModelProxy(model, invocation.case_id))
        for name in names
        if (model := invocation.models.get(name))
    }


def _url_of(proxies: dict[str, ModelProxy], name: str) -> str | None:
    proxy = proxies.get(name)
    return proxy.url if proxy else None


async def _run(argv: list[str], proxies: dict[str, ModelProxy]) -> None:
    try:
        await anyio.to_thread.run_sync(dgml.run, argv)
    except dgml.DgmlFailed as exception:
        # The binary only saw a 502 and reports its own version of it; say what actually broke.
        failure = next((p.failure for p in proxies.values() if p.failure), None)
        if failure is None:
            raise
        raise dgml.DgmlFailed(
            failure.message or "the model call failed", failure.type or "ModelUnavailable"
        ) from exception


def _outcome(report: dict, error_type: str) -> Outcome:
    if str(report.get("status", "")).lower() == "ok":
        return COMPLETED, None

    return FAILED, JobError(
        type=error_type,
        message=str(report.get("error") or "DgmlService reported a failed run"),
    )


async def _report(
    client: httpx.AsyncClient, invocation: GeomInvocation, status: str, error: JobError | None
) -> None:
    try:
        await workflow_api.complete(client, invocation.callback_url, status, error)
    except Exception:  # noqa: BLE001 - already failing; the log is all that is left
        logger.exception(
            json.dumps(
                {
                    "event": "callback_failed",
                    "status": status,
                    "job_uid": invocation.job_uid,
                    "case_id": invocation.case_id,
                }
            )
        )
