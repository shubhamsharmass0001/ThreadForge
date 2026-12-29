# Multi-arch (linux/amd64 and linux/arm64) build, test, and benchmark image
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    clang \
    clang-format \
    clang-tidy \
    cmake \
    ninja-build \
    git \
    python3 \
    python3-pip \
    python3-venv \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

RUN python3 -m pip install --no-cache-dir --break-system-packages \
    pandas \
    matplotlib

WORKDIR /workspace
COPY . /workspace

RUN cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DTHREADFORGE_BUILD_TESTS=ON \
        -DTHREADFORGE_BUILD_EXAMPLES=ON \
        -DTHREADFORGE_BUILD_BENCHMARKS=ON \
    && cmake --build build --parallel \
    && ctest --test-dir build --output-on-failure

CMD ["/bin/bash"]
