# cmake/ppocr_models_download.cmake
# Script-mode cmake file called by the PaddleOCRModels target.
# Downloads pre-converted PP-OCR ONNX models with SHA256 verification.
#
# Required variables (passed via -D):
#   PPOCR_MODELS_DIR      — output directory for models
#   PPOCR_MODELS_VERSION  — bundle version stamp (e.g. ppocrv5-mobile-r1)
#   PPOCR_RELEASE_BASE    — base URL of the release assets
#   PPOCR_DET_ASSET/SHA256, PPOCR_REC_ASSET/SHA256, PPOCR_KEYS_ASSET/SHA256

set(_DET_FILE  "${PPOCR_MODELS_DIR}/det.onnx")
set(_REC_FILE  "${PPOCR_MODELS_DIR}/rec.onnx")
set(_KEYS_FILE "${PPOCR_MODELS_DIR}/japan_dict.txt")
set(_STAMP_FILE "${PPOCR_MODELS_DIR}/models_version.txt")
set(_CHECKSUM_FILE "${PPOCR_MODELS_DIR}/models.sha256")

# ---------------------------------------------------------------------------
# Version stamp: wipe stale artifacts when the pinned bundle changes.
# ---------------------------------------------------------------------------
set(_current_stamp "")
if(EXISTS "${_STAMP_FILE}")
    file(READ "${_STAMP_FILE}" _current_stamp)
    string(STRIP "${_current_stamp}" _current_stamp)
endif()

if(NOT _current_stamp STREQUAL "${PPOCR_MODELS_VERSION}")
    if(_current_stamp)
        message(STATUS "PP-OCR models: replacing '${_current_stamp}' with '${PPOCR_MODELS_VERSION}'")
    endif()
    file(REMOVE "${_DET_FILE}" "${_REC_FILE}" "${_KEYS_FILE}" "${_STAMP_FILE}")
endif()

# ---------------------------------------------------------------------------
# Helper: download one asset with SHA256 verification.
#
# The model release lives in a private repository, so the primary route is
# `gh release download` (authenticated via the developer's gh login or the
# CI GITHUB_TOKEN). The anonymous URL is kept as a fallback for a public
# repository. Either way the SHA256 pin is enforced afterwards.
# ---------------------------------------------------------------------------
find_program(_GH_CLI gh)

function(fetch_model_asset ASSET_NAME SHA256 OUTPUT_FILE)
    if(EXISTS "${OUTPUT_FILE}")
        file(SHA256 "${OUTPUT_FILE}" _existing_hash)
        if(_existing_hash STREQUAL "${SHA256}")
            return()
        endif()
        message(STATUS "PP-OCR models: ${ASSET_NAME} hash mismatch — re-downloading")
        file(REMOVE "${OUTPUT_FILE}")
    endif()

    message(STATUS "Downloading ${ASSET_NAME} ...")
    if(_GH_CLI)
        get_filename_component(_out_dir "${OUTPUT_FILE}" DIRECTORY)
        execute_process(
            COMMAND "${_GH_CLI}" release download "${PPOCR_RELEASE_TAG}"
                --repo "${PPOCR_RELEASE_REPO}"
                --pattern "${ASSET_NAME}"
                --output "${OUTPUT_FILE}"
                --clobber
            RESULT_VARIABLE _gh_rc
            ERROR_VARIABLE _gh_err
            TIMEOUT 600)
        if(NOT _gh_rc EQUAL 0)
            message(STATUS "gh download failed (${_gh_err}); trying anonymous URL")
        endif()
    endif()

    if(NOT EXISTS "${OUTPUT_FILE}")
        file(DOWNLOAD
            "${PPOCR_RELEASE_BASE}/${ASSET_NAME}"
            "${OUTPUT_FILE}"
            SHOW_PROGRESS
            TIMEOUT 600
            INACTIVITY_TIMEOUT 60 # a stall fails in a minute, not ten
            STATUS _dl_status)
        list(GET _dl_status 0 _dl_code)
        if(NOT _dl_code EQUAL 0)
            file(REMOVE "${OUTPUT_FILE}")
            message(WARNING "Failed to download ${ASSET_NAME}: ${_dl_status}\n"
                            "OCR will be disabled at runtime.")
            return()
        endif()
    endif()

    # Enforce the pin regardless of transport.
    file(SHA256 "${OUTPUT_FILE}" _got_hash)
    if(NOT _got_hash STREQUAL "${SHA256}")
        file(REMOVE "${OUTPUT_FILE}")
        message(WARNING "SHA256 mismatch for ${ASSET_NAME} "
                        "(got ${_got_hash}, expected ${SHA256}) — discarded.")
    endif()
endfunction()

fetch_model_asset("${PPOCR_DET_ASSET}"  "${PPOCR_DET_SHA256}"  "${_DET_FILE}")
fetch_model_asset("${PPOCR_REC_ASSET}"  "${PPOCR_REC_SHA256}"  "${_REC_FILE}")
fetch_model_asset("${PPOCR_KEYS_ASSET}" "${PPOCR_KEYS_SHA256}" "${_KEYS_FILE}")

# ---------------------------------------------------------------------------
# Final status + stamp
# ---------------------------------------------------------------------------
if(EXISTS "${_DET_FILE}" AND EXISTS "${_REC_FILE}" AND EXISTS "${_KEYS_FILE}")
    file(WRITE "${_STAMP_FILE}" "${PPOCR_MODELS_VERSION}\n")

    # Weld the bundle's checksums next to the models (issue #281).
    #
    # The model set is fixed at build time: pinned here by SHA256, verified on
    # download, shipped by the installer, and changed only by installing a newer
    # build. There is no post-install refresh and no hosted manifest to fetch.
    #
    # Recording the hashes makes that decision useful rather than merely implicit:
    # the installed bundle becomes self-describing, so a corrupted or hand-swapped
    # model can be identified offline instead of surfacing later as unexplained
    # OCR failures. Standard sha256sum -c format, so ordinary tools can check it.
    # configure_file, not file(WRITE): in script mode on Windows CMake
    # writes CRLF, and a checksums file with CR at the end of each name
    # breaks the very `sha256sum -c` invocation this file documents.
    # NEWLINE_STYLE UNIX makes it verifiable with ordinary tools.
    configure_file("${CMAKE_CURRENT_LIST_DIR}/models.sha256.in"
                   "${_CHECKSUM_FILE}" @ONLY NEWLINE_STYLE UNIX)
    message(STATUS "PP-OCR ONNX models verified: ${PPOCR_MODELS_VERSION}")
else()
    message(WARNING
        "PP-OCR ONNX models incomplete. OCR will be disabled at runtime.\n"
        "Expected files:\n"
        "  ${_DET_FILE}\n"
        "  ${_REC_FILE}\n"
        "  ${_KEYS_FILE}")
endif()
