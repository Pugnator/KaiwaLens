/*! \file A WordNet Examples parser class */

#pragma once

#include <string>
#include "corpus_base.hpp"
#include "base_dict_compiler.hpp"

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

  private:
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
