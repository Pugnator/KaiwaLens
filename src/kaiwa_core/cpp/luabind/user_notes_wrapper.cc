#include "user_notes.hpp"
#include <luabind/lua_bind.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
static Notes::UserNotes::Ptr &getUserNotesInstance()
{
    static auto inst = std::make_shared<Notes::UserNotes>(); // NOSONAR — lazy init requires function-local static
    return inst;
}

static int UserNotes_wordNotesListClear(lua_State *L)
{
    RECORD_CALL();
    LOG_DEBUG("[LUA] Clearing user words list\n");
    getUserNotesInstance()->wordNotesListClear(luaL_checkinteger(L, -1));
    return 0;
}

static int UserNotes_kanjiNotesListClear(lua_State *L)
{
    RECORD_CALL();
    LOG_DEBUG("[LUA] Clearing user kanji list\n");
    getUserNotesInstance()->kanjiNotesListClear(luaL_checkinteger(L, -1));
    return 0;
}

static int UserNotes_sentenceNotesListClear(lua_State *L)
{
    RECORD_CALL();
    LOG_DEBUG("[LUA] Clearing user sentences list\n");
    getUserNotesInstance()->sentenceNotesListClear(luaL_checkinteger(L, -1));
    return 0;
}

static int UserNotes_getUserWordNotesList(lua_State *L)
{
    RECORD_CALL();
    LOG_DEBUG("[LUA] Getting user words list\n");
    auto result = getUserNotesInstance()->getUserWordNotesList(luaL_checkinteger(L, -1));
    return luaPushVectorInt(L, result);
}

static int UserNotes_getUserKanjiNotesList(lua_State *L)
{
    RECORD_CALL();
    LOG_DEBUG("[LUA] Getting user kanji list\n");
    auto result = getUserNotesInstance()->getUserKanjiNotesList(luaL_checkinteger(L, -1));
    return luaPushVectorInt(L, result);
}

static int UserNotes_getUserSentenceNotesList(lua_State *L)
{
    RECORD_CALL();
    LOG_DEBUG("[LUA] Getting user sentences list\n");
    auto result = getUserNotesInstance()->getUserSentenceNotesList(luaL_checkinteger(L, -1));
    return luaPushVectorInt(L, result);
}

static int UserNotes_addWord(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Adding word {} for user {}\n", index, userID);
    bool result = getUserNotesInstance()->addWord(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_rmWord(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Removing word {} from user {}\n", index, userID);
    bool result = getUserNotesInstance()->rmWord(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_addKanji(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Adding kanji {} for user {}\n", index, userID);
    bool result = getUserNotesInstance()->addKanji(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_rmKanji(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Removing kanji {} for user {}\n", index, userID);
    bool result = getUserNotesInstance()->rmKanji(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_addSentence(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Adding sentence {} for user {}\n", index, userID);
    bool result = getUserNotesInstance()->addSentence(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_rmSentence(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Removing sentence {} for user {}\n", index, userID);
    bool result = getUserNotesInstance()->rmSentence(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_isWordAdded(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Checking if word {} is added for user {}\n", index, userID);
    bool result = getUserNotesInstance()->isWordAdded(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_isKanjiAdded(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Checking if kanji {} is added for user {}\n", index, userID);
    bool result = getUserNotesInstance()->isKanjiAdded(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_isSentenceAdded(lua_State *L)
{
    RECORD_CALL();
    auto index = luaCheckInteger<uint32_t>(L, -2);
    int64_t userID = luaL_checkinteger(L, -1);
    LOG_DEBUG("[LUA] Checking if sentence {} is added for user {}\n", index, userID);
    bool result = getUserNotesInstance()->isSentenceAdded(index, userID);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_exportWordList(lua_State *L)
{
    RECORD_CALL();
    int64_t userID = luaL_checkinteger(L, -2);
    std::string filename = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Exporting word list for user {} to {}\n", userID, filename);
    bool result = getUserNotesInstance()->exportWordList(userID, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_exportKanjiList(lua_State *L)
{
    RECORD_CALL();
    int64_t userID = luaL_checkinteger(L, -2);
    std::string filename = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Exporting kanji list for user {} to {}\n", userID, filename);
    bool result = getUserNotesInstance()->exportKanjiList(userID, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_exportSentenceList(lua_State *L)
{
    RECORD_CALL();
    int64_t userID = luaL_checkinteger(L, -2);
    std::string filename = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Exporting sentence list for user {} to {}\n", userID, filename);
    bool result = getUserNotesInstance()->exportSentenceList(userID, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_importWordList(lua_State *L)
{
    RECORD_CALL();
    int64_t userID = luaL_checkinteger(L, -2);
    std::string filename = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Importing word list for user {} from {}\n", userID, filename);
    bool result = getUserNotesInstance()->importWordList(userID, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_importKanjiList(lua_State *L)
{
    RECORD_CALL();
    int64_t userID = luaL_checkinteger(L, -2);
    std::string filename = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Importing kanji list for user {} from {}\n", userID, filename);
    bool result = getUserNotesInstance()->importKanjiList(userID, filename);
    lua_pushboolean(L, result);
    return 1;
}

static int UserNotes_importSentenceList(lua_State *L)
{
    RECORD_CALL();
    int64_t userID = luaL_checkinteger(L, -2);
    std::string filename = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Importing sentence list for user {} from {}\n", userID, filename);
    bool result = getUserNotesInstance()->importSentenceList(userID, filename);
    lua_pushboolean(L, result);
    return 1;
}

static const luaL_Reg NotesSearchMethodsLib[] = {{"wordNotesClear", UserNotes_wordNotesListClear},
                                                 {"kanjiNotesClear", UserNotes_kanjiNotesListClear},
                                                 {"sentenceNotesClear", UserNotes_sentenceNotesListClear},
                                                 {"wordNotesList", UserNotes_getUserWordNotesList},
                                                 {"kanjiNotesList", UserNotes_getUserKanjiNotesList},
                                                 {"sentenceNotesList", UserNotes_getUserSentenceNotesList},
                                                 {"addWord", UserNotes_addWord},
                                                 {"rmWord", UserNotes_rmWord},
                                                 {"addKanji", UserNotes_addKanji},
                                                 {"rmKanji", UserNotes_rmKanji},
                                                 {"addSentence", UserNotes_addSentence},
                                                 {"rmSentence", UserNotes_rmSentence},
                                                 {"isWordAdded", UserNotes_isWordAdded},
                                                 {"isKanjiAdded", UserNotes_isKanjiAdded},
                                                 {"isSentenceAdded", UserNotes_isSentenceAdded},
                                                 {"exportWordList", UserNotes_exportWordList},
                                                 {"exportKanjiList", UserNotes_exportKanjiList},
                                                 {"exportSentenceList", UserNotes_exportSentenceList},
                                                 {"importWordList", UserNotes_importWordList},
                                                 {"importKanjiList", UserNotes_importKanjiList},
                                                 {"importSentenceList", UserNotes_importSentenceList},
                                                 {nullptr, nullptr}};

void registerUserNotes(lua_State *L)
{
    luaL_newlib(L, NotesSearchMethodsLib);
    lua_setglobal(L, "UserNotes");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting