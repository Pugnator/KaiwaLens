/*! \file A JMDICT parser class */
#pragma once

#include <string>
#include "base_dict_compiler.hpp"
#include "corpus_base.hpp"

using xmlNode = struct _xmlNode;
using xmlNodePtr = xmlNode *;

using xmlDoc = struct _xmlDoc;
using xmlDocPtr = xmlDoc *;

namespace SQLite
{
class Database;
}

class JmdictCompiler : public BaseDictCompiler
{
  public:
    explicit JmdictCompiler(const std::string &filename = std::string());

    ~JmdictCompiler();
    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    static std::unique_ptr<JmdictCompiler> JmdictCompilerPtr(const std::string &filename = std::string());

    std::string getSelfName() const override;

  private:
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string &filename) final;
    void iterate_elements(xmlNode * /*element*/) const
    { /* unused virtual override */
    }
    void entryNode(xmlNode *entry);
    void senseNode(xmlNode *sense) const;
    void readNode(xmlNode *read) const;
    void kanjiNode(xmlNode *kanji) const;
    void iterateXmlDoc(xmlDocPtr doc);

    uint32_t entryID = 0;
    std::shared_ptr<Nihongo::CorpusBase> base_;
};
