-- tests/data/grammar/kaiser.lua
-- Stefan Kaiser, Yasuko Ichikawa, Noriko Kobayashi, Hilofumi Yamamoto,
-- Japanese: A Comprehensive Grammar, 2nd ed., Routledge 2013. Facts and citations only (spec 030).
--
-- The PDF has a text layer. Scan page = printed page + 29 (the front matter is in
-- roman numerals). The inventory is the numbered contents (sections 1.1.1 ... 28.4.3,
-- scan pages 6-24) and the index, printed pp. 683-698. A citation names a section
-- number in `paragraph` ("8.2") and the printed page.
return {
  source = {
    id = "kaiser",
    title = "Japanese: A Comprehensive Grammar",
    authors = {"Stefan Kaiser", "Yasuko Ichikawa", "Noriko Kobayashi", "Hilofumi Yamamoto"},
    edition = "2nd ed.",
    year = 2013,
    publisher = "Routledge",
    isbn = "978-0-415-68737-9",
    language = "en",
    kind = "text-pdf",
    pages = 729,
    scan_offset = 29,
    inventory = {pages = {683, 698}, contents_scan_pages = {6, 24}},
  },
  families = {
  },
  patterns = {
  },
}
