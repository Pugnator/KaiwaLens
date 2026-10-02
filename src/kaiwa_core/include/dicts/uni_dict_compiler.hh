/*! \file A WordNet Examples parser class */

#pragma once

#include <string>
#include "corpus_base.hh"
#include "base_dict_compiler.hh"

class UniDictCompiler : public BaseDictCompiler
{
  public:
    explicit UniDictCompiler(const std::string &filename = std::string());

    ~UniDictCompiler();
    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    static std::unique_ptr<UniDictCompiler> UniDictCompilerPtr(const std::string &filename = std::string());

    std::string getSelfName() const override;

    /**
     * @brief Fetch the UniDic archive for its MeCab files alone (#335).
     *
     * The MeCab dictionary is only retained as a side effect of compile(),
     * so an install that imported UniDic before #317 has the lexicon in the
     * corpus and no dicdir on disk — and stays on max-match forever, because
     * compile() correctly reports NoUpdateRequired.
     *
     * Re-running a full update to recover five files from an archive we
     * already know how to fetch is the wrong shape: it re-parses 800k lexicon
     * rows and rewrites the UniDic table for no gain. This downloads the same
     * archive and extracts only the MeCab files. This call never opens the
     * corpus database, so it cannot be harmed here, and last_update is left
     * alone — the lexicon really is still current.
     *
     * Ignores dictionaries.UNIDIC.keep_mecab_dic: reaching this is already an
     * explicit request for the files, and refusing it because a setting that
     * governs *automatic* retention is off would be obtuse.
     *
     * @return Success once the dicdir is complete (including when it already
     *         was), NetworkError if the download failed, Error if the archive
     *         did not yield a complete dicdir.
     */
    [[nodiscard]] UpdateResult retainMeCabDictionaryOnly();

    /**
     * @brief Write the joining tables into the corpus that already holds
     * UniDic (spec 033, contracts/corpus-joins.md), without re-importing it:
     * from the retained MeCab dictionary's matrix.bin when there is one, else
     * from the UniDic archive, downloaded for that file alone.
     * @return Success once the tables are written; Error when UniDic is not
     *         in the corpus or no matrix could be read; NetworkError when the
     *         download failed.
     */
    [[nodiscard]] UpdateResult deriveWordJoinsOnly();

    /// Derive the joining tables into the corpus UniDic was just merged into,
    /// from the matrix.bin compile() set aside (spec 033), and the unknown
    /// words' rows from its unk.def (spec 034).
    void afterMerge(Nihongo::CorpusBase &corpus) override;

  private:
    /// Derive the joining tables from the matrix.bin at @p matrixPath and
    /// write them into @p corpus (spec 033): contexts grouped by UniDic's
    /// fields, the most used counted over the corpus's Japanese example
    /// sentences.
    [[nodiscard]] static bool deriveWordJoins(const std::string &matrixPath, Nihongo::CorpusBase &corpus);
    /// The archive's matrix.bin, set aside by compile() for afterMerge(), in
    /// the update's scratch folder.
    std::string pendingMatrix_;
    /// Copy UniDic's unk.def at @p unkDefPath into @p corpus's UniDicUnknown
    /// (spec 034): what a word the dictionary lacks costs, by its class.
    [[nodiscard]] static bool deriveUnknownWords(const std::string &unkDefPath, Nihongo::CorpusBase &corpus);
    /// The archive's unk.def, set aside by compile() as the matrix is.
    std::string pendingUnknown_;
    /// The archive's top folder, from its URL ("unidic-cwj-3.1.0").
    static std::string archiveStem(const std::string &url);
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string &filename) final;
    /// Keep the MeCab-format dictionary files from the downloaded zip when
    /// dictionaries.UNIDIC.keep_mecab_dic is enabled (#317). Best-effort and
    /// all-or-nothing; never fails the build.
    /// @param force Bypass the keep_mecab_dic setting (see
    ///        retainMeCabDictionaryOnly, where the request is explicit).
    void retainMeCabDictionary(const std::string &zipPath, const std::string &url, bool force = false) const;

    /// True when <dict_dir>/unidic-mecab holds a dicdir MeCab can open.
    static bool meCabDictionaryPresent();
    std::shared_ptr<Nihongo::CorpusBase> base_;
};
