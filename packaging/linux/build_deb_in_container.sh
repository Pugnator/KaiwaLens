#!/bin/bash
# Build KaiwaLens's .deb at the version VERSION.txt names, inside the Ubuntu 26.04
# baseline container (tools/release_upload.cmd runs this; docs/RELEASING.md).
#
# Mounts the caller provides:
#   /src     the repository, read-only
#   /work    the build volume: /work/src is a mirror of /src, /work/build the
#            incremental build tree (kaiwa-work-2604)
#   /ccache  the compiler cache (kaiwa-ccache-2604)
#   /out     where the package is copied
#
# Usage: build_deb_in_container.sh <version>
#   <version> is what tools/release_upload.cmd read from VERSION.txt and tagged;
#   it is checked against the mirrored VERSION.txt, so the package cannot carry
#   a version the source does not.
set -euo pipefail

expected="${1:?version}"

# The mirror, without what the build never reads: the git store, other
# build trees, the owner's reference books and the third-party corpora
# (never published, spec 030).
rsync -a --delete \
  --exclude .git --exclude build --exclude 'build-*' --exclude '.claude' \
  --exclude '*.djvu' --exclude '*.pdf' --exclude tests/data/grammar/third_party \
  /src/ /work/src/

version=$(head -1 /work/src/src/kaiwa_core/VERSION.txt | tr -d '[:space:]')
[[ "$version" == "$expected" ]] || { echo "VERSION.txt says $version, the release is $expected" >&2; exit 1; }
deb="kaiwalens_${version}_amd64.deb"

# A fresh build volume has no OCR models, and this container cannot fetch
# them: they are release assets of a private repository, and it has no gh
# login. They come from a Windows build tree of the same checkout instead,
# when there is one; configure checks them against models.sha256 either way.
models=/work/build/models/ppocr
if [[ ! -f "$models/models.sha256" ]]; then
  for tree in /src/build/models/ppocr /src/build-msvc-full/models/ppocr /src/build-msvc-full/bin/models/ppocr; do
    if [[ -f "$tree/models.sha256" ]]; then
      mkdir -p "$models"
      cp -a "$tree/." "$models/"
      echo "models: seeded from ${tree#/src/}"
      break
    fi
  done
fi

export CCACHE_DIR=/ccache
cd /work
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
  -DKAIWA_LENS_WITH_APP=ON -DKAIWA_WITH_PADDLEOCR=ON -DKAIWA_REQUIRE_OCR=ON -DKAIWA_WERROR=ON \
  -DKAIWA_RELEASE=ON src
cmake --build build --target kaiwa_deb KAIWA_CLI

# The engine from the command line, as another program asks it (spec 038),
# before anything is handed over: the grammar patterns need no corpus, so
# the container can answer.
answer=$(build/bin/kaiwa_cli grammar --json --no-settings 行かなければならない)
echo "kaiwa_cli grammar: $answer"
[[ "$answer" == *'"ok":true'* && "$answer" == *'"id":"obligation"'* ]] \
  || { echo "kaiwa_cli did not name the obligation pattern" >&2; exit 1; }

[[ -f "build/$deb" ]] || { echo "build/$deb was not produced" >&2; ls build/*.deb >&2 || true; exit 1; }
dpkg-deb --info "build/$deb" | grep -E '^ (Package|Version|Depends|Recommends):'
cp "build/$deb" /out/
echo "deb: /out/$deb ($(du -m "build/$deb" | cut -f1) MB)"
