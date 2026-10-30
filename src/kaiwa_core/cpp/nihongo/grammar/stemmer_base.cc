#include "nihongo/grammar/stemmer_base.hh"

#include <cstdint>
#include <utility>

#include "luabind/lua_context.hh"

#include "luabind/lua_facade.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"

namespace Grammar
{
namespace
{
constexpr const char *kDefaultStemmerModule = "Stemmer";

std::vector<std::string> readStringField(lua_State *L, int32_t tableIndex, const char *field)
{
    std::vector<std::string> result;
    const int32_t absIndex = lua_absindex(L, tableIndex);
    lua_getfield(L, absIndex, field);
    if (lua_istable(L, -1))
    {
        const int32_t arrayIndex = lua_absindex(L, -1);
        lua_pushnil(L);
        while (lua_next(L, arrayIndex) != 0)
        {
            if (lua_isstring(L, -1))
            {
                size_t len = 0;
                const char *value = lua_tolstring(L, -1, &len);
                result.emplace_back(value, len);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return result;
}

std::string readStringValue(lua_State *L, int32_t tableIndex, const char *field)
{
    std::string result;
    lua_getfield(L, tableIndex, field);
    if (lua_isstring(L, -1))
    {
        size_t len = 0;
        const char *value = lua_tolstring(L, -1, &len);
        result.assign(value, len);
    }
    lua_pop(L, 1);
    return result;
}

StemMatch readSingleStemMatch(lua_State *L, int32_t tableIndex)
{
    StemMatch detail;

    detail.base = readStringValue(L, tableIndex, "base");
    // The chain records' extras; absent on the per-class records.
    detail.ids = readStringField(L, tableIndex, "ids");
    detail.tense = readStringValue(L, tableIndex, "tense");
    detail.polarity = readStringValue(L, tableIndex, "polarity");
    detail.formality = readStringValue(L, tableIndex, "formality");

    lua_getfield(L, tableIndex, "matches");
    if (lua_istable(L, -1))
    {
        const int32_t matchesIndex = lua_absindex(L, -1);
        lua_pushnil(L);
        while (lua_next(L, matchesIndex) != 0)
        {
            if (lua_isstring(L, -1))
            {
                size_t len = 0;
                const char *matchValue = lua_tolstring(L, -1, &len);
                detail.matches.emplace_back(matchValue, len);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    return detail;
}

/// The strings of the array @p field, in index order (lua_next keeps none).
std::vector<std::string> readStringArray(lua_State *L, int32_t tableIndex, const char *field)
{
    std::vector<std::string> result;
    lua_getfield(L, tableIndex, field);
    if (lua_istable(L, -1))
    {
        const lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, -1));
        for (lua_Integer i = 1; i <= n; ++i)
        {
            lua_rawgeti(L, -1, i);
            if (lua_isstring(L, -1))
            {
                size_t len = 0;
                const char *value = lua_tolstring(L, -1, &len);
                result.emplace_back(value, len);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return result;
}

void readMatchDetails(lua_State *L, int32_t detailsIndex, const char *field, std::vector<StemMatch> &out)
{
    lua_getfield(L, detailsIndex, field);
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        return;
    }

    const int32_t listIndex = lua_absindex(L, -1);
    lua_pushnil(L);
    while (lua_next(L, listIndex) != 0)
    {
        if (lua_istable(L, -1))
        {
            out.emplace_back(readSingleStemMatch(L, lua_absindex(L, -1)));
        }
        lua_pop(L, 1);
    }

    lua_pop(L, 1);
}
} // namespace

class BaseStemmer::Impl
{
  public:
    explicit Impl(std::string word)
    {
        if (!word.empty())
        {
            setWord(std::move(word));
        }
    }

    void setWord(std::string word)
    {
        RECORD_CALL();

        input_ = std::move(word);
        bareStem_.clear();
        terminalForm_.clear();
        stems_.clear();
        possiblePos_.clear();
        ichidan_.clear();
        godan_.clear();
        irregular_.clear();
        all_.clear();
        ichidanDetails_.clear();
        godanDetails_.clear();
        irregularDetails_.clear();
        bestPlainForm_.clear();

        if (input_.empty())
        {
            return;
        }

        // Spans the calls and the unref of the reference they return (#329).
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());

        LuaScripting::TableReference tableRef = LUA_NOREF;
        auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
        try
        {
            tableRef = facade_->callFunction<LuaScripting::TableReference>("getPlainForms", input_);
            parseResults(tableRef);
            bestPlainForm_ = facade_->callFunction<std::string>("getBestPlainForm", input_);
        }
        catch (const LuaScripting::LuaException &e)
        {
            if (tableRef != LUA_NOREF)
            {
                luaL_unref(L, LUA_REGISTRYINDEX, tableRef);
            }
            LOG_DEBUG("BaseStemmer Lua exception: {}\n", e.what());
            throw;
        }

        if (tableRef != LUA_NOREF)
        {
            luaL_unref(L, LUA_REGISTRYINDEX, tableRef);
        }

        // No answer from Lua is an answer: with the dictionary present, nothing
        // validated (本, から, グレズリー), and the first guess (本る) is the
        // one getBestPlainForm refuses to hand a consumer. Without the
        // dictionary, Lua makes its own legacy guess.
        bareStem_ = bestPlainForm_;
        terminalForm_ = input_;
        stems_ = all_;

        if (!ichidan_.empty())
        {
            possiblePos_.emplace_back("Ichidan");
        }
        if (!godan_.empty())
        {
            possiblePos_.emplace_back("Godan");
        }
        if (!irregular_.empty())
        {
            possiblePos_.emplace_back("Irregular");
        }

        if (bareStem_.empty())
        {
            bareStem_ = input_;
        }
        if (terminalForm_.empty())
        {
            terminalForm_ = input_;
        }
        if (stems_.empty() && !bareStem_.empty())
        {
            stems_.push_back(bareStem_);
        }
    }

    const std::string &input() const
    {
        return input_;
    }

    const std::string &bareStem() const
    {
        return bareStem_;
    }

    const std::string &terminal() const
    {
        return terminalForm_;
    }

    const std::vector<std::string> &stems() const
    {
        return stems_;
    }

    const std::vector<std::string> &possiblePos() const
    {
        return possiblePos_;
    }

    const std::vector<std::string> &ichidan() const
    {
        return ichidan_;
    }

    const std::vector<std::string> &godan() const
    {
        return godan_;
    }

    const std::vector<std::string> &irregular() const
    {
        return irregular_;
    }

    const std::vector<std::string> &all() const
    {
        return all_;
    }

    const std::vector<StemMatch> &ichidanDetails() const
    {
        return ichidanDetails_;
    }

    const std::vector<StemMatch> &godanDetails() const
    {
        return godanDetails_;
    }

    const std::vector<StemMatch> &irregularDetails() const
    {
        return irregularDetails_;
    }

    const std::vector<StemMatch> &chainDetails() const
    {
        return chainDetails_;
    }

    const std::string &bestPlainForm() const
    {
        return bestPlainForm_;
    }

    std::string explain() const
    {
        if (input_.empty())
        {
            return {};
        }
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        return facade_->callFunction<std::string>("explainText", input_);
    }

    Explanation explainChains() const
    {
        Explanation out;
        if (input_.empty())
        {
            return out;
        }
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
        const auto tableRef = facade_->callFunction<LuaScripting::TableReference>("explainChains", input_);
        if (tableRef == LUA_NOREF)
        {
            return out;
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
        const int32_t tableIndex = lua_gettop(L);
        out.best = readStringValue(L, tableIndex, "best");
        lua_getfield(L, tableIndex, "deinflector");
        out.deinflector = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        lua_getfield(L, tableIndex, "chains");
        if (lua_istable(L, -1))
        {
            const lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, -1));
            for (lua_Integer i = 1; i <= n; ++i)
            {
                lua_rawgeti(L, -1, i);
                if (lua_istable(L, -1))
                {
                    const int32_t chainIndex = lua_absindex(L, -1);
                    ExplainedChain chain;
                    chain.base = readStringValue(L, chainIndex, "base");
                    chain.ids = readStringArray(L, chainIndex, "ids");
                    chain.classes = readStringArray(L, chainIndex, "classes");
                    chain.validatedAs = readStringValue(L, chainIndex, "validated");
                    chain.tense = readStringValue(L, chainIndex, "tense");
                    chain.polarity = readStringValue(L, chainIndex, "polarity");
                    chain.formality = readStringValue(L, chainIndex, "formality");
                    chain.voice = readStringValue(L, chainIndex, "voice");
                    out.chains.push_back(std::move(chain));
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 2);
        luaL_unref(L, LUA_REGISTRYINDEX, tableRef);
        return out;
    }

    std::string stemIfInflected() const
    {
        if (input_.empty())
        {
            return {};
        }
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        return facade_->callFunction<std::string>("stemIfInflected", input_);
    }

    std::string bookLemma() const
    {
        if (input_.empty())
        {
            return {};
        }
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        return facade_->callFunction<std::string>("bookLemma", input_);
    }

    bool isVoiceForm() const
    {
        if (input_.empty())
        {
            return false;
        }
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        return facade_->callFunction<bool>("isVoiceForm", input_);
    }

    /// One of the stemmer's answers about text that is not this stemmer's word.
    template <typename Ret, typename... Args> static Ret ask(const char *function, const Args &...args)
    {
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        LuaScripting::LuaTableFacade facade(kDefaultStemmerModule);
        return facade.callFunction<Ret>(function, args...);
    }

    /// The whole of inflection/forms.lua, walked once; the caller keeps it.
    static std::vector<BaseStemmer::InflectionForm> inflectionForms()
    {
        std::vector<BaseStemmer::InflectionForm> forms;
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
        LuaScripting::LuaTableFacade facade(kDefaultStemmerModule);
        const LuaScripting::TableReference tableRef =
            facade.callFunction<LuaScripting::TableReference>("inflectionForms");
        if (tableRef == LUA_NOREF)
        {
            return forms;
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
        const int32_t tableIndex = lua_gettop(L);
        lua_pushnil(L);
        while (lua_next(L, tableIndex) != 0)
        {
            if (lua_isstring(L, -2) && lua_istable(L, -1))
            {
                const int32_t entryIndex = lua_absindex(L, -1);
                BaseStemmer::InflectionForm form;
                size_t len = 0;
                const char *method = lua_tolstring(L, -2, &len);
                form.method.assign(method, len);
                form.tense = readStringValue(L, entryIndex, "tense");
                form.polarity = readStringValue(L, entryIndex, "polarity");
                form.formality = readStringValue(L, entryIndex, "formality");
                form.label = readStringValue(L, entryIndex, "label");
                lua_getfield(L, entryIndex, "dictionary");
                form.dictionary = lua_toboolean(L, -1) != 0;
                lua_pop(L, 1);
                forms.push_back(std::move(form));
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        luaL_unref(L, LUA_REGISTRYINDEX, tableRef);
        return forms;
    }

  private:
    void parseResults(LuaScripting::TableReference tableRef)
    {
        // Reached with the lock already held from the caller above; taken
        // again so the function is safe on its own terms (#329).
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());

        auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
        lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
        const int32_t resultsIndex = lua_gettop(L);

        ichidan_ = readStringField(L, resultsIndex, "ichidan");
        godan_ = readStringField(L, resultsIndex, "godan");
        irregular_ = readStringField(L, resultsIndex, "irregular");
        all_ = readStringField(L, resultsIndex, "all");

        lua_getfield(L, resultsIndex, "details");
        if (lua_istable(L, -1))
        {
            const int32_t detailsIndex = lua_absindex(L, -1);
            readMatchDetails(L, detailsIndex, "ichidan", ichidanDetails_);
            readMatchDetails(L, detailsIndex, "godan", godanDetails_);
            readMatchDetails(L, detailsIndex, "irregular", irregularDetails_);
            readMatchDetails(L, detailsIndex, "chains", chainDetails_);
        }
        lua_pop(L, 1);

        if (all_.empty())
        {
            all_ = ichidan_;
            all_.insert(all_.end(), godan_.begin(), godan_.end());
            all_.insert(all_.end(), irregular_.begin(), irregular_.end());
        }

        lua_pop(L, 1);
    }

    LuaScripting::LuaTableFacade::Ptr facade_ = std::make_unique<LuaScripting::LuaTableFacade>(kDefaultStemmerModule);
    std::string input_;
    std::string bareStem_;
    std::string terminalForm_;
    std::vector<std::string> stems_;
    std::vector<std::string> possiblePos_;
    std::vector<std::string> ichidan_;
    std::vector<std::string> godan_;
    std::vector<std::string> irregular_;
    std::vector<std::string> all_;
    std::vector<StemMatch> ichidanDetails_;
    std::vector<StemMatch> godanDetails_;
    std::vector<StemMatch> irregularDetails_;
    std::vector<StemMatch> chainDetails_;
    std::string bestPlainForm_;
};

BaseStemmer::BaseStemmer(std::string word) : pimpl_(std::make_unique<Impl>(std::move(word)))
{
}

BaseStemmer::~BaseStemmer() = default;

BaseStemmer::BaseStemmer(BaseStemmer &&) noexcept = default;

BaseStemmer &BaseStemmer::operator=(BaseStemmer &&) noexcept = default;

BaseStemmer &BaseStemmer::word(const std::string &word)
{
    pimpl_->setWord(word);
    return *this;
}

const std::string &BaseStemmer::word() const
{
    return pimpl_->input();
}

std::string BaseStemmer::String() const
{
    // The best plain form, else the word itself (bareStem): never the first
    // unvalidated guess, which getBestPlainForm withholds on purpose.
    if (!pimpl_->bestPlainForm().empty())
    {
        return pimpl_->bestPlainForm();
    }
    return pimpl_->bareStem();
}

std::string BaseStemmer::bareStem() const
{
    return pimpl_->bareStem();
}

std::string BaseStemmer::stemIfInflected() const
{
    return pimpl_->stemIfInflected();
}

Explanation BaseStemmer::explainChains() const
{
    RECORD_CALL();
    return pimpl_->explainChains();
}

std::string BaseStemmer::stemIfInflected(const std::string &text)
{
    RECORD_CALL();
    if (text.empty())
    {
        return {};
    }
    return Impl::ask<std::string>("stemIfInflected", text);
}

std::string BaseStemmer::bookLemma() const
{
    return pimpl_->bookLemma();
}

bool BaseStemmer::isVoiceForm() const
{
    return pimpl_->isVoiceForm();
}

bool BaseStemmer::mayBeSuru(const std::string &word)
{
    return Impl::ask<bool>("mayBeSuru", word);
}

std::string BaseStemmer::suruLemma(const std::string &word, const std::string &lemma)
{
    return Impl::ask<std::string>("suruLemma", word, lemma);
}

std::string BaseStemmer::dictionarySpelling(const std::string &lemma)
{
    return Impl::ask<std::string>("dictionarySpelling", lemma);
}

std::string BaseStemmer::compoundPos(const std::string &candidate)
{
    return Impl::ask<std::string>("compoundPos", candidate);
}

std::vector<BaseStemmer::InflectionForm> BaseStemmer::inflectionForms()
{
    return Impl::inflectionForms();
}

std::string BaseStemmer::terminalForm() const
{
    return pimpl_->terminal();
}

std::vector<std::string> BaseStemmer::stems() const
{
    return pimpl_->stems();
}

std::vector<std::string> BaseStemmer::possiblePos() const
{
    return pimpl_->possiblePos();
}

std::vector<std::string> BaseStemmer::ichidanPlainForms() const
{
    return pimpl_->ichidan();
}

std::vector<std::string> BaseStemmer::godanPlainForms() const
{
    return pimpl_->godan();
}

std::vector<std::string> BaseStemmer::irregularPlainForms() const
{
    return pimpl_->irregular();
}

std::vector<std::string> BaseStemmer::allPlainForms() const
{
    return pimpl_->all();
}

std::vector<StemMatch> BaseStemmer::ichidanDetails() const
{
    return pimpl_->ichidanDetails();
}

std::vector<StemMatch> BaseStemmer::godanDetails() const
{
    return pimpl_->godanDetails();
}

std::vector<StemMatch> BaseStemmer::irregularDetails() const
{
    return pimpl_->irregularDetails();
}

std::vector<StemMatch> BaseStemmer::chainDetails() const
{
    return pimpl_->chainDetails();
}

std::string scanLookupPrefix(const std::string &utf8)
{
    if (utf8.empty())
    {
        return {};
    }
    // Function-local facade: this runs on the UI/grammar call chain like the
    // stemmer itself (see the shared-DictSearch threading contract).
    static LuaScripting::LuaTableFacade facade("Stemmer"); // NOSONAR — lazy init by design
    try
    {
        return facade.callFunction<std::string>("scanPrefix", utf8);
    }
    catch (const LuaScripting::LuaException &e)
    {
        LOG_DEBUG("scanLookupPrefix Lua exception: {}\n", e.what());
        return {};
    }
}

std::vector<ScanWord> scanSegments(const std::string &utf8)
{
    std::vector<ScanWord> words;
    if (utf8.empty())
    {
        return words;
    }
    // The walk and its lookups under one lock, with the table read back
    // before another thread can enter the state (#329).
    LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    static LuaScripting::LuaTableFacade facade("Stemmer"); // NOSONAR — lazy init by design
    LuaScripting::TableReference tableRef = LUA_NOREF;
    try
    {
        tableRef = facade.callFunction<LuaScripting::TableReference>("segment", utf8);
        lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
        if (lua_istable(L, -1))
        {
            const int32_t listIndex = lua_gettop(L);
            const auto count = static_cast<lua_Integer>(lua_rawlen(L, listIndex));
            for (lua_Integer i = 1; i <= count; ++i)
            {
                lua_rawgeti(L, listIndex, i);
                if (lua_istable(L, -1))
                {
                    const int32_t entryIndex = lua_absindex(L, -1);
                    ScanWord word;
                    word.text = readStringValue(L, entryIndex, "text");
                    lua_getfield(L, entryIndex, "known");
                    word.known = lua_toboolean(L, -1) != 0;
                    lua_pop(L, 1);
                    word.base = readStringValue(L, entryIndex, "base");
                    if (!word.text.empty())
                    {
                        words.push_back(std::move(word));
                    }
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
    }
    catch (const LuaScripting::LuaException &e)
    {
        LOG_DEBUG("scanSegments Lua exception: {}\n", e.what());
        words.clear();
    }
    if (tableRef > 0)
    {
        luaL_unref(L, LUA_REGISTRYINDEX, tableRef);
    }
    return words;
}

std::string BaseStemmer::explain() const
{
    RECORD_CALL();
    return pimpl_->explain();
}

std::string BaseStemmer::bestPlainForm() const
{
    return pimpl_->bestPlainForm();
}
} // namespace Grammar