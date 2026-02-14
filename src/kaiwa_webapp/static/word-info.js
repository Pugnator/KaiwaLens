/**
 * @file word-info.js
 * @brief Client-side JavaScript for Word Info page
 */

// Global state
let apiBaseUrl = '';

// DOM elements
let wordInput, btnAnalyze, loading, error, results, emptyState;
let resultInput, resultDictForm, resultPos, resultConfidence, resultNote, resultNoteRow;
let conjugationInfo, resultTense, resultPolarity, resultFormality;
let conjugationTableSection, conjugationTableBody;
let btnBack;

/**
 * Initialize the page
 */
function init() {
    // Determine API base URL
    apiBaseUrl = window.location.origin;
    
    // Get DOM elements
    wordInput = document.getElementById('word-input');
    btnAnalyze = document.getElementById('btn-analyze');
    loading = document.getElementById('loading');
    error = document.getElementById('error');
    results = document.getElementById('results');
    emptyState = document.getElementById('empty-state');
    
    resultInput = document.getElementById('result-input');
    resultDictForm = document.getElementById('result-dict-form');
    resultPos = document.getElementById('result-pos');
    resultConfidence = document.getElementById('result-confidence');
    resultNote = document.getElementById('result-note');
    resultNoteRow = document.getElementById('result-note-row');
    
    conjugationInfo = document.getElementById('conjugation-info');
    resultTense = document.getElementById('result-tense');
    resultPolarity = document.getElementById('result-polarity');
    resultFormality = document.getElementById('result-formality');
    
    conjugationTableSection = document.getElementById('conjugation-table-section');
    conjugationTableBody = document.getElementById('conjugation-table-body');
    
    btnBack = document.getElementById('btn-back');
    
    // Event listeners
    const form = document.getElementById('word-info-form');
    form.addEventListener('submit', handleSubmit);
    
    btnBack.addEventListener('click', () => {
        window.history.back();
    });
    
    // Check for query parameter on page load
    checkQueryParameter();
}

/**
 * Check URL for query parameter and auto-analyze
 */
function checkQueryParameter() {
    const urlParams = new URLSearchParams(window.location.search);
    const query = urlParams.get('q');
    
    if (query && query.trim()) {
        wordInput.value = query.trim();
        analyzeWord(query.trim());
    }
}

/**
 * Handle form submission
 */
function handleSubmit(e) {
    e.preventDefault();
    
    const query = wordInput.value.trim();
    if (!query) {
        showError('Please enter a Japanese word');
        return;
    }
    
    // Update URL without page reload
    const newUrl = `${window.location.pathname}?q=${encodeURIComponent(query)}`;
    window.history.pushState({ query }, '', newUrl);
    
    analyzeWord(query);
}

/**
 * Analyze a word by calling the API
 */
async function analyzeWord(query) {
    // Hide results and error, show loading
    hideError();
    hideResults();
    showLoading();
    
    try {
        const response = await fetch(`${apiBaseUrl}/api/word-info?q=${encodeURIComponent(query)}`);
        
        if (!response.ok) {
            const errorData = await response.json();
            throw new Error(errorData.error || 'Analysis failed');
        }
        
        const data = await response.json();
        
        hideLoading();
        displayResults(data);
        
    } catch (err) {
        hideLoading();
        showError(err.message || 'Failed to analyze word. Please try again.');
        console.error('Analysis error:', err);
    }
}

/**
 * Display analysis results
 */
function displayResults(data) {
    // API returns: { "results": [...], "metadata": {...} }
    // Extract first result from results array
    if (!data.results || !data.results[0]) {
        showError('Invalid response format from server');
        return;
    }
    
    const result = data.results[0];
    
    // Main word info
    resultInput.textContent = result.input || '-';
    resultDictForm.textContent = result.dictionary_form || '-';
    resultPos.textContent = result.pos || 'Unknown';
    resultConfidence.textContent = result.confidence !== undefined ? result.confidence.toFixed(2) : '-';
    
    // Optional note
    if (result.note) {
        resultNote.textContent = result.note;
        resultNoteRow.classList.remove('hidden');
    } else {
        resultNoteRow.classList.add('hidden');
    }
    
    // Conjugation info (if available)
    if (result.conjugation && result.conjugation.tense) {
        resultTense.textContent = result.conjugation.tense || '-';
        resultPolarity.textContent = result.conjugation.polarity || '-';
        resultFormality.textContent = result.conjugation.formality || '-';
        conjugationInfo.classList.remove('hidden');
    } else {
        conjugationInfo.classList.add('hidden');
    }
    
    // Conjugation table (if available)
    if (result.conjugation_table && result.conjugation_table.length > 0) {
        displayConjugationTable(result.conjugation_table);
        conjugationTableSection.classList.remove('hidden');
    } else {
        conjugationTableSection.classList.add('hidden');
    }
    
    // Show results
    emptyState.classList.add('hidden');
    results.classList.remove('hidden');
}

/**
 * Display conjugation table
 */
function displayConjugationTable(conjugations) {
    // Clear existing rows
    conjugationTableBody.innerHTML = '';
    
    // Add rows for each conjugation
    conjugations.forEach(conj => {
        const row = document.createElement('tr');
        
        const formCell = document.createElement('td');
        formCell.textContent = conj.form || '-';
        row.appendChild(formCell);
        
        const conjugationCell = document.createElement('td');
        conjugationCell.textContent = conj.conjugation || '-';
        conjugationCell.style.fontWeight = '600';
        conjugationCell.style.color = 'var(--tg-theme-button-color, #0088cc)';
        row.appendChild(conjugationCell);
        
        conjugationTableBody.appendChild(row);
    });
}

/**
 * Show loading indicator
 */
function showLoading() {
    loading.classList.remove('hidden');
}

/**
 * Hide loading indicator
 */
function hideLoading() {
    loading.classList.add('hidden');
}

/**
 * Show error message
 */
function showError(message) {
    error.textContent = message;
    error.classList.remove('hidden');
}

/**
 * Hide error message
 */
function hideError() {
    error.classList.add('hidden');
}

/**
 * Show results section
 */
function showResults() {
    emptyState.classList.add('hidden');
    results.classList.remove('hidden');
}

/**
 * Hide results section
 */
function hideResults() {
    results.classList.add('hidden');
}

// Initialize on page load
if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
} else {
    init();
}
