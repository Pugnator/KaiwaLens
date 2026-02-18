#!/usr/bin/env python3
"""Download PP-OCRv4 models and convert to ONNX format.

Usage:
    python scripts/download_ocr_models.py --output-dir build/models/ppocr

Requirements:
    pip install paddle2onnx
"""

import argparse
import os
import sys
import tarfile
import urllib.request
import shutil
import subprocess

MODELS = {
    "det": {
        "url": "https://paddleocr.bj.bcebos.com/PP-OCRv4/chinese/ch_PP-OCRv4_det_infer.tar",
        "dir_pattern": "ch_PP-OCRv4_det_infer",
        "onnx_file": "det.onnx",
    },
    "rec": {
        "url": "https://paddleocr.bj.bcebos.com/PP-OCRv3/multilingual/japan_PP-OCRv3_rec_infer.tar",
        "dir_pattern": "japan_PP-OCRv3_rec_infer",
        "onnx_file": "rec.onnx",
    },
}

KEYS_URL = "https://raw.githubusercontent.com/PaddlePaddle/PaddleOCR/main/ppocr/utils/dict/japan_dict.txt"


def download(url: str, dest: str) -> bool:
    """Download a file, showing progress."""
    if os.path.exists(dest):
        return True
    print(f"  Downloading {os.path.basename(dest)} ...")
    try:
        urllib.request.urlretrieve(url, dest)
        return True
    except Exception as e:
        print(f"  ERROR: {e}", file=sys.stderr)
        return False


def extract_tar(tar_path: str, dest_dir: str) -> str | None:
    """Extract a tar file and return the extracted directory name."""
    try:
        with tarfile.open(tar_path) as tf:
            members = tf.getnames()
            tf.extractall(dest_dir, filter="data")
            # Find top-level directory
            top = set()
            for m in members:
                top.add(m.split("/")[0])
            return os.path.join(dest_dir, list(top)[0]) if len(top) == 1 else None
    except Exception as e:
        print(f"  ERROR extracting: {e}", file=sys.stderr)
        return None


def convert_to_onnx(model_dir: str, output_file: str) -> bool:
    """Convert a PaddlePaddle model to ONNX using paddle2onnx."""
    pdmodel = os.path.join(model_dir, "inference.pdmodel")
    pdparams = os.path.join(model_dir, "inference.pdiparams")

    if not os.path.exists(pdmodel) or not os.path.exists(pdparams):
        print(f"  ERROR: Model files not found in {model_dir}", file=sys.stderr)
        return False

    cmd = [
        sys.executable,
        "-c",
        "import sys; from paddle2onnx.command import main; sys.argv = ['paddle2onnx',"
        "'--model_dir', r'" + model_dir + "',"
        "'--model_filename', 'inference.pdmodel',"
        "'--params_filename', 'inference.pdiparams',"
        "'--save_file', r'" + output_file + "',"
        "'--opset_version', '11']; main()",
    ]

    print(f"  Converting to {os.path.basename(output_file)} ...")
    try:
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
        if result.returncode != 0:
            print(f"  ERROR: paddle2onnx failed:\n{result.stderr}", file=sys.stderr)
            return False
        return True
    except FileNotFoundError:
        print(
            "  ERROR: paddle2onnx not found. Install with: pip install paddle2onnx",
            file=sys.stderr,
        )
        return False
    except subprocess.TimeoutExpired:
        print("  ERROR: Conversion timed out", file=sys.stderr)
        return False


def main():
    parser = argparse.ArgumentParser(
        description="Download and convert PP-OCR models to ONNX"
    )
    parser.add_argument(
        "--output-dir", required=True, help="Output directory for ONNX models"
    )
    args = parser.parse_args()

    os.makedirs(args.output_dir, exist_ok=True)
    success = True

    # Download character dictionary
    keys_file = os.path.join(args.output_dir, "japan_dict.txt")
    if not os.path.exists(keys_file):
        if not download(KEYS_URL, keys_file):
            success = False

    # Process each model
    for name, info in MODELS.items():
        onnx_path = os.path.join(args.output_dir, info["onnx_file"])
        if os.path.exists(onnx_path):
            print(f"  {info['onnx_file']} already exists, skipping.")
            continue

        # Download tar
        tar_path = os.path.join(args.output_dir, f"{info['dir_pattern']}.tar")
        if not download(info["url"], tar_path):
            success = False
            continue

        # Extract
        model_dir = os.path.join(args.output_dir, info["dir_pattern"])
        if not os.path.exists(model_dir):
            extracted = extract_tar(tar_path, args.output_dir)
            if extracted and extracted != model_dir:
                shutil.move(extracted, model_dir)

        # Convert
        if not convert_to_onnx(model_dir, onnx_path):
            success = False
            continue

        # Cleanup tar and paddle model dir
        if os.path.exists(tar_path):
            os.remove(tar_path)
        if os.path.exists(model_dir):
            shutil.rmtree(model_dir)

    if success:
        print("All models converted successfully.")
    else:
        print("Some models failed. See errors above.", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
