#!/usr/bin/env python3
"""Icon table generator: the SVG files of assets/icons become src/ui/icons.generated.h, a C table of paths that src/ui/icons.c rasterises at the exact device size.

    python3 tools/generate_icons.py           write src/ui/icons.generated.h
    python3 tools/generate_icons.py --check   fail when it is stale

The set is the owner's choice "B, pieno arrotondato" (drawn for Ergaster, 93 icons on a 24-unit grid, currentColor, holes as real masks), plus pause and
step drawn in the same style. The SVGs are read here, at build time, never by the application: no runtime dependency.
What is supported is what the set uses, and anything else is refused, not approximated: path (M L H V C S Q T A Z, absolute and relative), rect (rx, ry), circle, ellipse,
translate(), fill and stroke in currentColor, stroke-width, round caps and joins, stroke-dasharray, opacity, fill-rule, and luminance masks made of a white full rectangle
and black shapes (a hole: what the masked group drew before loses the coverage of the shape). Arcs and quadratics become cubic Beziers; a dashed stroke becomes its dashes,
open sub-paths of straight segments. The table keeps the curves; the renderer flattens them for the size it draws.
"""
import math
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/icons'
OUT = ROOT / 'src/ui/icons.generated.h'
NS = '{http://www.w3.org/2000/svg}'
NUMBER = re.compile(r'[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?')


class Refused(Exception):
    pass


# ---------------------------------------------------------------- path data
class Reader:
    def __init__(self, d):
        self.d, self.i = d, 0

    def skip(self):
        while self.i < len(self.d) and self.d[self.i] in ' ,\t\r\n':
            self.i += 1

    def more_numbers(self):
        self.skip()
        return self.i < len(self.d) and (self.d[self.i].isdigit() or self.d[self.i] in '+-.')

    def command(self):
        self.skip()
        if self.i >= len(self.d):
            return None
        c = self.d[self.i]
        if c not in 'MmLlHhVvCcSsQqTtAaZz':
            raise Refused(f'path data: unexpected {c!r} at {self.i}')
        self.i += 1
        return c

    def number(self):
        self.skip()
        m = NUMBER.match(self.d, self.i)
        if not m:
            raise Refused(f'path data: a number expected at {self.i}')
        self.i = m.end()
        return float(m.group())

    def flag(self):   # an arc flag is one character: "01" is two flags
        self.skip()
        c = self.d[self.i:self.i + 1]
        if c not in ('0', '1'):
            raise Refused(f'path data: an arc flag expected at {self.i}')
        self.i += 1
        return c == '1'


def arc_to_cubics(p0, rx, ry, phi_deg, large, sweep, p1):
    """SVG 1.1 F.6.5: the endpoint arc as cubic Beziers of at most a quarter turn each."""
    (x1, y1), (x2, y2) = p0, p1
    if (x1, y1) == (x2, y2):
        return []
    rx, ry = abs(rx), abs(ry)
    if rx == 0 or ry == 0:
        return [('L', (x2, y2))]
    phi = math.radians(phi_deg)
    cp, sp = math.cos(phi), math.sin(phi)
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    xp, yp = cp * dx + sp * dy, -sp * dx + cp * dy
    lam = xp * xp / (rx * rx) + yp * yp / (ry * ry)
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp
    den = rx * rx * yp * yp + ry * ry * xp * xp
    co = math.sqrt(max(0.0, num / den))
    if large == sweep:
        co = -co
    cxp, cyp = co * rx * yp / ry, -co * ry * xp / rx
    cx, cy = cp * cxp - sp * cyp + (x1 + x2) / 2, sp * cxp + cp * cyp + (y1 + y2) / 2

    def angle(ux, uy, vx, vy):
        return math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
    t1 = angle(1, 0, (xp - cxp) / rx, (yp - cyp) / ry)
    dt = angle((xp - cxp) / rx, (yp - cyp) / ry, (-xp - cxp) / rx, (-yp - cyp) / ry)
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    n = max(1, math.ceil(abs(dt) / (math.pi / 2) - 1e-9))
    step = dt / n
    k = 4 / 3 * math.tan(step / 4)

    def point(a):
        return (cx + rx * math.cos(a) * cp - ry * math.sin(a) * sp, cy + rx * math.cos(a) * sp + ry * math.sin(a) * cp)

    def tangent(a):
        return (-rx * math.sin(a) * cp - ry * math.cos(a) * sp, -rx * math.sin(a) * sp + ry * math.cos(a) * cp)
    out = []
    for i in range(n):
        a0, a1 = t1 + i * step, t1 + (i + 1) * step
        P0, P1, D0, D1 = point(a0), point(a1), tangent(a0), tangent(a1)
        end = (x2, y2) if i == n - 1 else P1
        out.append(('C', (P0[0] + k * D0[0], P0[1] + k * D0[1]), (P1[0] - k * D1[0], P1[1] - k * D1[1]), end))
    return out


def parse_path(d, offset=(0.0, 0.0)):
    """Sub-paths: [start, [('L', p) | ('C', c1, c2, p)], closed], absolute coordinates."""
    r, subs = Reader(d), []
    cur = start = (0.0, 0.0)
    last_c2 = last_q = None
    cmd = None
    while True:
        if cmd is None or not r.more_numbers():
            c = r.command()
            if c is None:
                break
            cmd = c
            if cmd in 'Zz':
                if not subs:
                    raise Refused('path data: Z before M')
                subs[-1][2] = True
                cur, last_c2, last_q = start, None, None
                cmd = None
                continue
        elif cmd in 'Zz':
            raise Refused('path data: numbers after Z')
        rel = cmd.islower()
        C = cmd.upper()
        ox, oy = cur if rel else (0.0, 0.0)
        if C == 'M':
            p = (ox + r.number(), oy + r.number())
            subs.append([p, [], False])
            cur = start = p
            cmd = 'l' if rel else 'L'   # further pairs are lines
            last_c2 = last_q = None
            continue
        if not subs or subs[-1][2]:   # drawing after Z starts a new sub-path at the start point
            subs.append([cur, [], False])
            start = cur
        seg = subs[-1][1]
        if C == 'L':
            p = (ox + r.number(), oy + r.number())
            seg.append(('L', p)); cur = p; last_c2 = last_q = None
        elif C == 'H':
            p = ((cur[0] if rel else 0.0) + r.number(), cur[1])
            seg.append(('L', p)); cur = p; last_c2 = last_q = None
        elif C == 'V':
            p = (cur[0], (cur[1] if rel else 0.0) + r.number())
            seg.append(('L', p)); cur = p; last_c2 = last_q = None
        elif C == 'C':
            c1 = (ox + r.number(), oy + r.number()); c2 = (ox + r.number(), oy + r.number()); p = (ox + r.number(), oy + r.number())
            seg.append(('C', c1, c2, p)); cur, last_c2, last_q = p, c2, None
        elif C == 'S':
            c1 = (2 * cur[0] - last_c2[0], 2 * cur[1] - last_c2[1]) if last_c2 else cur
            c2 = (ox + r.number(), oy + r.number()); p = (ox + r.number(), oy + r.number())
            seg.append(('C', c1, c2, p)); cur, last_c2, last_q = p, c2, None
        elif C in 'QT':
            if C == 'Q':
                q = (ox + r.number(), oy + r.number())
            else:
                q = (2 * cur[0] - last_q[0], 2 * cur[1] - last_q[1]) if last_q else cur
            p = (ox + r.number(), oy + r.number())
            c1 = (cur[0] + 2 / 3 * (q[0] - cur[0]), cur[1] + 2 / 3 * (q[1] - cur[1]))
            c2 = (p[0] + 2 / 3 * (q[0] - p[0]), p[1] + 2 / 3 * (q[1] - p[1]))
            seg.append(('C', c1, c2, p)); cur, last_c2, last_q = p, None, q
        elif C == 'A':
            rx, ry, phi = r.number(), r.number(), r.number()
            large, sweep = r.flag(), r.flag()
            p = (ox + r.number(), oy + r.number())
            seg.extend(arc_to_cubics(cur, rx, ry, phi, large, sweep, p)); cur = p; last_c2 = last_q = None
    tx, ty = offset
    if tx or ty:
        def move(q):
            return (q[0] + tx, q[1] + ty)
        subs = [[move(s), [tuple([o[0]] + [move(q) for q in o[1:]]) for o in seg], closed] for s, seg, closed in subs]
    return subs


def ellipse_path(cx, cy, rx, ry):   # SVG 2: from (cx+rx, cy) through (cx, cy+ry), the positive angle direction
    return f'M{cx + rx} {cy}A{rx} {ry} 0 0 1 {cx} {cy + ry}A{rx} {ry} 0 0 1 {cx - rx} {cy}A{rx} {ry} 0 0 1 {cx} {cy - ry}A{rx} {ry} 0 0 1 {cx + rx} {cy}Z'


def rect_path(x, y, w, h, rx, ry):
    if rx is None and ry is None:
        rx = ry = 0.0
    rx = ry if rx is None else rx
    ry = rx if ry is None else ry
    rx, ry = min(rx, w / 2), min(ry, h / 2)
    if rx <= 0 or ry <= 0:
        return f'M{x} {y}H{x + w}V{y + h}H{x}Z'
    return (f'M{x + rx} {y}H{x + w - rx}A{rx} {ry} 0 0 1 {x + w} {y + ry}V{y + h - ry}A{rx} {ry} 0 0 1 {x + w - rx} {y + h}'
            f'H{x + rx}A{rx} {ry} 0 0 1 {x} {y + h - ry}V{y + ry}A{rx} {ry} 0 0 1 {x + rx} {y}Z')


def flatten(sub, steps=48):
    start, seg, closed = sub
    pts, cur = [start], start
    for o in seg:
        if o[0] == 'L':
            pts.append(o[1])
        else:
            c1, c2, p = o[1], o[2], o[3]
            for i in range(1, steps + 1):
                t = i / steps; u = 1 - t
                pts.append((u * u * u * cur[0] + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0] + t * t * t * p[0],
                            u * u * u * cur[1] + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1] + t * t * t * p[1]))
        cur = pts[-1]
    if closed:
        pts.append(start)
    return pts


def dash(subs, pattern):
    """The dashes of a stroke as open sub-paths of straight segments; the pattern restarts at every sub-path."""
    if len(pattern) % 2:
        pattern = pattern * 2
    if not pattern or sum(pattern) <= 0 or any(v < 0 for v in pattern):
        raise Refused('stroke-dasharray: invalid pattern')
    out = []
    for sub in subs:
        pts = flatten(sub)
        k, left, on, piece = 0, pattern[0], True, [pts[0]]
        for a, b in zip(pts, pts[1:]):
            length = math.dist(a, b)
            t = 0.0
            while length - t > left:
                t += left
                p = (a[0] + (b[0] - a[0]) * t / length, a[1] + (b[1] - a[1]) * t / length)
                if on:
                    piece.append(p)
                    out.append([piece[0], [('L', q) for q in piece[1:]], False])
                piece = [p]
                k = (k + 1) % len(pattern); left = pattern[k]; on = not on
            left -= length - t
            if on:
                piece.append(b)
        if on and len(piece) > 1:
            out.append([piece[0], [('L', q) for q in piece[1:]], False])
    return out


# ---------------------------------------------------------------- elements
INHERITED = ('fill', 'stroke', 'stroke-width', 'stroke-linecap', 'stroke-linejoin', 'fill-rule', 'stroke-dasharray')
KNOWN = set(INHERITED) | {'d', 'x', 'y', 'width', 'height', 'rx', 'ry', 'cx', 'cy', 'r', 'opacity', 'transform', 'mask', 'id', 'xmlns', 'viewBox', 'maskUnits'}


def length(v, name):
    try:
        return float(v)
    except (TypeError, ValueError):
        raise Refused(f'{name}: not a plain number: {v!r}')


def geometry(el):
    tag = el.tag[len(NS):] if el.tag.startswith(NS) else el.tag
    a = el.attrib
    off = (0.0, 0.0)
    if 'transform' in a:
        m = re.fullmatch(r'\s*translate\(\s*([^,\s)]+)(?:[\s,]+([^,\s)]+))?\s*\)\s*', a['transform'])
        if not m:
            raise Refused(f'transform {a["transform"]!r}: only translate() is supported')
        off = (float(m.group(1)), float(m.group(2) or 0))
    if tag == 'path':
        return parse_path(a['d'], off)
    if tag == 'rect':
        rx = length(a['rx'], 'rx') if 'rx' in a else None
        ry = length(a['ry'], 'ry') if 'ry' in a else None
        return parse_path(rect_path(length(a.get('x', 0), 'x'), length(a.get('y', 0), 'y'), length(a['width'], 'width'), length(a['height'], 'height'), rx, ry), off)
    if tag == 'circle':
        r = length(a['r'], 'r')
        return parse_path(ellipse_path(length(a.get('cx', 0), 'cx'), length(a.get('cy', 0), 'cy'), r, r), off)
    if tag == 'ellipse':
        return parse_path(ellipse_path(length(a.get('cx', 0), 'cx'), length(a.get('cy', 0), 'cy'), length(a['rx'], 'rx'), length(a['ry'], 'ry')), off)
    raise Refused(f'element <{tag}> is not supported')


def layer(el, style, knock):
    """One drawable element as a layer: (flags, width, opacity, subs)."""
    for k in el.attrib:
        if k not in KNOWN:
            raise Refused(f'attribute {k!r} is not supported')
    fill, stroke = style.get('fill', 'black'), style.get('stroke', 'none')
    ink = ('#000', '#000000', 'black') if knock else ('currentColor',)
    for name, value in (('fill', fill), ('stroke', stroke)):
        if value not in ink + ('none',):
            raise Refused(f'{name}={value!r}: {"a mask shape is black" if knock else "the set draws in currentColor"}')
    width = length(style.get('stroke-width', '1'), 'stroke-width') if stroke != 'none' else 0.0
    flags = []
    if fill != 'none':
        flags.append('LAB_ICON_LAYER_FILL')
        rule = style.get('fill-rule', 'nonzero')
        if rule not in ('nonzero', 'evenodd'):
            raise Refused(f'fill-rule={rule!r}')
        if rule == 'evenodd':
            flags.append('LAB_ICON_LAYER_EVENODD')
    if width > 0:
        flags.append('LAB_ICON_LAYER_STROKE')
        if style.get('stroke-linecap', 'butt') != 'round' or style.get('stroke-linejoin', 'miter') != 'round':
            raise Refused('strokes are drawn with round caps and joins only')
    if knock:
        flags.append('LAB_ICON_LAYER_KNOCK')
    if not flags or flags == ['LAB_ICON_LAYER_KNOCK']:
        return None
    opacity = length(el.attrib.get('opacity', '1'), 'opacity')
    subs = geometry(el)
    pattern = style.get('stroke-dasharray', 'none')
    if pattern != 'none':
        if fill != 'none':
            raise Refused('a dashed stroke on a filled shape')
        subs = dash(subs, [length(v, 'stroke-dasharray') for v in re.split(r'[\s,]+', pattern.strip())])
    return flags, width, opacity, subs


def styled(parent, el):
    s = dict(parent)
    for k in INHERITED:
        if k in el.attrib:
            s[k] = el.attrib[k]
    return s


def icon_layers(path):
    root = ET.parse(path).getroot()
    if root.attrib.get('viewBox', '0 0 24 24').split() != ['0', '0', '24', '24']:
        raise Refused('the grid is 24 units: viewBox 0 0 24 24')
    masks = {}
    for m in root.iter(NS + 'mask'):
        kids = [k for k in m if k.tag != NS + 'title']
        if not kids or kids[0].tag != NS + 'rect' or kids[0].attrib.get('fill') not in ('#fff', '#ffffff', 'white'):
            raise Refused(f'mask {m.attrib.get("id")}: a white rectangle first, then black shapes')
        r = kids[0].attrib
        if float(r['x']) > 0 or float(r['y']) > 0 or float(r['x']) + float(r['width']) < 24 or float(r['y']) + float(r['height']) < 24:
            raise Refused(f'mask {m.attrib.get("id")}: the white rectangle must cover the grid')
        masks[m.attrib['id']] = kids[1:]
    out = []
    root_style = styled({}, root)

    def walk(node, style):
        start = len(out)
        for el in node:
            tag = el.tag[len(NS):]
            if tag in ('title', 'desc', 'defs'):
                continue
            s = styled(style, el)
            if tag == 'g':
                if 'opacity' in el.attrib:
                    raise Refused('opacity on a group')
                mask = el.attrib.get('mask')
                if mask and len(out) != start:
                    raise Refused('a masked group after other drawing: the hole would also cut what is not in the group')
                walk(el, s)
                if mask:
                    m = re.fullmatch(r'url\(#([^)]+)\)', mask)
                    if not m or m.group(1) not in masks:
                        raise Refused(f'mask {mask!r} not found')
                    for hole in masks[m.group(1)]:
                        made = layer(hole, styled(root_style, hole), True)   # mask content inherits from the mask's own ancestors: the root
                        if made:
                            out.append(made)
                continue
            made = layer(el, s, False)
            if made:
                out.append(made)
    walk(root, root_style)
    if not out:
        raise Refused('nothing drawn')
    return out


# ---------------------------------------------------------------- the table
def num(v):
    s = f'{v:.3f}'.rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


def generate():
    files = sorted(SOURCE.glob('*.svg'))
    if not files:
        raise SystemExit(f'no SVG in {SOURCE}')
    names, points, layers, shapes = [], [], [], []
    for f in files:
        name = f.stem
        if not re.fullmatch(r'[a-z][a-z0-9-]*', name):
            raise SystemExit(f'{f.name}: the name of an icon is lower case words joined by "-"')
        try:
            made = icon_layers(f)
        except Refused as e:
            raise SystemExit(f'{f.name}: {e}')
        first = len(layers)
        for flags, width, opacity, subs in made:
            verbs, at = '', len(points)
            for start, seg, closed in subs:
                verbs += 'M'; points.append(start)
                for o in seg:
                    verbs += o[0]; points.extend(o[1:])
                if closed:
                    verbs += 'Z'
            layers.append((verbs, at, width, opacity, '|'.join(flags)))
        shapes.append((name, first, len(layers) - first))
        names.append(name)
    enum = ',\n'.join(f'    LAB_ICON_SHAPE_{n.upper().replace("-", "_")}' for n in names)
    lines = [f'/* Generated by tools/generate_icons.py from the SVG files of assets/icons ({len(names)} icons, {len(layers)} layers, {len(points)} points); edit the SVGs, not this file. */',
             '#ifndef LAB_ICONS_GENERATED_H', '#define LAB_ICONS_GENERATED_H',
             'enum {', enum + ',', '    LAB_ICON_SHAPE_COUNT', '};',
             f'static const float icon_points[{2 * len(points)}]={{']
    row = []
    for i, (x, y) in enumerate(points):
        row.append(f'{num(x)},{num(y)}')
        if len(row) == 12 or i == len(points) - 1:
            lines.append('    ' + ','.join(row) + ',')
            row = []
    lines.append('};')
    lines.append(f'static const LabIconLayer icon_layers[{len(layers)}]={{')
    for verbs, at, width, opacity, flags in layers:
        lines.append(f'    {{"{verbs}",icon_points+{2 * at},{num(width)},{num(opacity)},{flags}}},')
    lines.append('};')
    lines.append('static const LabIconShape icon_shapes[LAB_ICON_SHAPE_COUNT]={')
    for name, first, count in shapes:
        lines.append(f'    {{"{name}",icon_layers+{first},{count}}},')
    lines.append('};')
    lines.append('#endif')
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    text = generate()
    if '--check' in sys.argv:
        if not OUT.exists() or OUT.read_text() != text:
            raise SystemExit(f'{OUT.relative_to(ROOT)} is stale: run python3 tools/generate_icons.py')
        print(f'PASS: {OUT.relative_to(ROOT)} matches assets/icons')
    else:
        OUT.write_text(text)
        print(f'wrote {OUT.relative_to(ROOT)}')
