#pragma once

#include <archive.h>
#include <archive_entry.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace DictManagement
{
enum class ArchiveFormat
{
    GZ,
    ZIP,
    Bz2,
    TarBz2,
};

class ArchiveExtractor
{
  public:
    using Ptr = std::unique_ptr<ArchiveExtractor>;
    ArchiveExtractor(ArchiveFormat format, const std::string &archiveFilename)
        : archiveFilename_(archiveFilename), format_(format)
    {
    }
    ~ArchiveExtractor() = default;

    bool extract(const std::string &fileToExtract, const std::string &outFilename);
    bool extract(const std::string &outFilename);
    std::vector<std::string> listFiles();

  private:
    bool extractGz(const std::string &outFilename);
    bool extractBz2(const std::string &outFilename);
    bool extractZip(const std::string &fileToExtract, const std::string &outFilename);
    bool extractTarBz2(const std::string &fileToExtract, const std::string &outFilename);

    std::vector<std::string> listFilesZip();
    std::vector<std::string> listFilesTarBz2();
    std::string archiveFilename_;
    ArchiveFormat format_;
};
} // namespace DictManagement
