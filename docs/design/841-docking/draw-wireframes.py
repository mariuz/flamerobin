from PIL import Image, ImageDraw, ImageFont
import sys
OUT = sys.argv[1]
F = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
FB = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
FM = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
def font(s, b=False, m=False): return ImageFont.truetype(FM if m else (FB if b else F), s)
INK = (60, 64, 72); LINE = (150, 155, 165); FILL = (246, 247, 249); BG = (255, 255, 255)
BAR = (228, 231, 236); ACC = (37, 99, 235); ACCL = (219, 234, 254); MUT = (120, 125, 135)
W, H = 1200, 720

class Pic:
    def __init__(self, title, subtitle):
        self.im = Image.new("RGB", (W, H), BG); self.d = ImageDraw.Draw(self.im)
        self.d.text((32, 22), title, font=font(26, True), fill=INK)
        self.d.text((32, 58), subtitle, font=font(15), fill=MUT)
    def box(self, x, y, w, h, fill=FILL, out=LINE, wd=1, r=4):
        self.d.rounded_rectangle((x, y, x + w, y + h), r, fill=fill, outline=out, width=wd)
    def text(self, x, y, s, size=13, b=False, c=INK, m=False):
        self.d.text((x, y), s, font=font(size, b, m), fill=c)
    def window(self, x, y, w, h, title, menus=None, shadow=True):
        if shadow: self.d.rounded_rectangle((x + 5, y + 6, x + w + 5, y + h + 6), 8, fill=(225, 227, 232))
        self.box(x, y, w, h, BG, INK, 2, 8)
        self.d.rounded_rectangle((x, y, x + w, y + 28), 8, fill=BAR, outline=INK, width=2)
        self.d.rectangle((x + 2, y + 20, x + w - 2, y + 27), fill=BAR)
        self.d.line((x, y + 28, x + w, y + 28), fill=INK, width=2)
        for i, c in enumerate([(237, 106, 94), (245, 191, 79), (97, 197, 84)]):
            self.d.ellipse((x + 10 + i * 18, y + 9, x + 21 + i * 18, y + 20), fill=c)
        self.text(x + 70, y + 6, title, 13, True)
        top = y + 29
        if menus:
            self.d.rectangle((x + 2, top, x + w - 2, top + 22), fill=FILL)
            cx = x + 10
            for mname in menus:
                self.text(cx, top + 4, mname, 12); cx += font(12).getlength(mname) + 16
            self.d.line((x + 2, top + 22, x + w - 2, top + 22), fill=LINE)
            top += 23
        return top
    def toolbar(self, x, y, w, n=8):
        self.d.rectangle((x, y, x + w, y + 26), fill=BG); self.d.line((x, y + 26, x + w, y + 26), fill=LINE)
        for i in range(n): self.box(x + 8 + i * 28, y + 4, 20, 18, FILL, LINE, 1, 3)
        return y + 27
    def tree(self, x, y, w, h):
        self.box(x, y, w, h, BG, LINE)
        rows = [(0, "Servers", 1), (1, "Localhost", 1), (2, "employee.fdb", 1), (3, "Tables (10)", 1),
                (4, "COUNTRY", 0), (4, "CUSTOMER", 0), (4, "EMPLOYEE", 0), (3, "Views (1)", 0),
                (3, "Procedures (10)", 0), (3, "Triggers (4)", 0), (2, "test.fdb", 0)]
        for i, (lvl, s, op) in enumerate(rows):
            yy = y + 8 + i * 21
            if yy > y + h - 18: break
            xx = x + 8 + lvl * 14
            self.text(xx, yy, ("v " if op else "> ") if lvl < 4 else "  ", 11, c=MUT)
            self.box(xx + 14, yy + 2, 11, 11, ACCL if lvl == 2 else FILL, LINE, 1, 2)
            self.text(xx + 30, yy, s, 12)
    def tabs(self, x, y, w, names, active=0, close=True):
        self.d.line((x, y + 26, x + w, y + 26), fill=LINE)
        cx = x + 4
        for i, n in enumerate(names):
            tw = font(12, i == active).getlength(n) + (40 if close else 22)
            on = i == active
            self.d.rounded_rectangle((cx, y + 3, cx + tw, y + 27), 4, fill=BG if on else BAR, outline=ACC if on else LINE, width=2 if on else 1)
            if on: self.d.rectangle((cx + 2, y + 24, cx + tw - 2, y + 28), fill=BG)
            self.text(cx + 10, y + 8, n, 12, on, INK if on else MUT)
            if close: self.text(cx + tw - 17, y + 7, "x", 12, c=MUT)
            cx += tw + 3
        return y + 28
    def sql(self, x, y, w, h):
        self.box(x, y, w, h, BG, LINE)
        for i, s in enumerate(["SELECT e.FIRST_NAME, e.LAST_NAME, d.DEPARTMENT", "  FROM EMPLOYEE e", "  JOIN DEPARTMENT d ON d.DEPT_NO = e.DEPT_NO", " WHERE e.SALARY > 50000;"]):
            if y + 8 + i * 19 > y + h - 16: break
            self.text(x + 8, y + 8 + i * 19, "%2d" % (i + 1), 11, c=LINE, m=True); self.text(x + 34, y + 8 + i * 19, s, 12, m=True)
    def grid(self, x, y, w, h, cols=4, names=("FIRST_NAME", "LAST_NAME", "DEPARTMENT", "SALARY")):
        self.box(x, y, w, h, BG, LINE)
        cw = w / cols
        self.d.rectangle((x + 1, y + 1, x + w - 1, y + 20), fill=BAR)
        for r in range(1, int(h / 20)):
            self.d.line((x, y + 20 * r, x + w, y + 20 * r), fill=(232, 234, 238))
        for c in range(1, cols): self.d.line((x + c * cw, y, x + c * cw, y + h), fill=(225, 227, 232))
        for c, n in enumerate(list(names)[:cols]): self.text(x + c * cw + 6, y + 3, n, 11, True)
    def status(self, x, y, w, s):
        self.d.rectangle((x + 2, y, x + w - 2, y + 22), fill=FILL); self.d.line((x + 2, y, x + w - 2, y), fill=LINE)
        self.text(x + 8, y + 4, s, 11, c=MUT)
    def note(self, x, y, s, w=260):
        lines = s.split("\n"); h = 14 + 18 * len(lines)
        self.box(x, y, w, h, (255, 251, 235), (217, 119, 6), 1, 6)
        for i, l in enumerate(lines): self.text(x + 10, y + 7 + i * 18, l, 12, c=(120, 53, 15))
    def arrow(self, x1, y1, x2, y2):
        self.d.line((x1, y1, x2, y2), fill=(217, 119, 6), width=2); self.d.ellipse((x2 - 4, y2 - 4, x2 + 4, y2 + 4), fill=(217, 119, 6))
    def save(self, name): self.im.save(f"{OUT}/{name}")

SQLM = ["File", "Edit", "View", "History", "Statement", "Grid"]
MAINM = ["Database", "Edit", "View", "Server", "Object", "Help"]

# A: today
p = Pic("A. Today: separate windows", "Every tool is its own top-level window. Good for several monitors; many windows to arrange on one screen.")
t = p.window(32, 100, 270, 560, "FlameRobin", MAINM[:4]); p.tree(40, t + 6, 254, 560 - (t - 100) - 14)
t = p.window(330, 120, 560, 400, "SELECT e.FIRST_NAME… (employee)", SQLM); t = p.toolbar(332, t, 556)
p.sql(340, t + 6, 540, 120); p.tabs(340, t + 132, 540, ["Statistics", "Data", "Query Plan"], 1, False); p.grid(340, t + 162, 540, 150); p.status(330, 498, 560, "Rows fetched: 42      Transaction started")
t = p.window(620, 300, 540, 380, "EMPLOYEE (employee)", ["Properties"]); p.tabs(628, t + 4, 524, ["Summary", "Constraints", "Indices", "DDL"], 0); p.grid(628, t + 40, 524, 280, 4, ("Field", "Type", "Null", "Default"))
p.note(910, 120, "Each window has its own\nmenu, toolbar and status bar,\nand remembers its own\nposition and size.", 250)
p.save("wireframe-a-separate.png")

# B: step 1
p = Pic("B. First step: SQL editors as tabs (optional)", "The tree is docked on the left, SQL editors open as tabs. Off by default; separate windows stay available.")
t = p.window(32, 100, 1136, 590, "FlameRobin", SQLM, shadow=False)
p.text(46, t + 6, "Databases", 12, True); p.tree(40, t + 26, 250, 590 - (t - 100) - 34)
p.d.line((296, t + 2, 296, 688), fill=LINE, width=2)
y = p.tabs(302, t + 2, 860, ["employee: SELECT…", "test: Script.sql*", "employee: Editing trigger"], 0)
y = p.toolbar(302, y, 860); p.sql(310, y + 6, 846, 160)
p.tabs(310, y + 172, 846, ["Statistics", "Data", "Query Plan"], 1, False); p.grid(310, y + 202, 846, 200)
p.status(298, 666, 868, "Rows fetched: 42      Transaction started (Concurrency)")
p.note(820, 96, "The menu bar follows the focus:\ntree -> main menus,\nSQL tab -> that editor's menus.", 300)
p.arrow(820, 120, 600, 141)
p.note(64, 560, "Drag the divider to resize;\nthe tree can be hidden.", 220)
p.save("wireframe-b-sql-tabs.png")

# C: full IDE
p = Pic("C. Later: everything dockable", "Like an IDE: panes can be moved, stacked, floated or moved to another monitor. Layout is saved.")
t = p.window(32, 100, 1136, 590, "FlameRobin", ["Database", "Edit", "View", "Statement", "Grid", "Window", "Help"], shadow=False)
p.text(46, t + 6, "Databases", 12, True); p.tree(40, t + 26, 230, 300)
p.text(46, t + 336, "Search", 12, True); p.box(40, t + 356, 230, 26, BG, LINE); p.text(48, t + 361, "employee", 12, c=MUT)
p.d.line((276, t + 2, 276, 688), fill=LINE, width=2)
y = p.tabs(282, t + 2, 600, ["SELECT…", "EMPLOYEE", "Backup"], 0); y = p.toolbar(282, y, 600, 7)
p.sql(290, y + 6, 586, 200)
p.d.line((282, y + 214, 882, y + 214), fill=LINE, width=2)
p.tabs(282, y + 218, 600, ["Data", "Statistics", "Plan", "Log"], 0, False); p.grid(290, y + 250, 586, 150)
p.d.line((888, t + 2, 888, 688), fill=LINE, width=2)
p.tabs(894, t + 2, 270, ["Properties", "Events"], 0)
for i, (k, v) in enumerate([("Name", "EMPLOYEE"), ("Owner", "SYSDBA"), ("Fields", "11"), ("Rows", "42"), ("Created", "2026-12-01")]):
    p.text(902, t + 42 + i * 22, k, 12, c=MUT); p.text(990, t + 42 + i * 22, v, 12)
p.window(760, 470, 380, 190, "Event Monitor (floating)"); p.grid(770, 510, 360, 140, 2, ("Event", "Count"))
p.status(34, 666, 1132, "Connected: employee      Rows fetched: 42")
p.note(900, 300, "Window menu: reset layout,\nshow/hide panes, switch\nbetween tabs and windows.", 250)
p.save("wireframe-c-ide.png")
