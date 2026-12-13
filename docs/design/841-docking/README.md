# Dockable windows (discussion #841)

Wireframes of the layouts discussed in
https://github.com/mariuz/flamerobin/discussions/841.

| | Layout | State |
|---|---|---|
| A | [Separate windows](wireframe-a-separate.png): every tool is its own window | Today, stays the default |
| B | [SQL editors as tabs](wireframe-b-sql-tabs.png): the tree docked on the left, SQL editors as tabs in the main window | First step, optional |
| C | [Everything dockable](wireframe-c-ide.png): panes can be moved, stacked or floated, like an IDE | Possible later step |

The images are drawn by `draw-wireframes.py` (Python with Pillow):

    python3 draw-wireframes.py <output folder>
