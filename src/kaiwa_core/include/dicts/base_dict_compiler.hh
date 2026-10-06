#pragma once
#include <cstdint>
#include <fstream>
#include <vector>
#include <sstream>
#include <string>
#include <string_view>
#include <map>
#include <variant>
#include <type_traits>

enum class UpdateResult
{
    Success,
    NoUpdateRequired,
    Disabled,
    SQLerror,
    NetworkError,
    ParseError,
    Error
};

enum class TableName
{
    NotFound,
    KanjiElement,
    ReadElement,
    SenseElement,
    POS,
    GLOSS,
    MISC,
    KanjiDict,
    KanjiDictMeaning,
    KanjiDictNanori,
    KanjiDictOn,
    KanjiDictKun,
    GlobalEvents,
    KanjiVG,
    KanjiVG_group,
    KanjiVG_stroke,
    TatoebaJPNExamples,
    TatoebaRUSExamples,
    TatoebaENGExamples,
    TatoebaTranscriptions,
    TatoebaJPNRUSLinks,
    TatoebaJPNENGLinks,
    TatoebaIndices,
    TatoebaAudio,
    WordNetSynonyms,
    UniDic,
    JLPT,
    /// Every JMdict verb's and adjective's forms (spec 032 T052).
    ConjugatedForms,
};

enum class KanjiElementColumn
{
    ID,
    entry_id,
    keb,
    ke_inf,
    ke_pri
};

enum class ReadElementColumn
{
    ID,
    entry_id,
    reb,
    re_nokanji,
    re_restr,
    re_inf,
    re_pri
};

enum class SenseElementColumn
{
    ID,
    entry_id,
    stagk,
    stagr,
    xref,
    ant,
    field,
    s_inf,
    lsource,
    ls_lang,
    ls_wasei,
    ls_type,
    dial,
    /// 1-based index of the <sense> this row came from. 0 when the
    /// corpus predates the column.
    sense_no
};

enum class POSColumn
{
    ID,
    entry_id,
    pos
};

enum class GLOSSColumn
{
    ID,
    entry_id,
    gloss,
    g_lang,
    g_gend,
    g_type,
    sense_no
};

enum class MISCColumn
{
    ID,
    entry_id,
    misc,
    sense_no
};

enum class KanjiDictColumn
{
    ID,
    literal,
    rad_value,
    cp_value,
    jlpt,
    freq,
    stroke_count,
    grade
};

enum class KanjiDictMeaningColumn
{
    ID,
    translation,
    m_lang,
    kanjiID
};

enum class KanjiDictNanoriColumn
{
    ID,
    read,
    kanjiID
};

enum class KanjiDictOnColumn
{
    ID,
    read,
    kanjiID
};

enum class KanjiDictKunColumn
{
    ID,
    read,
    kanjiID
};

enum class GlobalEventsColumn
{
    ID,
    eventType,
    eventSource,
    eventStartTime,
    eventDesc,
    eventResult,
    eventProgress
};

enum class KanjiVGColumn
{
    ID,
    KVG,
    SVG
};

enum class KanjiVGGroupColumn
{
    ID,
    groupID,
    groupNUM,
    bottom,
    element,
    jis,
    kamae,
    left,
    nelson,
    number,
    nyo,
    nyoc,
    original,
    part,
    partial,
    phon,
    position,
    radical,
    radicalForm,
    right,
    tare,
    tarec,
    top,
    tradForm,
    tradit,
    variant
};

enum class KanjiVGStrokeColumn
{
    ID,
    strokeID,
    type,
    d
};

enum class TatoebaJPNExamplesColumn
{
    ID,
    example
};

enum class TatoebaRUSExamplesColumn
{
    ID,
    example
};

enum class TatoebaENGExamplesColumn
{
    ID,
    example
};

enum class TatoebaJPNRUSLinksColumn
{
    ID,
    JPNID,
    RUSID
};

enum class TatoebaJPNENGLinksColumn
{
    ID,
    JPNID,
    ENGID
};

enum class TatoebaTranscriptionsColumn
{
    ID,
    TatoebaID,
    transcription
};

enum class TatoebaAudioColumn
{
    ID,
    AudioID,
    Author,
    License,
    AuthorLink
};

enum class TatoebaIndicesColumn
{
    ID,
    plain_form,
    reading,
    sense,
    as_written,
    good_example,
    TatoebaID
};

enum class JLPTColumn
{
    ID,
    level,
    word
};

enum class ConjugatedFormsColumn
{
    ID,
    entry_id, ///< the JMdict entry
    method,   ///< the generator's method: "pastSimpleForm"
    form      ///< the form it made: 食べた
};

enum class WordNetSynonymsColumn
{
    ID,
    wordID,
    wordLemma,
    synonymID,
    synonymLemma
};

enum class UniDicColumn
{
    ID,
    surface,            // 表層形 (Surface form)
    left_id,            // 左文脈ID (Left context ID)
    right_id,           // 右文脈ID (Right context ID)
    cost,               // コスト (Cost)
    POS1,               // 品詞大分類 (Major POS classification)
    POS2,               // 品詞中分類 (Middle POS classification)
    POS3,               // 品詞小分類 (Small POS classification)
    POS4,               // 品詞細分類 (Fine POS classification)
    conjugation_type,   // 活用型 (Conjugation type)
    conjugation_form,   // 活用形 (Conjugation form)
    lemma_reading,      // 語彙素読み (Lexeme reading)
    lemma,              // 語彙素 (Lexeme)
    surface_form,       // 書字形出現形 (Orthography appearance type)
    pronunciation_form, // 発音形出現形 (Pronunciation appearance type)
    surface_base,       // 書字形基本形 (Orthography basic type)
    pronunciation_base, // 発音形基本形 (Pronunciation basic type)
    language_type,      // 語種 (Word type)
    // Accent, for the pitch notation in #289 §4. UniDic carries this and we
    // discarded it: the importer stopped at column 17 of 29.
    accent_type,     // アクセント型 aType — mora of the downstep, 0 = 平板.
                     // May hold several ("2,3") where both are accepted,
                     // which is why it is TEXT and not an integer.
    accent_con_type, // アクセント結合型 aConType — compound accent rule.
    accent_mod_type, // アクセント修飾型 aModType.
};

#define _s(X) reinterpret_cast<const char *>(X)
#define _q(X) quoteEscape(X)

using ColumnKey =
    std::variant<UniDicColumn, KanjiElementColumn, KanjiDictColumn, KanjiDictMeaningColumn, KanjiDictNanoriColumn,
                 KanjiDictOnColumn, SenseElementColumn, KanjiDictKunColumn, GlobalEventsColumn, KanjiVGColumn,
                 KanjiVGGroupColumn, KanjiVGStrokeColumn, TatoebaJPNExamplesColumn, TatoebaRUSExamplesColumn,
                 TatoebaENGExamplesColumn, TatoebaTranscriptionsColumn, TatoebaJPNRUSLinksColumn,
                 TatoebaJPNENGLinksColumn, TatoebaIndicesColumn, JLPTColumn, WordNetSynonymsColumn, ReadElementColumn,
                 POSColumn, GLOSSColumn, MISCColumn, TatoebaAudioColumn, ConjugatedFormsColumn>;

class corpus_file_open_error : public std::exception
{
  public:
    explicit corpus_file_open_error(std::string_view what_arg);
    explicit corpus_file_open_error(const char *what_arg);
    const char *what() const noexcept override
    {
        return what_.c_str();
    }

  private:
    std::string what_;
};

namespace Nihongo
{
class CorpusBase;
}

class BaseDictCompiler
{
  public:
    /// Called once this dictionary's data has been merged into @p corpus,
    /// for work that needs the whole corpus (UniDic's joining tables count
    /// context use over the Tatoeba sentences, spec 033). Does nothing by
    /// default; a failure is the dictionary's to log, not the update's.
    virtual void afterMerge(Nihongo::CorpusBase &corpus)
    {
        (void)corpus;
    }

    explicit BaseDictCompiler(const std::string &filename = std::string()) : selfFileName_(filename)
    {
    }

    // Compilers are created by factories as unique_ptr<BaseDictCompiler> and
    // destroyed through that base pointer (dict_mgmt.cc); without a virtual
    // destructor that delete is undefined behaviour (#301).
    virtual ~BaseDictCompiler() = default;

    virtual UpdateResult compile(bool force = false) = 0;
    virtual bool drop() = 0;
    const std::string &getSelfFileNameRef() const
    {
        return selfFileName_;
    }
    virtual std::string getSelfName() const = 0;

  protected:
    virtual bool createTables() = 0;
    std::vector<std::string> splitString(const std::string &s, char delim) const;
    std::string downloadURL(const std::string &url, const std::string &target = std::string(),
                            bool force = false) const;
    time_t urlGetDatetime(const std::string &url) const;
    /// What ctime() would print for @p t, newline included, without its
    /// shared buffer: dictionaries are compiled on worker threads.
    static std::string dateText(time_t t);
    std::string quoteEscape(std::string const &line) const;
    std::string readFile(std::string const &filename) const;
    virtual bool parseDictionary(const std::string &filename) = 0;
    static size_t downloadCallback(void const *ptr, size_t size, size_t nmemb, void *stream);
    void setSelfFileName(std::string_view filename)
    {
        selfFileName_ = filename;
    }

  private:
    BaseDictCompiler(const BaseDictCompiler &) = delete;
    BaseDictCompiler &operator=(const BaseDictCompiler &) = delete;
    BaseDictCompiler(BaseDictCompiler &&) = delete;
    BaseDictCompiler &operator=(BaseDictCompiler &&) = delete;

    std::string selfFileName_;
};

extern const std::map<TableName, std::string> tableNames;
class SQLBuilder
{
  private:
    static const std::map<TableName, std::map<ColumnKey, std::string>> tableColumnNames;

  public:
    /// @param ifNotExists  emit CREATE TABLE IF NOT EXISTS.
    ///
    /// Off by default, because the compilers build a corpus from nothing and
    /// a table that already exists there means the previous build left
    /// something behind — worth failing on. On for the one caller that runs
    /// against an EXISTING corpus on every connection, which was throwing
    /// and catching an exception per connection for a table that is
    /// obviously already there.
    static std::string CreateTableQuery(TableName table, bool ifNotExists = false)
    {
        std::string query =
            std::string("CREATE TABLE ") + (ifNotExists ? "IF NOT EXISTS " : "") + TableNameToString(table) + " (";

        bool isFirstColumn = true;
        for (const auto &[columnID, columnNameStr] : tableColumnNames.at(table))
        {
            if (!isFirstColumn)
            {
                query += ", ";
            }
            isFirstColumn = false;
            if (bool isPrimaryKey = std::visit(
                    []<typename T>(const T &id)
                    {
                        if constexpr (std::is_enum_v<T>)
                        {
                            return static_cast<int32_t>(id) == 0;
                        }
                        return false;
                    },
                    columnID);
                isPrimaryKey)
            {
                query += columnNameStr + " INTEGER PRIMARY KEY AUTOINCREMENT";
                continue;
            }
            query += columnNameStr + " " + ColumnAffinity(table, columnID);
        }

        query += ");";
        return query;
    }

    static std::string TableNameToString(TableName table)
    {
        return tableNames.at(table);
    }

    static TableName StringToTableName(const std::string_view &tableName)
    {
        for (const auto &[table, name] : tableNames)
        {
            if (name == tableName)
            {
                return table;
            }
        }
        return TableName::NotFound;
    }

    static std::string TableColumnName(TableName table, ColumnKey column)
    {
        return tableColumnNames.at(table).at(column);
    }

    /** Determine the SQL affinity for a single column variant. */
    template <typename ColT> static std::string columnAffinityFor(const ColT &col)
    {
        // The sense ordinal is a number in every table that carries it.
        if constexpr (std::is_same_v<ColT, SenseElementColumn>)
        {
            if (col == SenseElementColumn::sense_no)
            {
                return "INTEGER";
            }
        }
        else if constexpr (std::is_same_v<ColT, GLOSSColumn>)
        {
            if (col == GLOSSColumn::sense_no)
            {
                return "INTEGER";
            }
        }
        else if constexpr (std::is_same_v<ColT, MISCColumn>)
        {
            if (col == MISCColumn::sense_no)
            {
                return "INTEGER";
            }
        }

        if constexpr (std::is_same_v<ColT, KanjiDictColumn>)
        {
            switch (col)
            {
                using enum KanjiDictColumn;
            case jlpt:
            case freq:
            case stroke_count:
            case grade:
                return "INTEGER";
            default:
                break;
            }
        }
        else if constexpr (std::is_same_v<ColT, JLPTColumn>)
        {
            if (col == JLPTColumn::level)
            {
                return "INTEGER";
            }
        }
        else if constexpr (std::is_same_v<ColT, ConjugatedFormsColumn>)
        {
            if (col == ConjugatedFormsColumn::entry_id)
            {
                return "INTEGER";
            }
        }
        else if constexpr (std::is_same_v<ColT, TatoebaIndicesColumn>)
        {
            switch (col)
            {
            case TatoebaIndicesColumn::good_example:
            case TatoebaIndicesColumn::TatoebaID:
                return "INTEGER";
            default:
                break;
            }
        }
        return "TEXT";
    }

    static std::string ColumnAffinity([[maybe_unused]] TableName table, const ColumnKey &column)
    {
        return std::visit([](const auto &col) -> std::string { return columnAffinityFor(col); }, column);
    }
};