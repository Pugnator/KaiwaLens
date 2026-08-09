/**
 * @file miniapp_server.cc
 * @brief Telegram Mini App HTTP server executable
 *
 * Starts the Crow HTTP server for the Telegram Mini App on HTTPS (default 8443)
 * Provides dictionary lookup and example search endpoints via kaiwa_core
 */

#include "http_server.hpp"
#include "log_wrapper.hpp"
#include <logger/log.hpp>
#include <iostream>
#include <csignal>
#include <atomic>
#include <thread>
#include <chrono>
#include <string>
#include <cstring>
#include <filesystem>

using namespace KaiwaLens::MiniApp;

namespace
{
std::atomic<bool> g_running{true};
std::unique_ptr<HttpServer> g_server;
} // namespace

void signalHandler(int signal)
{
    if (signal == SIGINT || signal == SIGTERM)
    {
        MINIAPP_LOG_INFO("Received shutdown signal, stopping server...");
        g_running = false;
        if (g_server)
        {
            g_server->stop();
        }
    }
}

/**
 * Print server startup banner
 */
void printBanner()
{
    std::cout << "\n";
    std::cout << "╔═══════════════════════════════════════════════════════╗\n";
    std::cout << "║        KaiwaLens Telegram Mini App Server            ║\n";
    std::cout << "╚═══════════════════════════════════════════════════════╝\n";
    std::cout << "\n";
    std::cout << "  Dictionary & Example Search API for Telegram WebApp\n";
    std::cout << "\n";
    std::cout << "  📡 Endpoints:\n";
    std::cout << "     GET  /                   - Frontend HTML\n";
    std::cout << "     GET  /api/health         - Health check\n";
    std::cout << "     GET  /api/lookup         - Dictionary/Example search\n";
    std::cout << "\n";
    std::cout << "  🔍 Dictionary Search:\n";
    std::cout << "     GET /api/lookup?q=食べる&mode=dict\n";
    std::cout << "\n";
    std::cout << "  📚 Example Search:\n";
    std::cout << "     GET /api/lookup?q=行く&mode=example&limit=5\n";
    std::cout << "\n";
    std::cout << "  Press Ctrl+C to stop\n";
    std::cout << "\n";
    std::cout << "═══════════════════════════════════════════════════════\n";
}

int main(int argc, char *argv[])
{
    auto &logger = Log::get();

    std::string log_dir;
    std::string config_path;
    uint16_t port =
#ifdef CROW_ENABLE_SSL
        8443;
    const char *scheme = "https";
#else
        8080;
    const char *scheme = "http";
#endif

    // Parse arguments: [--config <path>] [--log-dir <path>] [port]
    for (int i = 1; i < argc; ++i)
    {
        if ((std::strcmp(argv[i], "--config") == 0) && i + 1 < argc)
        {
            config_path = argv[++i];
        }
        else if ((std::strcmp(argv[i], "--log-dir") == 0) && i + 1 < argc)
        {
            log_dir = argv[++i];
        }
        else
        {
            try
            {
                port = static_cast<uint16_t>(std::stoi(argv[i]));
            }
            catch (const std::exception &e)
            {
                std::cerr << "Invalid argument: " << argv[i] << "\n";
                std::cerr << "Usage: " << argv[0] << " [--config <path>] [--log-dir <dir>] [port]\n";
                return 1;
            }
        }
    }

    // Configure logging: file if log_dir specified, otherwise console
    if (!log_dir.empty())
    {
        std::filesystem::create_directories(log_dir);
        std::string log_path = (std::filesystem::path(log_dir) / "miniapp_server.log").string();
        constexpr RotationConfig logRotation{.max_file_size = 5 * 1024 * 1024, .max_backup_count = 5, .compress = true};
        logger.configure(TraceType::file, log_path, logRotation);
        std::cout << "Logging to " << log_path << "\n";
    }
    else
    {
        logger.configure(TraceType::console);
    }

    printBanner();
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);

    try
    {
        MINIAPP_LOG_INFO("Starting HTTP server on port {}", port);
        g_server = std::make_unique<HttpServer>(port);

        std::cout << "🚀 Server starting on " << scheme << "://localhost:" << port << "\n\n";

        if (!g_server->start())
        {
            std::cerr << "❌ Failed to start server\n";
            MINIAPP_LOG_ERROR("Failed to start HTTP server");
            return 1;
        }

        // Wait for server to initialize
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        std::cout << "✅ Server is running!\n";
        std::cout << "   Try: curl http://localhost:" << port << "/api/health\n\n";

        // Keep main thread alive
        while (g_running)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        // Stop server gracefully with timeout
        std::cout << "\n🛑 Shutting down server...\n";
        MINIAPP_LOG_INFO("Initiating graceful shutdown");

        if (!g_server->stop(2000))
        {
            std::cout << "⚠️  Server shutdown timeout - exiting immediately\n";
            std::cout << "   (This is a known Crow framework issue on Windows)\n";
            MINIAPP_LOG_WARNING("Server shutdown timeout - exiting anyway");
        }
        else
        {
            std::cout << "✅ Server stopped gracefully\n";
            MINIAPP_LOG_INFO("Server shutdown complete");
        }
    }
    catch (const std::exception &e)
    {
        std::cerr << "❌ Fatal error: " << e.what() << "\n";
        MINIAPP_LOG_ERROR("Fatal error in main: {}", e.what());
        return 1;
    }

    return 0;
}
