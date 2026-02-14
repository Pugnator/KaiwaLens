/**
 * @file tst_http_server.cc
 * @brief GoogleTest suite for HttpServer class
 * @details Tests server lifecycle, endpoint responses, error handling,
 *          and concurrency
 */

#include <gtest/gtest.h>
#include "http_server.hpp"
#include <thread>
#include <chrono>
#include <curl/curl.h>
#include <sstream>

using namespace KaiwaLens::MiniApp;

// Helper function for HTTP requests
struct HttpResponse {
    int status_code = 0;
    std::string body;
    
    static size_t WriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
        ((std::string*)userp)->append((char*)contents, size * nmemb);
        return size * nmemb;
    }
    
    static HttpResponse get(const std::string& url) {
        HttpResponse response;
        CURL* curl = curl_easy_init();
        
        if (curl) {
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
            
            CURLcode res = curl_easy_perform(curl);
            
            if (res == CURLE_OK) {
                long code;
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
                response.status_code = static_cast<int>(code);
            }
            
            curl_easy_cleanup(curl);
        }
        
        return response;
    }
};

class HttpServerTest : public ::testing::Test {
protected:
    std::unique_ptr<HttpServer> server;
    const int test_port = 18080; // Use different port from production
    const std::string base_url = "http://localhost:18080";
    
    void SetUp() override {
        // Initialize curl library
        curl_global_init(CURL_GLOBAL_DEFAULT);
        
        // Create server instance
        server = std::make_unique<HttpServer>(test_port);
    }
    
    void TearDown() override {
        if (server) {
            server->stop(2000); // 2 second timeout for tests
        }
        server.reset();
        
        curl_global_cleanup();
    }
    
    void startServerAndWait() {
        server->start();
        // Give server time to bind and start accepting connections
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
};

// ============================================================
// Server Lifecycle Tests
// ============================================================

TEST_F(HttpServerTest, ConstructorSucceeds) {
    EXPECT_NO_THROW({
        auto s = std::make_unique<HttpServer>(18081);
    });
}

TEST_F(HttpServerTest, StartServerSucceeds) {
    EXPECT_NO_THROW({
        server->start();
    });
    
    // Give server time to start
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
}

TEST_F(HttpServerTest, StopServerSucceeds) {
    server->start();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    
    EXPECT_NO_THROW({
        server->stop(2000);
    });
}

TEST_F(HttpServerTest, StopWithoutStartSucceeds) {
    // Should handle stop() without start() gracefully
    EXPECT_NO_THROW({
        server->stop(1000);
    });
}

TEST_F(HttpServerTest, MultipleStopsSucceed) {
    server->start();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    
    EXPECT_NO_THROW({
        server->stop(1000);
        server->stop(1000); // Second stop should be no-op
    });
}

// ============================================================
// Root Endpoint Tests
// ============================================================

TEST_F(HttpServerTest, RootEndpointResponds) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/");
    
    EXPECT_EQ(response.status_code, 200);
    EXPECT_FALSE(response.body.empty());
    EXPECT_NE(response.body.find("KaiwaLens"), std::string::npos);
}

TEST_F(HttpServerTest, RootEndpointContainsWelcomeMessage) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/");
    
    EXPECT_NE(response.body.find("Mini App"), std::string::npos);
    EXPECT_NE(response.body.find("API"), std::string::npos);
}

// ============================================================
// Health Endpoint Tests
// ============================================================

TEST_F(HttpServerTest, HealthEndpointResponds) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/health");
    
    EXPECT_EQ(response.status_code, 200);
}

TEST_F(HttpServerTest, HealthEndpointReturnsJSON) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/health");
    
    EXPECT_NE(response.body.find("{"), std::string::npos);
    EXPECT_NE(response.body.find("}"), std::string::npos);
    EXPECT_NE(response.body.find("\"status\""), std::string::npos);
}

TEST_F(HttpServerTest, HealthEndpointReturnsOK) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/health");
    
    EXPECT_NE(response.body.find("\"status\":\"ok\""), std::string::npos);
    EXPECT_NE(response.body.find("\"service\":\"kaiwa-miniapp\""), std::string::npos);
    EXPECT_NE(response.body.find("\"version\":\"1.0.0\""), std::string::npos);
}

// ============================================================
// Lookup Endpoint Tests
// ============================================================

TEST_F(HttpServerTest, LookupEndpointRequiresQuery) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/lookup");
    
    // Should return 400 Bad Request for missing query
    EXPECT_EQ(response.status_code, 400);
}

TEST_F(HttpServerTest, LookupEndpointDictionaryModeWorks) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/lookup?q=猫&mode=dict");
    
    EXPECT_EQ(response.status_code, 200);
    EXPECT_NE(response.body.find("\"mode\":\"dict\""), std::string::npos);
    EXPECT_NE(response.body.find("\"query\":\"猫\""), std::string::npos);
}

TEST_F(HttpServerTest, LookupEndpointExampleModeWorks) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/lookup?q=食べる&mode=example");
    
    EXPECT_EQ(response.status_code, 200);
    EXPECT_NE(response.body.find("\"mode\":\"example\""), std::string::npos);
    EXPECT_NE(response.body.find("\"query\":\"食べる\""), std::string::npos);
}

TEST_F(HttpServerTest, LookupEndpointDefaultsToDict) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/lookup?q=猫");
    
    EXPECT_EQ(response.status_code, 200);
    EXPECT_NE(response.body.find("\"mode\":\"dict\""), std::string::npos);
}

TEST_F(HttpServerTest, LookupEndpointRespectsLimit) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/lookup?q=cat&mode=dict&limit=1");
    
    EXPECT_EQ(response.status_code, 200);
    // Response should contain result_count field
    EXPECT_NE(response.body.find("\"result_count\""), std::string::npos);
}

TEST_F(HttpServerTest, LookupEndpointInvalidModeDefaultsToDict) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/lookup?q=猫&mode=invalid");
    
    EXPECT_EQ(response.status_code, 200);
    EXPECT_NE(response.body.find("\"mode\":\"dict\""), std::string::npos);
}

TEST_F(HttpServerTest, LookupEndpointHandlesURLEncoding) {
    startServerAndWait();
    
    // %E9%A3%9F%E3%81%B9%E3%82%8B is URL-encoded 食べる
    auto response = HttpResponse::get(base_url + "/api/lookup?q=%E9%A3%9F%E3%81%B9%E3%82%8B&mode=dict");
    
    EXPECT_EQ(response.status_code, 200);
}

// ============================================================
// CORS Tests
// ============================================================

TEST_F(HttpServerTest, OptionsRequestSucceeds) {
    startServerAndWait();
    
    // Create CURL request with OPTIONS method
    CURL* curl = curl_easy_init();
    HttpResponse response;
    
    if (curl) {
        curl_easy_setopt(curl, CURLOPT_URL, (base_url + "/api/lookup").c_str());
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "OPTIONS");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, HttpResponse::WriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
        
        CURLcode res = curl_easy_perform(curl);
        
        if (res == CURLE_OK) {
            long code;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
            response.status_code = static_cast<int>(code);
        }
        
        curl_easy_cleanup(curl);
    }
    
    EXPECT_EQ(response.status_code, 200);
}

// ============================================================
// Concurrency Tests
// ============================================================

TEST_F(HttpServerTest, ConcurrentRequestsSucceed) {
    startServerAndWait();
    
    const int num_threads = 10;
    std::vector<std::thread> threads;
    std::atomic<int> successful_requests{0};
    
    for (int i = 0; i < num_threads; ++i) {
        threads.emplace_back([&, i]() {
            auto response = HttpResponse::get(base_url + "/api/health");
            if (response.status_code == 200) {
                successful_requests++;
            }
        });
    }
    
    for (auto& t : threads) {
        t.join();
    }
    
    EXPECT_EQ(successful_requests.load(), num_threads);
}

TEST_F(HttpServerTest, ConcurrentLookupRequestsSucceed) {
    startServerAndWait();
    
    const int num_threads = 5;
    std::vector<std::thread> threads;
    std::atomic<int> successful_requests{0};
    
    std::vector<std::string> queries = {"猫", "食べる", "行く", "cat", "dog"};
    
    for (int i = 0; i < num_threads; ++i) {
        threads.emplace_back([&, i]() {
            auto response = HttpResponse::get(
                base_url + "/api/lookup?q=" + queries[i] + "&mode=dict"
            );
            if (response.status_code == 200) {
                successful_requests++;
            }
        });
    }
    
    for (auto& t : threads) {
        t.join();
    }
    
    EXPECT_EQ(successful_requests.load(), num_threads);
}

// ============================================================
// Error Handling Tests
// ============================================================

TEST_F(HttpServerTest, NonExistentEndpoint404) {
    startServerAndWait();
    
    auto response = HttpResponse::get(base_url + "/api/nonexistent");
    
    EXPECT_EQ(response.status_code, 404);
}

TEST_F(HttpServerTest, ServerHandlesInvalidUTF8) {
    startServerAndWait();
    
    // Send invalid UTF-8 bytes (0xFF 0xFE)
    auto response = HttpResponse::get(base_url + "/api/lookup?q=%FF%FE&mode=dict");
    
    // Should either return 400 or handle gracefully
    EXPECT_TRUE(response.status_code == 200 || response.status_code == 400);
}

// ============================================================
// Performance Tests
// ============================================================

TEST_F(HttpServerTest, HealthEndpointFastResponse) {
    startServerAndWait();
    
    auto start = std::chrono::high_resolution_clock::now();
    auto response = HttpResponse::get(base_url + "/api/health");
    auto end = std::chrono::high_resolution_clock::now();
    
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    
    EXPECT_EQ(response.status_code, 200);
    // Health check should be very fast (< 1 second)
    EXPECT_LT(duration.count(), 1000)
        << "Health check took " << duration.count() << "ms (expected < 1000ms)";
}

TEST_F(HttpServerTest, LookupEndpointReasonableResponse) {
    startServerAndWait();
    
    auto start = std::chrono::high_resolution_clock::now();
    auto response = HttpResponse::get(base_url + "/api/lookup?q=猫&mode=dict");
    auto end = std::chrono::high_resolution_clock::now();
    
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    
    EXPECT_EQ(response.status_code, 200);
    // Allow up to 15 seconds for first request (DB load + search)
    EXPECT_LT(duration.count(), 15000)
        << "Lookup took " << duration.count() << "ms (expected < 15000ms)";
}
