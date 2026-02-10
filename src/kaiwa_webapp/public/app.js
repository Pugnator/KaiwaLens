/**
 * KaiwaLens Mini App - Frontend Logic
 */

// App state
const state = {
    currentMode: 'dict',
    loading: false,
    lastQuery: ''
};

// API configuration
const API_BASE = window.location.origin;

// DOM elements
const elements = {
    searchInput: null,
    btnSearch: null,
    btnDict: null,
    btnExample: null,
    loading: null,
    error: null,
    results: null,
    resultsContainer: null,
    emptyState: null
};

// Initialize app
document.addEventListener('DOMContentLoaded', () => {
    initializeElements();
    initializeTelegram();
    attachEventListeners();
});

function initializeElements() {
    elements.searchInput = document.getElementById('search-input');
    elements.btnSearch = document.getElementById('btn-search');
    elements.btnDict = document.getElementById('btn-dict');
    elements.btnExample = document.getElementById('btn-example');
    elements.loading = document.getElementById('loading');
    elements.error = document.getElementById('error');
    elements.results = document.getElementById('results');
    elements.resultsContainer = document.getElementById('results-container');
    elements.emptyState = document.getElementById('empty-state');
}

function initializeTelegram() {
    // Initialize Telegram WebApp
    if (window.Telegram && window.Telegram.WebApp) {
        const tg = window.Telegram.WebApp;
        tg.ready();
        tg.expand();
        
        // Apply Telegram theme
        document.body.style.backgroundColor = tg.themeParams.bg_color || '#ffffff';
        
        console.log('Telegram WebApp initialized');
    }
}

function attachEventListeners() {
    // Search button click
    elements.btnSearch.addEventListener('click', handleSearch);
    
    // Enter key in search input
    elements.searchInput.addEventListener('keypress', (e) => {
        if (e.key === 'Enter') {
            handleSearch();
        }
    });
    
    // Mode toggle
    elements.btnDict.addEventListener('click', () => setMode('dict'));
    elements.btnExample.addEventListener('click', () => setMode('example'));
}

function setMode(mode) {
    state.currentMode = mode;
    
    // Update UI
    if (mode === 'dict') {
        elements.btnDict.classList.add('active');
        elements.btnExample.classList.remove('active');
    } else {
        elements.btnExample.classList.add('active');
        elements.btnDict.classList.remove('active');
    }
}

async function handleSearch() {
    const query = elements.searchInput.value.trim();
    
    if (!query) {
        showError('Please enter a search term');
        return;
    }
    
    state.lastQuery = query;
    
    try {
        showLoading();
        hideError();
        hideResults();
        
        const results = await searchAPI(query, state.currentMode);
        
        hideLoading();
        
        if (results.results && results.results.length > 0) {
            displayResults(results);
        } else {
            showEmptyResults();
        }
    } catch (error) {
        hideLoading();
        showError(error.message || 'Search failed. Please try again.');
        console.error('Search error:', error);
    }
}

async function searchAPI(query, mode) {
    const url = `${API_BASE}/api/lookup?q=${encodeURIComponent(query)}&mode=${mode}`;
    
    const response = await fetch(url);
    
    if (!response.ok) {
        const errorData = await response.json().catch(() => ({}));
        throw new Error(errorData.error || `HTTP ${response.status}: ${response.statusText}`);
    }
    
    return await response.json();
}

function displayResults(data) {
    elements.resultsContainer.innerHTML = '';
    
    if (state.currentMode === 'dict') {
        displayDictionaryResults(data.results);
    } else {
        displayExampleResults(data.results);
    }
    
    showResults();
}

function displayDictionaryResults(entries) {
    entries.forEach(entry => {
        const entryDiv = document.createElement('div');
        entryDiv.className = 'dict-entry';
        
        // Headword
        const headword = document.createElement('div');
        headword.className = 'headword';
        headword.textContent = entry.headword;
        entryDiv.appendChild(headword);
        
        // Readings
        if (entry.readings && entry.readings.length > 0) {
            const readings = document.createElement('div');
            readings.className = 'readings';
            readings.textContent = entry.readings.join('、');
            entryDiv.appendChild(readings);
        }
        
        // Senses (meanings)
        if (entry.senses && entry.senses.length > 0) {
            entry.senses.forEach((sense, index) => {
                const senseDiv = document.createElement('div');
                senseDiv.className = 'sense';
                
                const gloss = document.createElement('div');
                gloss.className = 'gloss';
                gloss.textContent = `${index + 1}. ${sense.gloss}`;
                senseDiv.appendChild(gloss);
                
                if (sense.pos) {
                    const pos = document.createElement('div');
                    pos.className = 'pos';
                    pos.textContent = sense.pos;
                    senseDiv.appendChild(pos);
                }
                
                entryDiv.appendChild(senseDiv);
            });
        }
        
        // Metadata (JLPT level, frequency)
        const metadata = document.createElement('div');
        metadata.className = 'metadata';
        
        if (entry.jlpt_level) {
            const jlptBadge = document.createElement('span');
            jlptBadge.className = 'badge jlpt';
            jlptBadge.textContent = entry.jlpt_level;
            metadata.appendChild(jlptBadge);
        }
        
        if (entry.frequency && entry.frequency > 0) {
            const freqBadge = document.createElement('span');
            freqBadge.className = 'badge freq';
            freqBadge.textContent = `Freq: ${entry.frequency}`;
            metadata.appendChild(freqBadge);
        }
        
        if (metadata.children.length > 0) {
            entryDiv.appendChild(metadata);
        }
        
        // Add "Analyze Grammar" button
        const analyzeBtn = document.createElement('button');
        analyzeBtn.className = 'btn-analyze-grammar';
        analyzeBtn.textContent = '📝 Analyze Grammar';
        analyzeBtn.onclick = () => openWordInfo(entry.headword);
        entryDiv.appendChild(analyzeBtn);
        
        elements.resultsContainer.appendChild(entryDiv);
    });
}

/**
 * Open Word Info page with pre-populated query
 */
function openWordInfo(word) {
    window.location.href = `/word-info?q=${encodeURIComponent(word)}`;
}

function displayExampleResults(examples) {
    // Placeholder for User Story 2
    const placeholder = document.createElement('div');
    placeholder.className = 'dict-entry';
    placeholder.innerHTML = '<p>Example search coming in User Story 2!</p>';
    elements.resultsContainer.appendChild(placeholder);
}

function showLoading() {
    state.loading = true;
    elements.loading.classList.remove('hidden');
    elements.emptyState.classList.add('hidden');
}

function hideLoading() {
    state.loading = false;
    elements.loading.classList.add('hidden');
}

function showError(message) {
    elements.error.textContent = message;
    elements.error.classList.remove('hidden');
}

function hideError() {
    elements.error.classList.add('hidden');
}

function showResults() {
    elements.results.classList.remove('hidden');
    elements.emptyState.classList.add('hidden');
}

function hideResults() {
    elements.results.classList.add('hidden');
}

function showEmptyResults() {
    elements.emptyState.classList.remove('hidden');
    elements.emptyState.innerHTML = `
        <div class="empty-icon">😕</div>
        <p>No results found for "${state.lastQuery}"</p>
        <p class="empty-hint">Try a different word or check your spelling</p>
    `;
}
