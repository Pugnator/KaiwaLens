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
  public:
    explicit KanjiVgDictCompilerDom(const std::string &filename = std::string());

    ~KanjiVgDictCompilerDom();
    static std::unique_ptr<KanjiVgDictCompilerDom> KanjiVgDictCompilerPtr(const std::string &filename = std::string());

    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    std::string getSelfName() const override;

  private:
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string &filename) final;
    [[nodiscard]] bool parseDictionary_v2(const std::string &filename);
    void iterateDoc(const xmlDoc *doc, const std::string &namespaceURI);
    void handleKanjiEntry(xmlNode *entry, const std::string &namespaceURI);
    void handleKanjiGroup(xmlNode *entry, const std::string &namespaceURI);
    void handleStrokeGroup(xmlNode *entry) const;
    void updateGraphics(std::string_view kanjiId);
    std::string file2base64(std::string &filename) const;
    std::shared_ptr<Nihongo::CorpusBase> base_;
    std::string currentID{};
    uint32_t totalNodes = 0;
    std::string filenameVG_;
};
