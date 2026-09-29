-- tests/data/grammar/iori.lua
-- 庵功雄, 高梨信乃, 中西久実子, 山田敏弘 (白川博之 監修), 中上級を教える人のための日本語文法ハンドブック,
-- スリーエーネットワーク 2001. Facts and citations only (spec 030).
--
-- A scan with no text layer. Scan page = printed page + 25 (measured: scan 30 is
-- printed 5, scan 600 is printed 575). The inventory is the subject index (事項索引),
-- printed pp. 575-601: a term and its pages. Its terms map onto the families of
-- lavrentiev.lua and the patterns of jamashii.lua as extra citations (research R5);
-- a term in neither becomes an entry here.
return {
  source = {
    id = "iori",
    title = "中上級を教える人のための日本語文法ハンドブック",
    authors = {"庵功雄", "高梨信乃", "中西久実子", "山田敏弘", "白川博之 (監修)"},
    edition = "初版",
    year = 2001,
    publisher = "スリーエーネットワーク",
    isbn = "978-4-88319-201-4",
    language = "ja",
    kind = "scan-pdf",
    pages = 626,
    scan_offset = 25,
    inventory = {pages = {575, 601}},
  },
  families = {
  },
  patterns = {
  },
}
