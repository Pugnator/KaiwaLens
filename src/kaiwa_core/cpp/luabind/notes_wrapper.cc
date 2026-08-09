#include "user_notes.hpp"
#include "luabind/lua_bind.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
static int Notes_notesAddWord(lua_State *L)
{
    RECORD_CALL();
    auto jmid = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesAddWord(jmid, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesRmWord(lua_State *L)
{
    RECORD_CALL();
    auto jmid = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesRmWord(jmid, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesAddKanji(lua_State *L)
{
    RECORD_CALL();
    auto kanjiId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesAddKanji(kanjiId, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesRmKanji(lua_State *L)
{
    RECORD_CALL();
    auto kanjiId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesRmKanji(kanjiId, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesAddSentence(lua_State *L)
{
    RECORD_CALL();
    auto tatoebaId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesAddSentence(tatoebaId, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesRmSentence(lua_State *L)
{
    RECORD_CALL();
    auto tatoebaId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesRmSentence(tatoebaId, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesIsWordAdded(lua_State *L)
{
    RECORD_CALL();
    auto jmid = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesIsWordAdded(jmid, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesIsKanjiAdded(lua_State *L)
{
    RECORD_CALL();
    auto kanjiId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesIsKanjiAdded(kanjiId, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesIsSentenceAdded(lua_State *L)
{
    RECORD_CALL();
    auto tatoebaId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    int64_t userId = luaL_checkinteger(L, 2);
    bool result = Notes::notesIsSentenceAdded(tatoebaId, userId);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesWordNotesListClear(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    Notes::notesWordNotesListClear(userId);
    return 0;
}

static int Notes_notesKanjiNotesListClear(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    Notes::notesKanjiNotesListClear(userId);
    return 0;
}

static int Notes_notesSentenceNotesListClear(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    Notes::notesSentenceNotesListClear(userId);
    return 0;
}

static int Notes_notesExportWordList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    const char *filename = luaL_checkstring(L, 2);
    bool result = Notes::notesExportWordList(userId, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesExportKanjiList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    const char *filename = luaL_checkstring(L, 2);
    bool result = Notes::notesExportKanjiList(userId, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesExportSentenceList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    const char *filename = luaL_checkstring(L, 2);
    bool result = Notes::notesExportSentenceList(userId, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesImportWordList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    const char *filename = luaL_checkstring(L, 2);
    bool result = Notes::notesImportWordList(userId, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesImportKanjiList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    const char *filename = luaL_checkstring(L, 2);
    bool result = Notes::notesImportKanjiList(userId, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesImportSentenceList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    const char *filename = luaL_checkstring(L, 2);
    bool result = Notes::notesImportSentenceList(userId, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int Notes_notesGetUserWordNotesList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    auto list = Notes::notesGetUserWordNotesList(userId);
    return luaPushVectorInt(L, list);
}

static int Notes_notesGetUserKanjiNotesList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    auto list = Notes::notesGetUserKanjiNotesList(userId);
    return luaPushVectorInt(L, list);
}

static int Notes_notesGetUserSentenceNotesList(lua_State *L)
{
    RECORD_CALL();
    int64_t userId = luaL_checkinteger(L, 1);
    auto list = Notes::notesGetUserSentenceNotesList(userId);
    return luaPushVectorInt(L, list);
}

void registerNotes(lua_State *L)
{
    static const luaL_Reg notesLib[] = {{"notesAddWord", Notes_notesAddWord},
                                        {"notesRmWord", Notes_notesRmWord},
                                        {"notesAddKanji", Notes_notesAddKanji},
                                        {"notesRmKanji", Notes_notesRmKanji},
                                        {"notesAddSentence", Notes_notesAddSentence},
                                        {"notesRmSentence", Notes_notesRmSentence},
                                        {"notesIsWordAdded", Notes_notesIsWordAdded},
                                        {"notesIsKanjiAdded", Notes_notesIsKanjiAdded},
                                        {"notesIsSentenceAdded", Notes_notesIsSentenceAdded},
                                        {"notesWordNotesListClear", Notes_notesWordNotesListClear},
                                        {"notesKanjiNotesListClear", Notes_notesKanjiNotesListClear},
                                        {"notesSentenceNotesListClear", Notes_notesSentenceNotesListClear},
                                        {"notesExportWordList", Notes_notesExportWordList},
                                        {"notesExportKanjiList", Notes_notesExportKanjiList},
                                        {"notesExportSentenceList", Notes_notesExportSentenceList},
                                        {"notesImportWordList", Notes_notesImportWordList},
                                        {"notesImportKanjiList", Notes_notesImportKanjiList},
                                        {"notesImportSentenceList", Notes_notesImportSentenceList},
                                        {"notesGetUserWordNotesList", Notes_notesGetUserWordNotesList},
                                        {"notesGetUserKanjiNotesList", Notes_notesGetUserKanjiNotesList},
                                        {"notesGetUserSentenceNotesList", Notes_notesGetUserSentenceNotesList},
                                        {nullptr, nullptr}};

    luaL_newlib(L, notesLib);
    lua_setglobal(L, "Notes");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting
