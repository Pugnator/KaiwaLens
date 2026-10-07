/**
 * @file ankiconnect_api.cc
 * @brief C API bridge — extern "C" functions forwarding to AcContext.
 */

#include <cstdint>
#include <nihongo/anki/ankiconnect_api.h>
#include "ac_context.hh"
#include <cstdlib>
#include <cstring>

// Bridge between C opaque handle (struct AcContext*) and C++ class (Anki::AcContext*)
static inline Anki::AcContext *impl(AcHandle h)
{
    return reinterpret_cast<Anki::AcContext *>(h);
}
static inline AcHandle handle(Anki::AcContext *p)
{
    return reinterpret_cast<AcHandle>(p);
}

using enum AcErrorCode;
using enum AcStatus;

// ═══════════════════════════ Lifecycle ═══════════════════════════════════

extern "C"
{

    AcHandle ac_create(const char *db_path)
    {
        if (!db_path)
        {
            return nullptr;
        }
        try
        {
            auto *ctx = new Anki::AcContext(db_path);
            ctx->applySettingsFromManager();
            return handle(ctx);
        }
        catch (const std::exception &) // NOSONAR — extern "C" boundary, multiple exception types
        {
            return nullptr;
        }
    }

    void ac_destroy(AcHandle ctx)
    {
        if (ctx)
        {
            delete impl(ctx);
        }
    }

    // ═══════════════════════════ Configuration ═══════════════════════════════

    void ac_configure(AcHandle ctx, const char *host, int32_t port, int32_t timeout_ms)
    {
        if (!ctx)
        {
            return;
        }
        impl(ctx)->configure(host ? host : "127.0.0.1", port, timeout_ms);
    }

    void ac_set_defaults(AcHandle ctx, const char *deck, const char *model, const char *tag_prefix)
    {
        if (!ctx)
        {
            return;
        }
        impl(ctx)->setDefaults(deck ? deck : "", model ? model : "", tag_prefix ? tag_prefix : "");
    }

    void ac_set_field_mapping(AcHandle ctx, const char *field, const char *anki_field_name)
    {
        if (!ctx || !field || !anki_field_name)
        {
            return;
        }
        impl(ctx)->setFieldMapping(field, anki_field_name);
    }

    void ac_set_progress_callback(AcHandle ctx, AcProgressCallback cb, void *user_data)
    {
        if (!ctx)
        {
            return;
        }
        impl(ctx)->setProgressCallback(cb, user_data);
    }

    void ac_set_log_callback(AcHandle ctx, AcLogCallback cb, void *user_data)
    {
        if (!ctx)
        {
            return;
        }
        impl(ctx)->setLogCallback(cb, user_data);
    }

    // ═══════════════════════════ Connection ══════════════════════════════════

    AcStatus ac_check_connection(AcHandle ctx)
    {
        if (!ctx)
        {
            return AC_STATUS_DISCONNECTED;
        }
        return impl(ctx)->checkConnection();
    }

    int32_t ac_get_version(AcHandle ctx)
    {
        if (!ctx)
        {
            return 0;
        }
        return impl(ctx)->getVersion();
    }

    int32_t ac_get_deck_names(AcHandle ctx, char ***names)
    {
        if (!ctx || !names)
        {
            return -1;
        }
        return impl(ctx)->getDeckNames(names);
    }

    int32_t ac_get_cached_deck_names(AcHandle ctx, char ***names)
    {
        if (!ctx || !names)
        {
            return -1;
        }
        return impl(ctx)->getCachedDeckNames(names);
    }

    int64_t ac_seconds_since_last_import(AcHandle ctx)
    {
        if (!ctx)
        {
            return -1;
        }
        return impl(ctx)->secondsSinceLastImport();
    }

    int32_t ac_should_resync(AcHandle ctx, int64_t max_age_seconds)
    {
        if (!ctx)
        {
            return 1; // no handle, no cache to trust
        }
        return Anki::shouldResync(impl(ctx)->secondsSinceLastImport(), max_age_seconds) ? 1 : 0;
    }

    int32_t ac_get_model_names(AcHandle ctx, char ***names)
    {
        if (!ctx || !names)
        {
            return -1;
        }
        return impl(ctx)->getModelNames(names);
    }

    int32_t ac_create_deck(AcHandle ctx, const char *deck_name)
    {
        if (!ctx || !deck_name)
        {
            return 0;
        }
        return impl(ctx)->createDeck(deck_name) ? 1 : 0;
    }

    int32_t ac_ensure_kaiwa_note_type(AcHandle ctx)
    {
        if (!ctx)
        {
            return 0;
        }
        return impl(ctx)->ensureNoteType(Anki::kaiwaNoteType()) ? 1 : 0;
    }

    int32_t ac_get_model_fields(AcHandle ctx, const char *model, char ***fields)
    {
        if (!ctx || !model || !fields)
        {
            return -1;
        }
        return impl(ctx)->getModelFields(model, fields);
    }

    void ac_free_strings(char **names, int32_t count)
    {
        if (!names)
        {
            return;
        }
        for (int32_t i = 0; i < count; ++i)
        {
            delete[] names[i];
        }
        delete[] names;
    }

    // ═══════════════════════════ Import (Async) ══════════════════════════════

    AcErrorCode ac_import_due(AcHandle ctx, const char *query, int32_t limit)
    {
        if (!ctx)
        {
            return AC_ERR_INVALID_ARG;
        }
        return impl(ctx)->importDue(query ? query : "", limit);
    }

    // ═══════════════════════════ Add Note (Async) ════════════════════════════

    AcErrorCode ac_add_note(AcHandle ctx, const AcNoteFields *note)
    {
        if (!ctx || !note)
        {
            return AC_ERR_INVALID_ARG;
        }
        return impl(ctx)->addNote(*note);
    }

    AcErrorCode ac_add_notes_batch(AcHandle ctx, const AcNoteFields *notes, int32_t count)
    {
        if (!ctx || !notes)
        {
            return AC_ERR_INVALID_ARG;
        }
        return impl(ctx)->addNotesBatch(notes, count);
    }

    // ═══════════════════════════ Control ═════════════════════════════════════

    void ac_cancel(AcHandle ctx)
    {
        if (!ctx)
        {
            return;
        }
        impl(ctx)->cancel();
    }

    int32_t ac_is_busy(AcHandle ctx)
    {
        if (!ctx)
        {
            return 0;
        }
        return impl(ctx)->isBusy() ? 1 : 0;
    }

    AcResult ac_get_last_result(AcHandle ctx)
    {
        if (!ctx)
        {
            AcResult r{};
            r.error_code = AC_ERR_INVALID_ARG;
            return r;
        }
        return impl(ctx)->getLastResult();
    }

    const char *ac_get_last_error(AcHandle ctx)
    {
        if (!ctx)
        {
            return "";
        }
        static thread_local std::string errorBuf;
        errorBuf = impl(ctx)->getLastError();
        return errorBuf.c_str();
    }

    // ═══════════════════════════ Local DB Queries ════════════════════════════

    AcStudyItem *ac_get_session_items(AcHandle ctx, const AcSessionConfig *config, int32_t *out_count)
    {
        if (!ctx || !config || !out_count)
        {
            return nullptr;
        }
        return impl(ctx)->getSessionItems(*config, out_count);
    }

    int32_t ac_get_item_count(AcHandle ctx, const char *deck_filter)
    {
        if (!ctx)
        {
            return 0;
        }
        return impl(ctx)->getItemCount(deck_filter ? deck_filter : "");
    }

    int32_t ac_has_note_for(AcHandle ctx, const char *surface)
    {
        if (!ctx || !surface || !surface[0])
        {
            return 0;
        }
        return impl(ctx)->hasNoteFor(surface) ? 1 : 0;
    }

    AcStudyItem *ac_get_item(AcHandle ctx, int64_t local_id)
    {
        if (!ctx)
        {
            return nullptr;
        }
        return impl(ctx)->getItem(local_id);
    }

    // ═══════════════════════════ Memory ═════════════════════════════════════

    void ac_free_items(AcStudyItem *items, int32_t count)
    {
        if (!items)
        {
            return;
        }
        for (int32_t i = 0; i < count; ++i)
        {
            delete[] items[i].surface;
            delete[] items[i].reading;
            delete[] items[i].meaning;
            delete[] items[i].example_ja;
            delete[] items[i].example_en;
            delete[] items[i].parts_of_speech;
            delete[] items[i].tags;
            delete[] items[i].jlpt_level;
            delete[] items[i].deck;
            delete[] items[i].model;
        }
        delete[] items;
    }

    void ac_free_item(AcStudyItem *item)
    {
        if (!item)
        {
            return;
        }
        delete[] item->surface;
        delete[] item->reading;
        delete[] item->meaning;
        delete[] item->example_ja;
        delete[] item->example_en;
        delete[] item->parts_of_speech;
        delete[] item->tags;
        delete[] item->jlpt_level;
        delete[] item->deck;
        delete[] item->model;
        delete item;
    }

} // extern "C"
