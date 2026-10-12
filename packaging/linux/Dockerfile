# The Ubuntu 26.04 baseline the release builds KaiwaLens's .deb in
# (build_deb_in_container.sh, docs/RELEASING.md), as code. release_upload.cmd
# builds it when it is missing:
#
#   docker build -t kaiwa-linux-2604:pw packaging/linux
#
# The context is this folder alone, so the build sends a few kilobytes, not
# the repository. The packages are the list's (ubuntu-26.04.packages): the
# same ones CI installs, so the image is the CI job's system. Until
# 2026-10-12 the image was made by hand and existed only in Docker's store;
# when Docker lost it there was nothing to rebuild it from.
FROM ubuntu:26.04

ENV DEBIAN_FRONTEND=noninteractive
COPY ubuntu-26.04.packages install_deps.sh /opt/kaiwa/
RUN bash /opt/kaiwa/install_deps.sh base gcc libs package \
 && rm -rf /var/lib/apt/lists/*
