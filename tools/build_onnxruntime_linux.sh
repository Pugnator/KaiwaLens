#!/usr/bin/env bash
# Build ONNX Runtime with the OpenVINO provider from source, for Linux x86_64.
#
# Microsoft's Linux archive has no OpenVINO provider, so enabling
# KAIWA_WITH_OPENVINO builds the runtime here. The result has the layout of the
# release archives that cmake/onnxruntime.cmake consumes:
#
#   <dest>/include/*.h                       (onnxruntime_cxx_api.h, ...)
#   <dest>/lib/libonnxruntime.so.<version>
#   <dest>/lib/libonnxruntime_providers_shared.so
#   <dest>/lib/libonnxruntime_providers_openvino.so
#   <dest>/LICENSE, <dest>/ThirdPartyNotices.txt
#
#   tools/build_onnxruntime_linux.sh <version> <dest> [CPU|GPU|NPU]
#
# It needs an installed OpenVINO toolkit (its setupvars.sh, or OpenVINO_DIR
# already in the environment), Python 3.10+, CMake and a C++ compiler.
# cmake/onnxruntime.cmake runs this itself when KAIWA_WITH_OPENVINO is ON and
# <dest> is missing. It takes 20-60 minutes the first time.

set -euo pipefail

version="${1:?usage: $0 <version> <dest> [CPU|GPU|NPU]}"
dest="${2:?usage: $0 <version> <dest> [CPU|GPU|NPU]}"
device="${3:-GPU}"

if [[ "$(uname -s)" != "Linux" ]]; then
    echo "build_onnxruntime_linux.sh runs on Linux only" >&2
    exit 2
fi

# The toolkit's environment, unless the caller already has it.
if [[ -z "${INTEL_OPENVINO_DIR:-}" ]]; then
    for setup in /opt/intel/openvino*/setupvars.sh /usr/share/openvino/setupvars.sh; do
        if [[ -f "$setup" ]]; then
            # shellcheck disable=SC1090
            source "$setup"
            break
        fi
    done
fi
if [[ -z "${INTEL_OPENVINO_DIR:-}" ]]; then
    echo "OpenVINO toolkit not found: install it and source its setupvars.sh" >&2
    exit 1
fi

work="$(dirname "$dest")/_ort_src_${version}_linux"
if [[ ! -d "$work/.git" ]]; then
    rm -rf "$work"
    git clone --depth 1 --branch "v${version}" --recurse-submodules --shallow-submodules \
        https://github.com/microsoft/onnxruntime.git "$work"
fi

py=""
for c in python3.14 python3.13 python3.12 python3.11 python3.10 python3; do
    if command -v "$c" >/dev/null && "$c" -c 'import sys; sys.exit(sys.version_info < (3, 10))'; then
        py="$c"; break
    fi
done
[[ -n "$py" ]] || { echo "Python 3.10+ is required" >&2; exit 1; }

cd "$work"
"$py" tools/ci_build/build.py \
    --build_dir build \
    --config Release \
    --build_shared_lib \
    --parallel \
    --use_openvino "$device" \
    --skip_tests \
    --compile_no_warning_as_error \
    --cmake_extra_defines \
        "CMAKE_POLICY_VERSION_MINIMUM=3.5" \
        "onnxruntime_BUILD_UNIT_TESTS=OFF"

built="build/Release"
so="$built/libonnxruntime.so.${version}"
[[ -f "$so" ]] || { echo "build produced no $so" >&2; exit 1; }

rm -rf "$dest"
mkdir -p "$dest/lib"
# Headers the C++ API includes (same set as the release archives).
mkdir -p "$dest/include"
cp include/onnxruntime/core/session/*.h "$dest/include/"
cp "$so" "$dest/lib/"
for p in libonnxruntime_providers_shared.so libonnxruntime_providers_openvino.so; do
    [[ -f "$built/$p" ]] || { echo "build produced no $p" >&2; exit 1; }
    cp "$built/$p" "$dest/lib/"
done
cp LICENSE ThirdPartyNotices.txt "$dest/"
echo "ONNX Runtime ${version} (linux x86_64, OpenVINO ${device}) staged at $dest"
