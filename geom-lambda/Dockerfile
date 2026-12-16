FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends python3 python3-venv ca-certificates \
    && rm -rf /var/lib/apt/lists/*

ENV PATH=/opt/venv/bin:$PATH
RUN python3 -m venv /opt/venv

COPY requirements.txt /tmp/requirements.txt
RUN pip install --no-cache-dir awslambdaric==4.0.2 -r /tmp/requirements.txt

# The bundle from scripts/bundle_linux.sh: DgmlService plus every .so it needs, rpath=$ORIGIN.
COPY DgmlService-linux-x64/ /opt/dgml/
RUN chmod +x /opt/dgml/DgmlService \
    && /opt/dgml/DgmlService 2>&1 | grep -q "Usage: DgmlService"

ENV LAMBDA_TASK_ROOT=/var/task
WORKDIR ${LAMBDA_TASK_ROOT}
COPY app/ ${LAMBDA_TASK_ROOT}/app/
COPY handler.py ${LAMBDA_TASK_ROOT}/

ENV DGML_BINARY=/opt/dgml/DgmlService \
    WORK_DIR=/tmp \
    SEGMENTATION_METHOD=occlusal

ENTRYPOINT ["/opt/venv/bin/python", "-m", "awslambdaric"]
CMD ["handler.handler"]
