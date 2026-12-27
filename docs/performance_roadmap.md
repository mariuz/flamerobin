# FlameRobin Performance Roadmap

This roadmap tracks prioritized performance improvements identified across FlameRobin's DAL, metadata engine, DataGrid, SQL editor, HTML property pages, and startup paths.

---

## Tier 1 — High-Impact Quick Wins (Completed)

Focused, low-risk changes targeting the highest-frequency hot paths:

1. **DAL attachment-immutable info caching & SQL parameter preprocessing fast-path** (PR #899 — Merged)
   - Cache `isc_info_db_sql_dialect`, `isc_info_ods_version`, and `isc_info_version` once per attachment generation on `FbCppDatabase` via a single batched `getInfo()` call, eliminating synchronous server round-trips on every `FbCppTransaction::start()` and `FbCppStatement::prepare()`.
   - Fast-path `FbCppStatement::preprocessSqlForParameters()` when no `:`/`?` markers exist and replace `std::ostringstream` with pre-reserved `std::string`.
2. **ArtProvider icon caching & startup disk-flush elimination** (PR #900 — Merged)
   - Cache resolved `wxBitmapBundle`s in `ArtProvider` and check `images/` directory existence once, eliminating ~1,400–1,700 failed `stat()` syscalls at startup.
   - Avoid building all 66 `DBHTreeImages` bundles twice at startup.
   - Skip redundant `config().setValue("HideDisconnected*", false)` disk flushes in `MainFrame::buildMainMenu()` when values are already `false`.
3. **DataGrid hot-path paint & selection traversal** (PR #901 — Merged)
   - Cache `gridShowMultilineText`, resolved theme colors, and virtual `ResultsetColumnDef::isBlob()` instead of calling `config().get()`, linear `"Default Style"` lookup, and `dynamic_cast<BlobColumnDef*>` on every cell paint.
   - Replace full-grid `O(rows × cols)` scans in `DataGrid::OnTimer` (auto-sum) and `copyToClipboard*` with direct selection-geometry traversal (`GetSelectionBlockTopLeft/BottomRight`, `GetSelectedRows/Cols/Cells`).
4. **SQL Editor typing & `StatsOutputCtrl` logging responsiveness** (PR #902 — Merged)
   - Debounce and viewport-bound `ExecuteSqlFrame::highlightOccurrences()` (skipping unchanged words/clears and configuring indicator style once).
   - Replace per-keystroke `::wxSafeYield()` in `OnSqlEditCharAdded()` with Scintilla `Colourise()`.
   - Call `SetUndoCollection(false)` on `StatsOutputCtrl` and `TextControl`/`LogTextControl` to stop unbounded undo-buffer growth during large scripts, and throttle `flushLogView()` (skipping hidden tabs).
5. **Template conditional short-circuiting & HTML render caching** (PR #903 — Merged)
   - Evaluate `{%if%}`, `{%ifeq%}`, and `{%ifcontains%}` conditions before expanding untaken branches in `TemplateProcessor`.
   - Statically cache Base64-encoded SVG data URIs in `PrintableHtmlWindow::embedSvgIconsInHtml()` and replace redundant full-HTML `.Lower()`/`Replace()` passes.

---

## Tier 2 — High-Impact Core Improvements (Completed)

6. **Eliminate N+1 metadata SQL queries** (PR #904 — Merged)
   - Fetch `rdb$fields` + `rdb$character_sets` datatype columns directly inside `Relation::loadChildren()` and `Procedure::loadChildren()` instead of issuing 1 `RDB$FIELDS` query per column/parameter on tree expansion.
   - Collapse `Table::loadForeignKeys()` (`1 + K` queries) into a single joined SQL query.
   - Replace `Relation::getRebuildSql()`'s all-tables FK scan with a single SQL query filtering `r2.rdb$relation_name = ?`.
   - Fetch `rdb$relation_name` during `Database::loadTriggerCollections()` to avoid loading every DML trigger on `DROP TABLE`/`DROP VIEW`.
   - Decouple `MON$TRANSACTIONS` from `FbCppDatabase::getInfo()` so scalar DB-info callers do not pay for a transaction + monitoring snapshot.
   - Deduplicate `Indices::load()` / `UsrIndices::load()` and merge user/system scans during `Database::loadCollections()`.
7. **Reuse `MetadataLoader` prepared statements across transactions** (PR #905 — Merged)
   - Keep attachment-owned prepared statements cached across `MetadataLoader::transactionCommit()` (rebinding the active transaction) with an O(1) LRU index and higher cache cap (24–32).
8. **Eliminate O(N²) scaling in `MetadataCollection<T>`, `Subject`, and `DBHTreeControl`** (PR #906 — Merged)
   - Add a hash-map index to `MetadataCollection<T>` for O(1) `findByName()` and O(N) `setItems()` refreshes.
   - Observe `DBHTreeConfigCache` once on `DBHTreeControl` (or index `Subject::observersM`) and avoid running `acceptVisitor()`/`update()` twice per inserted child node.
   - Debounce main-tree live search (`OnSearchTextChange`) and avoid synchronous metadata SQL queries while typing.
9. **Native DataGrid binary sorting, sampled auto-fit, & faster SQL parsing/autocomplete** (PR #907 — Merged)
   - Add virtual binary `compareValues()` to `ResultsetColumnDef` subclasses and run large sorts on the background worker thread.
   - Sample `AutoSizeColumns`/`AutoSizeRows` on visible/first rows and avoid redundant `ForceRefresh()` / `OnIdle` fetch polling.
   - Keep autocomplete identifiers pre-sorted instead of splitting/sorting/re-joining on every keystroke.
   - Single-pass UTF-8 `MultiStatement` / `SqlTokenizer` scanning without redundant 5× tokenization or `O(M × N)` UTF-8 iterator subtraction.

---

## Tier 3 — Larger Architectural Wins (Planned)

10. **Chunked/packed `DataGridRowBuffer` & lazy BLOB previews** — reduce per-row heap allocations (5–15 → chunked blocks + bitsets + 1-byte booleans), use hex lookup tables for OCTETS/BLOBs, and support lazy/viewport BLOB preview loading.
11. **Persistent SQL worker thread for multi-statement scripts** — avoid spawning 2 OS threads + 2 nested event loops + 4 `UpdateWindowUI` passes per statement, and cache `rdb$relation_id -> relation_name` in `collectTableActivity()`.
12. **Unified indexed `StatementHistory` storage** — replace one-file-per-statement + per-item `wxYield()` + O(N) delete renames with an indexed store supporting per-DB filtering (#776).
