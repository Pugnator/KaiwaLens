/*! \file A Kanji Vector Graphics parser class */

#pragma once
#include "base_dict_compiler.hpp"
#include "corpus_base.hpp"
#include <libxml/xmlstring.h>

using xmlNode = struct _xmlNode;
using xmlNodePtr = xmlNode *;

using xmlDoc = struct _xmlDoc;
using xmlDocPtr = xmlDoc *;

class KanjiVgDictCompilerDom : public BaseDictCompiler
{
private:
  explicit KanjiVgDictCompilerDom(const std::string &filename = std::string());

public:
  ~KanjiVgDictCompilerDom();

  [[nodiscard]] UpdateResult compile(bool force) final;
  [[nodiscard]] bool drop() final;

  static std::unique_ptr<KanjiVgDictCompilerDom> KanjiVgDictCompilerPtr(const std::string &filename = std::string())
  {
    if (!filename.empty())
      return std::unique_ptr<KanjiVgDictCompilerDom>(new KanjiVgDictCompilerDom(filename));

    throw std::runtime_error("Filename is empty");
  }

  const std::string getSelfName() const;

private:
  [[nodiscard]] bool createTables() final;
  [[nodiscard]] bool parseDictionary(const std::string &filename) final;
  void iterateDoc(xmlDocPtr doc, const std::string &namespaceURI);
  void handleKanjiEntry(xmlNode *entry, const std::string &namespaceURI);
  void handleKanjiGroup(xmlNode *entry, const std::string &namespaceURI);
  void handleStrokeGroup(xmlNode *entry);
  void updateGraphics(std::string &kanjiId);
  std::string file2base64(std::string &filename) const;
  std::shared_ptr<Nihongo::CorpusBase> base_;
  std::string currentID;
  uint32_t totalNodes = 0;
  std::string filenameVG_;
};
