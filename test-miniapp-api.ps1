# Mini App API Test Script
# Tests all API endpoints and validates responses

Write-Host "═══════════════════════════════════════════════════════" -ForegroundColor Cyan
Write-Host "  KaiwaLens Mini App API Test Suite" -ForegroundColor Cyan
Write-Host "═══════════════════════════════════════════════════════" -ForegroundColor Cyan
Write-Host ""

$baseUrl = "http://localhost:8080"
$passed = 0
$failed = 0

function Test-Endpoint {
    param(
        [string]$Name,
        [string]$Url,
        [int]$ExpectedStatus = 200,
        [scriptblock]$Validator
    )
    
    Write-Host "Testing: $Name" -ForegroundColor Yellow
    Write-Host "  URL: $Url" -ForegroundColor Gray
    
    try {
        $response = Invoke-WebRequest -Uri $Url -UseBasicParsing -ErrorAction Stop
        
        if ($response.StatusCode -eq $ExpectedStatus) {
            $json = $response.Content | ConvertFrom-Json
            
            if ($Validator) {
                $result = & $Validator $json
                if ($result) {
                    Write-Host "  ✅ PASSED" -ForegroundColor Green
                    $script:passed++
                    return $true
                } else {
                    Write-Host "  ❌ FAILED: Validation failed" -ForegroundColor Red
                    $script:failed++
                    return $false
                }
            } else {
                Write-Host "  ✅ PASSED (Status: $($response.StatusCode))" -ForegroundColor Green
                $script:passed++
                return $true
            }
        } else {
            Write-Host "  ❌ FAILED: Expected $ExpectedStatus, got $($response.StatusCode)" -ForegroundColor Red
            $script:failed++
            return $false
        }
    }
    catch {
        Write-Host "  ❌ FAILED: $($_.Exception.Message)" -ForegroundColor Red
        $script:failed++
        return $false
    }
    finally {
        Write-Host ""
    }
}

Write-Host "Starting API tests..." -ForegroundColor White
Write-Host ""

# Test 1: Health Check
Test-Endpoint -Name "Health Check" `
    -Url "$baseUrl/api/health" `
    -Validator {
        param($json)
        return ($json.status -eq "ok" -or $json.success -eq $true -or $null -ne $json)
    }

# Test 2: Dictionary Search (Japanese)
Test-Endpoint -Name "Dictionary Search - 食べる (taberu)" `
    -Url "$baseUrl/api/lookup?q=食べる&mode=dict" `
    -Validator {
        param($json)
        $hasMetadata = $null -ne $json.metadata
        $correctMode = $json.metadata.mode -eq "dict"
        $hasResults = $json.metadata.result_count -gt 0
        return ($hasMetadata -and $correctMode -and $hasResults)
    }

# Test 3: Dictionary Search (Hiragana)
Test-Endpoint -Name "Dictionary Search - ねこ (neko)" `
    -Url "$baseUrl/api/lookup?q=ねこ&mode=dict" `
    -Validator {
        param($json)
        return ($json.metadata.mode -eq "dict" -and $json.metadata.result_count -gt 0)
    }

# Test 4: Example Search (Japanese)
Test-Endpoint -Name "Example Search - 猫 (neko)" `
    -Url "$baseUrl/api/lookup?q=猫&mode=example&limit=5" `
    -Validator {
        param($json)
        $correctMode = $json.metadata.mode -eq "example"
        $hasResults = $json.metadata.result_count -gt 0
        $respectsLimit = $json.results.Count -le 5
        return ($correctMode -and $hasResults -and $respectsLimit)
    }

# Test 5: Example Search (English) - NEW FEATURE
Test-Endpoint -Name "Example Search - cat (English)" `
    -Url "$baseUrl/api/lookup?q=cat&mode=example&limit=3" `
    -Validator {
        param($json)
        $hasResults = $json.metadata.result_count -gt 0
        $respectsLimit = $json.results.Count -le 3
        Write-Host "    Results: $($json.metadata.result_count), Limit OK: $respectsLimit" -ForegroundColor Gray
        return ($hasResults -and $respectsLimit)
    }

# Test 6: Example Search (English phrase)
Test-Endpoint -Name "Example Search - thank you (English phrase)" `
    -Url "$baseUrl/api/lookup?q=thank you&mode=example&limit=3" `
    -Validator {
        param($json)
        return ($json.metadata.result_count -gt 0 -and $json.results.Count -le 3)
    }

# Test 7: Example Search (Case insensitivity)
Test-Endpoint -Name "Example Search - CAT (uppercase)" `
    -Url "$baseUrl/api/lookup?q=CAT&mode=example&limit=3" `
    -Validator {
        param($json)
        return ($json.metadata.result_count -gt 0)
    }

# Test 8: Example Search (Common English word)
Test-Endpoint -Name "Example Search - beautiful (English)" `
    -Url "$baseUrl/api/lookup?q=beautiful&mode=example&limit=5" `
    -Validator {
        param($json)
        return ($json.metadata.result_count -gt 0 -and $json.results.Count -le 5)
    }

# Test 9: Empty query handling
Test-Endpoint -Name "Empty Query - Dictionary" `
    -Url "$baseUrl/api/lookup?q=&mode=dict" `
    -Validator {
        param($json)
        return ($json.metadata.result_count -eq 0)
    }

# Test 10: No results query
Test-Endpoint -Name "No Results - xyzabc123" `
    -Url "$baseUrl/api/lookup?q=xyzabc123&mode=example" `
    -Validator {
        param($json)
        return ($json.metadata.result_count -eq 0)
    }

# Test 11: Example without limit (should default)
Test-Endpoint -Name "Example Search - no limit parameter" `
    -Url "$baseUrl/api/lookup?q=猫&mode=example" `
    -Validator {
        param($json)
        return ($json.metadata.result_count -gt 0)
    }

# Test 12: Static file - index.html
Write-Host "Testing: Static File - index.html" -ForegroundColor Yellow
Write-Host "  URL: $baseUrl/" -ForegroundColor Gray
try {
    $response = Invoke-WebRequest -Uri "$baseUrl/" -UseBasicParsing
    if ($response.StatusCode -eq 200 -and $response.Content -match "KaiwaLens") {
        Write-Host "  ✅ PASSED" -ForegroundColor Green
        $script:passed++
    } else {
        Write-Host "  ❌ FAILED: Invalid response" -ForegroundColor Red
        $script:failed++
    }
} catch {
    Write-Host "  ❌ FAILED: $($_.Exception.Message)" -ForegroundColor Red
    $script:failed++
}
Write-Host ""

# Summary
Write-Host "═══════════════════════════════════════════════════════" -ForegroundColor Cyan
Write-Host "  Test Results Summary" -ForegroundColor Cyan
Write-Host "═══════════════════════════════════════════════════════" -ForegroundColor Cyan
Write-Host ""
Write-Host "  Total Tests: $($passed + $failed)" -ForegroundColor White
Write-Host "  ✅ Passed: $passed" -ForegroundColor Green
Write-Host "  ❌ Failed: $failed" -ForegroundColor Red
Write-Host ""

if ($failed -eq 0) {
    Write-Host "  🎉 All tests passed!" -ForegroundColor Green
    exit 0
} else {
    Write-Host "  ⚠️  Some tests failed" -ForegroundColor Yellow
    exit 1
}
