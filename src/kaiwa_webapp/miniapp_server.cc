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

using namespace KaiwaLens::MiniApp;

namespace
{
  std::atomic<bool> g_running{true};
  std::unique_ptr<HttpServer> g_server;
}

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
  logger.configure(TraceType::console);

  uint16_t port =
#ifdef CROW_ENABLE_SSL
      8443;
  const char *scheme = "https";
#else
      8080;
  const char *scheme = "http";
#endif
  if (argc > 1)
  {
    try
    {
      port = static_cast<uint16_t>(std::stoi(argv[1]));
    }
    catch (const std::exception &e)
    {
      std::cerr << "Invalid port number: " << argv[1] << "\n";
      std::cerr << "Usage: " << argv[0] << " [port]\n";
      return 1;
    }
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
