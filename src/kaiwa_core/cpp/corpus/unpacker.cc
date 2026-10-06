#include "dicts/unpacker.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>
#include <fstream>
#include <iostream>
#include <bzlib.h>
namespace DictManagement
{

bool ArchiveExtractor::extract(const std::string &fileToExtract, const std::string &outFilename)
{
    RECORD_CALL();
    switch (format_)
    {
    case ArchiveFormat::ZIP:
        return extractZip(fileToExtract, outFilename);
    case ArchiveFormat::TarBz2:
        return extractTarBz2(fileToExtract, outFilename);
    default:
        LOG_DEBUG("Unknown archive format\n");
        return false;
    }
}

bool ArchiveExtractor::extract(const std::string &outFilename)
{
    RECORD_CALL();
    switch (format_)
    {
    case ArchiveFormat::GZ:
        return extractGz(outFilename);
    case ArchiveFormat::Bz2:
        return extractBz2(outFilename);
    default:
        LOG_DEBUG("Unknown archive format\n");
        return false;
    }
}

std::vector<std::string> ArchiveExtractor::listFiles()
{
    RECORD_CALL();
    std::vector<std::string> result;
    switch (format_)
    {
    case ArchiveFormat::ZIP:
        return listFilesZip();
    case ArchiveFormat::TarBz2:
        return listFilesTarBz2();
    default:
        LOG_DEBUG("Unknown archive format\n");
        return result;
    }
}

std::vector<std::string> ArchiveExtractor::listFilesZip()
{
    struct archive *a;
    struct archive_entry *entry;

    a = archive_read_new();
    archive_read_support_format_zip(a);

    if (archive_read_open_filename(a, archiveFilename_.c_str(), 10240) != ARCHIVE_OK)
    {
        LOG_DEBUG("Could not open file: {}\n", archiveFilename_);
        archive_read_free(a);
        return {}; // Return an empty vector in case of failure
    }

    std::vector<std::string> fileNames;
    while (archive_read_next_header(a, &entry) == ARCHIVE_OK)
    {
        std::string currentFile = archive_entry_pathname(entry);
        fileNames.push_back(currentFile);
        archive_read_data_skip(a); // Skip the data of the current entry
    }

    archive_read_close(a);
    archive_read_free(a);
    return fileNames;
}
std::vector<std::string> ArchiveExtractor::listFilesTarBz2()
{
    return std::vector<std::string>();
}

bool ArchiveExtractor::extractBz2(const std::string &outFilename)
{
    RECORD_CALL();
    LOG_DEBUG("Extracting BZ2 file: {}\n", archiveFilename_);
    FILE *inputFile = fopen(archiveFilename_.c_str(), "rb"); // NOSONAR — bzlib C API requires FILE*
    if (!inputFile)
    {
        LOG_DEBUG("Cannot open input file: {}\n", archiveFilename_);
        return false;
    }

    FILE *outputFile = fopen(outFilename.c_str(), "wb"); // NOSONAR — bzlib C API requires FILE*
    if (!outputFile)
    {
        (void)fclose(inputFile);
        LOG_DEBUG("Cannot open output file: {}\n", outFilename);
        return false;
    }

    int32_t bzError;
    BZFILE *bzipInput = BZ2_bzReadOpen(&bzError, inputFile, 0, 0, nullptr, 0);
    if (bzError != BZ_OK)
    {
        (void)fclose(inputFile);
        (void)fclose(outputFile);
        LOG_DEBUG("Error opening bz2 file: {}\n", bzError);
        return false;
    }

    const int32_t BufferSize = 8192;
    std::vector<char> buffer(BufferSize);
    while (bzError == BZ_OK)
    {
        int32_t bytesRead = BZ2_bzRead(&bzError, bzipInput, buffer.data(), BufferSize);
        if (bzError == BZ_OK || bzError == BZ_STREAM_END)
        {
            const auto bytesToWrite = static_cast<size_t>(bytesRead);
            size_t bytesWritten = fwrite(buffer.data(), 1, bytesToWrite, outputFile);
            if (bytesWritten < bytesToWrite)
            {
                (void)fclose(inputFile);
                (void)fclose(outputFile);
                BZ2_bzReadClose(&bzError, bzipInput);
                LOG_DEBUG("Error writing to file\n");
                return false;
            }
        }
    }

    if (bzError != BZ_STREAM_END)
    {
        (void)fclose(inputFile);
        (void)fclose(outputFile);
        BZ2_bzReadClose(&bzError, bzipInput);
        LOG_DEBUG("Error reading bz2 file: {}\n", bzError);
        return false;
    }

    BZ2_bzReadClose(&bzError, bzipInput);
    (void)fclose(inputFile);
    // The last buffered bytes reach the disk only here.
    if (fclose(outputFile) != 0)
    {
        LOG_DEBUG("Error writing to file {}\n", outFilename);
        return false;
    }
    return true;
}

/** Write the current archive entry to a file.
 *  Returns true on success. */
static bool writeArchiveEntry(struct archive *a, const std::string &outFilename)
{
    std::ofstream outputFile(outFilename, std::ios_base::binary);
    if (!outputFile)
    {
        LOG_DEBUG("Could not open the destination file: {}\n", outFilename);
        return false;
    }

    const void *buff;
    size_t size;
    la_int64_t offset;

    while (archive_read_data_block(a, &buff, &size, &offset) == ARCHIVE_OK)
    {
        outputFile.write(static_cast<const char *>(buff), static_cast<std::streamsize>(size));
    }

    outputFile.close();
    return true;
}

bool ArchiveExtractor::extractTarBz2(const std::string &fileToExtract, const std::string &outFilename)
{
    RECORD_CALL();
    struct archive *a;
    struct archive_entry *entry;

    a = archive_read_new();
    archive_read_support_format_tar(a);
    archive_read_support_filter_bzip2(a);

    if (archive_read_open_filename(a, archiveFilename_.c_str(), 10240) != ARCHIVE_OK)
    {
        LOG_DEBUG("Error opening the archive: {} [{}:{}]\n", archiveFilename_, archive_errno(a),
                  archive_error_string(a));
        archive_read_free(a);
        return false;
    }

    bool extracted = false;
    bool found = false;
    while (!found && archive_read_next_header(a, &entry) == ARCHIVE_OK)
    {
        std::string currentFile = archive_entry_pathname(entry);
        if (currentFile != fileToExtract)
        {
            archive_read_data_skip(a);
            continue;
        }
        found = true;
        extracted = writeArchiveEntry(a, outFilename);
    }
    archive_read_close(a);
    archive_read_free(a);
    return extracted;
}

bool ArchiveExtractor::extractZip(const std::string &fileToExtract, const std::string &outFilename)
{
    RECORD_CALL();
    struct archive *a;
    struct archive_entry *entry;

    a = archive_read_new();
    archive_read_support_format_zip(a);

    if (archive_read_open_filename(a, archiveFilename_.c_str(), 10240) != ARCHIVE_OK)
    {
        LOG_DEBUG("Error opening the archive: {} [{}:{}]\n", archiveFilename_, archive_errno(a),
                  archive_error_string(a));
        archive_read_free(a);
        return false;
    }

    bool extracted = false;
    while (archive_read_next_header(a, &entry) == ARCHIVE_OK)
    {
        std::string currentFile = archive_entry_pathname(entry);
        if (currentFile != fileToExtract)
        {
            archive_read_data_skip(a); // Skip files not matching
            continue;
        }

        std::ofstream outputFile(outFilename, std::ios_base::binary);
        if (!outputFile)
        {
            LOG_DEBUG("Could not open the destination file: {}\n", outFilename);
            break;
        }

        const void *buff;
        size_t size;
        la_int64_t offset;
        while (archive_read_data_block(a, &buff, &size, &offset) == ARCHIVE_OK)
        {
            outputFile.write(static_cast<const char *>(buff), static_cast<std::streamsize>(size));
        }

        outputFile.close();
        extracted = true;
        break;
    }

    archive_read_close(a);
    archive_read_free(a);
    return extracted;
}

bool ArchiveExtractor::extractGz(const std::string &outFilename)
{
    RECORD_CALL();
    LOG_DEBUG("Extracting GZ file: {}\n", archiveFilename_);
    struct archive *a;
    struct archive_entry *entry;

    a = archive_read_new();
    archive_read_support_filter_gzip(a);
    archive_read_support_format_raw(a); // Needed for single-file formats like gzip

    if (archive_read_open_filename(a, archiveFilename_.c_str(), 10240) != ARCHIVE_OK)
    {
        LOG_DEBUG("Error opening the archive: {} [{}:{}]\n", archiveFilename_, archive_errno(a),
                  archive_error_string(a));
        archive_read_free(a);
        return false;
    }

    if (archive_read_next_header(a, &entry) == ARCHIVE_OK)
    {
        std::ofstream outputFile(outFilename, std::ios_base::binary);
        if (!outputFile)
        {
            LOG_DEBUG("Could not open the destination file: {}\n", outFilename);
            archive_read_close(a);
            archive_read_free(a);
            return false;
        }

        const void *buff;
        size_t size;
        la_int64_t offset;

        while (archive_read_data_block(a, &buff, &size, &offset) == ARCHIVE_OK)
        {
            outputFile.write(static_cast<const char *>(buff), static_cast<std::streamsize>(size));
        }

        outputFile.close();
    }

    archive_read_close(a);
    archive_read_free(a);
    return true;
}
} // namespace DictManagement