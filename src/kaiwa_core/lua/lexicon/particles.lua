--[[
    The particles the tokenizers treat specially (spec 030, Phase 8;
    GRAMMAR-CPP-SWEEP 2026-09-29, finding 5). C++ reads these once and holds
    no list of its own.

    tokenizer_split: the case and topic particles the max-match tokenizer
    will not let a longer dictionary match swallow at its end, when the
    match without the particle is itself a word (京都は -> 京都 | は).
]] local M = {}

M.tokenizer_split = {"は", "が", "を", "に", "へ", "と", "も", "の", "で", "や", "か"}

--- The words a sentence's known share does not count (spec 032 T058): the
--- particles, and the copula and the polite auxiliary as Tatoeba lists them
--- (だ, です, ます). Anyone reading Japanese knows these, and counting them
--- would make every sentence look easy.
M.uncounted = {
    "は", "が", "を", "に", "へ", "と", "も", "の", "で", "や", "か", "から", "まで", "より",
    "ね", "よ", "な", "って", "けど", "けれど", "し", "ぞ", "ぜ", "さ", "わ", "だけ", "など",
    "だ", "です", "ます"
}

--- The lists as C++ asks for them (a facade calls functions, not fields).
function M.tokenizerSplit()
    return M.tokenizer_split
end

return M
