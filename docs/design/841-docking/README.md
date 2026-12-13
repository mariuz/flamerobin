# Dockable windows (discussion #841)

Wireframes of the layouts discussed in
https://github.com/mariuz/flamerobin/discussions/841.

| | Layout | State |
|---|---|---|
| A | [Separate windows](wireframe-a-separate.png): every tool is its own window | Today, stays the default |
| B | [SQL editors as tabs](wireframe-b-sql-tabs.png): the tree docked on the left, SQL editors as tabs in the main window | First step, optional |
| C | [Everything dockable](wireframe-c-ide.png): panes can be moved, stacked or floated, like an IDE | Possible later step |

## First step: SQL editors as tabs

Screenshots of the implementation, taken on Linux (GTK) with the window
contents only:

- [SQL editors as tabs](screenshot-sql-tabs.png), with the editor's menus
  while a tab has the focus
- [The tree has the focus](screenshot-tree-focus.png), with the main menus
- [The preference](screenshot-preference.png) under General
- [Separate windows](screenshot-separate-windows.png), unchanged when the
  preference is off

## Wireframes

The images are drawn by `draw-wireframes.py` (Python with Pillow):

    python3 draw-wireframes.py <output folder>
