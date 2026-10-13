# cmake/asr_models.cmake
#
# Fetches a speech model for kaiwa_asr (spec 065, research R6): the upstream
# sherpa-onnx release archive, pinned by SHA-256 and not re-hosted, unpacked
# into <dest>/<name>/ with only the files model.json lists, plus the voice
# activity model and the committed src/kaiwa_asr/models/<name>/model.json.
# model.json pins each unpacked file again, and kaiwa_asr checks those
# before it says ready.
#
# Script mode (what a developer runs):
#   cmake -DKAIWA_ASR_MODEL=reazonspeech-k2-v2 -DKAIWA_ASR_DEST=build-asr/models \
#         [-DKAIWA_ASR_CACHE=<folder holding the archives>] -P cmake/asr_models.cmake
#
# Learner download is the product spec's job; this feature is not released.

set(_asr_release "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models")

# silero VAD (MIT), shared by the offline kinds.
set(_asr_vad_name "silero_vad.onnx")
set(_asr_vad_sha256 "9e2449e1087496d8d4caba907f23e0bd3f78d91fa552479bb9c23ac09cbb1fd6")

# Each model's archive, pin and files live in cmake/asr_models/<name>.cmake, so a model
# is one added file (the child branches of spec 065 each add one).

function(kaiwa_fetch_asr_model NAME DEST CACHE)
  set(_model_file "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/asr_models/${NAME}.cmake")
  if(NOT EXISTS "${_model_file}")
    message(FATAL_ERROR "asr_models: no model named '${NAME}'")
  endif()
  include("${_model_file}") # sets _asr_archive, _asr_sha256, _asr_files
  set(_archive "${_asr_archive}")
  set(_sha256 "${_asr_sha256}")
  set(_out "${DEST}/${NAME}")
  file(MAKE_DIRECTORY "${_out}" "${CACHE}")

  function(_asr_download URL FILE SHA256)
    if(EXISTS "${FILE}")
      file(SHA256 "${FILE}" _have)
      if(_have STREQUAL "${SHA256}")
        return()
      endif()
      file(REMOVE "${FILE}")
    endif()
    message(STATUS "Downloading ${URL}")
    file(DOWNLOAD "${URL}" "${FILE}" EXPECTED_HASH SHA256=${SHA256} SHOW_PROGRESS TIMEOUT 1800 INACTIVITY_TIMEOUT 120)
  endfunction()

  _asr_download("${_asr_release}/${_archive}.tar.bz2" "${CACHE}/${_archive}.tar.bz2" "${_sha256}")
  _asr_download("${_asr_release}/${_asr_vad_name}" "${CACHE}/${_asr_vad_name}" "${_asr_vad_sha256}")

  set(_patterns "")
  foreach(_file IN LISTS _asr_files)
    list(APPEND _patterns "${_archive}/${_file}")
  endforeach()
  set(_scratch "${CACHE}/unpacked-${_archive}")
  file(REMOVE_RECURSE "${_scratch}")
  file(ARCHIVE_EXTRACT INPUT "${CACHE}/${_archive}.tar.bz2" DESTINATION "${_scratch}" PATTERNS ${_patterns})
  foreach(_file IN LISTS _asr_files)
    file(COPY "${_scratch}/${_archive}/${_file}" DESTINATION "${_out}")
  endforeach()
  file(REMOVE_RECURSE "${_scratch}")
  file(COPY "${CACHE}/${_asr_vad_name}" DESTINATION "${_out}")
  file(COPY "${CMAKE_CURRENT_LIST_DIR}/../src/kaiwa_asr/models/${NAME}/model.json" DESTINATION "${_out}")
  message(STATUS "ASR model ${NAME} installed in ${_out}")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  if(NOT KAIWA_ASR_MODEL OR NOT KAIWA_ASR_DEST)
    message(FATAL_ERROR "usage: cmake -DKAIWA_ASR_MODEL=<name> -DKAIWA_ASR_DEST=<folder> [-DKAIWA_ASR_CACHE=<folder>] -P asr_models.cmake")
  endif()
  if(NOT KAIWA_ASR_CACHE)
    set(KAIWA_ASR_CACHE "${KAIWA_ASR_DEST}/.cache")
  endif()
  kaiwa_fetch_asr_model("${KAIWA_ASR_MODEL}" "${KAIWA_ASR_DEST}" "${KAIWA_ASR_CACHE}")
endif()
