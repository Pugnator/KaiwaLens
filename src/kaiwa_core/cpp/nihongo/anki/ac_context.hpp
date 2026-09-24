/**
 * @file ac_context.hpp
 * @brief AcContext — opaque handle implementation owning all internal objects.
 */

#ifndef AC_CONTEXT_HPP
#define AC_CONTEXT_HPP

#include <nihongo/anki/ac_types.h>
#include "ac_protocol.hpp"
#include "ac_store.hpp"
#include "ac_worker.hpp"
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace Anki
{

// Forward declarations for command structs
struct ImportDueCommand;
struct AddNoteCommand;
struct AddBatchCommand;

/**
 * Internal context class implementing the AcHandle.
 *
 * Owns the worker thread, store, and configuration. All extern "C"
 * functions cast AcHandle to AcContext* and forward to methods here.
 */
class AcContext
{
  public:
    explicit AcContext(const std::string &dbPath);
    ~AcContext();

    // ──────── Configuration ────────
    void configure(const std::string &host, int port, int timeoutMs);
    void setDefaults(std::string_view deck, std::string_view model, std::string_view tagPrefix);
    void setFieldMapping(std::string_view field, std::string_view ankiFieldName);
    void setProgressCallback(AcProgressCallback cb, void *userData);
    void setLogCallback(AcLogCallback cb, void *userData);

    /** Apply settings from SettingsManager (if available). */
    void applySettingsFromManager();

    /** Check if Anki integration has consent (consent_shown flag in settings). */
    bool hasConsent() const
    {
        return consentGranted_;
    }

    /** Set consent flag (called after user acknowledges consent dialog). */
    void setConsent(bool granted)
    {
        consentGranted_ = granted;
    }

    // ──────── Connection ────────
    AcStatus checkConnection();
    int getVersion() const
    {
        return version_.load();
    }

    int getDeckNames(char ***names) const;
    /// Deck names from the LOCAL cache — no Anki, no network. Not const:
    /// the store is queried through a mutable connection.
    int getCachedDeckNames(char ***names);
    /// Seconds since the last completed import, or -1 if there has never
    /// been one (or the stamp cannot be read).
    int64_t secondsSinceLastImport();
    bool createDeck(const std::string &deckName) const;
    int getModelNames(char ***names) const;
    int getModelFields(const std::string &model, char ***fields) const;

    // ──────── Import (Async) ────────
    AcErrorCode importDue(std::string_view query, int limit);

    // ──────── Add Note (Async) ────────
    AcErrorCode addNote(const AcNoteFields &note);
    AcErrorCode addNotesBatch(const AcNoteFields *notes, int count);

    // ──────── Control ────────
    bool isBusy() const;
    void cancel();
    AcResult getLastResult() const;
    std::string getLastError() const;

    // ──────── Query ────────
    AcStudyItem *getSessionItems(const AcSessionConfig &config, int *outCount);
    int getItemCount(const std::string &deckFilter);
    bool hasNoteFor(const std::string &surface);
    AcStudyItem *getItem(int64_t localId);

    // ──────── Accessors for internal use ────────
    AcStore &store()
    {
        return *store_;
    }
    AcWorker &worker()
    {
        return *worker_;
    }
    const FieldMapping &fieldMapping() const
    {
        return fieldMapping_;
    }
    const std::string &host() const
    {
        return host_;
    }
    int port() const
    {
        return port_;
    }
    int timeoutMs() const
    {
        return timeoutMs_;
    }
    std::string url() const;
    const std::string &defaultDeck() const
    {
        return defaultDeck_;
    }
    const std::string &defaultModel() const
    {
        return defaultModel_;
    }
    const std::string &tagPrefix() const
    {
        return tagPrefix_;
    }

    // ──────── Health Check ────────
    void startHealthCheck(int intervalMs = 30000);
    void stopHealthCheck();

  private:
    AcResult handleCommand(AcCommand &cmd, std::atomic<bool> &cancelFlag);

    // Helper: convert string array result to char** for C API
    int stringVecToCharArray(const std::vector<std::string> &vec, char ***out) const;

    std::unique_ptr<AcStore> store_;
    std::unique_ptr<AcWorker> worker_;

    std::string host_ = "127.0.0.1";
    int port_ = 8765;
    int timeoutMs_ = 5000;

    std::string defaultDeck_ = "Default";
    std::string defaultModel_ = "Basic";
    std::string tagPrefix_ = "kaiwalens";

    FieldMapping fieldMapping_;

    std::atomic<int> version_{0};
    std::atomic<AcStatus> status_{AcStatus::AC_STATUS_UNKNOWN};

    // Health check thread
    std::jthread healthThread_;
    std::atomic<bool> healthStop_{false};
    int healthIntervalMs_ = 30000;

    bool consentGranted_ = false;
};

} // namespace Anki

#endif // AC_CONTEXT_HPP
