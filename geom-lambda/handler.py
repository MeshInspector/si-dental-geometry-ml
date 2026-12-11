from __future__ import annotations

import asyncio
import logging
from typing import Any

from mangum import Mangum

from app.job import run_job
from app.main import app
from app.schemas import GeomInvocation

logger = logging.getLogger(__name__)

_http = Mangum(app, lifespan="off")

_HTTP_EVENT_MARKERS = ("requestContext", "rawPath", "httpMethod", "routeKey")


def _is_http_event(event: Any) -> bool:
    return isinstance(event, dict) and any(marker in event for marker in _HTTP_EVENT_MARKERS)


def handler(event: Any, context: Any) -> Any:
    """
    Two shapes arrive here. workflow-jobs-service invokes the function directly with the job payload,
    which Mangum cannot read — it expects an API Gateway or Function URL event. So the payload is run
    as a job, and anything HTTP-shaped goes to FastAPI.
    """
    if _is_http_event(event):
        return _http(event, context)

    invocation = GeomInvocation.model_validate(event)
    logger.info("Direct invocation for job %s", invocation.job_uid)
    return asyncio.run(run_job(invocation))
