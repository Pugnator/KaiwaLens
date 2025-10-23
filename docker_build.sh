#/bin/bash
rm -rf build
docker build --file Dockerfile --tag kaiwalens:test .
