Lexicon = {}
Lexicon.__index = Lexicon

require("SearchRequest")

Lexicon.numerals = require("LexiconNumerals")
Lexicon.particles = require("LexiconParticles")

return Lexicon
