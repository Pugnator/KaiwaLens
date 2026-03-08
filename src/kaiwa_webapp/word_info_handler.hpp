/**
 * @file word_info_handler.hpp
 * @brief Word grammatical analysis endpoint handler
 */

#ifndef KAIWA_WEBAPP_WORD_INFO_HANDLER_HPP
#define KAIWA_WEBAPP_WORD_INFO_HANDLER_HPP

#include <crow.h>
#include "models.hpp"

namespace KaiwaLens
{
    namespace MiniApp
    {

        /**
         * @brief Handle word grammatical analysis requests
         * @param req Crow HTTP request
         * @return Crow HTTP response with JSON analysis results or error
         *
         * Endpoint: GET /api/word-info?q=<word>
         *
         * Analyzes a Japanese word and returns comprehensive grammatical information:
         * - Part of speech (POS) classification
         * - Dictionary/base form extraction
         * - Conjugation detection (tense, polarity, formality) for verbs/adjectives
         * - Reference conjugation table with possible forms
         *
         * Success (200):
         * {
         *   "metadata": {
         *     "query": "食べた",
         *     "result_count": 1,
         *     "latency_ms": 45
         *   },
         *   "results": [{
         *     "input": "食べた",
         *     "dictionary_form": "食べる",
         *     "pos": "Ichidan verb",
         *     "conjugation": {
         *       "tense": "past",
         *       "polarity": "positive",
         *       "formality": "plain",
         *       "form_type": "plain past"
         *     },
         *     "conjugation_table": [
         *       {"form": "dictionary form", "conjugation": "食べる"},
         *       {"form": "plain past", "conjugation": "食べた"},
         *       ...
         *     ],
         *     "confidence": 1.0,
         *     "note": ""
         *   }]
         * }
         *
         * Error (400):
         * {
         *   "error": "Missing required parameter",
         *   "details": "Query parameter 'q' is required",
         *   "code": "MISSING_QUERY"
         * }
         *
         * Error (500):
         * {
         *   "error": "Analysis failed",
         *   "details": "<exception message>",
         *   "code": "ANALYSIS_ERROR"
         * }
         */
        crow::response handleWordInfo(const crow::request &req);

    } // namespace MiniApp
} // namespace KaiwaLens

#endif // KAIWA_WEBAPP_WORD_INFO_HANDLER_HPP
