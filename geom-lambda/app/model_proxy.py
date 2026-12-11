from __future__ import annotations

import json
import logging
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any

import boto3
from botocore.config import Config
from botocore.exceptions import BotoCoreError, ClientError

from .config import settings
from .schemas import JobError, ModelRef

logger = logging.getLogger(__name__)

UNAVAILABLE = "ModelUnavailable"

# All the binary is told. The reason lives in ModelProxy.failure and reaches the callback intact.
PROXY_ERROR_BODY = b'{"error":{"type":"ProxyError","message":"the model call failed"}}'

_client_lock = threading.Lock()
_client: Any = None


def lambda_client() -> Any:
    """One per container: building a client parses the service model, and it is not cheap."""
    global _client

    with _client_lock:
        if _client is None:
            _client = boto3.client(
                "lambda",
                region_name=settings.aws_region,
                config=Config(
                    read_timeout=settings.model_invoke_timeout_seconds,
                    connect_timeout=10,
                    # A retry here is a second cold start: another model load, billed again.
                    retries={"max_attempts": 0},
                    tcp_keepalive=True,
                ),
            )
    return _client


def failure_in(model_id: str, payload: bytes) -> JobError | None:
    """A failed model answers 200 with an error envelope, so the bytes have to be looked at."""
    try:
        answer = json.loads(payload)
    except (ValueError, UnicodeDecodeError):
        return JobError(type=UNAVAILABLE, message=f"model '{model_id}' answered with non-JSON bytes")

    if not isinstance(answer, dict):
        return JobError(
            type=UNAVAILABLE,
            message=f"model '{model_id}' answered with {type(answer).__name__}, expected an object",
        )

    envelope = answer.get("error")
    if envelope is None:
        return None

    fields = envelope if isinstance(envelope, dict) else {}
    return JobError(
        type=str(fields.get("type") or UNAVAILABLE),
        message=f"model '{model_id}': {fields.get('message') or envelope}",
    )


class ModelProxy:
    """
    DgmlService speaks nothing but HTTP to `-occlusalAiUrl`, so this invokes the model Lambda on its
    behalf over loopback. Direct invocation, not the route through workflow-jobs-service: that one is
    capped at 30s by API Gateway and a cold model needs ~40s.
    """

    def __init__(self, model: ModelRef, case_id: str | None = None) -> None:
        self._model = model
        self._case_id = case_id
        self._failure: JobError | None = None
        self._failure_lock = threading.Lock()
        self._server = ThreadingHTTPServer(("127.0.0.1", settings.model_proxy_port), _make_handler(self))
        self._thread = threading.Thread(target=self._server.serve_forever, daemon=True)

    @property
    def url(self) -> str:
        host, port = self._server.server_address[:2]
        return f"http://{host}:{port}/"

    @property
    def failure(self) -> JobError | None:
        with self._failure_lock:
            return self._failure

    def _record(self, failure: JobError) -> None:
        with self._failure_lock:
            if self._failure is None:  # the first failure is the one that explains the run
                self._failure = failure

    def answer(self, body: bytes) -> tuple[int, bytes]:
        name = self._model.function_name
        if self._case_id:
            body = json.dumps({**json.loads(body), "case_id": self._case_id}).encode()
        try:
            answer = lambda_client().invoke(
                FunctionName=name, InvocationType="RequestResponse", Payload=body
            )
        except (BotoCoreError, ClientError) as exception:
            logger.exception(json.dumps({"event": "model_invoke_failed", "function": name, "case_id": self._case_id}))
            self._record(JobError(type=UNAVAILABLE, message=f"invoking '{name}' failed: {exception}"))
            return 502, PROXY_ERROR_BODY

        payload = answer["Payload"].read()

        if answer.get("FunctionError"):
            detail = payload[:500].decode("utf-8", "replace")
            logger.error(
                json.dumps(
                    {
                        "event": "model_function_error",
                        "function": name,
                        "case_id": self._case_id,
                        "error": answer["FunctionError"],
                        "detail": detail,
                    }
                )
            )
            self._record(JobError(type=UNAVAILABLE, message=f"'{name}' raised: {detail}"))
            return 502, PROXY_ERROR_BODY

        failure = failure_in(self._model.model_id, payload)
        if failure is not None:
            logger.error(
                json.dumps(
                    {
                        "event": "model_error_envelope",
                        "function": name,
                        "case_id": self._case_id,
                        "detail": failure.message,
                    }
                )
            )
            self._record(failure)
            return 502, PROXY_ERROR_BODY

        return 200, payload

    def __enter__(self) -> "ModelProxy":
        self._thread.start()
        logger.info("Model proxy on %s invoking %s", self.url, self._model.function_name)
        return self

    def __exit__(self, *_: object) -> None:
        self._server.shutdown()
        self._server.server_close()
        self._thread.join(timeout=5)


def _make_handler(proxy: ModelProxy) -> type[BaseHTTPRequestHandler]:
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def do_POST(self) -> None:  # noqa: N802 - the name is BaseHTTPRequestHandler's
            length = int(self.headers.get("Content-Length", "0"))
            body = self.rfile.read(length)
            status, answer = proxy.answer(body)
            self._reply(status, answer)

        def _reply(self, status: int, body: bytes) -> None:
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_: object) -> None:
            pass

    return Handler
