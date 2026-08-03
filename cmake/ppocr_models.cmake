# cmake/ppocr_models.cmake
# Fetch pre-converted PP-OCRv5 ONNX models from the project's model release.
#
# Models are converted ONCE per generation (see tools/convert_ppocrv5_models.sh)
# and published as checksummed GitHub release assets — the build no longer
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

set(PPOCR_MODELS_VERSION "ppocrv5-mobile-r1")
set(_PPOCR_RELEASE_REPO "Pugnator/KaiwaLens")
set(_PPOCR_RELEASE_TAG "models-ppocrv5-r1")
set(_PPOCR_RELEASE_BASE
    "https://github.com/${_PPOCR_RELEASE_REPO}/releases/download/${_PPOCR_RELEASE_TAG}")

# Asset name / on-disk name / SHA256. On-disk names keep their historical
# values (det.onnx / rec.onnx / japan_dict.txt) so existing user configs keep
# working; japan_dict.txt now holds the PP-OCRv5 multilingual dictionary
# (SC/TC/EN/JA — 18383 entries).
set(_PPOCR_DET_ASSET  "PP-OCRv5_mobile_det.onnx")
set(_PPOCR_DET_SHA256 "0c5eeee2f49f63ef01626bf3cd149bab5d2e51b820a096abf916ff11771d51e5")
set(_PPOCR_REC_ASSET  "PP-OCRv5_mobile_rec.onnx")
set(_PPOCR_REC_SHA256 "fd864cccfdc00c16658f98c24fffbafb7dd6ef9b9e78130acd6e1a8db3f2e18c")
set(_PPOCR_KEYS_ASSET  "ppocrv5_dict.txt")
set(_PPOCR_KEYS_SHA256 "d1979e9f794c464c0d2e0b70a7fe14dd978e9dc644c0e71f14158cdf8342af1b")

file(MAKE_DIRECTORY "${PPOCR_MODELS_DIR}")

# ---------------------------------------------------------------------------
# Custom target that ensures models exist at build time.
# ---------------------------------------------------------------------------
add_custom_target(PaddleOCRModels
    COMMENT "Checking PP-OCR ONNX models (${PPOCR_MODELS_VERSION}) ..."
    COMMAND ${CMAKE_COMMAND}
        -DPPOCR_MODELS_DIR=${PPOCR_MODELS_DIR}
        -DPPOCR_MODELS_VERSION=${PPOCR_MODELS_VERSION}
        -DPPOCR_RELEASE_REPO=${_PPOCR_RELEASE_REPO}
        -DPPOCR_RELEASE_TAG=${_PPOCR_RELEASE_TAG}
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
