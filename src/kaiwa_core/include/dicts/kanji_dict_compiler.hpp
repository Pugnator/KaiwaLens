/*! \file A Kanji Dictionary parser class */

#pragma once

#include <string>

#include "base_dict_compiler.hpp"
#include "corpus_base.hpp"
#include <vector>
#include <map>

struct xmlContent;
using KanjiMap = std::map<std::string, xmlContent, std::less<>>;

using xmlNode = struct _xmlNode;
using xmlNodePtr = xmlNode *;

using xmlDoc = struct _xmlDoc;
using xmlDocPtr = xmlDoc *;

class KanjiDictCompiler : public BaseDictCompiler
{
private:
  explicit KanjiDictCompiler(const std::string &filename = std::string());

public:
  ~KanjiDictCompiler();

  [[nodiscard]] UpdateResult compile(bool force) final;
  [[nodiscard]] bool drop() final;

  static std::unique_ptr<KanjiDictCompiler> KanjiDictCompilerPtr(const std::string &filename = std::string())
  {
    return std::unique_ptr<KanjiDictCompiler>(new KanjiDictCompiler(filename));
  }

  const std::string getSelfName() const;

private:
  [[nodiscard]] bool createTables() final;
  [[nodiscard]] bool parseDictionary(const std::string &filename) final;

  //! Element iterator.
  /*!
    \param element XML node element.
  */
  //! Handle a single character element.
  void character(xmlNode *character, KanjiMap &kmap) const;
  void radical(xmlNode *character, KanjiMap &kmap) const;
  void codepoint(xmlNode *character, KanjiMap &kmap) const;
  void misc_group(xmlNode *misc, KanjiMap &kmap) const;
  void reading_meaning(xmlNode *reading) const;
  void iterateXmlDoc(xmlDocPtr doc);

  uint32_t kanjiID;
  std::shared_ptr<Nihongo::CorpusBase> base_;
};
