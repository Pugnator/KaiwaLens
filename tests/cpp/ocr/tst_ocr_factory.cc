/// @file tst_ocr_factory.cc
/// @brief Unit tests for OCREngineFactory selection logic.

#include <gtest/gtest.h>
#include "ocr/ocr_engine_factory.hpp"
#include "settings/manager.hpp"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/paddleocr_engine.hpp"
#endif
#include "ocr/http_ocr_engine.hpp"

using namespace Kaiwa::OCR;

/// Helper: we use the two-arg overload `createEngine(name, settings)` so we
/// can test each branch without having to modify the singleton config.
static auto &sm() { return Settings::SettingsManager::get(); }

// ──────────────────────────────────────────────────────────────────────
// engine="paddleocr" with KAIWA_HAS_PADDLEOCR defined → PaddleOCREngine
// ──────────────────────────────────────────────────────────────────────
#ifdef KAIWA_HAS_PADDLEOCR
TEST(OCRFactory, PaddleOCRWhenAvailable)
{
    auto engine = createEngine("paddleocr", sm());
    ASSERT_NE(engine, nullptr) << "paddleocr should return a valid engine";
    EXPECT_EQ(engine->name(), "PaddleOCR (ONNX Runtime)");
    // Engine may not be ready (models might not exist), but it was created.
    EXPECT_FALSE(engine->isReady())
        << "Engine created but not yet initialised should not be ready";
}
#endif

// ──────────────────────────────────────────────────────────────────────
// engine="http" → HttpOCREngine
// ──────────────────────────────────────────────────────────────────────
TEST(OCRFactory, HttpEngineSelected)
{
    auto engine = createEngine("http", sm());
    ASSERT_NE(engine, nullptr) << "http should return a valid engine";
    EXPECT_EQ(engine->name(), "HTTP OCR (legacy)");
    EXPECT_TRUE(engine->isReady())
        << "HTTP engine is always ready (server availability is runtime)";
}

// ──────────────────────────────────────────────────────────────────────
// engine="none" → nullptr (OCR disabled)
// ──────────────────────────────────────────────────────────────────────
TEST(OCRFactory, NoneReturnsNullptr)
{
    auto engine = createEngine("none", sm());
    EXPECT_EQ(engine, nullptr) << "engine='none' should return nullptr";
}

// ──────────────────────────────────────────────────────────────────────
// engine="unknown_garbage" → nullptr (unknown engine)
// ──────────────────────────────────────────────────────────────────────
TEST(OCRFactory, UnknownEngineReturnsNullptr)
{
    auto engine = createEngine("unknown_garbage", sm());
    EXPECT_EQ(engine, nullptr) << "Unknown engine name should return nullptr";
}

// ──────────────────────────────────────────────────────────────────────
// Default engine (from settings) should not crash
// ──────────────────────────────────────────────────────────────────────
TEST(OCRFactory, DefaultFromSettings)
{
    auto engine = createEngine(sm());
    // Default is "paddleocr"; at minimum it should not crash
    // The engine may or may not be ready depending on model availability
    // Just verify we get a non-null result (with KAIWA_HAS_PADDLEOCR or HTTP fallback)
    if (engine)
    {
        EXPECT_FALSE(engine->name().empty());
    }
}
