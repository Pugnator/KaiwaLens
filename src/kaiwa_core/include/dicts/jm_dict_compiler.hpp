/*! \file A JMDICT parser class */
#pragma once

#include <string>
#include "base_dict_compiler.hpp"
#include "corpus_base.hpp"

typedef struct _xmlNode xmlNode;
typedef xmlNode *xmlNodePtr;

typedef struct _xmlDoc xmlDoc;
typedef xmlDoc *xmlDocPtr;

namespace SQLite
{
  class Database;
}

class JmdictCompiler : public BaseDictCompiler
{
private:
  explicit JmdictCompiler(const std::string &filename = std::string());

public:
  ~JmdictCompiler();
  [[nodiscard]] UpdateResult compile(bool force) final;
  [[nodiscard]] bool drop() final;

  static std::unique_ptr<JmdictCompiler> JmdictCompilerPtr(const std::string &filename = std::string());

  std::string getSelfName() const override;

private:
  [[nodiscard]] bool createTables() final;
  [[nodiscard]] bool parseDictionary(const std::string &filename) final;
  void iterate_elements(xmlNode *element) const {};
  void entryNode(xmlNode *entry);
  void senseNode(xmlNode *sense) const;
  void readNode(xmlNode *read) const;
  void kanjiNode(xmlNode *kanji) const;
  void iterateXmlDoc(xmlDocPtr doc);

  uint32_t entryID = 0;
  std::shared_ptr<Nihongo::CorpusBase> base_;
};
