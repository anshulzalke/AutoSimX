FROM ubuntu:24.04 AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    cmake ninja-build g++ git ca-certificates \
    nlohmann-json3-dev libgtest-dev libpqxx-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt ./
COPY include ./include
COPY src ./src
COPY backend ./backend
COPY benchmarks ./benchmarks
COPY tests ./tests
COPY assets ./assets

RUN cmake -S . -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DAUTOSIMX_BUILD_QT_UI=OFF \
    -DAUTOSIMX_BUILD_BACKEND=ON \
    -DAUTOSIMX_BUILD_BENCHMARKS=ON \
    -DBUILD_TESTING=OFF && \
    cmake --build build --target autosimx_backend autosimx_runner autosimx_benchmarks -j

FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends \
    libstdc++6 libpqxx-7.8t64 && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=builder /src/build/autosimx_backend /app/autosimx_backend
COPY --from=builder /src/build/autosimx_runner /app/autosimx_runner
COPY --from=builder /src/build/autosimx_benchmarks /app/autosimx_benchmarks
COPY --from=builder /src/assets /app/assets

EXPOSE 8080
ENV AUTOSIMX_PORT=8080
CMD ["/app/autosimx_backend", "--port", "8080"]
