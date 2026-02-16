# cmake/ppocr_models.cmake
# Auto-download PP-OCRv4 models and convert to ONNX format.
#
# Strategy:
#   1. Check for existing ONNX models (skip if already converted)
#   2. Download PaddlePaddle format models
#   3. Convert using the C++ paddle2onnx_converter tool (no Python needed)
#
# Creates custom target: PaddleOCRModels
# Depends on: paddle2onnx_converter (built from cmake/paddle2onnx.cmake)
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

file(MAKE_DIRECTORY "${PPOCR_MODELS_DIR}")

# ---------------------------------------------------------------------------
# Custom target that ensures models exist at build time.
# Uses the C++ paddle2onnx_converter tool instead of Python.
# ---------------------------------------------------------------------------
add_custom_target(PaddleOCRModels
    COMMENT "Checking PP-OCR ONNX models (C++ converter) ..."
    COMMAND ${CMAKE_COMMAND}
        -DPPOCR_MODELS_DIR=${PPOCR_MODELS_DIR}
        -DPPOCR_DET_URL=${_PPOCR_DET_URL}
        -DPPOCR_REC_URL=${_PPOCR_REC_URL}
        -DPPOCR_KEYS_URL=${_PPOCR_KEYS_URL}
        -DPADDLE2ONNX_CONVERTER=${PADDLE2ONNX_CONVERTER}
        -P "${CMAKE_SOURCE_DIR}/cmake/ppocr_models_download.cmake"
    DEPENDS paddle2onnx_converter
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
