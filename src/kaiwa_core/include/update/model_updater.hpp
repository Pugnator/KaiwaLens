/**
 * @file model_updater.hpp
 * @brief Runtime OCR model updates (issue #281).
 *
 * Models ship as versioned, SHA256-pinned bundles (see the models-ppocrv5-r1
 * release and cmake/ppocr_models.cmake). This module makes the same bundle
 * mechanism available at runtime: fetch a manifest, compare against the
 * installed version stamp, download + verify into a staging directory, and
 * atomically swap the live files with rollback on failure.
 *
 * Manifest format (JSON):
 * @code
 * {
 *   "version": "ppocrv5-mobile-r1",
 *   "files": [
 *     { "name": "det.onnx",       "url": "https://.../PP-OCRv5_mobile_det.onnx", "sha256": "<hex>" },
 *     { "name": "rec.onnx",       "url": "https://.../PP-OCRv5_mobile_rec.onnx", "sha256": "<hex>" },
 *     { "name": "japan_dict.txt", "url": "https://.../ppocrv5_dict.txt",         "sha256": "<hex>" }
 *   ]
 * }
 * @endcode
 *
 * The installed version lives in <modelsDir>/models_version.txt — the same
 * stamp the build pipeline writes, so build-time and runtime updates share
 * one source of truth. file:// URLs are supported (tests, local mirrors).
 *
 * After a successful update the OCR engine must be reloaded
 * (PaddleOCREngine::reinitialize / OCRManager engine reload) — that is the
 * caller's responsibility; this module only manages files.
 */

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "kaiwa_api.hpp"

namespace Update
{
  /// One downloadable model file within a bundle.
  struct ModelFileSpec
  {
    std::string name;   ///< Target filename inside the models directory.
    std::string url;    ///< Download URL (https or file).
    std::string sha256; ///< Expected SHA256, lowercase hex.
  };

  /// A versioned model bundle description.
  struct ModelManifest
  {
    std::string version;              ///< Bundle stamp, e.g. "ppocrv5-mobile-r1".
    std::vector<ModelFileSpec> files; ///< Files making up the bundle.
  };

  /// Parse a manifest JSON document. Returns nullopt on malformed input
  /// (missing version, empty file list, or a file missing name/url/sha256).
  KAIWA_API std::optional<ModelManifest> parseModelManifest(const std::string &json);

  /// Read the installed bundle stamp from <modelsDir>/models_version.txt.
  /// Empty string when no stamp exists.
  KAIWA_API std::string installedModelVersion(const std::string &modelsDir);

  /// @return true when the file exists and its SHA256 equals @p expectedHex
  /// (case-insensitive).
  KAIWA_API bool verifyFileSha256(const std::string &path, const std::string &expectedHex);

  enum class ModelUpdateStatus
  {
    UpToDate,            ///< Installed version already matches the manifest.
    Updated,             ///< New bundle downloaded, verified, and swapped in.
    ManifestUnavailable, ///< Manifest could not be fetched or parsed.
    DownloadFailed,      ///< A file download failed.
    VerifyFailed,        ///< A downloaded file failed its SHA256 check.
    SwapFailed           ///< Filesystem swap failed (originals restored).
  };

  /**
   * @brief Check the manifest at @p manifestUrl and update @p modelsDir.
   *
   * Blocking (network + disk I/O) — call from a worker thread.
   * @param statusMessage Human-readable outcome for logs/UI.
   */
  KAIWA_API ModelUpdateStatus updateModels(const std::string &manifestUrl,
                                           const std::string &modelsDir,
                                           std::string &statusMessage);
} // namespace Update
