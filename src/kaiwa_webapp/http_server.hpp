/**
 * @file http_server.hpp
 * @brief HTTP server for Telegram Mini App using Crow framework
 *
 * Provides RESTful API endpoints for dictionary lookups and example searches.
 * Runs embedded in kaiwa_bot process, shares kaiwa_core DLL for dictionary access.
 */

#ifndef KAIWA_BOT_MINIAPP_HTTP_SERVER_HPP
#define KAIWA_BOT_MINIAPP_HTTP_SERVER_HPP

#include <crow.h>
#include <memory>
#include <thread>
#include <atomic>
#include <string>

namespace KaiwaLens
{
    namespace MiniApp
    {

        using CrowApp = crow::SimpleApp;

        /**
         * @brief HTTP server for Mini App API endpoints
         *
         * Lifecycle:
         * - Construction: Initialize Crow app, configure routes and middleware
         * - start(): Launch server in background thread (non-blocking)
         * - stop(): Gracefully shutdown server and join thread
         * - Destruction: Automatic cleanup if stop() not called
         */
        class HttpServer
        {
        public:
            /**
             * @brief Construct HTTP server with specified port
             * @param port Port number to listen on (default: 8080)
             */
            explicit HttpServer(uint16_t port = 8080);

            /**
             * @brief Destructor - ensures server is stopped
             */
            ~HttpServer();

            // Prevent copying (server manages unique resources)
            HttpServer(const HttpServer &) = delete;
            HttpServer &operator=(const HttpServer &) = delete;

            // Allow moving
            HttpServer(HttpServer &&) noexcept = default;
            HttpServer &operator=(HttpServer &&) noexcept = default;

            /**
             * @brief Start HTTP server in background thread
             * @return true if server started successfully, false if already running
             *
             * Non-blocking - server runs in separate thread.
             * Use isRunning() to check status.
             */
            bool start();

            /**
             * @brief Stop HTTP server and wait for graceful shutdown
             * @param timeout_ms Maximum time to wait for shutdown (default: 5000ms)
             * @return true if stopped gracefully, false if timeout
             */
            bool stop(uint32_t timeout_ms = 5000);

            /**
             * @brief Check if server is currently running
             * @return true if server thread is active and accepting connections
             */
            bool isRunning() const noexcept { return running_.load(); }

#ifdef CROW_ENABLE_SSL
            bool isTlsEnabled() const noexcept { return tls_enabled_; }
#endif

            /**
             * @brief Get the port number server is listening on
             * @return Port number (0 if not configured)
             */
            uint16_t getPort() const noexcept { return port_; }

        private:
            /**
             * @brief Configure all HTTP routes (called in constructor)
             */
            void setupRoutes();

            /**
             * @brief Configure middleware (CORS, logging, error handling)
             */
            void setupMiddleware();

            /**
             * @brief Server thread main function
             */
            void serverThread();

            /**
             * @brief Serve a static file from disk
             * @param file_path Path to the file relative to working directory
             * @param content_type MIME type of the file
             * @return Crow response with file contents or error
             */
            static crow::response serveStaticFile(const std::string &file_path, const std::string &content_type);

            // Crow application instance
            std::unique_ptr<CrowApp> app_;

            // Server configuration
            uint16_t port_;

#ifdef CROW_ENABLE_SSL
            bool tls_enabled_{false};
            std::string cert_path_;
            std::string key_path_;
#endif

            // Thread management
            std::unique_ptr<std::thread> server_thread_;
            std::atomic<bool> running_{false};
            std::atomic<bool> should_stop_{false};
        };

    } // namespace MiniApp
} // namespace KaiwaLens

#endif // KAIWA_BOT_MINIAPP_HTTP_SERVER_HPP
