-- tests/data/grammar/lavrentiev.lua
-- Б. П. Лаврентьев, Практическая грамматика японского языка, 3-е изд., Живой язык, Москва 2002.
-- Facts and citations only: headwords, forms, classes, page and § numbers, our own
-- example forms and formation rules in our words. No text of the book (spec 030).
--
-- The scan carries the cover: scan page = printed page + 1. Pages are printed pages.
-- The book's own inventory is its index of forms and function words, pp. 341-346,
-- in Cyrillic transcription; its contents (§1-§159 with pages) are pp. 347-352.
-- The first slice is the morphology, §36-§97 (adjectives, verbs, aspect, mood,
-- directive, voice); the function words and clause types (§98-§151) come later.
return {
  source = {
    id = "lavrentiev",
    title = "Практическая грамматика японского языка",
    authors = {"Б. П. Лаврентьев"},
    edition = "3-е изд., испр.",
    year = 2002,
    publisher = "Живой язык",
    isbn = "5-8033-0045-4",
    language = "ru",
    kind = "scan-djvu",
    pages = 353,
    scan_offset = 1,
    inventory = {pages = {341, 346}, contents = {347, 352}, paragraphs = {36, 97}, no_family = {}},
  },
  families = {
  },
  patterns = {
  },
}
