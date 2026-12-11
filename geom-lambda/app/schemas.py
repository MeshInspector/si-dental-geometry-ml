from __future__ import annotations

from typing import Any

from pydantic import BaseModel, ConfigDict, Field

OUTPUT_JSON = "output.json"
OUTPUT_IMAGE = "pair.png"

COMPLETED = "Completed"
FAILED = "Failed"

SEGMENTATION = "segmentation"
ARTICULATION = "articulation"

ROLE_UPPER = "upper"
ROLE_LOWER = "lower"


class ModelRef(BaseModel):
    model_config = ConfigDict(extra="ignore", protected_namespaces=())

    model_id: str
    function_name: str


class InputFile(BaseModel):
    """`role` and `occlusal_direction` are set only by the tasks that have them."""

    model_config = ConfigDict(extra="ignore")

    download_url: str
    role: str | None = None
    occlusal_direction: list[float] | None = None


class GeomInvocation(BaseModel):
    """
    What workflow-jobs-service invokes this Lambda with. `job_type` says which task to run; its absence
    means segmentation, the only job there ever was.
    """

    model_config = ConfigDict(extra="ignore")

    job_uid: str
    case_id: str | None = None
    callback_url: str
    output_presigned_urls_url: str
    job_type: str = SEGMENTATION
    models: dict[str, ModelRef] = Field(default_factory=dict)
    # Refused by the task, not here: a validation error would skip the callback.
    input_files: list[InputFile] = Field(default_factory=list)
    segmentation_method: str | None = None  # None -> SEGMENTATION_METHOD
    # The caller's case parameters for the task.json, opaque to the service and to this wrapper alike:
    # DgmlService is the one that knows what they mean. Absent when the caller sent none.
    metadata: dict[str, Any] | None = None


class JobError(BaseModel):
    type: str | None = None
    message: str | None = None


class JobOutcome(BaseModel):
    """The body posted back to `callback_url`."""

    status: str
    error: JobError | None = None
