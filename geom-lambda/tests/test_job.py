from __future__ import annotations

import asyncio
import json
from pathlib import Path

import httpx
import pytest

from app import job
from app.config import settings
from app.dgml import NO_NETWORK, DgmlFailed, read_status, write_articulation_task, write_segmentation_task
from app.inputs import Jaw, download_by_role, name_of, pick_scan
from app.job import task_of
from app.model_proxy import UNAVAILABLE, failure_in
from app.schemas import COMPLETED, FAILED, ROLE_LOWER, ROLE_UPPER, SEGMENTATION, GeomInvocation, InputFile

def write(directory: Path, name: str, text: str) -> Path:
    path = directory / name
    path.write_text(text, encoding="utf-8")
    return path


def test_name_comes_from_the_url_path_not_the_query(self=None) -> None:
    url = "https://bucket.s3.amazonaws.com/jobs/a/b/input/meta.json?X-Amz-Signature=abc&x=y.ply"
    assert name_of(url) == "meta.json"


def test_the_scan_is_the_mesh_among_the_inputs(tmp_path: Path) -> None:
    notes = write(tmp_path, "0-notes.json", json.dumps({"hello": "world"}))
    scan = write(tmp_path, "1-anything.ctm", "not really a mesh")

    assert pick_scan([notes, scan]) == scan


def test_a_scan_alone_makes_a_task_without_metadata(tmp_path: Path) -> None:
    scan = write(tmp_path, "0-scan.ply", "mesh")

    assert pick_scan([scan]) == scan
    task_path = tmp_path / "task.json"
    write_segmentation_task(
        task_path, scan, "https://s3/o.ply", "https://s3/o.bin", tmp_path / "status.json", None, None
    )
    assert "metadata" not in json.loads(task_path.read_text(encoding="utf-8"))


def test_no_inputs_is_no_scan() -> None:
    with pytest.raises(ValueError, match="No scan"):
        pick_scan([])


def test_the_task_json_carries_both_outputs_and_a_local_status_file(tmp_path: Path) -> None:
    scan = tmp_path / "scan.ctm"
    task_path = tmp_path / "task.json"

    argv = write_segmentation_task(
        task_path, scan, "https://s3/ply", "https://s3/bin", tmp_path / "output.json",
        "http://127.0.0.1:9/", "http://127.0.0.1:10/",
    )
    task = json.loads(task_path.read_text(encoding="utf-8"))

    assert argv[argv.index("-segmentation") + 1] == str(task_path)
    assert task["scan"] == str(scan)
    assert task["output_ply"] == "https://s3/ply"
    assert task["output_bin"] == "https://s3/bin"
    assert task["output_status"] == str(tmp_path / "output.json")
    assert task["occlusalAiUrl"] == "http://127.0.0.1:9/"
    assert task["cylindricalAiUrl"] == "http://127.0.0.1:10/"


def test_the_method_comes_from_the_invocation_when_it_carries_one(tmp_path: Path) -> None:
    task_path = tmp_path / "task.json"

    write_segmentation_task(
        task_path, tmp_path / "scan.ctm", "https://s3/ply", "https://s3/bin", tmp_path / "output.json",
        None, None, "cylindrical",
    )

    assert json.loads(task_path.read_text(encoding="utf-8"))["method"] == "cylindrical"


def test_the_method_falls_back_to_the_setting(tmp_path: Path) -> None:
    task_path = tmp_path / "task.json"

    write_segmentation_task(
        task_path, tmp_path / "scan.ctm", "https://s3/ply", "https://s3/bin", tmp_path / "output.json",
        None, None, None,
    )

    assert json.loads(task_path.read_text(encoding="utf-8"))["method"] == settings.method


def test_the_invocation_metadata_goes_into_the_task_json_inline(tmp_path: Path) -> None:
    task_path = tmp_path / "task.json"
    metadata = {"caseName": "case-42", "method": "cylindrical", "occlusal": [0.0, 0.0, 1.0]}

    write_segmentation_task(
        task_path, tmp_path / "scan.ctm", "https://s3/ply", "https://s3/bin", tmp_path / "output.json",
        None, None, None, metadata,
    )

    assert json.loads(task_path.read_text(encoding="utf-8"))["metadata"] == metadata


def test_the_task_json_omits_the_ai_urls_when_no_model_was_given(tmp_path: Path) -> None:
    task_path = tmp_path / "task.json"

    write_segmentation_task(
        task_path, tmp_path / "scan.ctm", "https://s3/ply", "https://s3/bin", tmp_path / "output.json", None, None
    )
    task = json.loads(task_path.read_text(encoding="utf-8"))

    assert "occlusalAiUrl" not in task
    assert "cylindricalAiUrl" not in task


def test_a_missing_status_file_is_a_failure(tmp_path: Path) -> None:
    with pytest.raises(DgmlFailed, match="no status json"):
        read_status(tmp_path / "output.json")


def test_status_json_is_returned_as_parsed(tmp_path: Path) -> None:
    path = write(tmp_path, "output.json", json.dumps({"status": "ok", "teeth": []}))

    assert read_status(path)["status"] == "ok"


def test_the_invocation_ignores_fields_it_does_not_know() -> None:
    invocation = GeomInvocation.model_validate(
        {
            "job_uid": "job-1",
            "callback_url": "https://api/callback",
            "output_presigned_urls_url": "https://api/output",
            "input_files": [{"download_url": "https://s3/scan.ctm"}],
            "models": {"occlusal": {"model_id": "m1", "function_name": "seg-m1", "extra": 1}},
            "something_new": True,
        }
    )

    assert invocation.models["occlusal"].model_id == "m1"


def test_the_model_ref_carries_the_function_name_when_the_service_sends_one() -> None:
    invocation = GeomInvocation.model_validate(
        {
            "job_uid": "job-1",
            "callback_url": "https://api/callback",
            "output_presigned_urls_url": "https://api/output",
            "input_files": [{"download_url": "https://s3/scan.ctm"}],
            "models": {
                "occlusal": {
                    "model_id": "m1",
                    "function_name": "ml-ios-segmentation-dev-m1-lambda",
                }
            },
        }
    )

    assert invocation.models["occlusal"].function_name == "ml-ios-segmentation-dev-m1-lambda"


def test_a_clean_answer_is_not_a_failure() -> None:
    assert failure_in("m1", b'{"prediction":{"instances":[]}}') is None


def test_the_error_envelope_keeps_its_own_type() -> None:
    payload = b'{"error":{"type":"ClientInputError","message":"image_png_b64 is required"}}'

    failure = failure_in("m1", payload)

    assert failure is not None
    assert failure.type == "ClientInputError"
    assert "image_png_b64 is required" in (failure.message or "")


def test_bytes_that_are_not_json_are_a_failure() -> None:
    failure = failure_in("m1", b"<html>502</html>")

    assert failure is not None
    assert failure.type == UNAVAILABLE


def test_the_job_type_defaults_to_segmentation() -> None:
    invocation = GeomInvocation.model_validate(
        {
            "job_uid": "job-1",
            "callback_url": "https://api/callback",
            "output_presigned_urls_url": "https://api/output",
            "input_files": [{"download_url": "https://s3/scan.ctm"}],
        }
    )

    assert invocation.job_type == SEGMENTATION
    assert invocation.input_files[0].role is None
    assert invocation.metadata is None
    assert task_of(invocation) is not None


def test_the_invocation_keeps_metadata_as_it_arrived() -> None:
    invocation = GeomInvocation.model_validate(
        {
            "job_uid": "job-1",
            "job_type": "articulation",
            "callback_url": "https://api/callback",
            "output_presigned_urls_url": "https://api/output",
            "metadata": {"postprocess": False, "canvas": {"widthPx": 640}, "caseName": "case-42"},
        }
    )

    assert invocation.metadata == {"postprocess": False, "canvas": {"widthPx": 640}, "caseName": "case-42"}


def test_an_articulation_invocation_carries_its_scans_with_roles() -> None:
    invocation = GeomInvocation.model_validate(
        {
            "job_uid": "job-1",
            "job_type": "articulation",
            "callback_url": "https://api/callback",
            "output_presigned_urls_url": "https://api/output",
            "input_files": [
                {"role": "upper", "download_url": "https://s3/upper.ctm", "occlusal_direction": [0.0, 0.0, -1.0]},
                {"role": "lower", "download_url": "https://s3/lower.ctm"},
            ],
            "models": {"articulation": {"model_id": "a1", "function_name": "articulation-a1"}},
        }
    )

    assert [f.role for f in invocation.input_files] == ["upper", "lower"]
    assert invocation.input_files[0].occlusal_direction == [0.0, 0.0, -1.0]
    assert invocation.input_files[1].occlusal_direction is None


def test_a_job_type_nobody_serves_is_refused_rather_than_segmented() -> None:
    invocation = GeomInvocation.model_validate(
        {
            "job_uid": "job-1",
            "job_type": "final_position",
            "callback_url": "https://api/callback",
            "output_presigned_urls_url": "https://api/output",
        }
    )

    with pytest.raises(ValueError, match="Unknown job_type"):
        task_of(invocation)


def test_the_articulation_task_json_names_both_jaws_and_the_flag_says_which_format(tmp_path: Path) -> None:
    task_path = tmp_path / "task.json"

    argv = write_articulation_task(
        task_path=task_path,
        jaws={
            ROLE_UPPER: Jaw(tmp_path / "upper.ctm", [0.0, 0.0, -1.0]),
            ROLE_LOWER: Jaw(tmp_path / "lower.ctm", None),
        },
        status_path=tmp_path / "output.json",
        image_url="https://s3/pair.png",
        ply_urls={ROLE_UPPER: "https://s3/upper.ply", ROLE_LOWER: "https://s3/lower.ply"},
        bin_urls={ROLE_UPPER: "https://s3/upper.bin", ROLE_LOWER: "https://s3/lower.bin"},
        occlusal_ai_url="http://127.0.0.1:9/",
        articulation_ai_url="http://127.0.0.1:10/",
        case_name="job-1",
    )
    task = json.loads(task_path.read_text(encoding="utf-8"))

    assert argv[argv.index("-articulation") + 1] == str(task_path)
    assert task["scan_upper"] == str(tmp_path / "upper.ctm")
    assert task["scan_lower"] == str(tmp_path / "lower.ctm")
    assert task["output_status"] == str(tmp_path / "output.json")
    assert task["output_image"] == "https://s3/pair.png"
    assert task["output_ply_upper"] == "https://s3/upper.ply"
    assert task["output_bin_upper"] == "https://s3/upper.bin"
    assert task["output_ply_lower"] == "https://s3/lower.ply"
    assert task["output_bin_lower"] == "https://s3/lower.bin"
    assert task["occlusalAiUrl"] == "http://127.0.0.1:9/"
    assert task["articulationAiUrl"] == "http://127.0.0.1:10/"
    assert task["occlusal_upper"] == [0.0, 0.0, -1.0]
    assert task["caseName"] == "job-1"
    assert "occlusal_lower" not in task
    assert "method" not in task
    assert "metadata" not in task


def test_no_articulation_model_asks_for_no_network_rather_than_the_default_port(tmp_path: Path) -> None:
    task_path = tmp_path / "task.json"

    write_articulation_task(
        task_path=task_path,
        jaws={
            ROLE_UPPER: Jaw(tmp_path / "upper.ctm", None),
            ROLE_LOWER: Jaw(tmp_path / "lower.ctm", None),
        },
        status_path=tmp_path / "output.json",
        image_url="https://s3/pair.png",
        ply_urls={},
        bin_urls={},
        occlusal_ai_url="http://127.0.0.1:9/",
        articulation_ai_url=None,
    )

    assert json.loads(task_path.read_text(encoding="utf-8"))["articulationAiUrl"] == NO_NETWORK


def test_the_articulation_task_json_carries_the_metadata_inline(tmp_path: Path) -> None:
    task_path = tmp_path / "task.json"
    metadata = {"postprocess": False, "caseName": "case-42"}

    write_articulation_task(
        task_path=task_path,
        jaws={
            ROLE_UPPER: Jaw(tmp_path / "upper.ctm", None),
            ROLE_LOWER: Jaw(tmp_path / "lower.ctm", None),
        },
        status_path=tmp_path / "output.json",
        image_url="https://s3/pair.png",
        ply_urls={},
        bin_urls={},
        occlusal_ai_url="http://127.0.0.1:9/",
        articulation_ai_url=None,
        case_name="job-1",
        metadata=metadata,
    )
    task = json.loads(task_path.read_text(encoding="utf-8"))

    assert task["metadata"] == metadata
    assert task["caseName"] == "job-1"


def test_an_articulation_input_without_a_role_is_refused(tmp_path: Path) -> None:
    import asyncio

    with pytest.raises(ValueError, match="carries no role"):
        asyncio.run(
            download_by_role(None, [InputFile(download_url="https://s3/upper.ctm")], tmp_path)
        )


def invocation_with(input_files: list[dict], metadata: dict | None = None) -> GeomInvocation:
    return GeomInvocation.model_validate(
        {
            "job_uid": "job-1",
            "callback_url": "https://api/callback",
            "output_presigned_urls_url": "https://api/output",
            "input_files": input_files,
            "metadata": metadata,
        }
    )


def fake_storage() -> httpx.AsyncClient:
    return httpx.AsyncClient(transport=httpx.MockTransport(lambda request: httpx.Response(200, content=b"mesh")))


def scans_of(invocation: GeomInvocation, into: Path) -> dict:
    async def go() -> dict:
        async with fake_storage() as client:
            return await job.segmentation_scans(client, invocation, into)

    return asyncio.run(go())


def test_inputs_without_roles_are_one_scan_named_output(tmp_path: Path) -> None:
    metadata = {"jawType": "Upper"}

    scans = scans_of(invocation_with([{"download_url": "https://s3/scan.ctm"}], metadata), tmp_path)

    assert list(scans) == ["output"]
    assert scans["output"].metadata == metadata


def test_jaws_are_named_by_role_and_carry_their_own_jaw_type_and_direction(tmp_path: Path) -> None:
    invocation = invocation_with(
        [
            {"role": "Upper", "download_url": "https://s3/a.ctm", "occlusal_direction": [0.0, 0.0, -1.0]},
            {"role": "lower", "download_url": "https://s3/b.ctm"},
        ],
        {"caseName": "case-42", "jawType": "Lower", "occlusal": [1.0, 0.0, 0.0]},
    )

    scans = scans_of(invocation, tmp_path)

    assert scans["upper"].metadata == {"caseName": "case-42", "jawType": "upper", "occlusal": [0.0, 0.0, -1.0]}
    assert scans["lower"].metadata == {"caseName": "case-42", "jawType": "lower", "occlusal": [1.0, 0.0, 0.0]}
    assert scans["upper"].path.read_bytes() == b"mesh"


def test_a_role_that_is_not_a_jaw_is_refused(tmp_path: Path) -> None:
    with pytest.raises(ValueError, match="Unknown jaw role 'output'"):
        scans_of(invocation_with([{"role": "output", "download_url": "https://s3/a.ctm"}]), tmp_path)


def segment_jaws(monkeypatch: pytest.MonkeyPatch, tmp_path: Path, runs: dict, input_files: list | None = None) -> tuple:
    """`runs` says what the DgmlService run of each scan does: writes this report, or raises this."""
    if input_files is None:
        input_files = [{"role": role, "download_url": f"https://s3/{role}.ctm"} for role in runs]
    invocation = invocation_with(input_files)
    reserved: list[str] = []

    async def reserve(client, url, names):
        reserved.extend(names)
        return {name: f"https://s3/out/{name}" for name in names}

    async def run_dgml(argv, proxies):
        task = json.loads(Path(argv[-1]).read_text(encoding="utf-8"))
        answer = runs[Path(task["output_status"]).stem]
        if isinstance(answer, Exception):
            raise answer
        Path(task["output_status"]).write_text(json.dumps(answer), encoding="utf-8")

    async def upload(client, url, path):
        pass

    monkeypatch.setattr(job.workflow_api, "reserve_output_urls", reserve)
    monkeypatch.setattr(job.workflow_api, "upload", upload)
    monkeypatch.setattr(job, "_run", run_dgml)

    async def go():
        async with fake_storage() as client:
            return await job._segment(client, invocation, tmp_path)

    return asyncio.run(go()), reserved


def test_both_jaws_done_is_a_completed_job_with_outputs_per_jaw(monkeypatch, tmp_path: Path) -> None:
    outcome, reserved = segment_jaws(monkeypatch, tmp_path, {"upper": {"status": "ok"}, "lower": {"status": "ok"}})

    assert outcome == (COMPLETED, None)
    assert sorted(reserved) == sorted(
        ["upper.ply", "upper.bin", "upper.json", "lower.ply", "lower.bin", "lower.json"]
    )


def test_a_scan_without_a_role_keeps_the_output_names_and_unprefixed_errors(monkeypatch, tmp_path: Path) -> None:
    (status, error), reserved = segment_jaws(
        monkeypatch, tmp_path, {"output": {"status": "error", "error": "no teeth"}},
        [{"download_url": "https://s3/scan.ctm"}],
    )

    assert reserved == ["output.ply", "output.bin", "output.json"]
    assert status == FAILED
    assert error.message == "no teeth"


def test_one_failed_jaw_fails_the_job_and_names_the_jaw(monkeypatch, tmp_path: Path) -> None:
    (status, error), _ = segment_jaws(
        monkeypatch, tmp_path, {"upper": {"status": "ok"}, "lower": {"status": "error", "error": "no teeth"}}
    )

    assert status == FAILED
    assert error.message == "lower jaw: no teeth"


def test_a_crashed_jaw_run_keeps_its_error_type_and_names_the_jaw(monkeypatch, tmp_path: Path) -> None:
    with pytest.raises(DgmlFailed, match="upper jaw: boom") as failure:
        segment_jaws(monkeypatch, tmp_path, {"upper": DgmlFailed("boom", "NonZeroExit"), "lower": {"status": "ok"}})

    assert failure.value.error_type == "NonZeroExit"
