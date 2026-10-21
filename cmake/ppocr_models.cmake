# cmake/ppocr_models.cmake
# Fetch the OCR ONNX models (PP-OCRv5 mobile detection, PP-OCRv6 small recognition) from the project's site (kaiwalens.org).
#
# The detector is PP-OCRv5 mobile, converted once to ONNX (see
# tools/convert_ppocrv5_models.sh); the recogniser is PaddlePaddle's own PP-OCRv6
# small ONNX, unmodified. They are published with their LICENSE and NOTICE as
# checksummed files on kaiwalens.org — the build no longer
# compiles protobuf + paddle2onnx just to convert models it downloads anyway
# (issues #281/#282: Paddle 3.x PIR models cannot be converted by the old C++
# converter, and the Python converter needs a full paddle environment).
#
# Version stamping: PPOCR_MODELS_VERSION is written next to the models. When
# the pinned version changes, stale artifacts are removed and re-downloaded —
# a plain if(NOT EXISTS) would keep old-generation models forever.
#
# Creates custom target: PaddleOCRModels
# Sets PPOCR_MODELS_DIR for downstream use

set(PPOCR_MODELS_DIR "${CMAKE_BINARY_DIR}/models/ppocr" CACHE PATH "PP-OCR ONNX models directory")

# The PP-OCRv6 small detector draws boxes about a fifth taller than v5's, which
# spreads the glyph sizes measured from them (30 to 39 px on one body text,
# v5 holds 30 to 31); the v6 recogniser alone keeps the reading gain.
set(PPOCR_MODELS_VERSION "ppocr-r2")
set(_PPOCR_RELEASE_BASE "https://kaiwalens.org/downloads/models/ppocr-r2")

# Asset name / on-disk name / SHA256. On-disk names keep their historical
# values (det.onnx / rec.onnx / japan_dict.txt) so existing user configs keep
# working; japan_dict.txt holds the recogniser's PP-OCRv6 character list (Chinese,
# Japanese, English and Latin scripts, 18708 entries), taken from the
# recognition model's inference.yml.
set(_PPOCR_DET_ASSET  "PP-OCRv5_mobile_det.onnx")
set(_PPOCR_DET_SHA256 "0c5eeee2f49f63ef01626bf3cd149bab5d2e51b820a096abf916ff11771d51e5")
set(_PPOCR_REC_ASSET  "PP-OCRv6_small_rec.onnx")
set(_PPOCR_REC_SHA256 "5435fd747c9e0efe15a96d0b378d5bd157e9492ed8fd80edf08f30d02fa24634")
set(_PPOCR_KEYS_ASSET  "ppocrv6_dict.txt")
set(_PPOCR_KEYS_SHA256 "b5f2bfe2bdd9448429e3e82b51c789775d9b42f2403d082b00662eb77e401c5d")

file(MAKE_DIRECTORY "${PPOCR_MODELS_DIR}")

# ---------------------------------------------------------------------------
# Custom target that ensures models exist at build time.
# ---------------------------------------------------------------------------
add_custom_target(PaddleOCRModels
    COMMENT "Checking PP-OCR ONNX models (${PPOCR_MODELS_VERSION}) ..."
    COMMAND ${CMAKE_COMMAND}
        -DPPOCR_MODELS_DIR=${PPOCR_MODELS_DIR}
        -DPPOCR_MODELS_VERSION=${PPOCR_MODELS_VERSION}
        -DPPOCR_RELEASE_BASE=${_PPOCR_RELEASE_BASE}
        -DPPOCR_DET_ASSET=${_PPOCR_DET_ASSET}
        -DPPOCR_DET_SHA256=${_PPOCR_DET_SHA256}
        -DPPOCR_REC_ASSET=${_PPOCR_REC_ASSET}
        -DPPOCR_REC_SHA256=${_PPOCR_REC_SHA256}
        -DPPOCR_KEYS_ASSET=${_PPOCR_KEYS_ASSET}
        -DPPOCR_KEYS_SHA256=${_PPOCR_KEYS_SHA256}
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

message(STATUS "PP-OCR models: ${PPOCR_MODELS_VERSION} in ${PPOCR_MODELS_DIR}")
