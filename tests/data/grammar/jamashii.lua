-- tests/data/grammar/jamashii.lua
-- グループ・ジャマシイ, 日本語文型辞典 改訂版, くろしお出版 2023. Facts and citations only (spec 030).
--
-- A scan with no text layer. Scan page = printed page + 12 for the body (measured:
-- scan 30 is printed 18). The inventory is the numbered index (50音順索引) appended
-- after the book, scan pages 621-666, with its own numbering "Page 1" to "Page 46":
-- one row per pattern, `#<number>  <initial kana>  <headword>  <body pages>`, where a
-- row with → is a cross-reference and a row with 【か】 opens a section. A citation
-- names the index number in `entry` and the body's printed page.
return {
  source = {
    id = "jamashii",
    title = "日本語文型辞典 改訂版",
    authors = {"グループ・ジャマシイ"},
    edition = "改訂版",
    year = 2023,
    publisher = "くろしお出版",
    isbn = "978-4-87424-949-9",
    language = "ja",
    kind = "scan-pdf",
    pages = 666,
    scan_offset = 12,
    inventory = {scan_pages = {621, 666}, numbering = "own, Page 1-46, appended after the book"},
  },
  families = {
  },
  patterns = {
  },
}
