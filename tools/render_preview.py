#!/usr/bin/env python3
"""Render UI mockups for a LilyGO T-Display-S3 Grok Build status notifier.
All screen content is example data. This is a visual preview, not firmware.
"""
from pathlib import Path
import math, random
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs"
W, H = 320, 170
S = 4
FPS = 20
DURATION = 4
NF = FPS * DURATION

FONT = str(ROOT / "tools" / "fonts" / "SpaceGrotesk-Variable.ttf")
BG = (8, 9, 10)
WHITE = (244, 244, 241)
GREY = (166, 168, 174)
DIM = (112, 115, 122)
LINE = (39, 41, 45)
FACE = (24, 25, 28)

def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i+2], 16) for i in (0, 2, 4))

def mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(round(a[i] * (1-t) + b[i] * t) for i in range(3))

_fonts = {}
def font(size, weight=500):
    key = (size, weight)
    if key not in _fonts:
        f = ImageFont.truetype(FONT, size)
        f.set_variation_by_axes([weight])
        _fonts[key] = f
    return _fonts[key]

STATES = {
 "idle": dict(title="Idle", label="IDLE", accent=rgb("A9BED6"),
              desc="Calm eyes, slow blinks", still=0.10),
 "creating": dict(title="CREATING", label="CREATING", accent=rgb("6EA8FF"),
              name=["Sensor demo ·", "plan review"], repo="sensor-demo", time="00:03",
              desc="Eyes open as a loading ring turns", still=0.65),
 "running": dict(title="RUNNING", label="RUNNING", accent=rgb("45D9E8"),
              name=["Wallet demo ·", "QA round 2"], repo="wallet-demo", time="04:32",
              desc="Focused eyes read left to right", still=0.20),
 "waiting": dict(title="WAITING_FOR_BACKGROUND_WORK", label="WAITING", accent=rgb("F3C75B"),
              name=["Wallet demo ·", "integration tests"], repo="wallet-demo", time="08:17",
              desc="Narrowed eyes and thinking dots", still=0.30),
 "finished": dict(title="FINISHED", label="FINISHED", accent=rgb("78E6A5"),
              name=["Sensor demo ·", "UI review"], repo="sensor-demo", time="06:48",
              desc="Happy eyes and a short celebration", still=0.28),
 "error": dict(title="ERROR", label="ERROR", accent=rgb("FF5C62"),
              name=["Sensor demo ·", "build check"], repo="sensor-demo", time="02:11",
              desc="Worried eyes with a warning mark", still=0.30),
 "cancelled": dict(title="CANCELLED / EXPIRED", label="CANCELLED", accent=rgb("92949C"),
              name=["Wallet demo ·", "refactor docs"], repo="wallet-demo", time="01:05",
              desc="Sleepy closed eyes, muted grey", still=0.45),
 "overview": dict(title="Multi-agent overview", label="OVERVIEW", accent=rgb("E9E9E6"),
              desc="Four agents and their status at a glance", still=0.30),
}

def clamp(x, a=0.0, b=1.0):
    return max(a, min(b, x))

def smooth(x):
    x = clamp(x)
    return x*x*(3-2*x)

def blink(t, start, length=0.24):
    """1 = open, 0 = closed."""
    if start <= t <= start + length:
        p = (t-start)/length
        return 1 - max(0.0, math.sin(math.pi*p))**0.8
    return 1.0

class Canvas:
    def __init__(self):
        self.im = Image.new("RGB", (W*S, H*S), BG)
        self.d = ImageDraw.Draw(self.im)
        self.texts = []

    def rect(self, box, r=0, fill=None, outline=None, width=1):
        b = [round(v*S) for v in box]
        self.d.rounded_rectangle(b, radius=round(r*S), fill=fill, outline=outline,
                                 width=max(1, round(width*S)))

    def ellipse(self, box, fill=None, outline=None, width=1):
        self.d.ellipse([round(v*S) for v in box], fill=fill, outline=outline,
                       width=max(1, round(width*S)))

    def circle(self, x, y, r, fill=None, outline=None, width=1):
        self.ellipse((x-r, y-r, x+r, y+r), fill, outline, width)

    def line(self, pts, fill, width=1, rounded=True):
        p = [(x*S, y*S) for x, y in pts]
        self.d.line(p, fill=fill, width=max(1, round(width*S)), joint="curve")
        if rounded:
            for x, y in (pts[0], pts[-1]):
                self.circle(x, y, width/2, fill=fill)

    def arc(self, box, a0, a1, fill, width=1, rounded=True):
        self.d.arc([round(v*S) for v in box], a0, a1, fill=fill,
                   width=max(1, round(width*S)))
        if rounded:
            cx, cy = (box[0]+box[2])/2, (box[1]+box[3])/2
            rx, ry = (box[2]-box[0])/2-width/2, (box[3]-box[1])/2-width/2
            for a in (a0, a1):
                rad = math.radians(a)
                self.circle(cx+rx*math.cos(rad), cy+ry*math.sin(rad), width/2, fill)

    def text(self, x, y, s, size=12, fill=WHITE, weight=500, align="left"):
        assert size >= 12
        self.texts.append((x, y, s, size, fill, weight, align))

    def finish(self):
        im = self.im.resize((W, H), Image.Resampling.LANCZOS)
        d = ImageDraw.Draw(im)
        boxes = []
        for x, y, s, size, fill, weight, align in self.texts:
            f = font(size, weight)
            anchor = {"left": "lm", "center": "mm", "right": "rm"}[align]
            bb = d.textbbox((x, y), s, font=f, anchor=anchor)
            boxes.append((s, bb))
            d.text((x, y), s, font=f, fill=fill, anchor=anchor)
        for i, (s, b) in enumerate(boxes):
            if b[0] < 2 or b[1] < 2 or b[2] > W-2 or b[3] > H-2:
                raise ValueError(f"Text outside screen: {s} {b}")
            for s2, b2 in boxes[i+1:]:
                if b[0] < b2[2] and b2[0] < b[2] and b[1] < b2[3] and b2[1] < b[3]:
                    raise ValueError(f"Overlapping text: {s} {b} / {s2} {b2}")
        return im

def width(s, size=12, weight=500):
    return font(size, weight).getlength(s)

class FacePainter:
    """Draw facial features in a local coordinate system."""
    def __init__(self, c, cx, cy):
        self.c = c
        self.cx, self.cy = cx, cy

    def eye(self, dx, dy, w, h, color=WHITE, tilt=0, cut_top=0, cut_bottom=0, side=0):
        """Rounded vertical eye. cut_top > 0 lowers the inner corner (focused);
        cut_top < 0 lowers the outer corner (worried)."""
        size = 100
        m = Image.new("L", (size*S, size*S), 0)
        d = ImageDraw.Draw(m)
        cx = cy = size*S/2
        w = max(w, 2)
        h = max(h, 2.5)
        box = [cx-w*S/2, cy-h*S/2, cx+w*S/2, cy+h*S/2]
        d.rounded_rectangle(box, radius=min(w, h)*S*0.46, fill=255)
        if cut_top:
            # side=-1 left eye, +1 right eye
            # inner direction is towards center
            inner = -side
            L, R = cx-w*S, cx+w*S
            if cut_top > 0:
                def level(xx):
                    rel = (xx-cx)/(w*S/2)
                    return cy-h*S/2 + (cut_top*S) * (0.5 + 0.5*rel*inner)
            else:
                def level(xx):
                    rel = (xx-cx)/(w*S/2)
                    return cy-h*S/2 + (-cut_top*S) * (0.5 - 0.5*rel*inner)
            d.polygon([(L, 0), (R, 0), (R, level(R)), (L, level(L))], fill=0)
        if cut_bottom:
            yy = cy+h*S/2-cut_bottom*S
            d.rectangle([0, yy, size*S, size*S], fill=0)
        if tilt:
            m = m.rotate(-tilt, resample=Image.Resampling.BICUBIC)
        x = round((self.cx+dx-size/2)*S)
        y = round((self.cy+dy-size/2)*S)
        self.c.im.paste(Image.new("RGB", m.size, color), (x, y), m)

    def curve(self, dx, dy, w, depth, color=WHITE, thickness=5):
        pts = []
        for i in range(25):
            u = -1 + 2*i/24
            x = self.cx + dx + u*w/2
            y = self.cy + dy + depth*(1-u*u)
            pts.append((x, y))
        self.c.line(pts, color, thickness)

def sparkle(c, x, y, r, color):
    if r < 0.6:
        return
    pts = []
    for i in range(8):
        a = -math.pi/2 + i*math.pi/4
        rr = r if i % 2 == 0 else r*0.30
        pts.append(((x+rr*math.cos(a))*S, (y+rr*math.sin(a))*S))
    c.d.polygon(pts, fill=color)

def draw_face(c, state, t):
    cfg = STATES[state]
    a = cfg["accent"]
    p = t / DURATION
    cx, cy = 66, 83
    dx = dy = 0
    radius = 50

    if state == "idle":
        dy = 1.2*math.sin(2*math.pi*p)
    elif state == "running":
        dy = 0.7*math.sin(4*math.pi*p)
    elif state == "waiting":
        dx = 1.5*math.sin(2*math.pi*p)
        dy = -1.0 + math.sin(2*math.pi*p)
    elif state == "finished":
        if t < 1.8:
            dy = -abs(math.sin(math.pi*t/0.9))*7*math.sin(math.pi*min(t/1.8, 1))**0.35
        else:
            dy = 0.8*math.sin(2*math.pi*(t-1.8)/2.2)
    elif state == "error":
        if 0.15 < t < 0.75:
            q = (t-0.15)/0.6
            dx = math.sin(q*math.pi*6)*3*(1-q)
        dy = 1.0 + 0.7*math.sin(2*math.pi*p)
    elif state == "cancelled":
        dy = 2 + 1.5*math.sin(2*math.pi*p)

    x, y = cx+dx, cy+dy

    # Soft, subtle halo behind the avatar.
    halo = Image.new("L", (W, H), 0)
    hd = ImageDraw.Draw(halo)
    hd.ellipse((cx-47, cy-47, cx+47, cy+47), fill=55 if state != "cancelled" else 20)
    halo = halo.filter(ImageFilter.GaussianBlur(12)).resize((W*S, H*S), Image.Resampling.BILINEAR)
    c.im.paste(Image.new("RGB", c.im.size, a), (0, 0), halo)

    c.circle(x, y, radius, fill=mix(FACE, a, 0.07), outline=mix(BG, a, 0.55), width=1.5)

    f = FacePainter(c, x, y)

    if state == "idle":
        op = blink(t, 1.25, 0.65) * blink(t, 3.25, 0.45)
        glance = 0
        if 2.1 < t < 3.2:
            glance = 4*math.sin(math.pi*(t-2.1)/1.1)
        for side in (-1, 1):
            f.eye(side*16+glance, -1, 14, 32*op, WHITE, tilt=10)
    elif state == "creating":
        # Loading ring outside the head.
        start = -90 + 360*p*2
        box = (x-55, y-55, x+55, y+55)
        c.circle(x, y, 55, outline=mix(BG, a, 0.18), width=1.5)
        c.arc(box, start, start+100, a, width=2.5)
        c.arc(box, start+180, start+225, mix(BG, a, 0.55), width=2.5)
        if t < 1.15:
            op = 0.08 + 0.92*smooth((t-0.15)/1.0)
        elif t < 3.55:
            op = blink(t, 2.45, 0.25)
        else:
            op = 1 - 0.92*smooth((t-3.55)/0.4)
        look = 2.5*math.sin(2*math.pi*p)
        for side in (-1, 1):
            f.eye(side*16+look, -1, 14, 34*op, WHITE, tilt=10)
    elif state == "running":
        # Reading: sweep left to right, snap back, repeat.
        phase = (t % 1.6)/1.6 if t < 3.2 else (t-3.2)/0.8
        if t < 3.2:
            scan = -5 + 10*smooth(phase/0.78) if phase < 0.78 else 5 - 10*smooth((phase-0.78)/0.22)
            row = -2 if t < 1.6 else 1
        else:
            scan = -5
            row = 1 - 3*smooth(phase)
        op = blink(t, 3.35, 0.24)
        for side in (-1, 1):
            f.eye(side*16+scan, row, 16, 23*op, WHITE,
                  cut_top=7*op, side=side)
    elif state == "waiting":
        glance = 3 + 2*math.sin(2*math.pi*p)
        op = blink(t, 2.7, 0.28)
        f.eye(-15+glance, -5, 20, 12*op, WHITE, tilt=-8)
        f.eye(17+glance, -7, 20, 9*op, WHITE, tilt=-8)
        f.curve(3, 18, 13, 0, mix(FACE, WHITE, 0.65), 3)
        # Thinking dots above and to the right of the face.
        bx, by = 100, 39
        c.circle(88, 48, 2.0, fill=mix(BG, a, .6))
        c.rect((91, 27, 124, 45), r=9, fill=(30, 28, 22), outline=mix(BG, a, .7), width=1)
        for i in range(3):
            pulse = max(0, math.sin(2*math.pi*(t*1.0 - i*0.16))) ** 2
            c.circle(100+i*8, 36-1.5*pulse, 2.2, fill=mix(mix(BG,a,.3), a, pulse))
    elif state == "finished":
        for side in (-1, 1):
            f.curve(side*16, 3, 22, -12, mix(WHITE, a, 0.25), 6)
        f.curve(0, 17, 22, 9, a, 4)
        # Celebration burst fades out before the loop restarts.
        env = math.sin(math.pi*clamp(t/2.2)) if t < 2.2 else 0
        particles = [
            (-52, -35, 5.5, 0), (49, -39, 7, .3), (-55, 9, 3.5, .6),
            (55, -4, 4.5, .2), (-43, 40, 3.5, .8), (51, 32, 5, .5),
            (0, -57, 3, .4), (25, -54, 3, .7),
        ]
        for px, py, rr, delay in particles:
            tw = .65 + .35*math.sin(2*math.pi*(t*1.5+delay))**2
            spread = 1 + .08*smooth(t/2.2)
            sparkle(c, cx+px*spread, cy+py*spread, rr*env*tw, a)
        # Keep a small check mark after the burst.
        if t >= 2.0:
            k = smooth((t-2.0)/.25) * (1-smooth((t-3.6)/.35))
            if k > .05:
                c.circle(106, 43, 10, fill=mix(BG,a,k))
                c.line([(101,43),(105,47),(112,39)], mix(BG,(10,30,18),k), 2.2)
    elif state == "error":
        op = blink(t, 2.3, .3)
        for side in (-1, 1):
            f.eye(side*16, -2, 15, 27*op, mix(WHITE,a,.35), cut_top=-13*op, side=side)
        f.curve(0, 24, 22, -7, a, 3.5)
        pulse = .75 + .25*math.cos(2*math.pi*p*2)
        c.circle(106, 42, 11, fill=BG)
        c.circle(106, 42, 9.5, fill=mix(BG,a,pulse))
        c.line([(106,37.5),(106,43)], BG, 2.4)
        c.circle(106, 46.8, 1.2, fill=BG)
    elif state == "cancelled":
        col = (145, 147, 154)
        for side in (-1, 1):
            f.curve(side*16, 0, 21, 7, col, 4.5)
        c.line([(x-7,y+20),(x+7,y+20)], (113,115,122), 3)
        for i in range(2):
            q = (p + i*.5) % 1
            alpha = math.sin(math.pi*q)
            zx = 103 + q*10 + i*2
            zy = 44 - q*12
            zs = 4 + 2*q
            c.line([(zx-zs,zy-zs),(zx+zs,zy-zs),(zx-zs,zy+zs),(zx+zs,zy+zs)],
                   mix(BG,a,alpha), 1.8)

def format_elapsed(s):
    return s

def detail(state, t):
    cfg = STATES[state]
    a = cfg["accent"]
    c = Canvas()

    draw_face(c, state, t)

    # Header
    label = cfg["label"]
    if state == "cancelled" and t >= 2:
        # The second half illustrates EXPIRED; keep the same visual treatment.
        label = "EXPIRED"
    c.circle(13, 13, 3, fill=a)
    c.text(22, 13, label, 12, a, 600)

    if state == "idle":
        c.text(310, 13, "Grok Build", 12, GREY, 500, "right")
        c.text(137, 45, "Ready", 20, WHITE, 600)
        c.text(137, 70, "No active agents", 14, GREY, 500)
        c.text(137, 101, "12:57", 28, WHITE, 500)
        c.text(137, 125, "All caught up", 12, GREY, 500)
    else:
        pages = {"creating":"2", "running":"1", "waiting":"3", "error":"4",
                 "finished":"5", "cancelled":"6"}
        c.text(310, 13, f'{pages[state]}/6', 12, GREY, 500, "right")
        x = 137
        c.text(x, 43, cfg["name"][0], 18, WHITE, 600)
        c.text(x, 65, cfg["name"][1], 18, WHITE, 600)
        c.text(x, 91, "example/" + cfg["repo"], 13, GREY, 500)

        elapsed = cfg["time"]
        if state in ("creating", "running", "waiting"):
            base = int(elapsed[:2])*60 + int(elapsed[3:])
            total = base + int(t)
            elapsed = f"{total//60:02d}:{total%60:02d}"
        suffix = {"creating":"elapsed", "running":"elapsed", "waiting":"elapsed",
                  "finished":"total", "error":"stopped", "cancelled":"total"}[state]
        # Clock icon
        c.circle(x+5, 119, 5, outline=GREY, width=1.1)
        c.line([(x+5,116),(x+5,119),(x+7.5,120.5)], GREY, 1.1)
        c.text(x+15, 119, f"{elapsed}  {suffix}", 13, mix(WHITE,GREY,.25), 500)

    # Footer
    c.line([(10,142),(310,142)], LINE, 1, rounded=False)
    if state == "idle":
        c.text(10, 156, "0 active", 12, GREY, 500)
        c.text(310, 156, "Wed 30 Dec", 12, GREY, 500, "right")
    else:
        active = "3 active  ·  "
        c.text(10, 156, active, 12, GREY, 500)
        xx = 10 + width(active,12,500)
        c.text(xx+2, 156, "1 error", 12, STATES["error"]["accent"], 500)

        # Small activity/status indicator at bottom right.
        if state == "running":
            for i in range(5):
                hh = 4 + 9*(.5+.5*math.sin(2*math.pi*(t*1.5+i*.21)))
                bx = 280+i*6
                c.line([(bx,156-hh/2),(bx,156+hh/2)], a, 3)
        elif state == "creating":
            for i in range(3):
                pulse=.5+.5*math.sin(2*math.pi*(t-.16*i))
                c.circle(288+i*9,156,2.5,fill=mix(LINE,a,pulse))
        elif state == "waiting":
            c.text(310,156,"Background work",12,a,500,"right")
        elif state == "finished":
            c.text(310,156,"Completed",12,a,500,"right")
        elif state == "error":
            c.text(310,156,"Needs attention",12,a,500,"right")
        elif state == "cancelled":
            c.text(310,156,"Stopped",12,a,500,"right")

    return finish_checked(c, state)

def finish_checked(c, state):
    # Ensure right-column text stays within its column.
    for x,y,s,size,fill,weight,align in c.texts:
        if state != "overview" and align == "left" and x >= 120 and 25 < y < 140:
            if x + width(s,size,weight) > 313:
                raise ValueError(f"Right column overflow: {state}: {s} {x+width(s,size,weight)}")
        if state != "overview" and align == "right" and y > 142:
            if x - width(s,size,weight) < 125:
                raise ValueError(f"Footer overflow: {state}: {s}")
    return c.finish()

OVERVIEW = [
    ("running", "Wallet demo · QA round 2", "Running", "04:32"),
    ("creating", "Sensor demo · plan review", "Creating", "00:03"),
    ("waiting", "Wallet demo · tests", "Waiting", "08:17"),
    ("error", "Sensor demo · build check", "Error", "02:11"),
]

def overview(t):
    c = Canvas()
    c.text(10, 13, "Grok Build", 14, WHITE, 600)
    c.text(298, 13, "3 active · 1 error", 12, GREY, 500, "right")
    # Selection advances only to demonstrate navigation with the buttons.
    selected = int(t) % 4
    for i, (st, name, status, elapsed) in enumerate(OVERVIEW):
        y0 = 27+i*29
        a = STATES[st]["accent"]
        cy = y0+12.5
        if i == selected:
            c.rect((6,y0,314,y0+26),r=5,fill=(27,29,32),outline=(65,67,72),width=.75)
        else:
            c.rect((6,y0,314,y0+26),r=5,fill=(15,16,18))
        pulse = .65+.35*math.cos(2*math.pi*t/2)**2 if st != "error" else 1
        c.circle(18,cy,3.5,fill=mix(BG,a,pulse))
        c.text(28,cy,name,13,WHITE,500)
        c.text(202,cy,status,12,a,500)
        c.text(307,cy,elapsed,12,GREY,500,"right")
    # Rotation 1: buttons on the right. Top is B (GPIO14), bottom is A (GPIO0).
    c.text(316,12,"B",12,DIM,500,"right")
    c.text(316,158,"A",12,DIM,500,"right")
    return c.finish()

def render(state, t):
    return overview(t) if state == "overview" else detail(state,t)

def upscale(im, n=3):
    return im.resize((W*n,H*n),Image.Resampling.NEAREST)

FILES = {
 "idle":"01-idle.gif",
 "creating":"02-creating.gif",
 "running":"running.gif",
 "waiting":"04-waiting-for-background-work.gif",
 "finished":"05-finished.gif",
 "error":"06-error.gif",
 "cancelled":"07-cancelled-expired.gif",
 "overview":"overview.gif",
}

def save_gif(state):
    frames = [render(state,i/FPS) for i in range(NF)]
    # Build a stable palette from a montage to avoid flicker.
    sample = frames[::8]
    montage = Image.new("RGB",(W, H*len(sample)))
    for i, fr in enumerate(sample):
        montage.paste(fr,(0,i*H))
    pal = montage.quantize(colors=128,method=Image.Quantize.MEDIANCUT)
    indexed=[]
    for fr in frames:
        q = fr.quantize(palette=pal,dither=Image.Dither.NONE)
        indexed.append(upscale(q,3))
    path=OUT/FILES[state]
    indexed[0].save(path,save_all=True,append_images=indexed[1:],
                    duration=1000//FPS,loop=0,optimize=False,disposal=1)
    print(path, path.stat().st_size, flush=True)


def board(screen, k=3):
    """Simple top-down render of a black T-Display-S3 in landscape.
    Returns the image and left/top offsets of the display."""
    bw, bh = 364, 216
    im = Image.new("RGBA", (bw*k, bh*k), (0,0,0,0))
    d = ImageDraw.Draw(im)
    def B(box): return tuple(round(v*k) for v in box)
    def rr(box,r,fill=None,outline=None,w=1):
        d.rounded_rectangle(B(box),radius=round(r*k),fill=fill,outline=outline,
                            width=max(1,round(w*k)))

    rr((9,12,352,213),9,fill=(25,26,29),outline=(76,78,84),w=1.1)

    # USB-C on the right short edge, with B above it and A below it.
    rr((346,91,363,129),3,fill=(139,141,146),outline=(184,186,190),w=.7)
    rr((357,96,363,124),1,fill=(48,49,53))

    # Landscape rotation 1: GPIO14 (B) is the top button, BOOT/GPIO0 (A) is the bottom button.
    for by in (62, 154):
        rr((344,by-12,356,by+12),2,fill=(100,102,108),outline=(145,147,152),w=.6)
        rr((354,by-8,363,by+8),2,fill=(211,212,213))

    for hx in (18,336):
        for hy in (21,204):
            d.ellipse(B((hx-2.6,hy-2.6,hx+2.6,hy+2.6)),fill=(111,103,83))
            d.ellipse(B((hx-1.5,hy-1.5,hx+1.5,hy+1.5)),fill=(10,10,11))

    for i in range(24):
        px=40+i*12.5
        rr((px-2,15,px+2,21),.8,fill=(139,124,91))
        rr((px-2,204,px+2,210),.8,fill=(139,124,91))

    sx,sy=24,28
    rr((sx-6,sy-5,sx+W+6,sy+H+5),4,fill=(3,3,4),outline=(52,53,57),w=.7)
    im.paste(upscale(screen,k),(sx*k,sy*k))
    return im

def contact_sheet():
    # 2 columns x 4 rows keeps each 320x170 screen at an integer 3x.
    CW = 2400
    k=3
    margin=60
    top=190
    bw,bh=364*k,216*k
    gapx=(CW-2*margin-2*bw)
    label_h=94
    rowh=label_h+bh+54
    bottom=132
    CH=top+4*rowh+bottom
    sheet=Image.new("RGB",(CW,CH),(236,235,231))
    d=ImageDraw.Draw(sheet)

    d.text((margin,48),"Grok Build notifier",font=font(64,600),fill=(15,16,18))
    d.text((margin,128),"UI preview  ·  LilyGO T-Display-S3 v1.2  ·  320 × 170 landscape",
           font=font(28,450),fill=(83,84,89))
    badge="EXAMPLE DATA"
    bwid=width(badge,22,600)+40
    d.rounded_rectangle((CW-margin-bwid,65,CW-margin,113),radius=24,fill=(220,219,213))
    d.text((CW-margin-bwid/2,89),badge,font=font(22,600),fill=(50,51,55),anchor="mm")

    for i,state in enumerate(STATES):
        col,row=i%2,i//2
        x=margin+col*(bw+gapx)
        y=top+row*rowh
        cfg=STATES[state]
        title=cfg["title"]
        num=f"{i+1:02d}"
        d.text((x+12,y+30),num,font=font(25,500),fill=(130,130,132),anchor="lm")
        d.ellipse((x+60,y+21,x+78,y+39),fill=mix(cfg["accent"],(0,0,0),.18),
                  outline=mix(cfg["accent"],(0,0,0),.35),width=1)
        title_size=34
        d.text((x+94,y+29),title,font=font(title_size,600),fill=(19,20,22),anchor="lm")
        d.text((x+12,y+68),cfg["desc"],font=font(24,450),fill=(91,92,96),anchor="lm")

        fr=render(state,cfg["still"])
        bd=board(fr,k)
        by=y+label_h

        shadow=Image.new("RGBA",sheet.size,(0,0,0,0))
        sd=ImageDraw.Draw(shadow)
        sd.rounded_rectangle((x+9*k,by+12*k+12,x+360*k,by+213*k+12),
                             radius=9*k,fill=(0,0,0,55))
        shadow=shadow.filter(ImageFilter.GaussianBlur(16))
        sheet=Image.alpha_composite(sheet.convert("RGBA"),shadow)
        sheet.alpha_composite(bd,(x,by))
        sheet=sheet.convert("RGB")
        d=ImageDraw.Draw(sheet)

    fy=top+4*rowh-8
    d.line((margin,fy,CW-margin,fy),fill=(207,206,200),width=2)
    d.text((margin,fy+30),"Buttons on the right:  top B, open selected agent     bottom A, next agent / overview",
           font=font(27,500),fill=(45,46,50))
    d.text((margin,fy+73),"All agent names, timings and counts are illustrative. No microphone or speaker.",
           font=font(24,450),fill=(99,100,104))
    path=OUT/"contact-sheet.png"
    sheet.save(path,optimize=True)
    print(path,sheet.size,flush=True)

# Additional screens (v2)
NEW_STATES = {
 "resting": dict(title="Resting idle", accent=rgb("8C91C7"),
                 desc="Centered, peaceful and dim; no text", still=1.0),
 "api_unreachable": dict(title="API unreachable", accent=rgb("CE8AD0"),
                 desc="Dazed spiral eyes and orbiting stars", still=0.35),
 "no_wifi": dict(title="No Wi-Fi", accent=rgb("E5A574"),
                 desc="Avatar searches for a Wi-Fi network", still=1.0),
}
FILES.update({
 "resting":"09-resting-idle.gif",
 "api_unreachable":"10-api-unreachable.gif",
 "no_wifi":"11-no-wifi.gif",
})

def soft_glow(c, cx, cy, radius, color, strength, blur=13):
    halo=Image.new("L",(W,H),0)
    ImageDraw.Draw(halo).ellipse((cx-radius,cy-radius,cx+radius,cy+radius),
                                 fill=round(strength))
    halo=halo.filter(ImageFilter.GaussianBlur(blur))
    halo=halo.resize((W*S,H*S),Image.Resampling.BILINEAR)
    c.im.paste(Image.new("RGB",c.im.size,color),(0,0),halo)

def resting(t):
    c=Canvas()
    p=t/DURATION
    breath=(1-math.cos(2*math.pi*p))/2
    cx,cy=160,86
    r=55*(1+.025*breath)
    a=NEW_STATES["resting"]["accent"]

    soft_glow(c,cx,cy,r-3,(70,75,133),38+30*breath,blur=17)
    c.circle(cx,cy,r,fill=mix((17,18,23),a,.08+.025*breath),
             outline=mix(BG,a,.25+.12*breath),width=1.3)

    s=r/55
    f=FacePainter(c,cx,cy)
    eye=mix((113,117,153),(143,146,180),breath)
    for side in (-1,1):
        f.curve(side*18*s,-1+1.0*breath,23*s,8*s,eye,4.2*s)
    f.curve(0,23*s+1.0*breath,10*s,2.5*s,mix(BG,a,.48),2.4)

    # Small drawn sleep marks, kept dim and decorative.
    for i in range(2):
        q=(p+i*.5)%1
        alpha=math.sin(math.pi*q)**1.5
        zx=232+12*q
        zy=65-25*q
        z=3.0+2.6*q
        c.line([(zx-z,zy-z),(zx+z,zy-z),(zx-z,zy+z),(zx+z,zy+z)],
               mix(BG,(128,132,170),alpha*.85),1.6)
    return c.finish()

def cloud_off(c,x,y,color):
    """Outlined cloud crossed by a diagonal slash."""
    # Union mask gives a clean outer contour.
    def mask(grow):
        m=Image.new("L",(W*S,H*S),0)
        d=ImageDraw.Draw(m)
        def ell(cx,cy,r):
            r+=grow
            d.ellipse(((x+cx-r)*S,(y+cy-r)*S,(x+cx+r)*S,(y+cy+r)*S),fill=255)
        ell(-8,2,6)
        ell(0,-3,9)
        ell(9,2,6)
        d.rectangle(((x-8)*S,(y+1-grow)*S,(x+9)*S,(y+8+grow)*S),fill=255)
        return m
    from PIL import ImageChops
    outer=mask(0)
    c.im.paste(color,(0,0),outer)
    c.im.paste(BG,(0,0),mask(-1.7))
    c.line([(x-13,y-12),(x+13,y+13)],BG,5)
    c.line([(x-13,y-12),(x+13,y+13)],color,1.8)

def api_unreachable(t):
    c=Canvas()
    a=NEW_STATES["api_unreachable"]["accent"]
    p=t/DURATION
    angle=8*math.sin(2*math.pi*p*2)
    cx=67+2.5*math.sin(2*math.pi*p*2)
    cy=88+1.5*math.cos(4*math.pi*p)-1.5
    rad=math.radians(angle)

    def tr(dx,dy):
        return (cx+dx*math.cos(rad)-dy*math.sin(rad),
                cy+dx*math.sin(rad)+dy*math.cos(rad))

    soft_glow(c,67,88,46,a,38)

    stars=[]
    for i in range(3):
        th=2*math.pi*(p+i/3)
        stars.append((cx+49*math.cos(th),
                      cy-43+12*math.sin(th),
                      math.sin(th),i))

    def draw_stars(front):
        for sx,sy,depth,i in stars:
            if (depth>=0)==front:
                col=mix(a,(242,224,244),.35) if front else mix(BG,a,.65)
                sparkle(c,sx,sy,4.5+1.8*(depth+1)/2,col)

    draw_stars(False)
    c.circle(cx,cy,48,fill=mix(FACE,a,.08),outline=mix(BG,a,.58),width=1.5)

    for side in (-1,1):
        pts=[]
        turns=1.65
        for j in range(65):
            u=j/64
            rr=0.7+12.0*u
            th=side*(u*turns*2*math.pi)-2*math.pi*p*2
            pts.append(tr(side*19+rr*math.cos(th),-5+rr*math.sin(th)))
        c.line(pts,mix(WHITE,a,.30),2.7)

    mouth=[]
    for j in range(33):
        u=-1+2*j/32
        mouth.append(tr(u*12,22+2.3*math.sin(u*math.pi*2+2*math.pi*p*2)))
    c.line(mouth,a,3)
    draw_stars(True)

    x=139
    cloud_off(c,x+15,54,a)
    c.text(x,88,"API unreachable",19,WHITE,600)

    remaining=12-int(t)
    c.text(x,115,f"retrying in {remaining}s",14,GREY,500)
    return c.finish()

def wifi_off(c,x,y,color,scale=1):
    base=(x,y+8*scale)
    for rr in (9,17,25):
        rr*=scale
        c.arc((base[0]-rr,base[1]-rr,base[0]+rr,base[1]+rr),
              225,315,color,width=2.1*scale)
    c.circle(base[0],base[1],1.8*scale,fill=color)
    c.line([(x-15*scale,y-17*scale),(x+15*scale,y+13*scale)],BG,5*scale)
    c.line([(x-15*scale,y-17*scale),(x+15*scale,y+13*scale)],color,2*scale)

def no_wifi(t):
    c=Canvas()
    a=NEW_STATES["no_wifi"]["accent"]
    p=t/DURATION
    # Look left, pause, look right, then return to center.
    keys=[(0,0,.0),(.7,-1,-1), (1.4,-1,-3), (2.1,1,-2),
          (2.9,1,1),(3.5,.25,-3),(4,0,0)]
    gx=gy=0
    for (t0,x0,y0),(t1,x1,y1) in zip(keys,keys[1:]):
        if t0<=t<=t1:
            k=smooth((t-t0)/(t1-t0))
            gx=x0+(x1-x0)*k
            gy=y0+(y1-y0)*k
            break

    cx,cy=66+3*gx,85
    soft_glow(c,66,85,46,a,32)
    c.circle(cx,cy,50,fill=mix(FACE,a,.07),outline=mix(BG,a,.55),width=1.5)
    f=FacePainter(c,cx,cy)
    op=blink(t,1.65,.25)
    for side in (-1,1):
        f.eye(side*16+9*gx,-3+gy,13,29*op,WHITE,tilt=10+4*gx)
    f.curve(5*gx,24,10,-2,mix(FACE,a,.8),2.8)

    pulse=.72+.28*(.5+.5*math.cos(2*math.pi*p*2))
    wifi_off(c,151,46,mix(BG,a,pulse),scale=.85)

    c.text(137,90,"No Wi-Fi",21,WHITE,600)
    c.text(137,119,"Searching for network…",13,GREY,500)
    return c.finish()

_render_original=render
def render(state,t):
    if state=="resting":
        return resting(t)
    if state=="api_unreachable":
        return api_unreachable(t)
    if state=="no_wifi":
        return no_wifi(t)
    return _render_original(state,t)

def contact_sheet_v2():
    # Three new screens side by side, each at 2x on the board.
    k=2
    margin=36
    gap=24
    bw,bh=364*k,216*k
    CW=2*margin+3*bw+2*gap
    top=108
    label_h=68
    CH=top+label_h+bh+40
    sheet=Image.new("RGBA",(CW,CH),(236,235,231,255))
    d=ImageDraw.Draw(sheet)
    d.text((margin,27),"Grok Build notifier - additional screens",
           font=font(40,600),fill=(15,16,18))
    d.text((CW-margin,51),"EXAMPLE DATA",font=font(18,600),
           fill=(83,84,89),anchor="rm")

    for i,(state,cfg) in enumerate(NEW_STATES.items()):
        x=margin+i*(bw+gap)
        y=top
        a=cfg["accent"]
        d.text((x+8,y+16),f"{i+9:02d}",font=font(20,500),fill=(130,130,132),anchor="lm")
        d.ellipse((x+44,y+9,x+58,y+23),fill=mix(a,(0,0,0),.18))
        d.text((x+70,y+16),cfg["title"],font=font(28,600),fill=(19,20,22),anchor="lm")
        d.text((x+8,y+48),cfg["desc"],font=font(19,450),fill=(91,92,96),anchor="lm")
        by=y+label_h
        shadow=Image.new("RGBA",sheet.size,(0,0,0,0))
        ImageDraw.Draw(shadow).rounded_rectangle(
            (x+9*k,by+12*k+8,x+360*k,by+213*k+8),radius=9*k,fill=(0,0,0,55))
        sheet=Image.alpha_composite(sheet,shadow.filter(ImageFilter.GaussianBlur(10)))
        sheet.alpha_composite(board(render(state,cfg["still"]),k),(x,by))
        d=ImageDraw.Draw(sheet)

    path=OUT/"contact-sheet-v2.png"
    sheet.convert("RGB").save(path,optimize=True)
    print(path,sheet.size,flush=True)

# Additional screens (v3)
V3_STATES = {
 "boot": dict(title="Boot wake-up", accent=rgb("D6D8DE"),
              desc="Wakes up, yawns, stretches and says hello", still=1.15),
 "long_run": dict(title="Long run", accent=rgb("45D9E8"),
              desc="Tired but still working after 30+ minutes", still=1.5),
 "multi": dict(title="Multiple agents", accent=rgb("6EA8FF"),
              desc="Splits into one mini avatar per active agent", still=1.8),
 "rate_limited": dict(title="Rate limited (HTTP 429)", accent=rgb("B5A6F5"),
              desc="Waits patiently while an hourglass flips", still=1.0),
 "invalid_key": dict(title="Invalid API key", accent=rgb("E99BB0"),
              desc="Holds a padlock with a worried expression", still=0.8),
 "night": dict(title="Night mode (23:00-07:00)", accent=rgb("62638F"),
              desc="Very dim sleeping avatar in a nightcap", still=2.0),
 "button": dict(title="Button reactions", accent=rgb("E9E9E6"),
              desc="A: wink    B: startled hop", still=0.8),
}
FILES.update({
 "boot":"12-boot-wakeup.gif",
 "long_run":"13-long-run.gif",
 "multi":"14-multi-agents.gif",
 "rate_limited":"15-rate-limited.gif",
 "invalid_key":"16-invalid-key.gif",
 "night":"17-night.gif",
})

def window(t,a,b,c,d):
    if t<=a or t>=d:
        return 0.0
    if t<b:
        return smooth((t-a)/(b-a))
    if t<=c:
        return 1.0
    return 1-smooth((t-c)/(d-c))

def polygon(c,pts,fill):
    c.d.polygon([(x*S,y*S) for x,y in pts],fill=fill)

def bezier(p0,p1,p2,p3,n=30):
    pts=[]
    for i in range(n+1):
        u=i/n
        v=1-u
        pts.append((v**3*p0[0]+3*v*v*u*p1[0]+3*v*u*u*p2[0]+u**3*p3[0],
                    v**3*p0[1]+3*v*v*u*p1[1]+3*v*u*u*p2[1]+u**3*p3[1]))
    return pts

def avatar(c,cx,cy,r,a,sx=1,sy=1):
    c.ellipse((cx-r*sx,cy-r*sy,cx+r*sx,cy+r*sy),
              fill=mix(FACE,a,.07),outline=mix(BG,a,.55),width=1.5)

def boot(t):
    c=Canvas()
    a=rgb("B8C4DA")
    cx=160
    stretch=window(t,.65,1.05,1.35,1.65)
    squash=window(t,1.55,1.75,1.78,2.0)
    bounce=window(t,1.94,2.10,2.12,2.35)
    sy=1+.16*stretch-.13*squash+.06*bounce
    sx=1-.10*stretch+.13*squash-.03*bounce
    r=47
    bottom=122
    cy=bottom-r*sy-4*bounce

    soft_glow(c,cx,cy,r,a,30+15*stretch)

    # Small arms rise during the stretch.
    if stretch>.02:
        for side in (-1,1):
            p0=(cx+side*39,cy+4)
            p1=(cx+side*(48+12*stretch),cy-2-8*stretch)
            p2=(cx+side*(48+17*stretch),cy-8-25*stretch)
            c.line([p0,p1,p2],mix(BG,a,.75),4)
            c.circle(*p2,4.5,fill=a)

    avatar(c,cx,cy,r,a,sx,sy)
    f=FacePainter(c,cx,cy)

    if t<.35:
        for side in (-1,1):
            f.curve(side*16,0,18,5,WHITE,3.8)
    elif t<1.65:
        yawn=window(t,.45,.8,1.3,1.62)
        if yawn>.15:
            for side in (-1,1):
                f.curve(side*16*sx,-5*sy,17,-3*yawn,WHITE,3.8)
        else:
            op=smooth((t-.35)/.3)
            for side in (-1,1):
                f.eye(side*16,-3,11,12+16*op,WHITE,tilt=10)
        if yawn>.05:
            c.ellipse((cx-7*yawn,cy+13-1,cx+7*yawn,cy+13+17*yawn),fill=a)
    else:
        op=smooth((t-1.65)/.25)*blink(t,3.15,.23)
        for side in (-1,1):
            f.eye(side*16,-3,12,28*op,WHITE,tilt=10)
        f.curve(0,23,17,5,a,3)

    wm=window(t,1.85,2.25,3.05,3.60)
    if wm>.01:
        c.text(160,147,"Grok Build notifier",12,mix(BG,GREY,wm),500,"center")

    im=c.finish()
    # Fade to black only to make the preview loop return to power-on.
    visibility=smooth(t/.25)*(1-smooth((t-3.65)/.35))
    if t==0:
        visibility=.15
    if visibility<1:
        im=Image.blend(Image.new("RGB",(W,H),BG),im,visibility)
    return im

def sweat(c,x,y,s,color):
    pts=[(x,y-8*s)]
    pts+=bezier((x,y-8*s),(x-2*s,y-3*s),(x-5*s,y), (x-5*s,y+2*s))
    pts+=bezier((x-5*s,y+2*s),(x-5*s,y+8*s),(x+5*s,y+8*s),(x+5*s,y+2*s))
    pts+=bezier((x+5*s,y+2*s),(x+5*s,y),(x+2*s,y-3*s),(x,y-8*s))
    polygon(c,pts,color)
    c.line([(x-2*s,y+1*s),(x-2*s,y+2.5*s)],mix(color,WHITE,.7),1.2*s)

def long_run(t):
    c=Canvas()
    a=STATES["running"]["accent"]
    p=t/DURATION
    cx=65
    cy=85+1.5*math.sin(2*math.pi*p)
    soft_glow(c,65,85,46,a,38)
    avatar(c,cx,cy,50,a,1+.012*math.sin(2*math.pi*p),1)
    f=FacePainter(c,cx,cy)

    scan=-3+6*(.5-.5*math.cos(2*math.pi*p*2))
    op=blink(t,2.65,.55)
    for side in (-1,1):
        # Heavy, flat upper eyelids.
        ex=cx+side*16+scan
        ey=cy-1
        eh=max(2.5,15*op)
        mw,mh=30*S,30*S
        m=Image.new("L",(mw,mh),0)
        d=ImageDraw.Draw(m)
        d.rounded_rectangle((8*S,15*S-eh*S/2,23*S,15*S+eh*S/2),
                            radius=min(6*S,eh*S/2),fill=255)
        d.rectangle((0,0,mw,15*S-eh*S*.15),fill=0)
        c.im.paste(WHITE,(round((ex-15)*S),round((ey-15)*S)),m)
        c.line([(ex-8,ey-eh*.15-side*.8),(ex+8,ey-eh*.15+side*.8)],WHITE,2.5)
        f.curve(side*16+scan,12,13,2,mix(FACE,a,.45),1.3)
    c.line([(cx-7,cy+26),(cx+1,cy+24),(cx+8,cy+26)],mix(WHITE,a,.45),2.7)

    q=(p*2)%1
    dx=112+2*q
    dy=49+23*q
    alpha=window(q,0,.12,.78,1)
    if alpha>.03:
        sweat(c,dx,dy,1.05,mix(BG,mix(a,WHITE,.35),alpha))

    c.circle(13,13,3,fill=a)
    c.text(22,13,"RUNNING",12,a,600)
    c.text(310,13,"1/6",12,GREY,500,"right")
    x=137
    c.text(x,43,"Wallet demo ·",18,WHITE,600)
    c.text(x,65,"QA round 2",18,WHITE,600)
    c.text(x,91,"example/wallet-demo",13,GREY,500)
    c.circle(x+5,119,5,outline=GREY,width=1.1)
    c.line([(x+5,116),(x+5,119),(x+7.5,120.5)],GREY,1.1)
    c.text(x+15,119,f"42:{10+int(t):02d}  elapsed",13,mix(WHITE,GREY,.25),500)

    c.line([(10,142),(310,142)],LINE,1,rounded=False)
    active="3 active  ·  "
    c.text(10,156,active,12,GREY,500)
    c.text(12+width(active,12,500),156,"1 error",12,STATES["error"]["accent"],500)
    c.text(310,156,"Long run",12,a,500,"right")
    return finish_checked(c,"long_run")

def mini_avatar(c,st,cx,cy,r,t,i):
    a=STATES[st]["accent"]
    p=t/DURATION
    avatar(c,cx,cy,r,a)
    s=r/30
    f=FacePainter(c,cx,cy)
    op=blink(t,1.65+i*.55,.25)

    if st=="running":
        scan=3*math.sin(2*math.pi*p*2)
        for side in (-1,1):
            f.eye((side*10+scan)*s,0,9*s,17*s*op,WHITE,
                  cut_top=4*s*op,side=side)
    elif st=="waiting":
        for side in (-1,1):
            f.eye((side*10+3)*s,-3*s,11*s,6*s*op,WHITE,tilt=-8)
        for j in range(3):
            pulse=.5+.5*math.sin(2*math.pi*(p*2-j*.2))
            c.circle(cx+(j-1)*6*s,cy+15*s,1.6*s,fill=mix(FACE,a,.35+.65*pulse))
    elif st=="creating":
        start=-90+360*p*2
        rr=r+4
        c.arc((cx-rr,cy-rr,cx+rr,cy+rr),start,start+110,a,width=2)
        op*=.35+.65*(.5+.5*math.sin(2*math.pi*p-.0)**2)
        for side in (-1,1):
            f.eye(side*10*s,0,8*s,18*s*op,WHITE,tilt=10)

def multi(t):
    c=Canvas()
    agents=[
        ("running","Wallet demo","QA round 2","Running"),
        ("waiting","Sensor demo","build check","Waiting"),
        ("creating","Sensor demo","plan review","Creating"),
    ]
    split=window(t,.30,1.05,3.35,3.95)
    c.text(10,13,"Grok Build",14,WHITE,600)
    c.text(310,13,"3 active",12,GREY,500,"right")

    centers=[55,160,265]
    if split<.015:
        soft_glow(c,160,70,36,WHITE,25)
        avatar(c,160,70,38,rgb("D6D8DE"))
        f=FacePainter(c,160,70)
        for side in (-1,1):
            f.eye(side*12,-1,10,24,WHITE,tilt=10)
    else:
        for i,(st,project,task,status) in enumerate(agents):
            a=STATES[st]["accent"]
            cx=160+(centers[i]-160)*split
            cy=70-math.sin(math.pi*split)*(8 if i!=1 else 0)
            cy+=1.5*math.sin(2*math.pi*(t/DURATION+i/3))*split
            r=30+(1-split)*8
            c.circle(cx,cy,r+2,fill=BG)
            mini_avatar(c,st,cx,cy,r,t,i)

    alpha=smooth((split-.78)/.22)
    if alpha>.01:
        for i,(st,project,task,status) in enumerate(agents):
            x=centers[i]
            a=STATES[st]["accent"]
            c.text(x,115,project,13,mix(BG,WHITE,alpha),600,"center")
            c.text(x,132,task,12,mix(BG,GREY,alpha),500,"center")
            c.text(x,154,status,12,mix(BG,a,alpha),500,"center")
    return c.finish()

def hourglass(c,x,y,angle,progress,a,k=1):
    th=math.radians(angle)
    def tr(dx,dy):
        dx*=k; dy*=k
        return (x+dx*math.cos(th)-dy*math.sin(th),
                y+dx*math.sin(th)+dy*math.cos(th))

    # Glass outline.
    left=bezier((-9,-16),(-9,-7),(-2,-4),(0,0))+bezier((0,0),(-2,4),(-9,7),(-9,16))
    right=[(-dx,dy) for dx,dy in left]
    polygon(c,[tr(*pt) for pt in left+right[::-1]],mix(BG,a,.10))

    top=1-progress
    if top>.03:
        h=12*math.sqrt(top)
        w=7.5*math.sqrt(top)
        polygon(c,[tr(-w,-1-h),tr(w,-1-h),tr(0,-1)],a)
        c.line([tr(0,0),tr(0,13)],mix(BG,a,.8),1.1)
    bottom=progress
    if bottom>.03:
        h=11*math.sqrt(bottom)
        polygon(c,[tr(-8,15),tr(8,15),tr(5,15-h*.65),tr(0,15-h),tr(-5,15-h*.65)],a)

    c.line([tr(*pt) for pt in left],a,1.6)
    c.line([tr(*pt) for pt in right],a,1.6)
    c.line([tr(-13,-17),tr(13,-17)],a,2.5)
    c.line([tr(-13,17),tr(13,17)],a,2.5)

def rate_limited(t):
    c=Canvas()
    a=V3_STATES["rate_limited"]["accent"]
    p=t/DURATION
    cx=65
    cy=85+math.sin(2*math.pi*p)
    soft_glow(c,65,85,46,a,38)
    avatar(c,cx,cy,50,a)
    f=FacePainter(c,cx,cy)
    op=blink(t,1.15,.35)*blink(t,3.1,.3)

    half=t%2
    if half<1.55:
        progress=half/1.55
        angle=0
    else:
        progress=1
        angle=180*smooth((half-1.55)/.45)

    # Follow the sand with a patient sideways glance.
    look_y=-3+4*progress
    for side in (-1,1):
        f.eye(side*16+5,look_y-2,13,23*op,WHITE,tilt=10)
    f.curve(3,23,12,2,mix(FACE,a,.85),2.8)

    x=139
    hourglass(c,x+17,49,angle,progress,a,k=1.05)
    c.text(x,88,"Slowing down",20,WHITE,600)
    c.text(x,115,f"retry in {30-int(t)}s",14,GREY,500)
    return c.finish()

def invalid_key(t):
    c=Canvas()
    a=V3_STATES["invalid_key"]["accent"]
    p=t/DURATION
    cx=65+1.3*math.sin(2*math.pi*p)
    cy=80+math.sin(2*math.pi*p*2)*.8
    soft_glow(c,65,82,46,a,38)
    avatar(c,cx,cy,49,a)
    f=FacePainter(c,cx,cy)
    op=blink(t,2.2,.28)
    glance=2*math.sin(2*math.pi*p)
    for side in (-1,1):
        f.eye(side*17+glance,-15,12,20*op,WHITE,cut_top=-7*op,side=side)
        c.ellipse((cx+side*29-4,cy-2,cx+side*29+4,cy+2),fill=mix(FACE,a,.38))

    # Padlock held against the lower part of the face.
    squeeze=1.5*(.5+.5*math.sin(2*math.pi*p))
    lx,ly=cx,cy+20
    c.arc((lx-10,ly-25,lx+10,ly+1),180,360,mix(WHITE,a,.25),width=3.5)
    c.line([(lx-8.5,ly-12),(lx-8.5,ly-3)],mix(WHITE,a,.25),3.5)
    c.line([(lx+8.5,ly-12),(lx+8.5,ly-3)],mix(WHITE,a,.25),3.5)

    arm=mix((70,53,62),a,.45)
    for side in (-1,1):
        armpts=bezier((cx+side*44,cy+7),(cx+side*51,cy+35),
                      (cx+side*34,cy+43),(lx+side*(18-squeeze),ly+8))
        c.line(armpts,BG,10)
        c.line(armpts,arm,6.5)

    c.rect((lx-18,ly-5,lx+18,ly+23),r=5,fill=a,outline=BG,width=1.2)
    c.circle(lx,ly+5,3.3,fill=(42,25,33))
    c.line([(lx,ly+6),(lx,ly+13)],(42,25,33),3)
    for side in (-1,1):
        hx=lx+side*(19-squeeze)
        c.circle(hx,ly+9,6.5,fill=mix(FACE,a,.30),outline=a,width=1.5)

    x=136
    c.text(x,65,"Invalid API key",19,WHITE,600)
    c.text(x,95,"Reconfigure via",14,GREY,500)
    c.text(x,114,"USB or portal",14,GREY,500)
    return c.finish()

def night(t):
    c=Canvas()
    p=t/DURATION
    breath=(1-math.cos(2*math.pi*p))/2
    cx,cy=160,94
    r=46*(1+.018*breath)
    fill=mix((12,12,17),(30,30,52),.32+.04*breath)
    outline=mix((35,35,51),(43,43,61),breath)

    # A few extremely dim stars.
    for i,(x,y,rr) in enumerate([(69,61,3),(86,112,2),(244,108,3),(251,48,2),(57,91,1.5)]):
        pulse=.65+.35*math.sin(2*math.pi*(p+i*.21))
        sparkle(c,x,y,rr,mix(BG,(65,66,94),pulse))

    c.circle(cx,cy,r,fill=fill,outline=outline,width=1.2)
    f=FacePainter(c,cx,cy+5)
    eye=mix((65,66,94),(76,77,106),breath)
    for side in (-1,1):
        f.curve(side*15,0,19,6,eye,3.3)
    f.curve(0,20,8,2,(45,45,66),2)

    sway=2*math.sin(2*math.pi*p)
    cap=mix((43,40,76),(49,46,85),breath)
    cap_edge=(65,60,104)
    # Floppy nightcap bending toward the right.
    pts=bezier((cx-37,cy-27),(cx-29,cy-57),(cx-5,cy-76),(cx+17,cy-65))
    pts+=bezier((cx+17,cy-65),(cx+39,cy-62),(cx+53,cy-48),(cx+57+sway,cy-25))
    pts+=bezier((cx+57+sway,cy-25),(cx+43,cy-39),(cx+36,cy-40),(cx+35,cy-28))
    polygon(c,pts,cap)
    c.line(pts+[pts[0]],cap_edge,1.2)

    # Subtle stripes clipped to the cap.
    mask=Image.new("L",c.im.size,0)
    ImageDraw.Draw(mask).polygon([(x*S,y*S) for x,y in pts],fill=255)
    stripe=Image.new("L",c.im.size,0)
    sd=ImageDraw.Draw(stripe)
    for p0,p1 in [
        ((cx-34,cy-41),(cx+42,cy-43)),
        ((cx-17,cy-57),(cx+24,cy-36)),
    ]:
        sd.line([(p0[0]*S,p0[1]*S),(p1[0]*S,p1[1]*S)],fill=255,width=4*S)
    from PIL import ImageChops
    c.im.paste((57,52,94),(0,0),ImageChops.multiply(mask,stripe))

    brim=bezier((cx-39,cy-25),(cx-15,cy-34),(cx+15,cy-35),(cx+38,cy-27))
    c.line(brim,(72,67,111),7)
    c.circle(cx+58+sway,cy-23,5.5,fill=(78,73,116))
    return c.finish()

def button_reaction(t):
    c=Canvas()
    a=rgb("B8C4DA")
    cx,cy=160,84
    sx=sy=1
    mode="neutral"

    wink=window(t,.25,.45,1.25,1.50)
    startled=window(t,2.05,2.15,2.95,3.35)

    # Anticipation, hop, landing.
    if 1.95<=t<2.15:
        q=math.sin(math.pi*(t-1.95)/.20)
        sx+=.10*q; sy-=.12*q
        cy+=4*q
    if 2.15<=t<2.85:
        q=(t-2.15)/.70
        cy-=20*math.sin(math.pi*q)
        sy+=.09*math.sin(math.pi*q)
        sx-=.05*math.sin(math.pi*q)
    if 2.85<=t<3.25:
        q=math.sin(math.pi*(t-2.85)/.40)
        sx+=.12*q; sy-=.12*q
        cy+=5*q

    cx+=3*wink
    if wink>.1:
        mode="wink"
    if startled>.1:
        mode="hop"
        a=mix(a,STATES["waiting"]["accent"],startled)

    shadow_scale=clamp(1+(cy-84)/30,.55,1.1)
    c.ellipse((160-30*shadow_scale,139,160+30*shadow_scale,144),fill=(25,26,30))
    soft_glow(c,cx,cy,44,a,32)
    avatar(c,cx,cy,48,a,sx,sy)
    f=FacePainter(c,cx,cy)

    if mode=="wink":
        f.eye(-16,-3,13,29,WHITE,tilt=10)
        if wink>.55:
            f.curve(16,0,22,-10,WHITE,5)
        else:
            f.eye(16,-3,13,29*(1-wink),WHITE,tilt=10)
        f.curve(0,23,20,7,a,3.2)
        sparkle(c,226,48,7*wink,WHITE)
        sparkle(c,239,64,3.5*wink,a)
    elif mode=="hop":
        for side in (-1,1):
            c.circle(cx+side*16,cy-5,10,fill=WHITE)
            c.circle(cx+side*16,cy-5,4,fill=(20,21,24))
        c.ellipse((cx-5,cy+14,cx+5,cy+27),fill=a)
        for side in (-1,1):
            c.line([(cx+side*59,cy-26),(cx+side*69,cy-34)],a,2.4)
            c.line([(cx+side*63,cy-9),(cx+side*75,cy-10)],a,2.4)
    else:
        op=blink(t,3.55,.22)
        for side in (-1,1):
            f.eye(side*16,-2,13,29*op,WHITE,tilt=10)
        f.curve(0,23,13,3,a,2.8)

    # Indicate which physical button triggers each reaction.
    for idx,(label,active) in enumerate([("A   Wink",wink),("B   Startled hop",startled)]):
        x=13 if idx==0 else 307
        col=mix(GREY,WHITE,active)
        c.text(x,157,label,12,col,500,"left" if idx==0 else "right")
    return c.finish()

_render_v2=render
def render(state,t):
    v3={
        "boot":boot,"long_run":long_run,"multi":multi,
        "rate_limited":rate_limited,"invalid_key":invalid_key,
        "night":night,"button":button_reaction,
    }
    if state in v3:
        return v3[state](t)
    return _render_v2(state,t)

def contact_sheet_v3():
    # Three columns at 2x; use the eighth cell for the second button reaction.
    k=2
    margin=36
    gap=24
    bw,bh=364*k,216*k
    CW=2*margin+3*bw+2*gap
    top=108
    label_h=68
    rowh=label_h+bh+40
    CH=top+2*rowh+4
    sheet=Image.new("RGBA",(CW,CH),(236,235,231,255))
    d=ImageDraw.Draw(sheet)
    d.text((margin,27),"Grok Build notifier - more animations",
           font=font(40,600),fill=(15,16,18))
    d.text((CW-margin,51),"EXAMPLE DATA",font=font(18,600),
           fill=(83,84,89),anchor="rm")

    items=[(f"{i+12:02d}",st,cfg) for i,(st,cfg) in enumerate(V3_STATES.items()) if st != "button"]

    for i,(num,state,cfg) in enumerate(items):
        row=i//3
        col=i%3
        row_count=min(3,len(items)-row*3)
        offset=(3-row_count)*(bw+gap)//2
        x=margin+offset+col*(bw+gap)
        y=top+row*rowh
        a=cfg["accent"]
        d.text((x+8,y+16),num,font=font(20,500),fill=(130,130,132),anchor="lm")
        d.ellipse((x+44,y+9,x+58,y+23),fill=mix(a,(0,0,0),.18))
        d.text((x+70,y+16),cfg["title"],font=font(28,600),fill=(19,20,22),anchor="lm")
        d.text((x+8,y+48),cfg["desc"],font=font(19,450),fill=(91,92,96),anchor="lm")
        by=y+label_h
        shadow=Image.new("RGBA",sheet.size,(0,0,0,0))
        ImageDraw.Draw(shadow).rounded_rectangle(
            (x+9*k,by+12*k+8,x+360*k,by+213*k+8),radius=9*k,fill=(0,0,0,55))
        sheet=Image.alpha_composite(sheet,shadow.filter(ImageFilter.GaussianBlur(10)))
        sheet.alpha_composite(board(render(state,cfg["still"]),k),(x,by))
        d=ImageDraw.Draw(sheet)

    path=OUT/"contact-sheet-v3.png"
    sheet.convert("RGB").save(path,optimize=True)
    print(path,sheet.size,flush=True)

if __name__ == "__main__":
    import sys
    from concurrent.futures import ProcessPoolExecutor

    flags=("--new-only","--v3-only")
    selected=[f for f in flags if f in sys.argv]
    if "--v3-only" in selected:
        contact_sheet_v3()
        todo=[st for st in V3_STATES if st != "button"]
    elif "--new-only" in selected:
        contact_sheet_v2()
        todo=list(NEW_STATES)
    else:
        contact_sheet()
        contact_sheet_v2()
        contact_sheet_v3()
        todo=[st for st in list(STATES)+list(NEW_STATES)+list(V3_STATES) if st != "button"]
    if "--stills" not in sys.argv:
        if "--v3-only" in selected:
            with ProcessPoolExecutor(max_workers=4) as ex:
                list(ex.map(save_gif,todo))
        else:
            for st in todo:
                save_gif(st)
