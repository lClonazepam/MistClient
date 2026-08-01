FROM debian:bookworm-slim AS build

RUN apt-get update \
  && apt-get install -y --no-install-recommends ca-certificates cmake g++ git libssl-dev make pkg-config \
  && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  && cmake --build build -j 2 \
  && ctest --test-dir build --output-on-failure

RUN ./build/mist_server --host 127.0.0.1 --port 18080 > /tmp/mist-server.log 2>&1 & \
  server_pid=$!; \
  ./build/mist_api_test http://127.0.0.1:18080; \
  result=$?; \
  kill $server_pid; \
  wait $server_pid || true; \
  exit $result

FROM debian:bookworm-slim

RUN apt-get update \
  && apt-get install -y --no-install-recommends ca-certificates libssl3 \
  && rm -rf /var/lib/apt/lists/* \
  && useradd --system --home /nonexistent --shell /usr/sbin/nologin mist \
  && mkdir -p /app/relay \
  && chown mist:mist /app/relay

WORKDIR /app
COPY --from=build /src/build/mist_server /app/mist_server
COPY --from=build /src/LICENSE /usr/share/doc/mist/LICENSE

USER mist
EXPOSE 18080

CMD ["/app/mist_server", "--host", "0.0.0.0", "--port", "18080"]
