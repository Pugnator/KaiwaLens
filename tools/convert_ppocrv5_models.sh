#!/usr/bin/env bash
# tools/convert_ppocrv5_models.sh
#
# Regenerate the PP-OCRv5 ONNX model bundle (issues #281/#282).
#
# Paddle 3.x ships models as PIR programs (inference.json + inference.pdiparams).
# Converting them needs paddle2onnx 2.x WITH a working paddlepaddle install —
# the Windows wheels of paddle2onnx 2.x are broken (DLL import failure against
# every paddle version tested), so run this on Linux (WSL works; needs
# Python <= 3.12 — no cp313 wheels exist for paddle2onnx 2.x).
#
# Usage:
#   bash tools/convert_ppocrv5_models.sh /path/to/workdir
#
# Then upload the three outputs as assets of a models-ppocrv5-rN release,
# update PPOCR_MODELS_VERSION and the SHA256 pins in cmake/ppocr_models.cmake.
set -e

WORKDIR="${1:-/tmp/ppocrv5-convert}"
mkdir -p "$WORKDIR"
cd "$WORKDIR"

DET_URL="https://paddle-model-ecology.bj.bcebos.com/paddlex/official_inference_model/paddle3.0.0/PP-OCRv5_mobile_det_infer.tar"
REC_URL="https://paddle-model-ecology.bj.bcebos.com/paddlex/official_inference_model/paddle3.0.0/PP-OCRv5_mobile_rec_infer.tar"
DICT_URL="https://raw.githubusercontent.com/PaddlePaddle/PaddleOCR/v3.2.0/ppocr/utils/dict/ppocrv5_dict.txt"

echo "== Downloading official Paddle models =="
[ -f det.tar ] || curl -L -o det.tar "$DET_URL"
[ -f rec.tar ] || curl -L -o rec.tar "$REC_URL"
[ -f ppocrv5_dict.txt ] || curl -L -o ppocrv5_dict.txt "$DICT_URL"
tar -xf det.tar
tar -xf rec.tar

echo "== Setting up converter (python <= 3.12 required) =="
PY_MINOR=$(python3 -c 'import sys; print(sys.version_info.minor)')
if [ "$PY_MINOR" -gt 12 ]; then
    echo "ERROR: python3.$PY_MINOR too new for paddle2onnx wheels; use python <= 3.12" >&2
    echo "(micromamba create -p ~/p2o312 python=3.12 pip -c conda-forge)" >&2
    exit 1
fi
python3 -m venv venv
venv/bin/pip install --quiet paddlepaddle "paddle2onnx>=2.1.0"

convert() {
    echo "== Converting $1 -> $2 =="
    venv/bin/paddle2onnx \
        --model_dir "$1" \
        --model_filename inference.json \
        --params_filename inference.pdiparams \
        --save_file "$2" \
        --opset_version 17 \
        --enable_onnx_checker True
}

convert PP-OCRv5_mobile_det_infer PP-OCRv5_mobile_det.onnx
convert PP-OCRv5_mobile_rec_infer PP-OCRv5_mobile_rec.onnx

echo "== SHA256 (pin these in cmake/ppocr_models.cmake) =="
sha256sum PP-OCRv5_mobile_det.onnx PP-OCRv5_mobile_rec.onnx ppocrv5_dict.txt
