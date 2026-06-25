FROM debian:bookworm-slim AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    ca-certificates \
    cmake \
    libcurl4-openssl-dev \
    libsqlite3-dev \
    nlohmann-json3-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --parallel

FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    libcurl4 \
    libsqlite3-0 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=builder /src/build/support_bot /usr/local/bin/support_bot

RUN useradd --system --uid 10001 --create-home bot \
    && mkdir -p /app/data \
    && chown -R bot:bot /app

USER bot
VOLUME ["/app/data"]

# The bot rewrites /app/data/heartbeat after every successful poll cycle. If it
# stops being refreshed the process is wedged and the container is unhealthy.
HEALTHCHECK --interval=60s --timeout=5s --start-period=30s --retries=3 \
    CMD test -n "$(find /app/data/heartbeat -mmin -3 2>/dev/null)" || exit 1

ENTRYPOINT ["/usr/local/bin/support_bot"]
