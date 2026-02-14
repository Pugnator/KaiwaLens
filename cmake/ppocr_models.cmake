# cmake/ppocr_models.cmake
# Auto-download PP-OCRv4 models and convert to ONNX format.
#
# Strategy:
#   1. Try to download pre-converted ONNX models (fastest)
#   2. If unavailable, download PaddlePaddle format + convert with paddle2onnx
#   3. If conversion tools unavailable, print manual instructions
#
# Creates custom target: PaddleOCRModels
# Sets PPOCR_MODELS_DIR for downstream use

set(PPOCR_MODELS_DIR "${CMAKE_BINARY_DIR}/models/ppocr" CACHE PATH "PP-OCR ONNX models directory")

set(_PPOCR_DET_ONNX "${PPOCR_MODELS_DIR}/det.onnx")
set(_PPOCR_REC_ONNX "${PPOCR_MODELS_DIR}/rec.onnx")
set(_PPOCR_KEYS "${PPOCR_MODELS_DIR}/japan_dict.txt")

# PaddlePaddle model URLs — detection is Chinese v4 (language-agnostic),
# recognition is Japanese v3 with japan_dict.txt.
set(_PPOCR_DET_URL "https://paddleocr.bj.bcebos.com/PP-OCRv4/chinese/ch_PP-OCRv4_det_infer.tar")
set(_PPOCR_REC_URL "https://paddleocr.bj.bcebos.com/PP-OCRv3/multilingual/japan_PP-OCRv3_rec_infer.tar")
set(_PPOCR_KEYS_URL "https://raw.githubusercontent.com/PaddlePaddle/PaddleOCR/main/ppocr/utils/dict/japan_dict.txt")

# Conversion script path
set(_PPOCR_CONVERT_SCRIPT "${CMAKE_SOURCE_DIR}/scripts/download_ocr_models.py")

file(MAKE_DIRECTORY "${PPOCR_MODELS_DIR}")

# ---------------------------------------------------------------------------
# Custom target that ensures models exist at build time
# ---------------------------------------------------------------------------
add_custom_target(PaddleOCRModels
    COMMENT "Checking PP-OCR ONNX models ..."
    COMMAND ${CMAKE_COMMAND}
        -DPPOCR_MODELS_DIR=${PPOCR_MODELS_DIR}
        -DPPOCR_DET_URL=${_PPOCR_DET_URL}
        -DPPOCR_REC_URL=${_PPOCR_REC_URL}
        -DPPOCR_KEYS_URL=${_PPOCR_KEYS_URL}
        -DPPOCR_CONVERT_SCRIPT=${_PPOCR_CONVERT_SCRIPT}
        -P "${CMAKE_SOURCE_DIR}/cmake/ppocr_models_download.cmake"
)

# ---------------------------------------------------------------------------
# Copy models to bin/ so they're next to the executable
# ---------------------------------------------------------------------------
add_custom_command(TARGET PaddleOCRModels POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/models/ppocr"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${PPOCR_MODELS_DIR}"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/models/ppocr"
    COMMENT "Copying PP-OCR models to bin/models/ppocr/"
)

message(STATUS "PP-OCR models directory: ${PPOCR_MODELS_DIR}")
