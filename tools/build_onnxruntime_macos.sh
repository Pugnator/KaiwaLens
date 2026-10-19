#!/usr/bin/env bash
# Build ONNX Runtime with the CoreML provider from source, for macOS Intel.
#
# Microsoft publishes the macOS archive for Apple Silicon only, so an Intel
# (x86_64) build, or a universal2 one, needs the runtime built here. The
# result has the layout of the release archives that cmake/onnxruntime.cmake
# consumes:
#
#   <dest>/include/*.h                       (onnxruntime_cxx_api.h, ...)
#   <dest>/include/onnxruntime/core/providers/coreml/coreml_provider_factory.h
#   <dest>/lib/libonnxruntime.<version>.dylib
#   <dest>/LICENSE, <dest>/ThirdPartyNotices.txt
#
#   tools/build_onnxruntime_macos.sh <version> <dest> [x86_64|arm64]
#
# cmake/onnxruntime.cmake runs this itself when KAIWA_WITH_COREML is ON on an
# Intel Mac and <dest> is missing. It takes 20-60 minutes the first time.

set -euo pipefail

version="${1:?usage: $0 <version> <dest> [arch]}"
dest="${2:?usage: $0 <version> <dest> [arch]}"
arch="${3:-$(uname -m)}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "build_onnxruntime_macos.sh runs on macOS only" >&2
    exit 2
fi

work="$(dirname "$dest")/_ort_src_${version}_${arch}"
if [[ ! -d "$work/.git" ]]; then
    rm -rf "$work"
    git clone --depth 1 --branch "v${version}" --recurse-submodules --shallow-submodules \
        https://github.com/microsoft/onnxruntime.git "$work"
fi

# ORT's build script needs Python 3.10+; the system python3 is 3.9.
py=""
for c in python3.14 python3.13 python3.12 python3.11 python3.10 python3; do
    if command -v "$c" >/dev/null && "$c" -c 'import sys; sys.exit(sys.version_info < (3, 10))'; then
        py="$c"; break
    fi
done
[[ -n "$py" ]] || { echo "Python 3.10+ is required (brew install python@3.11)" >&2; exit 1; }

cd "$work"
"$py" tools/ci_build/build.py \
    --build_dir build \
    --config Release \
    --build_shared_lib \
    --parallel \
    --use_coreml \
    --skip_tests \
    --compile_no_warning_as_error \
    --cmake_extra_defines \
        "CMAKE_OSX_ARCHITECTURES=${arch}" \
        "CMAKE_POLICY_VERSION_MINIMUM=3.5" \
        "onnxruntime_BUILD_UNIT_TESTS=OFF"

built="build/Release"
dylib="$built/libonnxruntime.${version}.dylib"
[[ -f "$dylib" ]] || { echo "build produced no $dylib" >&2; exit 1; }

rm -rf "$dest"
mkdir -p "$dest/include/onnxruntime/core/providers/coreml" "$dest/lib"
cp include/onnxruntime/core/session/*.h "$dest/include/"
cp include/onnxruntime/core/providers/coreml/coreml_provider_factory.h \
   "$dest/include/onnxruntime/core/providers/coreml/"
cp "$dylib" "$dest/lib/"
# The install name a binary links against, as the release archives set it.
install_name_tool -id "@rpath/libonnxruntime.${version}.dylib" "$dest/lib/libonnxruntime.${version}.dylib"
cp LICENSE ThirdPartyNotices.txt "$dest/"
lipo -info "$dest/lib/libonnxruntime.${version}.dylib"
echo "ONNX Runtime ${version} (${arch}, CoreML) staged at $dest"
