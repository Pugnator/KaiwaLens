-- tests/data/grammar/makino_tsutsui.lua
-- Seiichi Makino, Michio Tsutsui, A Dictionary of Advanced Japanese Grammar,
-- The Japan Times 2008. Facts and citations only (spec 030).
--
-- The PDF has a text layer. Scan page = printed page + 54. The main entries run
-- printed pp. 1-758; the inventory is the Japanese index, printed pp. 772-792, whose
-- bold entries are this volume's own (the plain ones point at the Basic and
-- Intermediate volumes, which are not in hand). A citation names the entry's
-- romanized headword in `entry` and the printed page.
return {
  source = {
    id = "makino_tsutsui",
    title = "A Dictionary of Advanced Japanese Grammar",
    authors = {"Seiichi Makino", "Michio Tsutsui"},
    edition = "1st ed.",
    year = 2008,
    publisher = "The Japan Times",
    isbn = "978-4-7890-1295-9",
    language = "en",
    kind = "text-pdf",
    pages = 849,
    scan_offset = 54,
    inventory = {pages = {772, 792}, main_entries = {1, 758}},
  },
  families = {
  },
  patterns = {
  },
}
