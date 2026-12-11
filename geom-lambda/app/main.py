from __future__ import annotations

import logging
import os

from fastapi import FastAPI

from .job import run_job
from .schemas import GeomInvocation

_LOG_LEVEL = os.environ.get("LOG_LEVEL", "INFO").upper()
logging.basicConfig(level=_LOG_LEVEL)
logging.getLogger().setLevel(_LOG_LEVEL)

_record_factory = logging.getLogRecordFactory()


def _add_log_fields(*args, **kwargs):
    record = _record_factory(*args, **kwargs)
    record.__dict__["service.name"] = os.environ.get("SERVICE_NAME")
    record.environment = os.environ.get("ENVIRONMENT")
    return record


logging.setLogRecordFactory(_add_log_fields)

app = FastAPI(title="dgml geom service", version="1.0.0")


@app.get("/status")
async def status() -> dict:
    return {"status": "UP"}


@app.post("/v1/geom/run")
async def run(invocation: GeomInvocation) -> dict:
    """
    Answers once the run is over, so the caller sees the outcome. workflow-jobs-service does not use
    this route — it invokes the Lambda directly and waits for the callback instead.
    """
    return await run_job(invocation)
