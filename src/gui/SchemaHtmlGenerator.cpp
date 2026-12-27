/*
  Copyright (c) 2004-2026 FlameRobin Development Team

  Permission is hereby granted, free of charge, to any person obtaining
  a copy of this software and associated documentation files (the
  "Software"), to deal in the Software without restriction, including
  without limitation the rights to use, copy, modify, merge, publish,
  distribute, sublicense, and/or sell copies of the Software, and to
  permit persons to whom the Software is furnished to do so, subject to
  the following conditions:

  The above copyright notice and this permission notice shall be included
  in all copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
  EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
  MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
  IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
  CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
  TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
  SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

#include "gui/SchemaHtmlGenerator.h"

namespace fr
{

// The page is self contained on purpose: it holds the schema of the database,
// so it loads nothing from the network and needs no library.
// (Two literals around the JSON; MSVC limits the length of a single one.)
static const char* const pageStart = R"HTML(<!DOCTYPE html>
<html id="viz-html">
<head>
<meta charset="UTF-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'">
<title>Schema Visualization</title>
<style>
  :root { --bg:#f8fafc; --panel:rgba(255,255,255,.96); --border:#e2e8f0; --text:#0f172a;
          --soft:#334155; --muted:#94a3b8; --head:#f1f5f9; --hover:#f8fafc; --pk:#d97706;
          --dot:rgba(100,116,139,.25); --line:rgba(100,116,139,.35); }
  body.dark { --bg:#0c101b; --panel:rgba(22,27,38,.96); --border:rgba(255,255,255,.1); --text:#f3f4f6;
          --soft:#d1d5db; --muted:#6b7280; --head:#111827; --hover:rgba(255,255,255,.05); --pk:#facc15;
          --dot:rgba(255,255,255,.08); --line:rgba(156,163,175,.35); }
  html#viz-html, body#viz-body { margin:0 !important; padding:0 !important; width:100%; height:100%;
          overflow:hidden !important; user-select:none !important;
          background:var(--bg) !important; color:var(--text) !important;
          font:12px/normal system-ui, -apple-system, "Segoe UI", Roboto, Arial, sans-serif !important; }
  #canvas { position:absolute; inset:0; cursor:grab;
          background-image:radial-gradient(var(--dot) 1.5px, transparent 1.5px); background-size:24px 24px; }
  #world { position:absolute; left:0; top:0; transform-origin:0 0; }
  #links { position:absolute; left:0; top:0; width:1px; height:1px; overflow:visible; }
  #links > path { fill:none; stroke:var(--line); stroke-width:1.5; }
  #links > path.on { stroke:#4f46e5; stroke-width:3.5; }
  #links.dim > path:not(.on) { opacity:.2; }
  .card { position:absolute; width:260px; box-sizing:border-box; border:1px solid var(--border);
          border-radius:14px; background:var(--panel); box-shadow:0 10px 25px rgba(0,0,0,.18); }
  #world.dim .card { opacity:.4; }
  #world.dim .card.on { opacity:1; border-color:#6366f1; box-shadow:0 8px 32px rgba(79,70,229,.3); }
  .title { height:45px; box-sizing:border-box; display:flex; align-items:center; justify-content:space-between;
          padding:0 16px; border-bottom:1px solid var(--border); border-radius:13px 13px 0 0;
          background:var(--head); font-weight:700; letter-spacing:.04em; cursor:move; }
  .columns { padding:8px 0; }
  .col { height:30px; display:flex; align-items:center; gap:8px; padding:0 16px; }
  .col:hover { background:var(--hover); }
  .icon { width:12px; flex:none; text-align:center; }
  .name, .title span { overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
  .name { flex:1; color:var(--soft); }
  .col.pk .name { color:var(--pk); font-weight:600; }
  .type { flex:none; margin-left:8px; font-size:10px; color:var(--muted); }
  .bar { position:absolute; top:16px; display:flex; align-items:center; gap:12px; padding:8px 14px;
          background:var(--panel); border:1px solid var(--border); border-radius:12px;
          box-shadow:0 10px 25px rgba(0,0,0,.18); }
  #about { left:16px; font-size:13px; }
  #about b { color:#6366f1; letter-spacing:.04em; }
  #count { color:var(--muted); font-size:11px; }
  #tools { right:16px; }
  input { width:230px; padding:6px 10px; font:inherit; font-size:13px; color:var(--text);
          background:transparent; border:1px solid var(--border); border-radius:8px; outline:none; }
  input:focus { border-color:#6366f1; }
  button { min-width:28px; padding:4px 8px; font:inherit; font-size:15px; color:var(--soft);
          background:transparent; border:0; border-radius:6px; cursor:pointer; }
  button:hover { background:var(--hover); }
</style>
</head>
<body id="viz-body">
<div id="canvas"><div id="world"><svg id="links"></svg></div></div>
<div class="bar" id="about"><b>SCHEMA VISUALIZER</b><span id="dbname"></span><span id="count"></span></div>
<div class="bar" id="tools">
  <input id="search" type="text" placeholder="Search tables or columns...">
  <button id="zoomin" title="Zoom In">+</button>
  <button id="zoomout" title="Zoom Out">&#8722;</button>
  <button id="reset" title="Reset View">&#8635;</button>
</div>
<script>
const dbSchema = )HTML";

static const char* const pageEnd = R"HTML(;

const cardWidth = 260, rowHeight = 30, firstRow = 46 + 8;
const byId = id => document.getElementById(id);
const canvas = byId('canvas'), world = byId('world'), links = byId('links');
const tables = new Map(dbSchema.tables.map(t => [t.name, t]));
const cards = new Map();
let zoom = 1, pan = { x: 0, y: 0 }, positions = {}, drag = null;

function element(tag, className, text) {
    const e = document.createElement(tag);
    if (className) e.className = className;
    if (text !== undefined) e.textContent = text;
    return e;
}

function initialPositions() {
    const perRow = Math.max(3, Math.ceil(Math.sqrt(dbSchema.tables.length)));
    const pos = {};
    let y = 100, tallest = 0;
    dbSchema.tables.forEach((t, i) => {
        if (i > 0 && i % perRow === 0) {
            y += tallest + 100;
            tallest = 0;
        }
        pos[t.name] = { x: (i % perRow) * (cardWidth + 140) + 100, y };
        // title, padding and border of a card, then its columns
        tallest = Math.max(tallest, firstRow + 10 + t.columns.length * rowHeight);
    });
    return pos;
}

links.innerHTML =
    '<defs><marker id="arrow" viewBox="0 0 10 10" refX="6" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">' +
    '<path d="M 0 1.5 L 8 5 L 0 8.5 z" fill="#4f46e5"/></marker>' +
    '<marker id="dot" viewBox="0 0 10 10" refX="5" refY="5" markerWidth="6" markerHeight="6">' +
    '<circle cx="5" cy="5" r="3" fill="#3b82f6"/></marker></defs>';

// one path for each column of each foreign key
const connections = [];
dbSchema.tables.forEach(table => (table.foreignKeys || []).forEach(fk => {
    const ref = tables.get(fk.refTable);
    const refCols = fk.refColumns || [];
    if (!ref) return;
    (fk.columns || []).forEach((column, i) => {
        if (i >= refCols.length) return;
        const from = table.columns.findIndex(c => c.name === column);
        const to = ref.columns.findIndex(c => c.name === refCols[i]);
        if (from < 0 || to < 0) return;
        const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        path.setAttribute('marker-start', 'url(#dot)');
        path.setAttribute('marker-end', 'url(#arrow)');
        links.appendChild(path);
        connections.push({ path, from, to, src: table.name, ref: ref.name });
    });
}));

function drawLinks() {
    connections.forEach(c => {
        const src = positions[c.src], ref = positions[c.ref];
        const y1 = src.y + firstRow + c.from * rowHeight + rowHeight / 2;
        const y2 = ref.y + firstRow + c.to * rowHeight + rowHeight / 2;
        if (src.x + cardWidth <= ref.x) {
            const x1 = src.x + cardWidth, x2 = ref.x;
            const bend = Math.max(40, (x2 - x1) * 0.6);
            c.path.setAttribute('d', `M ${x1} ${y1} C ${x1 + bend} ${y1}, ${x2 - bend} ${y2}, ${x2} ${y2}`);
        } else if (ref.x + cardWidth <= src.x) {
            const x1 = src.x, x2 = ref.x + cardWidth;
            const bend = Math.max(40, (x1 - x2) * 0.6);
            c.path.setAttribute('d', `M ${x1} ${y1} C ${x1 - bend} ${y1}, ${x2 + bend} ${y2}, ${x2} ${y2}`);
        } else {
            // Self-referencing FK or cards aligned in the same column: bow out on the right
            const x1 = src.x + cardWidth, x2 = ref.x + cardWidth;
            const ctrlX = Math.max(x1, x2) + Math.max(48, Math.min(120, Math.abs(y2 - y1) * 0.35 + 48));
            c.path.setAttribute('d', `M ${x1} ${y1} C ${ctrlX} ${y1}, ${ctrlX} ${y2}, ${x2} ${y2}`);
        }
    });
}

function placeCards() {
    cards.forEach((card, name) => {
        card.style.left = positions[name].x + 'px';
        card.style.top = positions[name].y + 'px';
    });
    drawLinks();
}

function applyView() {
    world.style.transform = `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`;
}

function highlight(name) {
    world.classList.toggle('dim', name !== null);
    links.classList.toggle('dim', name !== null);
    cards.forEach((card, n) => card.classList.toggle('on', n === name));
    connections.forEach(c => c.path.classList.toggle('on', c.src === name || c.ref === name));
}

dbSchema.tables.forEach(table => {
    const card = element('div', 'card');
    const title = element('div', 'title');
    title.append(element('span', '', table.name), element('span', '', '\u2261'));
    title.addEventListener('mousedown', e => {
        if (e.button !== 0) return;
        e.stopPropagation();
        const pos = positions[table.name];
        drag = { name: table.name, x: e.clientX / zoom - pos.x, y: e.clientY / zoom - pos.y };
    });
    const columns = element('div', 'columns');
    table.columns.forEach(col => {
        const row = element('div', col.pk ? 'col pk' : 'col');
        const icon = element('span', 'icon', col.pk ? '\u26BF' : (col.fk ? '\u26AD' : ''));
        icon.style.color = col.pk ? '#eab308' : '#3b82f6';
        row.append(icon, element('span', 'name', col.name),
                   element('span', 'type', col.type.toLowerCase()));
        columns.appendChild(row);
    });
    card.append(title, columns);
    card.addEventListener('mouseenter', () => highlight(table.name));
    card.addEventListener('mouseleave', () => highlight(null));
    cards.set(table.name, card);
    world.appendChild(card);
});

// cards are children of the canvas too: dragging inside one pans, as before
canvas.addEventListener('mousedown', e => {
    if (e.button === 0) drag = { name: null, x: e.clientX - pan.x, y: e.clientY - pan.y };
});
document.addEventListener('mousemove', e => {
    if (!drag) return;
    if (drag.name === null) {
        pan = { x: e.clientX - drag.x, y: e.clientY - drag.y };
        applyView();
    } else {
        positions[drag.name] = { x: e.clientX / zoom - drag.x, y: e.clientY / zoom - drag.y };
        placeCards();
    }
});
document.addEventListener('mouseup', () => { drag = null; });
document.documentElement.addEventListener('mouseleave', () => { drag = null; });
canvas.addEventListener('wheel', e => {
    e.preventDefault();
    const rect = canvas.getBoundingClientRect();
    const mx = e.clientX - rect.left, my = e.clientY - rect.top;
    const next = Math.min(3, Math.max(0.2, zoom * (e.deltaY < 0 ? 1.1 : 1 / 1.1)));
    pan = { x: mx - (mx - pan.x) * (next / zoom), y: my - (my - pan.y) * (next / zoom) };
    zoom = next;
    applyView();
}, { passive: false });

byId('zoomin').onclick = () => { zoom = Math.min(3, zoom + 0.1); applyView(); };
byId('zoomout').onclick = () => { zoom = Math.max(0.2, zoom - 0.1); applyView(); };
byId('reset').onclick = () => {
    zoom = 1; pan = { x: 0, y: 0 }; positions = initialPositions(); applyView(); placeCards();
};
byId('search').addEventListener('input', e => {
    const s = e.target.value.trim().toLowerCase();
    const visible = new Set();
    dbSchema.tables.forEach(t => {
        const found = !s || t.name.toLowerCase().includes(s) ||
            t.columns.some(c => c.name.toLowerCase().includes(s));
        cards.get(t.name).style.display = found ? '' : 'none';
        if (found) visible.add(t.name);
    });
    connections.forEach(c => {
        c.path.style.display = (visible.has(c.src) && visible.has(c.ref)) ? '' : 'none';
    });
    byId('count').textContent = s
        ? `${visible.size} / ${dbSchema.tables.length} tables`
        : `${dbSchema.tables.length} tables`;
});

document.body.classList.toggle('dark', !!dbSchema.isDark);
byId('dbname').textContent = dbSchema.databaseName;
byId('count').textContent = dbSchema.tables.length + ' tables';
positions = initialPositions();
placeCards();
</script>
</body>
</html>
)HTML";

wxString getSchemaHtmlTemplate(const wxString& schemaJson)
{
    // Escape "<" so a name cannot end the <script> element, plus U+2028/U+2029
    // line separators for older embedded JS engines.
    wxString json(schemaJson);
    json.Replace("<", "\\u003c");
    json.Replace(wxString::FromUTF8("\xE2\x80\xA8"), "\\u2028");
    json.Replace(wxString::FromUTF8("\xE2\x80\xA9"), "\\u2029");
    return wxString::FromUTF8(pageStart) + json + wxString::FromUTF8(pageEnd);
}

} // namespace fr
