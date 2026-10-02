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
     * @brief Write the joining tables into the corpus that already holds
     * UniDic (spec 033, contracts/corpus-joins.md), and the unknown words'
     * rows (spec 034), without re-importing it.
     * @param unidicDir An unpacked UniDic folder to read matrix.bin and
     *        unk.def from; empty downloads the UniDic archive for them.
     * @return Success once the tables are written; Error when UniDic is not
     *         in the corpus or the files could not be read; NetworkError when
     *         the download failed.
     */
    [[nodiscard]] UpdateResult deriveWordJoinsOnly(const std::string &unidicDir = std::string());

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
    std::shared_ptr<Nihongo::CorpusBase> base_;
};
