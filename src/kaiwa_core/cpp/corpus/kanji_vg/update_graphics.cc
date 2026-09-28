
#include "base64.hh"
#include "error.hh"
#include "dict_mgmt.hh"
#include "kanji_vg_dict_compiler.hh"
#include "dict_search.hh"
#include "nihongo/nihongo.hh"
#include "logger/log.hpp"
#include <chrono>
#include <format>
#include "utils.hh"
#include <dicts/unpacker.hh>
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hh"

std::string KanjiVgDictCompilerDom::file2base64(std::string &filename) const
{
    RECORD_CALL();
    std::string unpackedFilename = filenameVG_ + ".unpacked";
    if (auto extractor =
            std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::ZIP, filenameVG_);
        !extractor->extract(filename, unpackedFilename))
    {
        LOG_DEBUG("Could not extract file {}\n", filename);
        (void)std::remove(unpackedFilename.c_str());
        return std::string();
    }
    std::ifstream ifs(unpackedFilename);
    std::string svgData((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
    std::string data64 = base64_encode(svgData.data(), svgData.size());
    (void)std::remove(unpackedFilename.c_str());
    return data64;
}

void KanjiVgDictCompilerDom::updateGraphics(std::string_view kanjiId)
{
    RECORD_CALL();
    std::string vgID(kanjiId.substr(kanjiId.find("_") + 1));
    currentID = vgID;
    std::string svgpath = std::format("kanji/{}.svg", vgID);
    std::string encodedSVG = file2base64(svgpath);
    if (encodedSVG.empty())
    {
        throw SQLerror(std::format("Failed to open the file {}\n", svgpath));
    }

    try
    {
        SQLite::Statement stmt(*base_->getDatabase(), "INSERT INTO KanjiVG(KVG,SVG) VALUES (?,?);");
        stmt.bind(1, vgID);
        stmt.bind(2, encodedSVG);
        stmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return;
    }
}