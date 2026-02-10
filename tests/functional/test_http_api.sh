#!/bin/bash
#
# HTTP API Contract Tests for /api/word-info endpoint
# Tests grammatical analysis functionality via HTTP
#
# Requirements:
# - miniapp_server running on localhost:8080
# - curl and jq installed
#
# Usage:
#   ./test_http_api.sh
#

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE_URL="${KAIWA_API_URL:-http://localhost:8080}"
API_ENDPOINT="${BASE_URL}/api/word-info"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Test counters
TOTAL_TESTS=0
PASSED_TESTS=0
FAILED_TESTS=0

# Helper function to print test results
pass() {
    echo -e "${GREEN}✓${NC} $1"
    ((PASSED_TESTS++))
    ((TOTAL_TESTS++))
}

fail() {
    echo -e "${RED}✗${NC} $1"
    echo -e "  ${RED}Error:${NC} $2"
    ((FAILED_TESTS++))
    ((TOTAL_TESTS++))
}

info() {
    echo -e "${YELLOW}ℹ${NC} $1"
}

# Check if server is running
check_server() {
    info "Checking if server is accessible at ${BASE_URL}..."
    if curl -s -f "${BASE_URL}/api/health" > /dev/null 2>&1; then
        pass "Server is running"
        return 0
    else
        fail "Server health check" "Server not accessible at ${BASE_URL}"
        echo ""
        echo "Please start the server with:"
        echo "  ./build/bin/miniapp_server 8080"
        echo ""
        echo "Or set KAIWA_API_URL environment variable:"
        echo "  export KAIWA_API_URL=https://your-server.com"
        exit 1
    fi
}

# Test 1: Missing query parameter (should return 400)
test_missing_query() {
    info "Test: Missing query parameter"
    
    local response=$(curl -s -w "\n%{http_code}" "${API_ENDPOINT}")
    local body=$(echo "$response" | head -n -1)
    local status=$(echo "$response" | tail -n 1)
    
    if [[ "$status" != "400" ]]; then
        fail "Missing query returns 400" "Got status $status, expected 400"
        return
    fi
    
    local error_code=$(echo "$body" | jq -r '.code // empty')
    if [[ "$error_code" != "MISSING_QUERY" ]]; then
        fail "Missing query error code" "Got '$error_code', expected 'MISSING_QUERY'"
        return
    fi
    
    pass "Missing query returns 400 with MISSING_QUERY code"
}

# Test 2: Empty query parameter (should return 400)
test_empty_query() {
    info "Test: Empty query parameter"
    
    local response=$(curl -s -w "\n%{http_code}" "${API_ENDPOINT}?q=")
    local body=$(echo "$response" | head -n -1)
    local status=$(echo "$response" | tail -n 1)
    
    if [[ "$status" != "400" ]]; then
        fail "Empty query returns 400" "Got status $status, expected 400"
        return
    fi
    
    pass "Empty query returns 400"
}

# Test 3: Analyze simple noun (本)
test_noun_analysis() {
    info "Test: Noun analysis (本)"
    
    local response=$(curl -s -w "\n%{http_code}" "${API_ENDPOINT}?q=本")
    local body=$(echo "$response" | head -n -1)
    local status=$(echo "$response" | tail -n 1)
    
    if [[ "$status" != "200" ]]; then
        fail "Noun analysis returns 200" "Got status $status"
        return
    fi
    
    # Check metadata
    local query=$(echo "$body" | jq -r '.metadata.query // empty')
    if [[ "$query" != "本" ]]; then
        fail "Noun metadata.query" "Got '$query', expected '本'"
        return
    fi
    
    local result_count=$(echo "$body" | jq -r '.metadata.result_count // 0')
    if [[ "$result_count" != "1" ]]; then
        fail "Noun metadata.result_count" "Got $result_count, expected 1"
        return
    fi
    
    # Check result fields
    local input=$(echo "$body" | jq -r '.results[0].input // empty')
    local pos=$(echo "$body" | jq -r '.results[0].pos // empty')
    local conjugation=$(echo "$body" | jq -r '.results[0].conjugation // "null"')
    local table_size=$(echo "$body" | jq '.results[0].conjugation_table | length')
    
    if [[ "$input" != "本" ]]; then
        fail "Noun result.input" "Got '$input', expected '本'"
        return
    fi
    
    if [[ "$pos" != "Noun" ]]; then
        fail "Noun result.pos" "Got '$pos', expected 'Noun'"
        return
    fi
    
    if [[ "$conjugation" != "null" ]]; then
        fail "Noun conjugation null" "Expected null, got non-null"
        return
    fi
    
    if [[ "$table_size" != "0" ]]; then
        fail "Noun conjugation_table empty" "Got $table_size entries, expected 0"
        return
    fi
    
    pass "Noun analysis correct (本)"
}

# Test 4: Analyze ichidan verb past tense (食べた)
test_ichidan_verb() {
    info "Test: Ichidan verb analysis (食べた)"
    
    local word="食べた"
    local response=$(curl -s -w "\n%{http_code}" "${API_ENDPOINT}?q=${word}")
    local body=$(echo "$response" | head -n -1)
    local status=$(echo "$response" | tail -n 1)
    
    if [[ "$status" != "200" ]]; then
        fail "Ichidan verb returns 200" "Got status $status"
        return
    fi
    
    local input=$(echo "$body" | jq -r '.results[0].input // empty')
    local dict_form=$(echo "$body" | jq -r '.results[0].dictionary_form // empty')
    local pos=$(echo "$body" | jq -r '.results[0].pos // empty')
    local tense=$(echo "$body" | jq -r '.results[0].conjugation.tense // empty')
    local table_size=$(echo "$body" | jq '.results[0].conjugation_table | length')
    
    if [[ "$input" != "$word" ]]; then
        fail "Ichidan input" "Got '$input', expected '$word'"
        return
    fi
    
    if [[ "$dict_form" != "食べる" ]]; then
        fail "Ichidan dictionary_form" "Got '$dict_form', expected '食べる'"
        return
    fi
    
    if [[ "$pos" != "Ichidan verb" ]]; then
        fail "Ichidan pos" "Got '$pos', expected 'Ichidan verb'"
        return
    fi
    
    if [[ "$tense" != "past" ]]; then
        fail "Ichidan tense" "Got '$tense', expected 'past'"
        return
    fi
    
    if (( table_size < 8 )); then
        fail "Ichidan conjugation_table size" "Got $table_size entries, expected >= 8"
        return
    fi
    
    pass "Ichidan verb analysis correct (食べた)"
}

# Test 5: Analyze godan verb past tense (書いた)
test_godan_verb() {
    info "Test: Godan verb analysis (書いた)"
    
    local word="書いた"
    local response=$(curl -s -w "\n%{http_code}" "${API_ENDPOINT}?q=${word}")
    local body=$(echo "$response" | head -n -1)
    local status=$(echo "$response" | tail -n 1)
    
    if [[ "$status" != "200" ]]; then
        fail "Godan verb returns 200" "Got status $status"
        return
    fi
    
    local dict_form=$(echo "$body" | jq -r '.results[0].dictionary_form // empty')
    local pos=$(echo "$body" | jq -r '.results[0].pos // empty')
    local tense=$(echo "$body" | jq -r '.results[0].conjugation.tense // empty')
    local table_size=$(echo "$body" | jq '.results[0].conjugation_table | length')
    
    if [[ "$dict_form" != "書く" ]]; then
        fail "Godan dictionary_form" "Got '$dict_form', expected '書く'"
        return
    fi
    
    if [[ "$pos" != "Godan verb" ]]; then
        fail "Godan pos" "Got '$pos', expected 'Godan verb'"
        return
    fi
    
    if [[ "$tense" != "past" ]]; then
        fail "Godan tense" "Got '$tense', expected 'past'"
        return
    fi
    
    if (( table_size < 8 )); then
        fail "Godan conjugation_table size" "Got $table_size entries, expected >= 8"
        return
    fi
    
    pass "Godan verb analysis correct (書いた)"
}

# Test 6: Analyze i-adjective (楽しい)
test_i_adjective() {
    info "Test: I-adjective analysis (楽しい)"
    
    local word="楽しい"
    local response=$(curl -s -w "\n%{http_code}" "${API_ENDPOINT}?q=${word}")
    local body=$(echo "$response" | head -n -1)
    local status=$(echo "$response" | tail -n 1)
    
    if [[ "$status" != "200" ]]; then
        fail "I-adjective returns 200" "Got status $status"
        return
    fi
    
    local pos=$(echo "$body" | jq -r '.results[0].pos // empty')
    local dict_form=$(echo "$body" | jq -r '.results[0].dictionary_form // empty')
    local table_size=$(echo "$body" | jq '.results[0].conjugation_table | length')
    
    if [[ "$pos" != "I-adjective" ]]; then
        fail "I-adjective pos" "Got '$pos', expected 'I-adjective'"
        return
    fi
    
    if [[ "$dict_form" != "$word" ]]; then
        fail "I-adjective dictionary_form" "Got '$dict_form', expected '$word'"
        return
    fi
    
    if (( table_size < 5 )); then
        fail "I-adjective conjugation_table size" "Got $table_size entries, expected >= 5"
        return
    fi
    
    pass "I-adjective analysis correct (楽しい)"
}

# Test 7: CORS headers present
test_cors_headers() {
    info "Test: CORS headers"
    
    local headers=$(curl -s -I "${API_ENDPOINT}?q=本")
    
    if ! echo "$headers" | grep -qi "Access-Control-Allow-Origin"; then
        fail "CORS headers" "Access-Control-Allow-Origin header missing"
        return
    fi
    
    pass "CORS headers present"
}

# Test 8: Response has correct Content-Type
test_content_type() {
    info "Test: Content-Type header"
    
    local headers=$(curl -s -I "${API_ENDPOINT}?q=本")
    
    if ! echo "$headers" | grep -qi "Content-Type.*application/json"; then
        fail "Content-Type" "Expected application/json"
        return
    fi
    
    pass "Content-Type is application/json"
}

# Test 9: Latency metadata present
test_latency_metadata() {
    info "Test: Latency metadata"
    
    local response=$(curl -s "${API_ENDPOINT}?q=本")
    local latency=$(echo "$response" | jq -r '.metadata.latency_ms // empty')
    
    if [[ -z "$latency" ]] || [[ "$latency" == "null" ]]; then
        fail "Latency metadata" "latency_ms field missing or null"
        return
    fi
    
    if ! [[ "$latency" =~ ^[0-9]+$ ]]; then
        fail "Latency metadata format" "latency_ms should be numeric, got '$latency'"
        return
    fi
    
    pass "Latency metadata present ($latency ms)"
}

# Main test execution
main() {
    echo "=========================================="
    echo "KaiwaLens HTTP API Contract Tests"
    echo "Testing endpoint: ${API_ENDPOINT}"
    echo "=========================================="
    echo ""
    
    # Check server availability first
    check_server
    echo ""
    
    # Run all tests
    echo "Running tests..."
    echo ""
    
    test_missing_query
    test_empty_query
    test_noun_analysis
    test_ichidan_verb
    test_godan_verb
    test_i_adjective
    test_cors_headers
    test_content_type
    test_latency_metadata
    
    # Print summary
    echo ""
    echo "=========================================="
    echo "Test Summary"
    echo "=========================================="
    echo "Total:  $TOTAL_TESTS"
    echo -e "Passed: ${GREEN}$PASSED_TESTS${NC}"
    echo -e "Failed: ${RED}$FAILED_TESTS${NC}"
    echo "=========================================="
    echo ""
    
    if [[ $FAILED_TESTS -gt 0 ]]; then
        echo -e "${RED}❌ TESTS FAILED${NC}"
        exit 1
    else
        echo -e "${GREEN}✅ ALL TESTS PASSED${NC}"
        exit 0
    fi
}

# Run main
main
