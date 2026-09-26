/// @file tst_ocr_types.cc
/// @brief Unit tests for OCR result types and conversion helpers.

#include <gtest/gtest.h>
#include "ocr/ocr_engine.hpp"

using namespace Kaiwa::OCR;

// ──────────────────────────────────────────────────────────────────────
// Point2f: default construction
// ──────────────────────────────────────────────────────────────────────
TEST(OCRTypes, Point2fDefault)
{
    Point2f p;
    EXPECT_FLOAT_EQ(p.x, 0.f);
    EXPECT_FLOAT_EQ(p.y, 0.f);
}

// The direction is the engine's to state (spec 025 FR-013): one rule, read
// by every consumer. A crop 1.5x taller than wide is a column; exactly
// 1.5x is not, so a square-ish two-glyph box stays a row.
TEST(OCRTypes, VerticalIsTheEnginesDecision)
{
    OCRTextResult r;
    EXPECT_FALSE(r.vertical);
    EXPECT_TRUE(isVerticalTextCrop(160, 100));
    EXPECT_TRUE(isVerticalTextCrop(310, 40));
    EXPECT_FALSE(isVerticalTextCrop(150, 100));
    EXPECT_FALSE(isVerticalTextCrop(100, 100));
    EXPECT_FALSE(isVerticalTextCrop(40, 310));
}

// ──────────────────────────────────────────────────────────────────────
// OCRTextResult: polygon of 4 points is lossless
// ──────────────────────────────────────────────────────────────────────
TEST(OCRTypes, PolygonMappingLossless)
{
    OCRTextResult r;
    r.text = "test";
    r.confidence = 0.95f;
    r.polygon = {{10.5f, 20.3f}, {100.7f, 20.3f}, {100.7f, 50.8f}, {10.5f, 50.8f}};

    ASSERT_EQ(r.polygon.size(), 4u);
    EXPECT_FLOAT_EQ(r.polygon[0].x, 10.5f);
    EXPECT_FLOAT_EQ(r.polygon[0].y, 20.3f);
    EXPECT_FLOAT_EQ(r.polygon[1].x, 100.7f);
    EXPECT_FLOAT_EQ(r.polygon[1].y, 20.3f);
    EXPECT_FLOAT_EQ(r.polygon[2].x, 100.7f);
    EXPECT_FLOAT_EQ(r.polygon[2].y, 50.8f);
    EXPECT_FLOAT_EQ(r.polygon[3].x, 10.5f);
    EXPECT_FLOAT_EQ(r.polygon[3].y, 50.8f);
}

// ──────────────────────────────────────────────────────────────────────
// OCRTextResult → legacy Point conversion
// ──────────────────────────────────────────────────────────────────────
TEST(OCRTypes, ConvertToLegacyPoint)
{
    // Simulate converting OCR::Point2f to the legacy Point struct
    Point2f src{123.456f, 789.012f};
    // Legacy Point has float x/y too — verify it's lossless
    float lx = src.x;
    float ly = src.y;
    EXPECT_FLOAT_EQ(lx, 123.456f);
    EXPECT_FLOAT_EQ(ly, 789.012f);
}

// ──────────────────────────────────────────────────────────────────────
// Confidence boundary values
// ──────────────────────────────────────────────────────────────────────
TEST(OCRTypes, ConfidenceBoundaryZero)
{
    OCRTextResult r;
    r.confidence = 0.0f;
    EXPECT_FLOAT_EQ(r.confidence, 0.0f);
    EXPECT_LE(r.confidence, 1.0f);
    EXPECT_GE(r.confidence, 0.0f);
}

TEST(OCRTypes, ConfidenceBoundaryHalf)
{
    OCRTextResult r;
    r.confidence = 0.5f;
    EXPECT_FLOAT_EQ(r.confidence, 0.5f);
    // Threshold check: item passes 0.5 threshold
    float threshold = 0.5f;
    EXPECT_GE(r.confidence, threshold);
}

TEST(OCRTypes, ConfidenceBoundaryOne)
{
    OCRTextResult r;
    r.confidence = 1.0f;
    EXPECT_FLOAT_EQ(r.confidence, 1.0f);
    EXPECT_LE(r.confidence, 1.0f);
}

TEST(OCRTypes, ConfidenceBelowThreshold)
{
    OCRTextResult r;
    r.confidence = 0.49f;
    float threshold = 0.5f;
    EXPECT_LT(r.confidence, threshold) << "0.49 should be below 0.5 threshold";
}

// ──────────────────────────────────────────────────────────────────────
// OCREngineResult: empty aggregate
// ──────────────────────────────────────────────────────────────────────
TEST(OCRTypes, EngineResultDefaults)
{
    OCREngineResult res;
    EXPECT_TRUE(res.items.empty());
    EXPECT_DOUBLE_EQ(res.elapsed_ms, 0.0);
}

// ──────────────────────────────────────────────────────────────────────
// OCREngineResult: items keep text, confidence and polygon
// ──────────────────────────────────────────────────────────────────────
TEST(OCRTypes, EngineResultToResultList)
{
    OCREngineResult res;
    res.elapsed_ms = 42.5;
    res.items.push_back({"hello", 0.8f, {{0, 0}, {10, 0}, {10, 10}, {0, 10}}});
    res.items.push_back({"world", 0.9f, {{20, 0}, {30, 0}, {30, 10}, {20, 10}}});

    ASSERT_EQ(res.items.size(), 2u);
    EXPECT_EQ(res.items[0].text, "hello");
    EXPECT_EQ(res.items[1].text, "world");
    EXPECT_FLOAT_EQ(res.items[0].confidence, 0.8f);
    EXPECT_FLOAT_EQ(res.items[1].confidence, 0.9f);
    EXPECT_EQ(res.items[0].polygon.size(), 4u);
}
