# Stage 1: Build environment
FROM ubuntu:latest as builder

# Install dependencies
RUN apt-get update && apt-get install -y \
    gcc-13 g++-13 ninja-build libboost-system-dev \
    libssl-dev zlib1g-dev libcurl4-openssl-dev cmake

# Copy your source code to the container
COPY . /project

# Build the application
WORKDIR /project
RUN cmake -B build -G Ninja -DWAKA_WITH_TELEGRAM_BOT=ON \
    && cmake --build build

# Stage 2: Runtime environment
FROM ubuntu:latest

# Install runtime dependencies
RUN apt-get update && apt-get install -y \
    libboost-system-dev libssl-dev zlib1g-dev libcurl4-openssl-dev

# Copy the built executable from the builder stage
COPY --from=builder /project/build/bin/wakabot /usr/local/bin/wakabot

# Set the working directory
WORKDIR /data

# Run the application
CMD ["wakabot"]
