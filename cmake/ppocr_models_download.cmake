# cmake/ppocr_models_download.cmake
# Script-mode cmake file called by the PaddleOCRModels target.
# Downloads PP-OCR models and converts to ONNX using the C++ paddle2onnx converter.
#
# Required variables (passed via -D):
#   PPOCR_MODELS_DIR        — output directory for models
#   PPOCR_DET_URL           — detection model tar URL
#   PPOCR_REC_URL           — recognition model tar URL
#   PPOCR_KEYS_URL          — character dictionary URL
#   PADDLE2ONNX_CONVERTER   — path to the C++ converter executable

set(_DET_ONNX "${PPOCR_MODELS_DIR}/det.onnx")
set(_REC_ONNX "${PPOCR_MODELS_DIR}/rec.onnx")
set(_KEYS_FILE "${PPOCR_MODELS_DIR}/japan_dict.txt")

# ---------------------------------------------------------------------------
# Helper: download a Paddle model tar, extract, convert to ONNX with C++ tool
# ---------------------------------------------------------------------------
macro(download_and_convert_model MODEL_URL MODEL_NAME ORIGINAL_DIR_PATTERN OUTPUT_ONNX)
    set(_TAR_FILE "${PPOCR_MODELS_DIR}/${MODEL_NAME}.tar")
    set(_MODEL_DIR "${PPOCR_MODELS_DIR}/${MODEL_NAME}")

    # Download
    if(NOT EXISTS "${_TAR_FILE}" AND NOT EXISTS "${_MODEL_DIR}")
        message(STATUS "Downloading ${MODEL_NAME} ...")
        file(DOWNLOAD "${MODEL_URL}" "${_TAR_FILE}"
             SHOW_PROGRESS TIMEOUT 600
             STATUS _dl_status)
        list(GET _dl_status 0 _dl_code)
        if(NOT _dl_code EQUAL 0)
            message(WARNING "Failed to download ${MODEL_NAME}: ${_dl_status}")
            return()
        endif()
    endif()

    # Extract
    if(EXISTS "${_TAR_FILE}" AND NOT EXISTS "${_MODEL_DIR}")
        message(STATUS "Extracting ${MODEL_NAME} ...")
        execute_process(
            COMMAND ${CMAKE_COMMAND} -E tar xf "${_TAR_FILE}"
            WORKING_DIRECTORY "${PPOCR_MODELS_DIR}"
            RESULT_VARIABLE _tar_rc)
        if(NOT _tar_rc EQUAL 0)
            message(WARNING "Failed to extract ${_TAR_FILE}")
            return()
        endif()
    endif()

    # The tar may extract to original dir name (e.g. ch_PP-OCRv4_det_infer)
    # Rename to our canonical name if needed
    if(NOT EXISTS "${_MODEL_DIR}")
        file(GLOB _extracted_dirs "${PPOCR_MODELS_DIR}/${ORIGINAL_DIR_PATTERN}*")
        list(LENGTH _extracted_dirs _num_dirs)
        if(_num_dirs GREATER 0)
            list(GET _extracted_dirs 0 _found_dir)
            # Only rename if it's not already our target
            if(NOT "${_found_dir}" STREQUAL "${_MODEL_DIR}")
                file(RENAME "${_found_dir}" "${_MODEL_DIR}")
            endif()
        endif()
    endif()

    # Convert using C++ paddle2onnx converter
    if(EXISTS "${_MODEL_DIR}/inference.pdmodel" AND NOT EXISTS "${OUTPUT_ONNX}")
        if(NOT PADDLE2ONNX_CONVERTER OR NOT EXISTS "${PADDLE2ONNX_CONVERTER}")
            message(WARNING
                "paddle2onnx_converter not found at: ${PADDLE2ONNX_CONVERTER}\n"
                "Build the paddle2onnx_converter target first.\n"
                "Cannot convert ${MODEL_NAME} to ONNX.")
            return()
        endif()

        message(STATUS "Converting ${MODEL_NAME} to ONNX (C++ converter) ...")
        execute_process(
            COMMAND "${PADDLE2ONNX_CONVERTER}"
                "${_MODEL_DIR}/inference.pdmodel"
                "${_MODEL_DIR}/inference.pdiparams"
                "${OUTPUT_ONNX}"
                "11"
            RESULT_VARIABLE _conv_rc
            OUTPUT_VARIABLE _conv_out
            ERROR_VARIABLE _conv_err
            TIMEOUT 300)

        if(NOT _conv_rc EQUAL 0)
            message(WARNING
                "paddle2onnx conversion failed for ${MODEL_NAME} (exit code ${_conv_rc}).\n"
                "stdout: ${_conv_out}\n"
                "stderr: ${_conv_err}")
        else()
            message(STATUS "Created ${OUTPUT_ONNX}")
            # Cleanup Paddle model dir and tar after successful conversion
            if(EXISTS "${_TAR_FILE}")
                file(REMOVE "${_TAR_FILE}")
            endif()
            if(EXISTS "${_MODEL_DIR}")
                file(REMOVE_RECURSE "${_MODEL_DIR}")
            endif()
        endif()
    endif()
endmacro()

# ---------------------------------------------------------------------------
# 1. Download character dictionary
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_KEYS_FILE}")
    message(STATUS "Downloading japan_dict.txt ...")
    file(DOWNLOAD "${PPOCR_KEYS_URL}" "${_KEYS_FILE}"
         TIMEOUT 60
         STATUS _dl_status)
    list(GET _dl_status 0 _dl_code)
    if(NOT _dl_code EQUAL 0)
        message(WARNING "Failed to download character dictionary: ${_dl_status}")
    endif()
endif()

# ---------------------------------------------------------------------------
# 2. Download and convert detection model
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_DET_ONNX}")
    download_and_convert_model(
        "${PPOCR_DET_URL}"
        "det_infer"
        "ch_PP-OCR"
        "${_DET_ONNX}")
endif()

# ---------------------------------------------------------------------------
# 3. Download and convert recognition model
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_REC_ONNX}")
    download_and_convert_model(
        "${PPOCR_REC_URL}"
        "rec_infer"
        "japan_PP-OCR"
        "${_REC_ONNX}")
endif()

# ---------------------------------------------------------------------------
# 4. Final status check
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_DET_ONNX}" OR NOT EXISTS "${_REC_ONNX}")
    message(WARNING
        "PP-OCR ONNX models not found. OCR will be disabled at runtime.\n"
        "Ensure paddle2onnx_converter is built and the PaddleOCRModels target succeeds.\n"
        "Expected files:\n"
        "  ${_DET_ONNX}\n"
        "  ${_REC_ONNX}\n"
        "  ${_KEYS_FILE}")
else()
    message(STATUS "PP-OCR ONNX models verified: det.onnx, rec.onnx, japan_dict.txt")
endif()
