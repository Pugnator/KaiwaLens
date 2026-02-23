/**
 * @file http_server.cc
 * @brief HTTP server implementation for Telegram Mini App
 */

#include "http_server.hpp"
#include "lookup_handler.hpp"
#include "word_info_handler.hpp"
#include "log_wrapper.hpp"
#include <chrono>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <cstdlib>
#include <system_error>
#include <stdexcept>

namespace KaiwaLens
{
    namespace MiniApp
    {

        HttpServer::HttpServer(uint16_t port)
            : app_(std::make_unique<CrowApp>()), port_(port)
        {
            MINIAPP_LOG_INFO("Initializing HTTP server on port " + std::to_string(port));

#ifdef CROW_ENABLE_SSL
            const char *cert_env = std::getenv("KAIWA_TLS_CERT");
            const char *key_env = std::getenv("KAIWA_TLS_KEY");

            cert_path_ = (cert_env && *cert_env) ? std::string{cert_env} : std::string{"/certs/server.crt"};
            key_path_ = (key_env && *key_env) ? std::string{key_env} : std::string{"/certs/server.key"};

            std::error_code fs_error;
            if (!std::filesystem::exists(cert_path_, fs_error) || fs_error)
            {
                MINIAPP_LOG_ERROR("TLS certificate not found at " + cert_path_);
                throw std::runtime_error("TLS certificate missing: " + cert_path_);
            }

            fs_error.clear();
            if (!std::filesystem::exists(key_path_, fs_error) || fs_error)
            {
                MINIAPP_LOG_ERROR("TLS private key not found at " + key_path_);
                throw std::runtime_error("TLS private key missing: " + key_path_);
            }

            tls_enabled_ = true;
            MINIAPP_LOG_INFO("TLS enabled using certificate " + cert_path_);

            try
            {
                app_->ssl_file(cert_path_, key_path_);
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_ERROR("Failed to configure TLS context: " + std::string(e.what()));
                throw;
            }
#endif

            setupMiddleware();
            setupRoutes();
        }

        HttpServer::~HttpServer()
        {
            if (running_.load())
            {
                MINIAPP_LOG_WARNING("HttpServer destroyed while running - forcing stop");
                stop(1000); // Short timeout on destruction
            }
        }

        bool HttpServer::start()
        {
            if (running_.load())
            {
                MINIAPP_LOG_WARNING("HTTP server already running");
                return false;
            }

            should_stop_.store(false);
            running_.store(true);

            // Launch server in background thread
            server_thread_ = std::make_unique<std::thread>(&HttpServer::serverThread, this);

            MINIAPP_LOG_INFO("HTTP server started on port " + std::to_string(port_));
            return true;
        }

        bool HttpServer::stop(uint32_t timeout_ms)
        {
            if (!running_.load())
            {
                MINIAPP_LOG_DEBUG("HTTP server already stopped");
                return true;
            }

            MINIAPP_LOG_INFO("Stopping HTTP server...");
            should_stop_.store(true);

            // Signal Crow to stop
            if (app_)
            {
                MINIAPP_LOG_DEBUG("Calling app->stop()");

                // Try to stop the server
                try
                {
                    app_->stop();
                }
                catch (const std::exception &e)
                {
                    MINIAPP_LOG_WARNING("Exception during app->stop(): " + std::string(e.what()));
                }

                MINIAPP_LOG_DEBUG("app->stop() returned");
            }

            // Wait for thread to finish with timeout
            if (server_thread_ && server_thread_->joinable())
            {
                MINIAPP_LOG_DEBUG("Waiting for server thread to exit...");
                auto start = std::chrono::steady_clock::now();

                // Give server thread a chance to exit gracefully
                while (running_.load())
                {
                    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::steady_clock::now() - start)
                                       .count();

                    if (elapsed > timeout_ms)
                    {
                        MINIAPP_LOG_ERROR("HTTP server shutdown timeout after " + std::to_string(timeout_ms) + "ms");
                        MINIAPP_LOG_WARNING("Detaching server thread - forcing process exit");

                        // Set running to false to prevent further waiting
                        running_.store(false);

                        // Detach the thread so we don't wait forever
                        if (server_thread_->joinable())
                        {
                            server_thread_->detach();
                        }

                        // Force exit since Crow won't release the thread on Windows
                        MINIAPP_LOG_WARNING("This is a known Crow framework issue on Windows");
                        std::this_thread::sleep_for(std::chrono::milliseconds(100)); // Let logs flush
                        std::exit(0);                                                // Clean exit - better than hanging forever
                    }

                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }

                // Thread exited cleanly, join it
                if (server_thread_->joinable())
                {
                    MINIAPP_LOG_DEBUG("Server thread finished, joining...");
                    server_thread_->join();
                    MINIAPP_LOG_DEBUG("Server thread joined successfully");
                }
            }

            running_.store(false);
            MINIAPP_LOG_INFO("HTTP server stopped");
            return true;
        }

        void HttpServer::setupMiddleware()
        {
            // CORS middleware for Telegram WebView
            CROW_ROUTE((*app_), "/<path>")
                .methods("OPTIONS"_method)([](const crow::request &, const std::string &)
                                           {
        crow::response res(204);  // No Content
        res.add_header("Access-Control-Allow-Origin", "*");
        res.add_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        res.add_header("Access-Control-Allow-Headers", "Content-Type, Authorization");
        res.add_header("Access-Control-Max-Age", "86400");  // 24 hours
        return res; });

            MINIAPP_LOG_DEBUG("Configured CORS middleware");
        }

        void HttpServer::setupRoutes()
        {
            // Lookup endpoint (dictionary and examples)
            CROW_ROUTE((*app_), "/api/lookup")
                .methods("GET"_method)([](const crow::request &req)
                                       { return handleLookup(req); });

            // Word info endpoint (grammatical analysis)
            CROW_ROUTE((*app_), "/api/word-info")
                .methods("GET"_method)([](const crow::request &req)
                                       { return handleWordInfo(req); });

            // Health check endpoint
            CROW_ROUTE((*app_), "/api/health")
                .methods("GET"_method)([]()
                                       {
        crow::json::wvalue response;
        response["status"] = "ok";
        response["version"] = "1.0.0";
        response["service"] = "kaiwa-miniapp";
        
        crow::response res(200, response);
        res.add_header("Access-Control-Allow-Origin", "*");
        res.add_header("Content-Type", "application/json");
        return res; });

            // Root endpoint - serve index.html
            CROW_ROUTE((*app_), "/")
                .methods("GET"_method)([]()
                                       { return serveStaticFile("public/index.html", "text/html"); });

            // Word Info page
            CROW_ROUTE((*app_), "/word-info")
                .methods("GET"_method)([]()
                                       { return serveStaticFile("public/word-info.html", "text/html"); });

            // Static file serving for CSS, JS, etc.
            CROW_ROUTE((*app_), "/styles.css")
                .methods("GET"_method)([]()
                                       { return serveStaticFile("public/styles.css", "text/css"); });

            CROW_ROUTE((*app_), "/app.js")
                .methods("GET"_method)([]()
                                       { return serveStaticFile("public/app.js", "application/javascript"); });

            CROW_ROUTE((*app_), "/word-info.js")
                .methods("GET"_method)([]()
                                       { return serveStaticFile("public/word-info.js", "application/javascript"); });

            // Generic static file handler for any other files in public/
            CROW_ROUTE((*app_), "/public/<path>")
                .methods("GET"_method)([](const std::string &path)
                                       {
        std::string file_path = "public/" + path;
        
        // Determine content type from extension
        std::string content_type = "application/octet-stream";
        if (path.ends_with(".html")) content_type = "text/html";
        else if (path.ends_with(".css")) content_type = "text/css";
        else if (path.ends_with(".js")) content_type = "application/javascript";
        else if (path.ends_with(".json")) content_type = "application/json";
        else if (path.ends_with(".png")) content_type = "image/png";
        else if (path.ends_with(".jpg") || path.ends_with(".jpeg")) content_type = "image/jpeg";
        else if (path.ends_with(".svg")) content_type = "image/svg+xml";
        else if (path.ends_with(".ico")) content_type = "image/x-icon";
        
        return serveStaticFile(file_path, content_type); });

            // Update channel — serves latest.json (and any future update metadata)
            CROW_ROUTE((*app_), "/update/<path>")
                .methods("GET"_method)([](const std::string &path)
                                       {
        // Only allow .json and .zip files from the update directory
        if (!path.ends_with(".json") && !path.ends_with(".zip"))
        {
            crow::json::wvalue error;
            error["error"] = "Forbidden";
            error["code"]  = "FORBIDDEN";
            crow::response res(403, error);
            res.add_header("Content-Type", "application/json");
            return res;
        }

        std::string file_path = "update/" + path;
        std::string content_type = path.ends_with(".json")
            ? "application/json"
            : "application/zip";

        return serveStaticFile(file_path, content_type); });

            // 404 handler (must be last)
            CROW_ROUTE((*app_), "/<path>")
                .methods("GET"_method, "POST"_method)([](const crow::request &, const std::string &path)
                                                      {
        crow::json::wvalue error;
        error["error"] = "Not Found";
        error["details"] = "Endpoint not found: /" + path;
        error["code"] = "NOT_FOUND";
        
        crow::response res(404, error);
        res.add_header("Access-Control-Allow-Origin", "*");
        res.add_header("Content-Type", "application/json");
        return res; });

            MINIAPP_LOG_DEBUG("Configured routes with static file serving");
        }

        crow::response HttpServer::serveStaticFile(const std::string &file_path, const std::string &content_type)
        {
            try
            {
                // Check if file exists
                if (!std::filesystem::exists(file_path))
                {
                    MINIAPP_LOG_WARNING("Static file not found: " + file_path);

                    crow::json::wvalue error;
                    error["error"] = "File Not Found";
                    error["details"] = "Static file not found: " + file_path;
                    error["code"] = "FILE_NOT_FOUND";

                    crow::response res(404, error);
                    res.add_header("Access-Control-Allow-Origin", "*");
                    res.add_header("Content-Type", "application/json");
                    return res;
                }

                // Read file contents
                std::ifstream file(file_path, std::ios::binary);
                if (!file.is_open())
                {
                    MINIAPP_LOG_ERROR("Failed to open static file: " + file_path);

                    crow::json::wvalue error;
                    error["error"] = "Internal Server Error";
                    error["details"] = "Failed to open file";
                    error["code"] = "FILE_READ_ERROR";

                    crow::response res(500, error);
                    res.add_header("Access-Control-Allow-Origin", "*");
                    res.add_header("Content-Type", "application/json");
                    return res;
                }

                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string content = buffer.str();

                // Create response with appropriate headers
                crow::response res(200, content);
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", content_type + "; charset=utf-8");
                res.add_header("Cache-Control", "public, max-age=3600"); // Cache for 1 hour

                MINIAPP_LOG_DEBUG("Served static file: " + file_path + " (" + std::to_string(content.size()) + " bytes)");
                return res;
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_ERROR("Exception serving static file " + file_path + ": " + std::string(e.what()));

                crow::json::wvalue error;
                error["error"] = "Internal Server Error";
                error["details"] = "Exception: " + std::string(e.what());
                error["code"] = "INTERNAL_ERROR";

                crow::response res(500, error);
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }
        }

        void HttpServer::serverThread()
        {
            try
            {
                MINIAPP_LOG_INFO("HTTP server thread started");

                auto &server = app_->port(port_)
                                   .multithreaded()
                                   .loglevel(crow::LogLevel::Debug);

#ifdef CROW_ENABLE_SSL
                if (tls_enabled_)
                {
                    MINIAPP_LOG_INFO("TLS context configured; accepting HTTPS connections");
                }
#endif

#ifdef CROW_ENABLE_SSL
                if (tls_enabled_)
                {
                    MINIAPP_LOG_INFO("Configuring TLS context with cert " + cert_path_ + " and key " + key_path_);
                    server.ssl_file(cert_path_, key_path_);
                }
#endif

                MINIAPP_LOG_INFO("Calling app->run() on port " + std::to_string(port_));

                // Run server (blocking call)
                server.run();

                MINIAPP_LOG_INFO("HTTP server thread exiting normally (app->run() returned)");
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_ERROR("HTTP server thread exception: " + std::string(e.what()));
            }
            catch (...)
            {
                MINIAPP_LOG_ERROR("HTTP server thread unknown exception");
            }

            running_.store(false);
        }

    } // namespace MiniApp
} // namespace KaiwaLens
