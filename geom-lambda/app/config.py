from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Settings:
    dgml_binary: Path
    work_dir: Path
    internal_api_key_parameter: str
    aws_region: str
    run_timeout_seconds: int
    http_timeout_seconds: int
    model_invoke_timeout_seconds: int
    model_proxy_port: int
    method: str

    @staticmethod
    def from_env() -> "Settings":
        return Settings(
            dgml_binary=Path(os.environ.get("DGML_BINARY", "/opt/dgml/DgmlService")),
            work_dir=Path(os.environ.get("WORK_DIR", "/tmp")),
            internal_api_key_parameter=os.environ.get(
                "INTERNAL_API_KEY_PARAM",
                "/services/workflow-jobs-service/INTERNAL_API_KEY",
            ),
            aws_region=os.environ.get("AWS_REGION", "us-east-1"),
            run_timeout_seconds=int(os.environ.get("RUN_TIMEOUT_SECONDS", "900")),
            http_timeout_seconds=int(os.environ.get("HTTP_TIMEOUT_SECONDS", "60")),
            model_invoke_timeout_seconds=int(
                os.environ.get("MODEL_INVOKE_TIMEOUT_SECONDS", "310")
            ),
            model_proxy_port=int(os.environ.get("MODEL_PROXY_PORT", "0")),
            method=os.environ.get("SEGMENTATION_METHOD", "occlusal"),
        )


settings = Settings.from_env()
