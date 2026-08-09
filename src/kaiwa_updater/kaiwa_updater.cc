/**
 * @file kaiwa_updater.cc
 * @brief Standalone update tool for KaiwaLens.
 *
 * Usage:
 *   kaiwa_updater.exe --pid=<PID> --url=<zip_url> --sha256=<hash> --app-dir=<dir>
 *
 * Steps:
 *   1. Wait for the main app (PID) to exit (up to 30 seconds)
 *   2. Download the ZIP from --url to a temp file
 *   3. Compute SHA256 of the downloaded file; compare with --sha256
 *   4. Extract ZIP contents over --app-dir
 *   5. Launch kaiwa_app.exe from --app-dir
 *   6. Exit
 *
 * Libraries: libcurl (download), libarchive (extract), picosha2 (SHA256).
 * All vendored within the KaiwaLens project — no extra dependencies.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#endif

#include <curl/curl.h>
#include <archive.h>
#include <archive_entry.h>
#include <picosha2.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <fstream>
#include <iostream>
#include <sstream>
#include <filesystem>
#include <chrono>
#include <thread>
#include <vector>
#include <algorithm>

namespace fs = std::filesystem;

// ══════════════════════════════════════════════════════════════════════════
// Argument parsing
// ══════════════════════════════════════════════════════════════════════════

struct UpdateArgs
{
    unsigned long pid{0};
    std::string url;
    std::string sha256;
    std::string appDir;
};

static void usage()
{
    std::cerr << "Usage: kaiwa_updater --pid=<PID> --url=<URL> --sha256=<HASH> --app-dir=<DIR>\n";
}

static bool parseArgs(int argc, char *argv[], UpdateArgs &args)
{
    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        auto eqPos = arg.find('=');
        if (eqPos == std::string::npos)
        {
            continue;
        }

        std::string key = arg.substr(0, eqPos);
        std::string val = arg.substr(eqPos + 1);

        if (key == "--pid")
        {
            args.pid = std::strtoul(val.c_str(), nullptr, 10);
        }
        else if (key == "--url")
        {
            args.url = val;
        }
        else if (key == "--sha256")
        {
            args.sha256 = val;
        }
        else if (key == "--app-dir")
        {
            args.appDir = val;
        }
    }

    if (args.url.empty() || args.sha256.empty() || args.appDir.empty())
    {
        usage();
        return false;
    }
    return true;
}

// ══════════════════════════════════════════════════════════════════════════
// Step 1: Wait for main process to exit
// ══════════════════════════════════════════════════════════════════════════

static bool waitForProcessExit(unsigned long pid, int timeoutSeconds)
{
    if (pid == 0)
    {
        return true; // No process to wait for
    }

    std::cout << "[Updater] Waiting for KaiwaLens (PID " << pid << ") to exit...\n";

#ifdef _WIN32
    HANDLE hProc = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!hProc)
    {
        // Process already exited or we can't access it
        std::cout << "[Updater] Process already exited.\n";
        return true;
    }

    DWORD result = WaitForSingleObject(hProc, timeoutSeconds * 1000);
    CloseHandle(hProc);

    if (result == WAIT_OBJECT_0)
    {
        std::cout << "[Updater] Process exited.\n";
        return true;
    }
    else
    {
        std::cerr << "[Updater] Timeout waiting for process to exit.\n";
        return false;
    }
#else
    // On Linux, poll /proc/<pid> existence
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (kill(static_cast<pid_t>(pid), 0) != 0)
        {
            std::cout << "[Updater] Process exited.\n";
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    std::cerr << "[Updater] Timeout waiting for process to exit.\n";
    return false;
#endif
}

// ══════════════════════════════════════════════════════════════════════════
// Step 2: Download ZIP
// ══════════════════════════════════════════════════════════════════════════

struct DownloadProgress
{
    FILE *file{nullptr};
    size_t totalWritten{0};
};

static size_t downloadWriteCb(char *data, size_t size, size_t nmemb, void *userp)
{
    auto *prog = static_cast<DownloadProgress *>(userp);
    size_t total = size * nmemb;
    size_t written = fwrite(data, 1, total, prog->file);
    prog->totalWritten += written;
    return written;
}

static int downloadProgressCb(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t /*ultotal*/,
                              curl_off_t /*ulnow*/)
{
    (void)clientp;
    if (dltotal > 0)
    {
        int pct = static_cast<int>(dlnow * 100 / dltotal);
        std::cout << "\r[Updater] Downloading... " << pct << "% (" << (dlnow / 1024) << " / " << (dltotal / 1024)
                  << " KB)" << std::flush;
    }
    return 0; // 0 = continue
}

static bool downloadFile(const std::string &url, const std::string &outPath)
{
    std::cout << "[Updater] Downloading update from:\n  " << url << "\n";

    CURL *curl = curl_easy_init();
    if (!curl)
    {
        std::cerr << "[Updater] Failed to initialize libcurl.\n";
        return false;
    }

    FILE *fp = fopen(outPath.c_str(), "wb");
    if (!fp)
    {
        std::cerr << "[Updater] Cannot create temp file: " << outPath << "\n";
        curl_easy_cleanup(curl);
        return false;
    }

    DownloadProgress prog;
    prog.file = fp;

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, downloadWriteCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &prog);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, downloadProgressCb);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "KaiwaLens-Updater/1.0");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    // No total timeout — large files may take a while

    CURLcode res = curl_easy_perform(curl);
    fclose(fp);

    if (res != CURLE_OK)
    {
        std::cerr << "\n[Updater] Download failed: " << curl_easy_strerror(res) << "\n";
        curl_easy_cleanup(curl);
        return false;
    }

    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_cleanup(curl);

    std::cout << "\n[Updater] Download complete: " << (prog.totalWritten / 1024) << " KB\n";

    if (httpCode != 200)
    {
        std::cerr << "[Updater] Server returned HTTP " << httpCode << "\n";
        return false;
    }

    return true;
}

// ══════════════════════════════════════════════════════════════════════════
// Step 3: SHA256 verification
// ══════════════════════════════════════════════════════════════════════════

static std::string computeSha256(const std::string &filePath)
{
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs)
    {
        return {};
    }

    std::vector<unsigned char> hash(picosha2::k_digest_size);
    picosha2::hash256(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>(), hash.begin(), hash.end());
    return picosha2::bytes_to_hex_string(hash.begin(), hash.end());
}

static bool verifySha256(const std::string &filePath, const std::string &expectedHash)
{
    std::cout << "[Updater] Verifying SHA256...\n";
    std::string actual = computeSha256(filePath);

    // Case-insensitive compare
    std::string expectedLower = expectedHash;
    std::transform(expectedLower.begin(), expectedLower.end(), expectedLower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string actualLower = actual;
    std::transform(actualLower.begin(), actualLower.end(), actualLower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (actualLower != expectedLower)
    {
        std::cerr << "[Updater] SHA256 MISMATCH!\n"
                  << "  Expected: " << expectedLower << "\n"
                  << "  Got:      " << actualLower << "\n"
                  << "[Updater] Update aborted — downloaded file may be corrupted.\n";
        return false;
    }

    std::cout << "[Updater] SHA256 verified: " << actualLower << "\n";
    return true;
}

// ══════════════════════════════════════════════════════════════════════════
// Step 4: Extract ZIP
// ══════════════════════════════════════════════════════════════════════════

static bool extractZipToDir(const std::string &zipPath, const std::string &destDir)
{
    std::cout << "[Updater] Extracting update to: " << destDir << "\n";

    struct archive *a = archive_read_new();
    archive_read_support_format_zip(a);

    if (archive_read_open_filename(a, zipPath.c_str(), 10240) != ARCHIVE_OK)
    {
        std::cerr << "[Updater] Cannot open archive: " << archive_error_string(a) << "\n";
        archive_read_free(a);
        return false;
    }

    struct archive *ext = archive_write_disk_new();
    archive_write_disk_set_options(ext, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_ACL |
                                            ARCHIVE_EXTRACT_FFLAGS);
    archive_write_disk_set_standard_lookup(ext);

    int fileCount = 0;
    struct archive_entry *entry;

    while (archive_read_next_header(a, &entry) == ARCHIVE_OK)
    {
        // Rewrite the entry pathname to be relative to destDir
        const char *pathname = archive_entry_pathname(entry);
        fs::path outPath = fs::path(destDir) / pathname;
        std::string outStr = outPath.string();
        archive_entry_set_pathname(entry, outStr.c_str());

        int r = archive_write_header(ext, entry);
        if (r != ARCHIVE_OK)
        {
            std::cerr << "[Updater] Write header error: " << archive_error_string(ext) << "\n";
        }
        else if (archive_entry_size(entry) > 0)
        {
            const void *buff;
            size_t size;
            la_int64_t offset;
            while (archive_read_data_block(a, &buff, &size, &offset) == ARCHIVE_OK)
            {
                archive_write_data_block(ext, buff, size, offset);
            }
        }
        archive_write_finish_entry(ext);
        ++fileCount;
    }

    archive_read_close(a);
    archive_read_free(a);
    archive_write_close(ext);
    archive_write_free(ext);

    std::cout << "[Updater] Extracted " << fileCount << " file(s).\n";
    return fileCount > 0;
}

// ══════════════════════════════════════════════════════════════════════════
// Step 5: Relaunch main app
// ══════════════════════════════════════════════════════════════════════════

static bool launchApp(const std::string &appDir)
{
    fs::path appExe = fs::path(appDir) / "kaiwa_app.exe";
    std::string exeStr = appExe.string();

    std::cout << "[Updater] Launching " << exeStr << "\n";

#ifdef _WIN32
    STARTUPINFOA si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};

    // Start from the app directory
    if (!CreateProcessA(exeStr.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, appDir.c_str(), &si, &pi))
    {
        std::cerr << "[Updater] Failed to launch app (error " << GetLastError() << ")\n";
        return false;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
#else
    pid_t child = fork();
    if (child == 0)
    {
        // Child
        std::string exe = (fs::path(appDir) / "kaiwa_app").string();
        execl(exe.c_str(), exe.c_str(), nullptr);
        _exit(1);
    }
    else if (child < 0)
    {
        std::cerr << "[Updater] Failed to fork\n";
        return false;
    }
#endif

    std::cout << "[Updater] Update complete. KaiwaLens is starting.\n";
    return true;
}

// ══════════════════════════════════════════════════════════════════════════
// main
// ══════════════════════════════════════════════════════════════════════════

int main(int argc, char *argv[])
{
    std::cout << "=== KaiwaLens Updater ===\n\n";

    UpdateArgs args;
    if (!parseArgs(argc, argv, args))
    {
        return 1;
    }

    // Step 1: Wait for main app to exit
    if (!waitForProcessExit(args.pid, 30))
    {
        std::cerr << "[Updater] Could not confirm app exit. Aborting.\n";
        return 1;
    }

    // Small grace period to let file handles release
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // Step 2: Download ZIP to temp file
    fs::path tempDir = fs::temp_directory_path();
    fs::path tempZip = tempDir / "kaiwalens_update.zip";
    std::string tempZipStr = tempZip.string();

    if (!downloadFile(args.url, tempZipStr))
    {
        std::cerr << "[Updater] Download failed. No files were modified.\n";
        return 1;
    }

    // Step 3: Verify SHA256
    if (!verifySha256(tempZipStr, args.sha256))
    {
        // Delete the corrupted download
        fs::remove(tempZip);
        std::cerr << "[Updater] Checksum verification failed. No files were modified.\n";
        return 1;
    }

    // Step 4: Extract over app directory
    if (!extractZipToDir(tempZipStr, args.appDir))
    {
        std::cerr << "[Updater] Extraction failed.\n";
        fs::remove(tempZip);
        return 1;
    }

    // Cleanup temp file
    fs::remove(tempZip);

    // Step 5: Relaunch
    if (!launchApp(args.appDir))
    {
        std::cerr << "[Updater] Failed to relaunch app. Please start it manually.\n";
        return 1;
    }

    return 0;
}
