/**
 * KaiwaLens Mini App - Main Application Logic
 * Telegram WebApp Integration with Japanese Dictionary API
 */

// ============================================
// Constants & Configuration
// ============================================

const API_BASE_URL = window.location.origin;
const MAX_RESULTS = 10;

// ============================================
// Telegram WebApp Initialization
// ============================================

const tg = window.Telegram?.WebApp;

function initTelegramWebApp() {
    if (!tg) {
        console.warn('Telegram WebApp not available. Running in standalone mode.');
        return;
    }

    // Expand the WebApp to full height
    tg.expand();

    // Enable closing confirmation
    tg.enableClosingConfirmation();

    // Apply Telegram theme
    applyTelegramTheme();

    // Set up theme change listener
    tg.onEvent('themeChanged', applyTelegramTheme);

    // Set header color
    tg.setHeaderColor(tg.themeParams.bg_color || '#2481cc');

    console.log('Telegram WebApp initialized', tg.initDataUnsafe);
}

function applyTelegramTheme() {
    if (!tg) return;

    const params = tg.themeParams;
    
    // Apply theme class
    if (tg.colorScheme === 'dark') {
        document.body.classList.add('dark-theme');
    } else {
        document.body.classList.remove('dark-theme');
    }

    // Override CSS variables with Telegram colors
    if (params.bg_color) {
        document.documentElement.style.setProperty('--tg-theme-bg-color', params.bg_color);
    }
    if (params.text_color) {
        document.documentElement.style.setProperty('--tg-theme-text-color', params.text_color);
    }
    if (params.hint_color) {
        document.documentElement.style.setProperty('--tg-theme-hint-color', params.hint_color);
    }
    if (params.link_color) {
        document.documentElement.style.setProperty('--tg-theme-link-color', params.link_color);
        document.documentElement.style.setProperty('--primary-color', params.link_color);
    }
    if (params.button_color) {
        document.documentElement.style.setProperty('--tg-theme-button-color', params.button_color);
    }
    if (params.secondary_bg_color) {
        document.documentElement.style.setProperty('--tg-theme-secondary-bg-color', params.secondary_bg_color);
    }
}

function triggerHapticFeedback(type = 'light') {
    if (tg && tg.HapticFeedback) {
        tg.HapticFeedback.impactOccurred(type);
    }
}

// ============================================
// State Management
// ============================================

const state = {
    currentMode: 'dict',
    lastQuery: '',
    isLoading: false,
    results: []
};

// ============================================
// DOM Elements
// ============================================

const elements = {
    searchInput: document.getElementById('searchInput'),
    clearButton: document.getElementById('clearButton'),
    searchButton: document.getElementById('searchButton'),
    modeButtons: document.querySelectorAll('.mode-button'),
    loadingState: document.getElementById('loadingState'),
    emptyState: document.getElementById('emptyState'),
    errorState: document.getElementById('errorState'),
    noResultsState: document.getElementById('noResultsState'),
    resultsContainer: document.getElementById('resultsContainer'),
    resultsList: document.getElementById('resultsList'),
    resultCount: document.getElementById('resultCount'),
    resultQuery: document.getElementById('resultQuery'),
    resultLatency: document.getElementById('resultLatency'),
    resultPlural: document.getElementById('resultPlural'),
    errorMessage: document.getElementById('errorMessage'),
    noResultsQuery: document.getElementById('noResultsQuery'),
    retryButton: document.getElementById('retryButton'),
    exampleChips: document.querySelectorAll('.example-chip')
};

// ============================================
// API Functions
// ============================================

async function searchAPI(query, mode = 'dict') {
    const url = `${API_BASE_URL}/api/lookup?q=${encodeURIComponent(query)}&mode=${mode}&limit=${MAX_RESULTS}`;
    
    const response = await fetch(url, {
        method: 'GET',
        headers: {
            'Accept': 'application/json',
        },
    });

    if (!response.ok) {
        throw new Error(`HTTP ${response.status}: ${response.statusText}`);
    }

    return await response.json();
}

// ============================================
// UI State Functions
// ============================================

function showState(stateName) {
    const states = ['loadingState', 'emptyState', 'errorState', 'noResultsState', 'resultsContainer'];
    
    states.forEach(name => {
        const element = elements[name];
        if (element) {
            element.style.display = (name === stateName) ? 'block' : 'none';
        }
    });
}

function updateSearchButtonState() {
    if (!elements.searchButton) {
        return;
    }

    const hasQuery = elements.searchInput.value && elements.searchInput.value.trim().length > 0;
    elements.searchButton.disabled = !hasQuery || state.isLoading;
}

function showLoading() {
    state.isLoading = true;
    showState('loadingState');
    updateSearchButtonState();
}

function showEmpty() {
    state.isLoading = false;
    showState('emptyState');
    updateSearchButtonState();
}

function showError(message = 'Something went wrong. Please try again.') {
    state.isLoading = false;
    elements.errorMessage.textContent = message;
    showState('errorState');
    triggerHapticFeedback('error');
    updateSearchButtonState();
}

function showNoResults(query) {
    state.isLoading = false;
    elements.noResultsQuery.textContent = query;
    showState('noResultsState');
    updateSearchButtonState();
}

function showResults() {
    state.isLoading = false;
    showState('resultsContainer');
    updateSearchButtonState();
}

// ============================================
// Result Rendering Functions
// ============================================

function renderDictionaryEntry(entry) {
    const card = document.createElement('div');
    card.className = 'dict-entry';
    
    // Headword
    const headword = document.createElement('div');
    headword.className = 'dict-headword';
    headword.textContent = entry.headword;
    card.appendChild(headword);
    
    // Readings
    if (entry.readings && entry.readings.length > 0) {
        const reading = document.createElement('div');
        reading.className = 'dict-reading';
        reading.textContent = entry.readings.join('、');
        card.appendChild(reading);
    }
    
    // Meta tags (JLPT, frequency)
    const metaContainer = document.createElement('div');
    metaContainer.className = 'dict-meta';
    
    if (entry.jlpt_level) {
        const jlptTag = document.createElement('span');
        jlptTag.className = 'meta-tag jlpt';
        jlptTag.textContent = entry.jlpt_level;
        metaContainer.appendChild(jlptTag);
    }
    
    if (entry.frequency && entry.frequency > 0) {
        const freqTag = document.createElement('span');
        freqTag.className = 'meta-tag';
        freqTag.textContent = `Freq: ${entry.frequency}`;
        metaContainer.appendChild(freqTag);
    }
    
    if (metaContainer.children.length > 0) {
        card.appendChild(metaContainer);
    }
    
    // Senses
    if (entry.senses && entry.senses.length > 0) {
        const sensesList = document.createElement('ol');
        sensesList.className = 'dict-senses';
        
        entry.senses.forEach(sense => {
            const senseItem = document.createElement('li');
            senseItem.className = 'dict-sense';
            
            if (sense.pos) {
                const posElem = document.createElement('div');
                posElem.className = 'sense-pos';
                posElem.textContent = sense.pos;
                senseItem.appendChild(posElem);
            }
            
            const glossElem = document.createElement('div');
            glossElem.className = 'sense-gloss';
            glossElem.textContent = sense.gloss;
            senseItem.appendChild(glossElem);
            
            sensesList.appendChild(senseItem);
        });
        
        card.appendChild(sensesList);
    }
    
    return card;
}

function renderExampleSentence(example) {
    const card = document.createElement('div');
    card.className = 'example-card';
    
    // Japanese sentence
    const japanese = document.createElement('div');
    japanese.className = 'example-japanese';
    japanese.textContent = example.japanese;
    card.appendChild(japanese);
    
    // English translation
    const english = document.createElement('div');
    english.className = 'example-english';
    english.textContent = example.english;
    card.appendChild(english);
    
    // Meta info
    const meta = document.createElement('div');
    meta.className = 'example-meta';
    meta.textContent = `Source: ${example.source}`;
    card.appendChild(meta);
    
    return card;
}

function renderResults(data) {
    const { metadata, results } = data;
    
    // Clear previous results
    elements.resultsList.innerHTML = '';
    
    // Update metadata
    elements.resultCount.textContent = metadata.result_count;
    elements.resultQuery.textContent = metadata.query;
    elements.resultLatency.textContent = metadata.latency_ms;
    elements.resultPlural.textContent = metadata.result_count === 1 ? '' : 's';
    
    // Render results based on mode
    if (results && results.length > 0) {
        results.forEach(result => {
            const card = metadata.mode === 'dict' 
                ? renderDictionaryEntry(result)
                : renderExampleSentence(result);
            
            elements.resultsList.appendChild(card);
        });
        
        showResults();
    } else {
        showNoResults(metadata.query);
    }
}

// ============================================
// Search Function
// ============================================

async function performSearch(query, mode) {
    if (!query || query.trim().length === 0) {
        showEmpty();
        return;
    }

    query = query.trim();
    
    state.lastQuery = query;
    state.currentMode = mode;

    showLoading();

    try {
        const data = await searchAPI(query, mode);
        renderResults(data);
        
        // Haptic feedback on success
        if (data.metadata.result_count > 0) {
            triggerHapticFeedback('light');
        }
    } catch (error) {
        console.error('Search error:', error);
        showError(`Failed to search: ${error.message}`);
}
    }

// ============================================
// Event Handlers
// ============================================

function handleSearchInput(event) {
    const rawValue = event.target.value;
    const trimmedValue = rawValue.trim();

    elements.clearButton.style.display = trimmedValue ? 'flex' : 'none';

    if (!trimmedValue && state.lastQuery) {
        state.lastQuery = '';
        showEmpty();
    }

    updateSearchButtonState();
}

function handleClearButton() {
    elements.searchInput.value = '';
    elements.clearButton.style.display = 'none';
    state.lastQuery = '';
    showEmpty();
    elements.searchInput.focus();
    triggerHapticFeedback('light');
    updateSearchButtonState();
}

function handleSearchButton() {
    const query = elements.searchInput.value.trim();
    if (!query) {
        return;
    }

    performSearch(query, state.currentMode);
    triggerHapticFeedback('light');
}

function handleModeChange(mode) {
    // Update active state
    elements.modeButtons.forEach(btn => {
        if (btn.dataset.mode === mode) {
            btn.classList.add('active');
        } else {
            btn.classList.remove('active');
        }
    });

    state.currentMode = mode;
    
    // Re-search if there's a query
    const query = elements.searchInput.value.trim();
    if (query) {
        performSearch(query, mode);
    }
    
    triggerHapticFeedback('selection_changed');
}

function handleExampleChipClick(query) {
    elements.searchInput.value = query;
    elements.clearButton.style.display = 'flex';
    updateSearchButtonState();
    performSearch(query, state.currentMode);
    elements.searchInput.focus();
    triggerHapticFeedback('light');
}

function handleRetry() {
    const query = elements.searchInput.value.trim();
    if (query) {
        performSearch(query, state.currentMode);
    }
    triggerHapticFeedback('light');
    updateSearchButtonState();
}

// ============================================
// Event Listeners
// ============================================

function attachEventListeners() {
    // Search input
    elements.searchInput.addEventListener('input', handleSearchInput);
    
    // Clear button
    elements.clearButton.addEventListener('click', handleClearButton);
    
    // Search button
    elements.searchButton.addEventListener('click', handleSearchButton);
    
    // Mode buttons
    elements.modeButtons.forEach(btn => {
        btn.addEventListener('click', () => handleModeChange(btn.dataset.mode));
    });
    
    // Example chips
    elements.exampleChips.forEach(chip => {
        chip.addEventListener('click', () => handleExampleChipClick(chip.dataset.query));
    });
    
    // Retry button
    elements.retryButton.addEventListener('click', handleRetry);
    
    // Enter key triggers manual search
    elements.searchInput.addEventListener('keydown', (event) => {
        if (event.key === 'Enter') {
            event.preventDefault();
            const query = event.target.value.trim();
            if (query) {
                performSearch(query, state.currentMode);
                triggerHapticFeedback('light');
            }
        }
    });
}

// ============================================
// Initialization
// ============================================

function init() {
    console.log('KaiwaLens Mini App initializing...');
    
    // Initialize Telegram WebApp
    initTelegramWebApp();
    
    // Attach event listeners
    attachEventListeners();
    
    // Show initial empty state
    showEmpty();
    updateSearchButtonState();
    
    // Focus search input
    elements.searchInput.focus();
    
    console.log('KaiwaLens Mini App ready!');
}

// Run when DOM is loaded
if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
} else {
    init();
}

// Export for debugging in console
window.KaiwaLens = {
    state,
    search: performSearch,
    tg
};
