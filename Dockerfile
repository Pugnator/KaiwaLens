# syntax=docker/dockerfile:1

#######################################
# Builder stage – mirrors Linux CI job #
#######################################
FROM ubuntu:24.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
   && apt-get install -y --no-install-recommends \
   build-essential gcc g++ cmake \
   ninja-build \
   cmake \
   libboost-system-dev \
   libssl-dev \
   zlib1g-dev \
   libcurl4-openssl-dev \
   libyaml-cpp-dev \
   libbz2-dev \
   libarchive-dev \
   nlohmann-json3-dev \
   python3 \
   python3-venv \
   git \
   ca-certificates \
   && rm -rf /var/lib/apt/lists/*

WORKDIR /project
COPY . .

# Configure and build
RUN cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
   && cmake --build build --config Release

#######################################
# Runtime stage – ship compiled assets #
#######################################
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
   && apt-get install -y --no-install-recommends \
   libboost-system1.83.0 \
   libssl-dev \
   zlib1g \
   libcurl4 \
   libyaml-cpp-dev \
   libbz2-1.0 \
   libarchive13 \
   libsqlite3-0 \
   libstdc++6 \
   libssh2-1 \
   ca-certificates \
   && rm -rf /var/lib/apt/lists/*

WORKDIR /opt/kaiwa

COPY --from=builder /project/build/bin ./bin
COPY --from=builder /project/src/kaiwa_webapp/static ./bin/static
COPY --from=builder /project/src/kaiwa_webapp/public ./bin/public

# Copy production configuration as default (can be overridden by a volume mount)
COPY config.production.yml ./bin/config.yml

# Copy entrypoint
COPY docker-entrypoint.sh /usr/local/bin/docker-entrypoint.sh
RUN chmod +x /usr/local/bin/docker-entrypoint.sh

ENV PATH="/opt/kaiwa/bin:${PATH}"
EXPOSE 8443

WORKDIR /opt/kaiwa/bin/
ENV LD_LIBRARY_PATH="/opt/kaiwa/bin"

ENTRYPOINT ["docker-entrypoint.sh"]
CMD ["miniapp_server"]