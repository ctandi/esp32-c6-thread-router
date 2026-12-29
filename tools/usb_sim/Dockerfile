# Home Assistant's OpenThread Border Router app with OpenThread's simulated radio and
# devices added, for testing USB mode without hardware (tools/usb_sim.py).
FROM debian:trixie-slim AS build
RUN apt-get update -q && apt-get install -qy --no-install-recommends git ca-certificates cmake ninja-build g++ python3
# The OpenThread version inside app 3.5.0 (ot-br-posix v2026.11.0).
ARG OPENTHREAD=ecd308b4a00f76d643b352f8f5c4ffc287bb33a2
RUN git init -q /ot && cd /ot && git fetch -q --depth 1 https://github.com/openthread/openthread.git ${OPENTHREAD} \
    && git checkout -q FETCH_HEAD && git submodule update -q --init --recursive --depth 1 \
    && cmake -S . -B build -G Ninja -DOT_PLATFORM=simulation -DOT_THREAD_VERSION=1.4 -DOT_RCP=ON \
       -DOT_APP_CLI=ON -DOT_APP_NCP=OFF -DOT_APP_RCP=ON -DOT_MTD=ON -DOT_FTD=ON -DOT_SRP_CLIENT=ON -DOT_ECDSA=ON \
       -DOT_COMPILE_WARNING_AS_ERROR=OFF \
    && ninja -C build ot-rcp ot-cli-ftd ot-cli-mtd

FROM ghcr.io/home-assistant/app-openthread-border-router:3.5.0
COPY --from=build /ot/build/examples/apps/ncp/ot-rcp /usr/local/bin/ot-sim-rcp
COPY --from=build /ot/build/examples/apps/cli/ot-cli-ftd /ot/build/examples/apps/cli/ot-cli-mtd /usr/local/bin/
