# cmake/ppocr_models_download.cmake
# Script-mode cmake file called by the PaddleOCRModels target.
# Downloads PP-OCR models and converts to ONNX if needed.

set(_DET_ONNX "${PPOCR_MODELS_DIR}/det.onnx")
set(_REC_ONNX "${PPOCR_MODELS_DIR}/rec.onnx")
set(_KEYS_FILE "${PPOCR_MODELS_DIR}/japan_dict.txt")

# ---------------------------------------------------------------------------
# Helper: download a Paddle model tar, extract, convert to ONNX
# ---------------------------------------------------------------------------
macro(download_and_convert_model MODEL_URL MODEL_NAME OUTPUT_ONNX)
    set(_TAR_FILE "${PPOCR_MODELS_DIR}/${MODEL_NAME}.tar")
    set(_MODEL_DIR "${PPOCR_MODELS_DIR}/${MODEL_NAME}")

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

    # Find the extracted directory (may have different name)
    if(NOT EXISTS "${_MODEL_DIR}")
        file(GLOB _extracted_dirs "${PPOCR_MODELS_DIR}/ch_PP-OCR*${MODEL_NAME}*")
        list(LENGTH _extracted_dirs _num_dirs)
        if(_num_dirs GREATER 0)
            list(GET _extracted_dirs 0 _found_dir)
            file(RENAME "${_found_dir}" "${_MODEL_DIR}")
        endif()
    endif()

    if(EXISTS "${_MODEL_DIR}/inference.pdmodel" AND NOT EXISTS "${OUTPUT_ONNX}")
        # Try paddle2onnx conversion — prefer system Python over MSYS2 Python
        find_program(_PYTHON NAMES python3 python
            HINTS "C:/Program Files/Python312" "C:/Program Files/Python311"
                  "C:/Program Files/Python310" "$ENV{LOCALAPPDATA}/Programs/Python"
            NO_CMAKE_FIND_ROOT_PATH)
        if(NOT _PYTHON)
            find_program(_PYTHON NAMES python3 python)
        endif()
        if(_PYTHON)
            message(STATUS "Converting ${MODEL_NAME} to ONNX ...")
            execute_process(
                COMMAND "${_PYTHON}" -c
                    "import sys; from paddle2onnx.command import main; sys.argv=['paddle2onnx','--model_dir','${_MODEL_DIR}','--model_filename','inference.pdmodel','--params_filename','inference.pdiparams','--save_file','${OUTPUT_ONNX}','--opset_version','11']; main()"
                RESULT_VARIABLE _conv_rc
                OUTPUT_VARIABLE _conv_out
                ERROR_VARIABLE _conv_err)
            if(NOT _conv_rc EQUAL 0)
                message(WARNING
                    "paddle2onnx conversion failed for ${MODEL_NAME}.\n"
                    "Install with: pip install paddle2onnx\n"
                    "Error: ${_conv_err}")
            else()
                message(STATUS "Created ${OUTPUT_ONNX}")
            endif()
        else()
            message(WARNING "Python not found. Cannot convert ${MODEL_NAME} to ONNX.")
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
# 2. Try Python download script first (handles everything)
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_DET_ONNX}" OR NOT EXISTS "${_REC_ONNX}")
    if(EXISTS "${PPOCR_CONVERT_SCRIPT}")
        find_program(_PYTHON2 NAMES python3 python
            HINTS "C:/Program Files/Python312" "C:/Program Files/Python311"
                  "C:/Program Files/Python310" "$ENV{LOCALAPPDATA}/Programs/Python"
            NO_CMAKE_FIND_ROOT_PATH)
        if(NOT _PYTHON2)
            find_program(_PYTHON2 NAMES python3 python)
        endif()
        if(_PYTHON2)
            message(STATUS "Running model download/conversion script ...")
            execute_process(
                COMMAND "${_PYTHON2}" "${PPOCR_CONVERT_SCRIPT}"
                    --output-dir "${PPOCR_MODELS_DIR}"
                RESULT_VARIABLE _script_rc
                OUTPUT_VARIABLE _script_out
                ERROR_VARIABLE _script_err)
            if(_script_rc EQUAL 0 AND EXISTS "${_DET_ONNX}" AND EXISTS "${_REC_ONNX}")
                message(STATUS "Models ready via conversion script.")
                return()
            else()
                message(STATUS "Conversion script did not produce all models. Trying manual download...")
                if(_script_err)
                    message(STATUS "Script output: ${_script_err}")
                endif()
            endif()
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# 3. Fallback: download and convert individually
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_DET_ONNX}")
    download_and_convert_model("${PPOCR_DET_URL}" "det_infer" "${_DET_ONNX}")
endif()

if(NOT EXISTS "${_REC_ONNX}")
    download_and_convert_model("${PPOCR_REC_URL}" "rec_infer" "${_REC_ONNX}")
endif()

# ---------------------------------------------------------------------------
# 4. Final status check
# ---------------------------------------------------------------------------
if(NOT EXISTS "${_DET_ONNX}" OR NOT EXISTS "${_REC_ONNX}")
    message(WARNING
        "PP-OCR ONNX models not found. OCR will be disabled at runtime.\n"
        "To convert models manually:\n"
        "  pip install paddle2onnx\n"
        "  paddle2onnx --model_dir <paddle_model> --model_filename inference.pdmodel "
        "--params_filename inference.pdiparams --save_file ${PPOCR_MODELS_DIR}/det.onnx --opset_version 11\n"
        "Or place pre-converted .onnx files at:\n"
        "  ${_DET_ONNX}\n"
        "  ${_REC_ONNX}\n"
        "  ${_KEYS_FILE}")
else()
    message(STATUS "PP-OCR ONNX models verified: det.onnx, rec.onnx, japan_dict.txt")
endif()
