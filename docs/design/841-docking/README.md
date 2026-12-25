# Dockable windows (discussion #841)

Wireframes of the layouts discussed in
https://github.com/mariuz/flamerobin/discussions/841.

| | Layout | State |
|---|---|---|
| A | [Separate windows](wireframe-a-separate.png): every tool is its own window | Today, stays the default |
| B | [SQL editors as tabs](wireframe-b-sql-tabs.png): the tree docked on the left, SQL editors as tabs in the main window | First step, optional |
| C | [Everything dockable](wireframe-c-ide.png): panes can be moved, stacked or floated, like an IDE | Second step, optional |

## First step: SQL editors as tabs

Screenshots of the implementation, taken on Linux (GTK) with the window
contents only:

- [SQL editors as tabs](screenshot-sql-tabs.png), with the editor's menus
  while a tab has the focus
- [The tree has the focus](screenshot-tree-focus.png), with the main menus
- [The preference](screenshot-preference.png) under General, now a choice
  of the window layout
- [Separate windows](screenshot-separate-windows.png), unchanged when the
  preference is off

## Second step: dockable panes

Preferences > General > Window layout > "Dockable panes, like an IDE", then
restart FlameRobin. It builds on the first step:

- The tree can be moved to any side of the main window or floated, also on
  another monitor. It can't be closed, so the main menus stay reachable.
- Property pages open in a pane instead of a separate window: one pane for
  each database, with the pages as tabs. A pane can be moved, stacked with
  others, floated or closed. A new pane opens where the last one was.
- SQL editors are tabs, as in the first step. The tabs can be dragged to
  show editors side by side, and an editor can move to its own window and
  back (right-click on its tab, or View > "Move to separate window").
- The layout is saved when FlameRobin closes. View > "Reset window layout"
  goes back to the layout of the screenshot below.

Screenshots, taken on Linux (GTK) with the window contents only:

- [Dockable panes](screenshot-dockable.png): the tree on the left, an SQL
  editor in the middle, property pages on the right
- [Panes moved](screenshot-dockable-moved.png): the property pages docked
  at the bottom and the tree floating. The floating window was captured
  separately and drawn over the main window, with a drawn title bar.
- [An SQL editor in its own window](screenshot-editor-own-window.png)

## Wireframes

The images are drawn by `draw-wireframes.py` (Python with Pillow):

    python3 draw-wireframes.py <output folder>
