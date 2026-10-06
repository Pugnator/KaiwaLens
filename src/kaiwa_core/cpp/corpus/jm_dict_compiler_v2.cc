#include "dicts/jm_dict_compiler_v2.hh"

#include <cstdint>
#include <array>
#include <chrono>
#include <cstdio>
#include <memory>
#include <cstdlib>
#include <ctime>
#include <stdexcept>

#include <SQLiteCpp/SQLiteCpp.h>
#include <libxml/xmlreader.h>

#include "dicts/jm_dict_compiler_common.hh"
#include "dicts/sqlite_pragma_tuner.hh"
#include "dicts/base_dict_compiler.hh"
#include "corpus_base.hh"
#include "dict_mgmt.hh"
#include "error.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <string_view>
#include "settings/manager.hh"
#include "dicts/unpacker.hh"
#include "utils.hh"

namespace
{
const std::string DICT_NAME = "JMDICT";
constexpr int32_t XML_READER_FLAGS =
    XML_PARSE_HUGE | XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_COMPACT | XML_PARSE_NOENT | XML_PARSE_DTDATTR;

void bindOptional(SQLite::Statement &stmt, int32_t index, const std::string &value)
{
    if (value.empty())
    {
        stmt.bind(index);
    }
    else
    {
        stmt.bind(index, value);
    }
}

void appendOrAssign(std::string &target, std::string_view value)
{
    if (target.empty())
    {
        target = value;
        return;
    }

    if (target == value)
    {
        return;
    }

    target.append("\n");
    target.append(value);
}

// ── EntryData ──────────────────────────────────────────────────────

struct EntryData
{
    struct KanjiRow
    {
        std::string keb;
        std::string ke_inf;
        std::string ke_pri;
    };

    struct ReadRow
    {
        std::string reb;
        std::string re_nokanji;
        std::string re_restr;
        std::string re_inf;
        std::string re_pri;
    };

    struct SenseRow
    {
        std::string stagk;
        std::string stagr;
        std::string xref;
        std::string ant;
        std::string field;
        std::string s_inf;
        std::string lsource;
        std::string ls_lang;
        std::string ls_wasei;
        std::string ls_type;
        std::string dial;
        int32_t senseNo{0};
    };

    struct GlossRow
    {
        std::string text;
        std::string lang;
        std::string gender;
        std::string type;
        int32_t senseNo{0};
    };

    /// A <misc> tag together with the sense it qualifies. It used to be
    /// a bare string, which made "this entry has a slang sense" the most
    /// that could be known - never WHICH sense, so a caller wanting to
    /// skip one had to skip the whole word.
    struct MiscRow
    {
        std::string text;
        int32_t senseNo{0};
    };

    void reset()
    {
        entryId = 0;
        kanjiRows.clear();
        readRows.clear();
        senseRows.clear();
        glossRows.clear();
        posEntries.clear();
        miscEntries.clear();
        senseOrdinal = 0;
    }

    uint32_t entryId{0};
    std::vector<KanjiRow> kanjiRows;
    std::vector<ReadRow> readRows;
    std::vector<SenseRow> senseRows;
    std::vector<GlossRow> glossRows;
    std::vector<std::string> posEntries;
    std::vector<MiscRow> miscEntries;
    /// Counts <sense> elements within the current entry, 1-based.
    int32_t senseOrdinal{0};
};

// ── Statement bundle passed to free-function flush ─────────────────

struct InsertStatements
{
    SQLite::Statement &kanji;
    SQLite::Statement &read;
    SQLite::Statement &sense;
    SQLite::Statement &gloss;
    SQLite::Statement &pos;
    SQLite::Statement &misc;
};

// ── Mutable parser context threaded through helpers ────────────────

struct ParserState
{
    EntryData entry;
    EntryData::KanjiRow currentKanji;
    EntryData::ReadRow currentRead;
    EntryData::SenseRow currentSense;
    EntryData::GlossRow currentGloss;

    bool inEntry = false;
    bool inKanji = false;
    bool inReading = false;
    bool inSense = false;
    bool inGloss = false;

    std::vector<std::string> elementStack;
    uint32_t processedEntries = 0;
};

// ── SQL flush (was JmdictCompilerV2::flushEntry) ───────────────────

void flushEntryData(const EntryData &entry, InsertStatements &stmts)
{
    if (entry.entryId == 0)
    {
        return;
    }

    try
    {
        for (const auto &row : entry.kanjiRows)
        {
            stmts.kanji.clearBindings();
            stmts.kanji.bind(1, entry.entryId);
            bindOptional(stmts.kanji, 2, row.keb);
            bindOptional(stmts.kanji, 3, row.ke_inf);
            bindOptional(stmts.kanji, 4, row.ke_pri);
            stmts.kanji.exec();
            stmts.kanji.reset();
        }

        for (const auto &row : entry.readRows)
        {
            stmts.read.clearBindings();
            stmts.read.bind(1, entry.entryId);
            bindOptional(stmts.read, 2, row.reb);
            bindOptional(stmts.read, 3, row.re_nokanji);
            bindOptional(stmts.read, 4, row.re_restr);
            bindOptional(stmts.read, 5, row.re_inf);
            bindOptional(stmts.read, 6, row.re_pri);
            stmts.read.exec();
            stmts.read.reset();
        }

        for (const auto &row : entry.senseRows)
        {
            stmts.sense.clearBindings();
            stmts.sense.bind(1, entry.entryId);
            bindOptional(stmts.sense, 2, row.stagk);
            bindOptional(stmts.sense, 3, row.stagr);
            bindOptional(stmts.sense, 4, row.xref);
            bindOptional(stmts.sense, 5, row.ant);
            bindOptional(stmts.sense, 6, row.field);
            bindOptional(stmts.sense, 7, row.s_inf);
            bindOptional(stmts.sense, 8, row.lsource);
            bindOptional(stmts.sense, 9, row.ls_lang);
            bindOptional(stmts.sense, 10, row.ls_wasei);
            bindOptional(stmts.sense, 11, row.ls_type);
            bindOptional(stmts.sense, 12, row.dial);
            stmts.sense.bind(13, row.senseNo);
            stmts.sense.exec();
            stmts.sense.reset();
        }

        for (const auto &row : entry.glossRows)
        {
            stmts.gloss.clearBindings();
            stmts.gloss.bind(1, entry.entryId);
            bindOptional(stmts.gloss, 2, row.text);
            const std::string lang = row.lang.empty() ? "eng" : row.lang;
            stmts.gloss.bind(3, lang);
            bindOptional(stmts.gloss, 4, row.gender);
            bindOptional(stmts.gloss, 5, row.type);
            stmts.gloss.bind(6, row.senseNo);
            stmts.gloss.exec();
            stmts.gloss.reset();
        }

        for (const auto &pos : entry.posEntries)
        {
            stmts.pos.clearBindings();
            bindOptional(stmts.pos, 1, pos);
            stmts.pos.bind(2, entry.entryId);
            stmts.pos.exec();
            stmts.pos.reset();
        }

        for (const auto &misc : entry.miscEntries)
        {
            stmts.misc.clearBindings();
            bindOptional(stmts.misc, 1, misc.text);
            stmts.misc.bind(2, entry.entryId);
            stmts.misc.bind(3, misc.senseNo);
            stmts.misc.exec();
            stmts.misc.reset();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        throw;
    }
}

// ── Text-node dispatch helpers ─────────────────────────────────────

void dispatchSenseText(EntryData::SenseRow &sense, EntryData &entry, std::string_view element, std::string_view value)
{
    if (element == "stagk")
    {
        appendOrAssign(sense.stagk, value);
    }
    else if (element == "stagr")
    {
        appendOrAssign(sense.stagr, value);
    }
    else if (element == "xref")
    {
        appendOrAssign(sense.xref, value);
    }
    else if (element == "ant")
    {
        appendOrAssign(sense.ant, value);
    }
    else if (element == "field")
    {
        appendOrAssign(sense.field, value);
    }
    else if (element == "s_inf")
    {
        appendOrAssign(sense.s_inf, value);
    }
    else if (element == "dial")
    {
        appendOrAssign(sense.dial, value);
    }
    else if (element == "lsource")
    {
        appendOrAssign(sense.lsource, value);
    }
    else if (element == "pos")
    {
        entry.posEntries.emplace_back(value);
    }
    else if (element == "misc")
    {
        entry.miscEntries.push_back(EntryData::MiscRow{std::string(value), entry.senseOrdinal});
    }
}

void dispatchKanjiText(EntryData::KanjiRow &kanji, std::string_view element, std::string_view value)
{
    if (element == "keb")
    {
        appendOrAssign(kanji.keb, value);
    }
    else if (element == "ke_inf")
    {
        appendOrAssign(kanji.ke_inf, value);
    }
    else if (element == "ke_pri")
    {
        appendOrAssign(kanji.ke_pri, value);
    }
}

void dispatchReadingText(EntryData::ReadRow &read, std::string_view element, std::string_view value)
{
    if (element == "reb")
    {
        appendOrAssign(read.reb, value);
    }
    else if (element == "re_nokanji")
    {
        appendOrAssign(read.re_nokanji, value);
    }
    else if (element == "re_restr")
    {
        appendOrAssign(read.re_restr, value);
    }
    else if (element == "re_inf")
    {
        appendOrAssign(read.re_inf, value);
    }
    else if (element == "re_pri")
    {
        appendOrAssign(read.re_pri, value);
    }
}

// ── XML node handlers ──────────────────────────────────────────────

bool processEndElement(ParserState &state, std::string_view name);

bool processStartElement(ParserState &state, xmlTextReaderPtr reader)
{
    std::string name(Jmdict::getLocalName(reader));
    state.elementStack.emplace_back(name);

    if (name == "entry")
    {
        state.inEntry = true;
        state.entry.reset();
    }
    else if (name == "k_ele")
    {
        state.inKanji = true;
        state.currentKanji = {};
    }
    else if (name == "r_ele")
    {
        state.inReading = true;
        state.currentRead = {};
    }
    else if (name == "sense")
    {
        state.inSense = true;
        state.currentSense = {};
        // 1-based, counted per entry. Everything nested in this element
        // - glosses, misc tags, the ant cell - takes the same number, so
        // they can be matched up again on the way out.
        ++state.entry.senseOrdinal;
        state.currentSense.senseNo = state.entry.senseOrdinal;
    }
    else if (name == "gloss")
    {
        state.inGloss = true;
        state.currentGloss = {};
        // The sense this gloss belongs to. Without it "the first gloss" was
        // the only sense-like thing a caller could ask for, and 猫 answered
        // with whichever of its six senses happened to sort first.
        state.currentGloss.senseNo = state.entry.senseOrdinal;
        state.currentGloss.lang = Jmdict::getAttribute(reader, "xml:lang");
        state.currentGloss.gender = Jmdict::getAttribute(reader, "g_gend");
        state.currentGloss.type = Jmdict::getAttribute(reader, "g_type");
        if (state.currentGloss.lang.empty())
        {
            state.currentGloss.lang = "eng";
        }
    }

    if (state.inSense && name == "lsource")
    {
        state.currentSense.ls_lang = Jmdict::getAttribute(reader, "xml:lang");
        if (state.currentSense.ls_lang.empty())
        {
            state.currentSense.ls_lang = "eng";
        }
        state.currentSense.ls_type = Jmdict::getAttribute(reader, "ls_type");
        state.currentSense.ls_wasei = Jmdict::getAttribute(reader, "ls_wasei");
    }

    if (xmlTextReaderIsEmptyElement(reader))
    {
        return processEndElement(state, name);
    }

    return false;
}

bool processEndElement(ParserState &state, std::string_view name)
{
    bool needsFlush = false;

    if (name == "gloss" && state.inGloss)
    {
        state.entry.glossRows.push_back(state.currentGloss);
        state.inGloss = false;
    }
    else if (name == "sense" && state.inSense)
    {
        state.entry.senseRows.push_back(state.currentSense);
        state.inSense = false;
    }
    else if (name == "k_ele" && state.inKanji)
    {
        state.entry.kanjiRows.push_back(state.currentKanji);
        state.inKanji = false;
    }
    else if (name == "r_ele" && state.inReading)
    {
        state.entry.readRows.push_back(state.currentRead);
        state.inReading = false;
    }
    else if (name == "entry" && state.inEntry)
    {
        needsFlush = true;
    }

    if (!state.elementStack.empty())
    {
        state.elementStack.pop_back();
    }

    return needsFlush;
}

void processTextNode(ParserState &state, xmlTextReaderPtr reader)
{
    if (state.elementStack.empty())
    {
        return;
    }

    const std::string &currentElement = state.elementStack.back();
    std::string value = Jmdict::getNodeValue(reader);
    if (value.empty())
    {
        return;
    }

    if (state.inGloss && currentElement == "gloss")
    {
        state.currentGloss.text = value;
    }
    else if (state.inSense)
    {
        dispatchSenseText(state.currentSense, state.entry, currentElement, value);
    }
    else if (state.inKanji)
    {
        dispatchKanjiText(state.currentKanji, currentElement, value);
    }
    else if (state.inReading)
    {
        dispatchReadingText(state.currentRead, currentElement, value);
    }
    else if (state.inEntry && currentElement == "ent_seq")
    {
        state.entry.entryId = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
    }
}

bool isTextNodeType(int32_t nodeType)
{
    return nodeType == XML_READER_TYPE_TEXT || nodeType == XML_READER_TYPE_SIGNIFICANT_WHITESPACE ||
           nodeType == XML_READER_TYPE_ENTITY_REFERENCE;
}
} // end anonymous namespace

std::unique_ptr<JmdictCompilerV2> JmdictCompilerV2::Create(const std::string &filename)
{
    RECORD_CALL();
    if (filename.empty())
    {
        return std::make_unique<JmdictCompilerV2>(getTempFileName());
    }

    return std::make_unique<JmdictCompilerV2>(filename);
}

JmdictCompilerV2::JmdictCompilerV2(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

JmdictCompilerV2::~JmdictCompilerV2()
{
    RECORD_CALL();
    (void)std::remove(getSelfFileNameRef().c_str());
}

std::string JmdictCompilerV2::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool JmdictCompilerV2::drop()
{
    RECORD_CALL();
    using enum TableName;
    LOG_DEBUG("Removing {}\n", DICT_NAME);
    base_->dropTable(SQLBuilder::TableNameToString(KanjiElement).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(ReadElement).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(SenseElement).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(POS).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(GLOSS).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(MISC).c_str());
    return true;
}

bool JmdictCompilerV2::createTables()
{
    RECORD_CALL();
    using enum TableName;
    if (!drop())
    {
        return false;
    }

    try
    {
        std::string createTablesQ;
        for (const TableName &table : {KanjiElement, ReadElement, SenseElement, POS, GLOSS, MISC})
        {
            createTablesQ += SQLBuilder::CreateTableQuery(table) + '\n';
        }
        LOG_DEBUG("Creating tables\n{}\n", createTablesQ);
        base_->getDatabase()->exec(createTablesQ);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }

    return true;
}

bool JmdictCompilerV2::prepareStatements()
{
    RECORD_CALL();
    try
    {
        const auto dbHandle = base_->getDatabase();
        auto &db = *dbHandle;
        insertKanjiStmt_ = std::make_unique<SQLite::Statement>(
            db, "INSERT INTO KanjiElement(entry_id,keb,ke_inf,ke_pri) VALUES (?,?,?,?)");
        insertReadStmt_ = std::make_unique<SQLite::Statement>(
            db, "INSERT INTO ReadElement(entry_id,reb,re_nokanji,re_restr,re_inf,re_pri) VALUES (?,?,?,?,?,?)");
        insertSenseStmt_ = std::make_unique<SQLite::Statement>(
            db,
            "INSERT INTO SenseElement(entry_id,stagk,stagr,xref,ant,field,s_inf,lsource,ls_lang,ls_wasei,ls_type,dial,"
            "sense_no) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)");
        insertGlossStmt_ = std::make_unique<SQLite::Statement>(
            db, "INSERT INTO GLOSS(entry_id,gloss,g_lang,g_gend,g_type,sense_no) VALUES (?,?,?,?,?,?)");
        insertPosStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO POS(pos,entry_id) VALUES (?,?)");
        insertMiscStmt_ =
            std::make_unique<SQLite::Statement>(db, "INSERT INTO MISC(misc,entry_id,sense_no) VALUES (?,?,?)");
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        clearStatements();
        return false;
    }

    return true;
}

void JmdictCompilerV2::clearStatements()
{
    RECORD_CALL();
    insertKanjiStmt_.reset();
    insertReadStmt_.reset();
    insertSenseStmt_.reset();
    insertGlossStmt_.reset();
    insertPosStmt_.reset();
    insertMiscStmt_.reset();
}

namespace
{
struct TableValidationRule
{
    const char *tableName;
    const char *columnName;
    bool requireNonEmptyText;
};
} // namespace

bool JmdictCompilerV2::validatePopulatedTables() const
{
    RECORD_CALL();
    static constexpr std::array<TableValidationRule, 6> kValidationRules = {
        TableValidationRule{"KanjiElement", "keb", true},
        TableValidationRule{"ReadElement", "reb", true},
        TableValidationRule{"SenseElement", "entry_id", false},
        TableValidationRule{"GLOSS", "gloss", true},
        TableValidationRule{"POS", "pos", true},
        TableValidationRule{"MISC", "misc", true}};

    try
    {
        const auto dbHandle = base_->getDatabase();
        const auto &database = *dbHandle;
        for (const auto &rule : kValidationRules)
        {
            std::string query = "SELECT COUNT(*) FROM ";
            query.append(rule.tableName);
            if (rule.requireNonEmptyText)
            {
                query.append(" WHERE ");
                query.append(rule.columnName);
                query.append(" IS NOT NULL AND LENGTH(TRIM(");
                query.append(rule.columnName);
                query.append(")) > 0");
            }

            SQLite::Statement statement(database, query);
            if (!statement.executeStep())
            {
                Log::get().log(TraceSeverity::error, "JMdict validation query failed for table {}", rule.tableName);
                return false;
            }

            const auto count = statement.getColumn(0).getInt64();
            if (count == 0)
            {
                Log::get().log(TraceSeverity::error, "JMdict validation failed: column {} in table {} is empty",
                               rule.columnName, rule.tableName);
                return false;
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }

    return true;
}

void JmdictCompilerV2::logProgress(uint32_t entriesProcessed, uint32_t totalEstimate) const
{
    if (entriesProcessed == 0)
    {
        return;
    }

    if (totalEstimate == 0)
    {
        if (entriesProcessed % 1000 == 0)
        {
            LOG_DEBUG("Processed {} JMdict entries\n", entriesProcessed);
        }
        return;
    }

    const auto progress = static_cast<uint32_t>((entriesProcessed * 100ULL) / totalEstimate);
    static uint32_t lastLogged = 0;
    if (progress != lastLogged)
    {
        lastLogged = progress;
        LOG_DEBUG("Progress: {}%\n", progress);
    }
}

namespace
{
uint32_t countEntries(const std::string &unpackedFilename)
{
    xmlTextReaderPtr reader = xmlReaderForFile(unpackedFilename.c_str(), "UTF-8", XML_READER_FLAGS);
    if (!reader)
    {
        return 0;
    }

    uint32_t total = 0;
    int32_t ret = xmlTextReaderRead(reader);
    while (ret == 1)
    {
        if (Jmdict::isStart(reader, "entry"))
        {
            ++total;
        }
        ret = xmlTextReaderRead(reader);
    }
    xmlFreeTextReader(reader);
    return total;
}
} // namespace

bool JmdictCompilerV2::parseDictionary(const std::string &filename)
{
    RECORD_CALL();
    LOG_DEBUG("Opening {} for parsing\n", filename.c_str());
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

    std::string unpackedFilename = filename + ".unpacked";

    try
    {
        LOG_DEBUG("Loading the archive\n");
        if (auto extractor =
                std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::GZ, filename);
            !extractor->extract(unpackedFilename))
        {
            LOG_DEBUG("Could not extract file {}\n", filename);
            return false;
        }

        const uint32_t totalEstimate = countEntries(unpackedFilename);

        xmlTextReaderPtr reader = xmlReaderForFile(unpackedFilename.c_str(), "UTF-8", XML_READER_FLAGS);
        if (!reader)
        {
            (void)std::remove(unpackedFilename.c_str());
            throw XMLerror("Failed to create XML reader");
        }

        ParserState state;
        state.elementStack.reserve(16);

        InsertStatements stmts{*insertKanjiStmt_, *insertReadStmt_, *insertSenseStmt_,
                               *insertGlossStmt_, *insertPosStmt_,  *insertMiscStmt_};

        int32_t ret = xmlTextReaderRead(reader);
        while (ret == 1)
        {
            const int32_t nodeType = xmlTextReaderNodeType(reader);
            bool needsFlush = false;

            if (nodeType == XML_READER_TYPE_ELEMENT)
            {
                needsFlush = processStartElement(state, reader);
            }
            else if (nodeType == XML_READER_TYPE_END_ELEMENT)
            {
                std::string name(Jmdict::getLocalName(reader));
                needsFlush = processEndElement(state, name);
            }
            else if (isTextNodeType(nodeType))
            {
                processTextNode(state, reader);
            }

            if (needsFlush)
            {
                flushEntryData(state.entry, stmts);
                ++state.processedEntries;
                logProgress(state.processedEntries, totalEstimate);
                state.inEntry = false;
                state.entry.reset();

                // Entry boundary: the only point where the parser holds no
                // half-built row, so it is the honest place to stop.
                if (DictManagement::cancelledDuringImport(state.processedEntries))
                {
                    xmlFreeTextReader(reader);
                    (void)std::remove(unpackedFilename.c_str());
                    return false;
                }
            }

            ret = xmlTextReaderRead(reader);
        }

        if (ret < 0)
        {
            xmlFreeTextReader(reader);
            (void)std::remove(unpackedFilename.c_str());
            throw XMLerror("Failed to parse XML stream");
        }

        xmlFreeTextReader(reader);
        (void)std::remove(unpackedFilename.c_str());

        std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        LOG_DEBUG("Operation took {}s\n",
                  std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    catch (const std::runtime_error &e) // NOSONAR — most specific type for this context
    {
        LOG_DEBUG("Decompression failed: {}\n", e.what());
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    catch (std::bad_alloc &exception)
    {
        (void)std::remove(unpackedFilename.c_str());
        LOG_DEBUG("Memory exception: {}\n", exception.what());
        return false;
    }
    catch (const XMLerror &e)
    {
        LOG_DEBUG("XML error: {}\n", e.what());
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }

    return true;
}

UpdateResult JmdictCompilerV2::compile(bool force)
{
    RECORD_CALL();
    LOG_DEBUG("Starting {}update of {}\n", force ? "forced " : "", DICT_NAME);

    auto dict = Settings::SettingsManager::get().getDictionarySettings(DICT_NAME);
    if (!force && !dict.enabled)
    {
        LOG_DEBUG("Dictionary {} is disabled\n", DICT_NAME);
        return UpdateResult::Disabled;
    }

    auto url = dict.urls[0];
    const auto dictTime = dict.last_update;
    LOG_DEBUG("Current dictionary's date: {}", dateText(dictTime));
    if (dictTime)
    {
        const time_t serverTime = urlGetDatetime(url);
        LOG_DEBUG("Server dictionary's date: {}", dateText(serverTime));
        // Up to date when our copy is at least as new as the server's. This
        // read "<=" — up to date when the SERVER is newer — which inverted
        // every decision: JMdict skipped a genuinely newer file while UniDic
        // re-downloaded half a gigabyte it already had, on every run.
        // serverTime == 0 means the HEAD request failed; treat an unknown
        // server date as "cannot tell" and update, rather than as epoch,
        // which would make everything look current for ever.
        if (!force && serverTime > 0 && dictTime >= serverTime)
        {
            LOG_DEBUG("Up to date\n");
            return UpdateResult::NoUpdateRequired;
        }
    }

    LOG_DEBUG("Opening the dictionary {} as {}\n", DICT_NAME, getSelfFileNameRef());
    base_ = Nihongo::CorpusBaseFactory::create(getSelfFileNameRef());
    if (!createTables())
    {
        return UpdateResult::SQLerror;
    }

    if (!prepareStatements())
    {
        return UpdateResult::SQLerror;
    }

    SqlitePragmaTuner pragmaTuner(*base_->getDatabase());

    auto dictFile = downloadURL(url, getTempFileName(), true);
    if (dictFile.empty())
    {
        (void)std::remove(dictFile.c_str());
        clearStatements();
        return UpdateResult::NetworkError;
    }

    UpdateResult result = UpdateResult::Success;
    try
    {
        SQLite::Transaction transaction(*base_->getDatabase());
        if (!parseDictionary(dictFile) || !validatePopulatedTables())
        {
            transaction.rollback();
            result = UpdateResult::ParseError;
        }
        else
        {
            transaction.commit();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        result = UpdateResult::SQLerror;
    }

    clearStatements();
    (void)std::remove(dictFile.c_str());
    return result;
}