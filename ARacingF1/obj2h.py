#!/usr/bin/env python3
"""OBJ + MTL -> C headers for A-Racing F1 3D (Arduboy), filled-polygon build.

Emits, per model: welded vertices, triangles with a 0..4 shade index, a packed
face normal and centroid for back-face culling and depth sorting, plus - for
the track - a centreline with separate left/right road limits for physics and
collisions.

The shade comes from the material's Kd, not from its name: the two .mtl files
number their greys in opposite directions, and Kd is what Blender actually
shows in the viewport.
"""
import math, collections, json, sys, os

TRACK_OBJ = TRACK_NAME = None     # set per circuit by build_track()
CAR_OBJ   = 'F1-player-car.obj'
CAR_MTL   = 'F1-player-car.mtl'

CAR_Q  = 16          # car vertices in 1/16 world units
CEN_N  = 64          # centreline nodes (power of two: the code masks with &63)
UP_DOT = 0.7         # a face is "ground" if its normal is within ~45 deg of up

# Blender units -> world units. The models were re-exported at roughly a sixth
# of their old size, so one factor restores the absolute scale the physics was
# tuned at. It is pinned to the CAR, not the road: 0.835 Blender units across
# the front axle must come out as the 4.58 world units the handling, the camera
# distance and the collision radii all assume.
WORLD = 4.581 / 0.83492      # = 5.4868

# start/finish: marked on the screenshot -- the light (S3) stripe across the
# left straight, between the two pit buildings. The lap runs up that straight,
# which is -Z in the .obj (Blender's +Y).
START_HINT = (0.0, -59.6 * WORLD)    # the light stripe across the left straight
START_DIR  = (0.0, -1.0)              # up the straight in Blender's top view


# ----------------------------------------------------------------- loading
def load_obj(path):
    """Track vertices come back already in world units; the cars are scaled
    later by emit(), because they also get centred and quantised.

    X is mirrored on the way in. The .obj is right-handed (Y up); the engine
    puts +X on the right of the screen when it looks down +Z, which is the
    left-handed way round. Without this every model came out as its mirror
    image: a right-hander in Blender was a left-hander in the game, and a
    circuit drawn clockwise was driven anticlockwise -- which looks for all
    the world like driving it backwards. A mirror also turns every face inside
    out, so the corner order is reversed with it."""
    s = WORLD if os.path.basename(path).startswith('track_') else 1.0
    V, F, Mat = [], [], []
    cur = None
    for ln in open(path):
        t = ln.split()
        if not t:
            continue
        if t[0] == 'v':
            x, y, z = (float(c) * s for c in t[1:4])
            V.append([-x, y, z])
        elif t[0] == 'usemtl':
            cur = t[1]
        elif t[0] == 'f':
            F.append([int(x.split('/')[0]) for x in t[1:]][::-1])
            Mat.append(cur)
    return V, F, Mat


def load_mtl(path):
    kd, cur = {}, None
    for ln in open(path):
        t = ln.split()
        if not t:
            continue
        if t[0] == 'newmtl':
            cur = t[1]
        elif t[0] == 'Kd' and cur:
            kd[cur] = float(t[1])
    return kd


def lin2srgb(c):
    return 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055


# The seven greys of the palette, S0..S6: #000 #222 #444 #808080 #999 #BBB
# #FFF. Each is one of the 4x4 Bayer levels (0, 2, 4, 8, 10, 12, 16 of 16) --
# see grey-dither-table.png. They are not evenly spaced, so a material snaps
# to the nearest of them rather than being quantised on a linear ramp.
RAMP = [v / 255.0 for v in (0x00, 0x22, 0x44, 0x80, 0x99, 0xBB, 0xFF)]   # S0..S6

def shade_of(name, kd):
    """0 = black .. 6 = white, taken from the material's Kd (linear; the
    palette is in sRGB, so convert before snapping to the nearest S0..S6)."""
    s = lin2srgb(kd)
    return min(range(len(RAMP)), key=lambda i: abs(RAMP[i] - s))


def palette_report(path_mtl, used):
    """Check every material against the S0..S6 table: the hex Blender will
    show, the tone it lands on, and a warning when it is not one of the seven
    or when its name says one S and its colour another."""
    kd = load_mtl(path_mtl)
    bad = 0
    for m in sorted(set(used)):
        if m not in kd:
            print("  !! %-10s has no Kd in %s" % (m, path_mtl)); bad += 1; continue
        v = int(round(lin2srgb(kd[m]) * 255))
        i = shade_of(m, kd[m])
        exact = abs(v - int(round(RAMP[i] * 255))) <= 2
        named = m[1] if len(m) > 1 and m[0] == 'S' and m[1].isdigit() else None
        note = []
        if not exact:
            note.append("not in the palette, drawn as S%d" % i)
        if named is not None and int(named) != i:
            note.append("named S%s but coloured as S%d" % (named, i))
        print("  %s %-10s #%02X%02X%02X -> S%d #%02X%s" % ("!!" if note else "ok", m, v, v, v, i,
              int(round(RAMP[i] * 255)), ("   <- " + "; ".join(note)) if note else ""))
        bad += bool(note)
    return bad


def weld(V, F, Mat, eps=3):
    key, remap, NV = {}, {}, []
    for i, v in enumerate(V, 1):
        k = tuple(round(c, eps) for c in v)
        if k not in key:
            key[k] = len(NV) + 1
            NV.append(v)
        remap[i] = key[k]
    NF, NM = [], []
    for f, m in zip(F, Mat):
        g = [remap[i] for i in f]
        h = [g[j] for j in range(len(g)) if g[j] != g[(j + 1) % len(g)]]
        if len(set(h)) >= 3:
            NF.append(h)
            NM.append(m)
    return NV, NF, NM


def triangulate(F, Mat):
    T, TM = [], []
    for f, m in zip(F, Mat):
        for k in range(1, len(f) - 1):          # fan; Blender's quads are convex
            T.append([f[0], f[k], f[k + 1]])
            TM.append(m)
    return T, TM


def polygons(V, F, Mat):
    """Keep a quad whole when it is flat and convex; split anything else.

    The renderer fills convex polygons of up to four corners. Drawing a road
    slab as one quad instead of two triangles projects four corners instead
    of six and paints each screen column once instead of twice -- the two
    halves of a quad overlap across its diagonal in nearly every column. A
    quad that is bent or concave would be filled as its convex hull, so those
    are still cut into triangles."""
    P, PM = [], []
    nq = 0
    for f, m in zip(F, Mat):
        if len(f) == 4:
            a, b, c, d = (V[i - 1] for i in f)
            n = face_normal(V, f)
            u = [b[k] - a[k] for k in range(3)]
            w = [c[k] - a[k] for k in range(3)]
            size = max(math.dist(a, c), math.dist(b, d)) or 1.0
            off = abs(sum(n[k] * (d[k] - a[k]) for k in range(3)))
            # convex: every turn the same way round the face normal
            def turn(p, q, r):
                x = [q[k] - p[k] for k in range(3)]
                y = [r[k] - q[k] for k in range(3)]
                cr = [x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]]
                return sum(cr[k] * n[k] for k in range(3))
            pts = [a, b, c, d]
            turns = [turn(pts[k], pts[(k + 1) % 4], pts[(k + 2) % 4]) for k in range(4)]
            if off < 0.01 * size and all(t > 0 for t in turns):
                P.append(list(f)); PM.append(m); nq += 1
                continue
        for k in range(1, len(f) - 1):
            P.append([f[0], f[k], f[k + 1]]); PM.append(m)
    return P, PM, nq


def face_normal(V, f):
    a, b, c = (V[i - 1] for i in f[:3])
    u = [b[k] - a[k] for k in range(3)]
    w = [c[k] - a[k] for k in range(3)]
    n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]
    L = math.sqrt(sum(x * x for x in n)) or 1.0
    return [x / L for x in n]


# ------------------------------------------------------------- centreline
def boundary_loops(F):
    cnt = collections.Counter()
    for f in F:
        for i in range(len(f)):
            a, b = f[i], f[(i + 1) % len(f)]
            cnt[(min(a, b), max(a, b))] += 1
    adj = collections.defaultdict(list)
    for e, c in cnt.items():
        if c == 1:
            adj[e[0]].append(e[1])
            adj[e[1]].append(e[0])
    seen, loops = set(), []
    for s in list(adj):
        if s in seen:
            continue
        loop, prev, cur = [s], None, s
        seen.add(s)
        while True:
            nx = [n for n in adj[cur] if n != prev and n not in seen]
            if not nx:
                break
            prev, cur = cur, nx[0]
            seen.add(cur)
            loop.append(cur)
        loops.append(loop)
    loops.sort(key=len, reverse=True)
    return loops


def resample(V, loop, N):
    P = [V[i - 1] for i in loop] + [V[loop[0] - 1]]
    seg = [math.dist((P[i][0], P[i][2]), (P[i + 1][0], P[i + 1][2])) for i in range(len(P) - 1)]
    cum = [0.0]
    for s in seg:
        cum.append(cum[-1] + s)
    L = cum[-1]
    out = []
    for k in range(N):
        t = L * k / N
        j = 0
        while cum[j + 1] < t:
            j += 1
        fr = (t - cum[j]) / seg[j]
        out.append([P[j][c] + (P[j + 1][c] - P[j][c]) * fr for c in range(3)])
    return out


def project_on_polyline(p, B):
    best = None
    for j in range(len(B)):
        q, r = B[j], B[(j + 1) % len(B)]
        ux, uz = r[0] - q[0], r[2] - q[2]
        L2 = ux * ux + uz * uz
        t = 0.0 if L2 == 0 else ((p[0] - q[0]) * ux + (p[2] - q[2]) * uz) / L2
        t = max(0.0, min(1.0, t))
        c = [q[k] + (r[k] - q[k]) * t for k in range(3)]
        d = math.dist((p[0], p[2]), (c[0], c[2]))
        if best is None or d < best[0]:
            best = (d, c)
    return best[1]


ROAD_PTS = set()      # corners of the road ribbon, filled by tarmac_strip()

def tarmac_strip(V, F, Mat):
    """The drivable surface used to be found as "flat at y == 0". That stopped
    working the moment the corners were banked, so the test is now: the face
    points roughly upward and wears the material most of the ground wears.
    That also drops the gantry panel over the start line, which is painted the
    road's material but hangs upside down above it."""
    ground = [i for i, f in enumerate(F) if face_normal(V, f)[1] > UP_DOT]
    global ROAD_MAT
    dom = collections.Counter(Mat[i] for i in ground).most_common(1)[0][0]
    ROAD_MAT = dom
    strip = [i for i in ground if Mat[i] == dom]
    # Other upward faces can wear the road's material too -- the roof of the
    # grandstand does. Only the largest piece joined edge to edge is the road.
    e2f = collections.defaultdict(list)
    for i in strip:
        f = F[i]
        for k in range(len(f)):
            a, b = f[k], f[(k + 1) % len(f)]
            e2f[(min(a, b), max(a, b))].append(i)
    nb = collections.defaultdict(set)
    for fs in e2f.values():
        for a in fs:
            for b in fs:
                if a != b: nb[a].add(b)
    seen, best = set(), []
    for i in strip:
        if i in seen: continue
        comp, todo = [], [i]
        seen.add(i)
        while todo:
            j = todo.pop(); comp.append(j)
            for k in nb[j]:
                if k not in seen: seen.add(k); todo.append(k)
        if len(comp) > len(best): best = comp
    print("tarmac: %d faces of '%s' (%d set aside)" % (len(best), dom, len(strip) - len(best)))
    ROAD_PTS.clear()
    for i in best:
        for j in F[i]:
            ROAD_PTS.add(tuple(round(c, 2) for c in V[j - 1]))
    return sorted(best)


def strip_rims(V, F, strip):
    """Walk the ribbon and hand back its two rims as ordered point lists.

    Two shapes turn up. An OPEN ribbon stops either side of the start/finish
    line, so its boundary is a single cycle; cutting that cycle at the two end
    caps leaves the two rims, and a cap is the boundary edge of an end face
    that runs across the ribbon rather than along it. A CLOSED ribbon -- which
    is what the re-modelled track is -- has no caps at all: its boundary is
    already two separate cycles, one per rim, and there is nothing to cut."""
    e2f = collections.defaultdict(list)
    for i in strip:
        f = F[i]
        for k in range(len(f)):
            a, b = f[k], f[(k + 1) % len(f)]
            e2f[(min(a, b), max(a, b))].append(i)
    dual = collections.defaultdict(list)
    for e, fs in e2f.items():
        if len(fs) == 2:
            dual[fs[0]].append(fs[1]); dual[fs[1]].append(fs[0])
    ends = [i for i in strip if len(dual[i]) <= 1]

    if not ends:                                   # closed loop: rims as-is
        bnd = [e for e, fs in e2f.items() if len(fs) == 1]
        adj = collections.defaultdict(list)
        for a, b in bnd:
            adj[a].append(b); adj[b].append(a)
        if any(len(v) != 2 for v in adj.values()):
            raise SystemExit("closed tarmac boundary is not two clean rims")
        rims, seen = [], set()
        for s0 in list(adj):
            if s0 in seen:
                continue
            chain, prev, cur = [s0], None, s0
            seen.add(s0)
            while True:
                nx = [n for n in adj[cur] if n != prev and n not in seen]
                if not nx:
                    break
                prev, cur = cur, nx[0]
                seen.add(cur)
                chain.append(cur)
            rims.append([V[i - 1] for i in chain])
        if len(rims) != 2:
            raise SystemExit("closed tarmac has %d boundary loops, not 2" % len(rims))
        print("tarmac: closed ribbon, rims of %d and %d points"
              % (len(rims[0]), len(rims[1])))
        # the two rims may wind in opposite senses; make them agree so that
        # pairing a point with its projection does not fold the road
        def signed_area(P):
            return sum(P[i][0] * P[(i + 1) % len(P)][2] - P[(i + 1) % len(P)][0] * P[i][2]
                       for i in range(len(P)))
        if signed_area(rims[0]) * signed_area(rims[1]) < 0:
            rims[1] = rims[1][::-1]
        return rims[0], rims[1]

    if len(ends) != 2:
        raise SystemExit("tarmac is not a simple open ribbon (%d ends)" % len(ends))

    cen_of = lambda i: [sum(V[j - 1][k] for j in F[i]) / len(F[i]) for k in range(3)]
    caps = []
    for i in ends:
        nb = cen_of(dual[i][0]); me = cen_of(i)
        dx, dz = nb[0] - me[0], nb[2] - me[2]
        L = math.hypot(dx, dz) or 1.0
        dx, dz = dx / L, dz / L
        f = F[i]
        best = None
        for k in range(len(f)):
            a, b = f[k], f[(k + 1) % len(f)]
            e = (min(a, b), max(a, b))
            if len(e2f[e]) != 1:
                continue
            ex, ez = V[b - 1][0] - V[a - 1][0], V[b - 1][2] - V[a - 1][2]
            eL = math.hypot(ex, ez) or 1.0
            align = abs((ex * dx + ez * dz) / eL)      # 0 = square across
            if best is None or align < best[0]:
                best = (align, e)
        caps.append(best[1])

    adj = collections.defaultdict(list)
    for e, fs in e2f.items():
        if len(fs) == 1 and e not in caps:
            adj[e[0]].append(e[1]); adj[e[1]].append(e[0])
    rims = []
    seen = set()
    for s0 in [caps[0][0], caps[0][1]]:
        if s0 in seen:
            continue
        chain, prev, cur = [s0], None, s0
        seen.add(s0)
        while True:
            nx = [n for n in adj[cur] if n != prev and n not in seen]
            if not nx:
                break
            prev, cur = cur, nx[0]
            seen.add(cur)
            chain.append(cur)
        rims.append([V[i - 1] for i in chain])
    if len(rims) != 2:
        raise SystemExit("could not split the ribbon into two rims")
    # make both run the same way along the ribbon
    if math.dist(rims[0][0], rims[1][0]) > math.dist(rims[0][0], rims[1][-1]):
        rims[1] = rims[1][::-1]
    return rims[0], rims[1]


def find_start(V, F, Mat):
    """The start line: an upward face lying across the road -- every corner on
    the road's edges -- in a tone other than the road's. Its centre in x/z."""
    road_rgb = None
    for i, f in enumerate(F):
        if face_normal(V, f)[1] <= UP_DOT or Mat[i] == ROAD_MAT:
            continue
        if all(tuple(round(c, 2) for c in V[j - 1]) in ROAD_PTS for j in f):
            cx = sum(V[j - 1][0] for j in f) / len(f); cz = sum(V[j - 1][2] for j in f) / len(f)
            print("start line: '%s' face at x %.0f z %.0f" % (Mat[i], cx, cz))
            return (cx, cz)
    print("start line: none found, starting at the first road vertex")
    return None


def build_centreline(V, F, Mat, N):
    global START_HINT
    A, B = strip_rims(V, F, tarmac_strip(V, F, Mat))
    if START_HINT is None:
        START_HINT = find_start(V, F, Mat) or (A[0][0], A[0][2])
    pts = []
    for a in A:
        b = project_on_polyline(a, B + [B[0]])
        pts.append(([(a[k] + b[k]) / 2 for k in range(3)], a, b))

    # close the ring across the start/finish gap and resample it evenly, so no
    # node ends up spanning that whole straight
    seg = [math.dist((pts[i][0][0], pts[i][0][2]),
                     (pts[(i + 1) % len(pts)][0][0], pts[(i + 1) % len(pts)][0][2]))
           for i in range(len(pts))]
    cum = [0.0]
    for x in seg:
        cum.append(cum[-1] + x)
    total = cum[-1]
    C, RA, RB = [], [], []
    for k in range(N):
        t = total * k / N
        j = 0
        while cum[j + 1] < t:
            j += 1
        fr = (t - cum[j]) / (seg[j] or 1.0)
        p0, p1 = pts[j], pts[(j + 1) % len(pts)]
        C.append([p0[0][c] + (p1[0][c] - p0[0][c]) * fr for c in range(3)])
        RA.append([p0[1][c] + (p1[1][c] - p0[1][c]) * fr for c in range(3)])
        RB.append([p0[2][c] + (p1[2][c] - p0[2][c]) * fr for c in range(3)])

    area = sum(C[i][0] * C[(i + 1) % N][2] - C[(i + 1) % N][0] * C[i][2] for i in range(N))
    if area < 0:
        C = C[:1] + C[:0:-1]; RA = RA[:1] + RA[:0:-1]; RB = RB[:1] + RB[:0:-1]

    k0 = min(range(N), key=lambda i: (C[i][0] - START_HINT[0]) ** 2 + (C[i][2] - START_HINT[1]) ** 2)
    tan = (C[(k0 + 1) % N][0] - C[k0][0], C[(k0 + 1) % N][2] - C[k0][2])
    if tan[0] * START_DIR[0] + tan[1] * START_DIR[1] < 0:
        C = C[::-1]; RA = RA[::-1]; RB = RB[::-1]
        k0 = N - 1 - k0
    C = C[k0:] + C[:k0]; RA = RA[k0:] + RA[:k0]; RB = RB[k0:] + RB[:k0]

    WL, WR = [], []
    for i in range(N):
        fx_ = C[(i + 1) % N][0] - C[i - 1][0]
        fz_ = C[(i + 1) % N][2] - C[i - 1][2]
        L = math.hypot(fx_, fz_) or 1.0
        rx, rz = fz_ / L, -fx_ / L
        wl = wr = 0.0
        for P in (RA[i], RB[i]):
            d = (P[0] - C[i][0]) * rx + (P[2] - C[i][2]) * rz
            if d >= 0:
                wr = max(wr, d)
            else:
                wl = max(wl, -d)
        WL.append(wl); WR.append(wr)
    for _ in range(2):
        WL = [(WL[i - 1] + 2 * WL[i] + WL[(i + 1) % N]) / 4 for i in range(N)]
        WR = [(WR[i - 1] + 2 * WR[i] + WR[(i + 1) % N]) / 4 for i in range(N)]
    return C, WL, WR, RA, RB


def carray(name, vals, ctype, per_line=12):
    s = "const %s %s[%d] PROGMEM = {\n" % (ctype, name, len(vals))
    for i in range(0, len(vals), per_line):
        s += "  " + ", ".join(str(v) for v in vals[i:i + per_line]) + ",\n"
    return s[:-2] + "\n};\n"


# ---- the track goes to the FX flash chip ---------------------------------
# One 30-byte record per face, faces grouped by centreline node and, inside a
# node, road surface first. A record carries its corners whole -- no index
# into a vertex table -- because the FX chip is read as a stream: a new
# address costs a 4-byte command, the next byte costs one clock-out.
#   0  u16  flags: 0-2 shade, 3-8 node, 9 two-sided, 10-13 reach, 14 triangle,
#           15 road
#   2  4 x { i16 x, i16 z, i8 y }           (a triangle's 4th is zeros)
#  22  4 x u16 vertex number, for the corner cache
# Only two small tables stay in the program: where each node's faces start,
# and where its non-road faces start.
REC = 30
TRACK_TABLES = {}
ROAD_MAT = None


def make_backdrop(name, H=23):
    """backdrop_<name>.png (128x64, black/white) -> sky_<name>.bin + its ground
    tile. The picture's horizon is its lowest all-white row; it lands on screen
    row H (which ends a page, so the sky is whole pages). Above the picture is
    open sky; below the horizon the picture's own 4x8 grass tile repeats."""
    from PIL import Image
    im = Image.open('backdrop_%s.png' % name).convert('L')
    assert im.size == (128, 64), im.size
    P = lambda x, y: 1 if im.getpixel((x, y)) > 127 else 0
    hz = max(y for y in range(64) if all(P(x, y) for x in range(128)))
    shift = hz - H
    def screen(x, y):
        iy = y + shift
        return 1 if iy < 0 else P(x, min(iy, 63))
    pages = (H + 1) // 8
    sky = bytes(sum(screen(x, pg * 8 + r) << r for r in range(8)) for pg in range(pages) for x in range(128))
    ground = [sum(screen(x, H + 1 + r) << r for r in range(8)) for x in range(4)]
    open('sky_%s.bin' % name, 'wb').write(sky)
    print("backdrop '%s': horizon row %d -> screen %d" % (name, hz, H))
    return ground, H, pages


def write_tracks_h(info):
    """tracks.h: per circuit, the two node tables and the numbers the engine
    needs, and a table of circuits pointing at their parts on the FX chip
    (offsets from fxdata.h, which fxbuild.py writes)."""
    out = ["// generated by obj2h.py -- do not edit. Faces, centreline and sky of",
           "// every circuit are on the FX chip (fxdata.bin); this is what stays in",
           "// the program.", "#pragma once", "#include <stdint.h>",
           "#ifndef PROGMEM", "#define PROGMEM", "#endif", '#include "fxdata.h"', "",
           "#define CEN_N %d" % CEN_N, "#define CEN_REC 17", "#define TRK_REC %d" % REC,
           "#define N_TRACKS %d" % len(info), ""]
    hs = set()
    for t in info:
        n = t['name']; T = TRACK_TABLES[n]
        ground, H, pages = make_backdrop(n)
        hs.add((H, pages))
        t.update(ground=ground)
    assert len(hs) == 1, "every backdrop has to put its horizon on the same row"
    H, pages = hs.pop()
    out += ["#define BG_HORIZON %d   // where every backdrop's horizon lands" % H,
            "#define BG_PAGES   %d" % pages, "",
            "typedef struct {",
            "    uint32_t faces, cen, sky;      // on the FX chip, from FX_DATA_PAGE",
            "    uint16_t menu;                 // its race set-up picture (art.py)",
            "    uint32_t nodes;                // per node: first face, first non-road face (FX)",
            "    uint8_t nf, rroad, robj;       // faces; how far road / other faces reach",
            "    uint8_t ground[4];             // grass tile under the horizon",
            "    uint8_t pace;                  // fastest rival's skill, /64",
            "    uint8_t nameEnd;               // x just after its name in that picture",
            "} TrackDef;", "",
            "const TrackDef trackDefs[N_TRACKS] PROGMEM = {"]
    for t in info:
        n = t['name']; T = TRACK_TABLES[n]; N = n.upper()
        out.append('    { FX_TRK_%s, FX_CEN_%s, FX_SKY_%s, FX_IMG_SETUP_%s, FX_TRK_%s + %d * TRK_REC, %d, %d, %d, { %s }, %d, %d },'
                   % (N, N, N, N, N, T['nf'], T['nf'], T['rroad'], T['robj'],
                      ", ".join("0x%02X" % b for b in t['ground']), t['pace'], 9 + 4 * len(t['title'])))
    out.append("};")
    open('tracks.h', 'w').write("\n".join(out) + "\n")
    print("tracks.h: %d circuits" % len(info))

def emit_track_fx(header, V, recs, vv, nquads, sh):
    import struct
    recs.sort()
    blob = bytearray()
    first, objs = [0] * (CEN_N + 1), [0] * CEN_N
    k = 0
    for n in range(CEN_N):
        first[n] = k
        while k < len(recs) and recs[k][0] == n and recs[k][1] == 0: k += 1
        objs[n] = k
        while k < len(recs) and recs[k][0] == n: k += 1
    first[CEN_N] = k
    assert k == len(recs)
    rmax_road = rmax_obj = 0
    for seg, notroad, _, flags, f in recs:
        r = (flags >> 10) & 15
        if notroad: rmax_obj = max(rmax_obj, r)
        else: rmax_road = max(rmax_road, r)
        b = struct.pack('<H', flags)
        for c in range(4):                      # coordinates first ...
            if c < len(f):
                i = f[c] - 1
                x, y, z = vv[i * 3], vv[i * 3 + 1], vv[i * 3 + 2]
                assert -128 <= y <= 127, "track: a height does not fit int8"
                b += struct.pack('<hhb', x, z, y)
            else:
                b += bytes(5)
        for c in range(4):                      # ... vertex numbers last: only pass 2 wants them
            b += struct.pack('<H', f[c] - 1 if c < len(f) else 0)
        assert len(b) == REC
        blob += b
    assert len(recs) <= 255, "track: more than 255 faces for 8-bit face numbers"
    # after the faces, per node: its first face and its first non-road face,
    # then the end -- so node n is three bytes at 2n: first, obj, next first
    blob += bytes(v for n in range(CEN_N) for v in (first[n], objs[n])) + bytes([first[CEN_N]])
    open('trk_%s.bin' % TRACK_NAME, 'wb').write(blob)
    TRACK_TABLES[TRACK_NAME] = dict(first=first, objs=objs, nf=len(recs),
                                    rroad=rmax_road, robj=rmax_obj, fx=len(blob))
    print("TRK    %3d verts %3d faces (%d quads)  shades %s  FX %d B"
          % (len(V), len(recs), nquads, dict(collections.Counter(sh)), len(blob)))
    return len(first) + len(objs)
    out = ["// generated by obj2h.py -- do not edit. The faces themselves are in",
           "// trk.bin, which goes to the FX chip inside fxdata.bin.",
           "#pragma once", "#include <stdint.h>",
           "#ifndef PROGMEM", "#define PROGMEM", "#endif", "",
           "#define TRK_NV %d" % len(V), "#define TRK_NF %d" % len(recs),
           "#define TRK_REC %d" % REC,
           "#define TRK_RMAX_ROAD %d    // farthest a road face reaches past its node" % rmax_road,
           "#define TRK_RMAX_OBJ  %d    // ... and anything else" % rmax_obj, ""]
    out.append(carray("trk_node", first, "uint8_t", 16))
    out.append(carray("trk_obj", objs, "uint8_t", 16))
    open(header, 'w').write("\n".join(out) + "\n")
    print("TRK    %3d verts %3d faces (%d quads)  shades %s  FX %d B, program %d B"
          % (len(V), len(recs), nquads, dict(collections.Counter(sh)), len(blob), len(first) + len(objs)))
    return len(first) + len(objs)


def emit(tag, path_obj, path_mtl, header, scale=1.0, q=1, centre=False,
         forward_flip=False, C=None):
    V, F, Mat = weld(*load_obj(path_obj))
    F, Mat, nquads = polygons(V, F, Mat)
    kd = load_mtl(path_mtl)
    print("palette check, %s:" % path_mtl)
    palette_report(path_mtl, Mat)
    sh = [shade_of(m, kd.get(m, 0.5)) for m in Mat]

    xs = [v[0] for v in V]; ys = [v[1] for v in V]; zs = [v[2] for v in V]
    ox = oy = oz = 0.0
    if centre:
        ox, oy, oz = (min(xs) + max(xs)) / 2, min(ys), (min(zs) + max(zs)) / 2
    sgn = -1.0 if forward_flip else 1.0

    def xf(v):
        return (sgn * (v[0] - ox) * scale * q,
                (v[1] - oy) * scale * q,
                sgn * (v[2] - oz) * scale * q)

    vv = []
    for v in V:
        x, y, z = xf(v)
        vv += [int(round(x)), int(round(y)), int(round(z))]

    # a face whose every edge belongs to nothing else is a standalone sheet --
    # the stylised trees are exactly that. Those get drawn from both sides,
    # because a sheet has no inside for back-face culling to hide.
    edge_count = collections.Counter()
    for f in F:
        for k in range(len(f)):
            a, b = f[k], f[(k + 1) % len(f)]
            edge_count[(min(a, b), max(a, b))] += 1

    idx, nor, cen_f, shseg, xtra, recs = [], [], [], [], [], []
    for f, s in zip(F, sh):
        idx += [i - 1 for i in f] + [0] * (4 - len(f))
        n = face_normal(V, f)
        if forward_flip:
            n = [-n[0], n[1], -n[2]]
        nor += [max(-127, min(127, int(round(c * 127)))) for c in n]
        pts = [xf(V[i - 1]) for i in f]
        cx = sum(p[0] for p in pts) / len(f); cy = sum(p[1] for p in pts) / len(f); cz = sum(p[2] for p in pts) / len(f)
        cen_f += [int(round(cx)), int(round(cy)), int(round(cz))]
        seg = reach = 0
        if C is not None:
            near = lambda x, z: min(range(len(C)), key=lambda k: (x - C[k][0]) ** 2 + (z - C[k][2]) ** 2)
            wx = sum(V[i - 1][0] for i in f) / len(f)
            wz = sum(V[i - 1][2] for i in f) / len(f)
            seg = near(wx, wz)
            # how many nodes the face stretches either side of its centre: a
            # pit building is several nodes long and must stay in the window
            # while any part of it is
            for i in f:
                d = (near(V[i - 1][0], V[i - 1][2]) - seg) % len(C)
                reach = max(reach, min(d, len(C) - d))
            reach = min(reach, 15)
        two = 1 if all(edge_count[(min(f[k], f[(k + 1) % len(f)]),
                                   max(f[k], f[(k + 1) % len(f)]))] == 1
                       for k in range(len(f))) else 0
        # bits: 0-2 shade, 3-8 node, 9 two-sided, 14 triangle
        # bit 15: road surface -- every corner on the ribbon (the start line too).
        # The road is drawn first, near to far, against the occlusion line;
        # everything else after it, far to near, as plain painter's order.
        road = 1 if C is not None and all(tuple(round(c, 2) for c in V[i - 1]) in ROAD_PTS for i in f) else 0
        shseg.append((s & 7) | (seg << 3) | (two << 9) | ((len(f) == 3) << 14) | (road << 15))
        # one more byte per face: bit k = bit 8 of corner k, top nibble = reach.
        # Corners stay 8-bit in trk_f; a ninth bit covers 511 vertices for a
        # quarter of what 16-bit indices cost.
        hi = sum((((i - 1) >> 8) & 1) << k for k, i in enumerate(f))
        xtra.append(hi | (reach << 4))
        recs.append((seg, 1 - road, len(recs), shseg[-1] | (reach << 10), f))

    if tag == 'TRK':
        return emit_track_fx(header, V, recs, vv, nquads, sh)
    wide = len(V) > 256
    assert tag == 'TRK' or not wide, "%s: %d vertices, model indices are 8-bit" % (tag, len(V))
    assert all(-128 <= c <= 127 for c in vv) or not centre, "%s: vertices do not fit int8" % tag

    out = ["// generated by obj2h.py -- do not edit",
           "#pragma once", "#include <stdint.h>",
           "#ifndef PROGMEM", "#define PROGMEM", "#endif", ""]
    out.append("#define %s_NV %d" % (tag, len(V)))
    out.append("#define %s_NF %d" % (tag, len(F)))
    out.append("")
    vtype = "int8_t" if centre else "int16_t"
    if tag == 'TRK':
        # x and z need a word; height never leaves a byte (the tallest thing on
        # the circuit is ~45 units), so it lives apart: 5 bytes a corner, not 6
        ys = vv[1::3]
        assert all(-128 <= y <= 127 for y in ys), "track: a height does not fit int8"
        xz = [c for k in range(0, len(vv), 3) for c in (vv[k], vv[k + 2])]
        out.append(carray("trk_v", xz, "int16_t"))
        out.append(carray("trk_y", ys, "int8_t", 16))
    else:
        out.append(carray("%s_v" % tag.lower(), vv, vtype))
    out.append(carray("%s_f" % tag.lower(), [i & 255 for i in idx], "uint8_t", 16))
    if tag == 'TRK':
        assert len(V) <= 512, "track: %d vertices, 9-bit corners stop at 512" % len(V)
        out.append(carray("trk_x", xtra, "uint8_t", 16))
    if tag != 'TRK':
        out.append(carray("%s_n" % tag.lower(), nor, "int8_t", 18))
        out.append(carray("%s_c" % tag.lower(), cen_f, vtype, 18))
    out.append(carray("%s_ss" % tag.lower(), shseg, "uint16_t", 14))
    open(header, 'w').write("\n".join(out) + "\n")

    bytes_ = (len(vv) * 5 // 3 if tag == 'TRK' else len(vv) * (1 if centre else 2)) + len(idx) + len(shseg) * 2 + (len(xtra) if tag == 'TRK' else 0)
    if tag != 'TRK':
        bytes_ += len(nor) + len(cen_f) * (1 if centre else 2)
    print("%-6s %3d verts %3d faces (%d quads)  shades %s  flash %d B"
          % (tag, len(V), len(F), nquads, dict(collections.Counter(sh)), bytes_))
    return bytes_


# ------------------------------------------------------------------- main
# Every circuit: its .obj/.mtl, and which way round it is driven (a vector in
# the .obj's x/z that the lap direction at the start line should agree with;
# (0, -1) is "up" in Blender's top view). The start line is found in the model
# itself: the one upward face lying across the road in a different tone.
#
# pace: the fastest rival's nerve (/64 of the corner speeds); the rest of the
# field steps down by 2. Set per circuit by racing the test autopilot: the
# leader about 2-4 s quicker over five laps, the back marker well behind.
TRACKS = [
    ('forest', 'track_forest.obj', 'track_forest.mtl', (0.0, -1.0), 58, 'FOREST'),
    ('fields', 'track_fields.obj', 'track_fields.mtl', (0.0, -1.0), 55, 'FIELDS'),
    ('city', 'track_city.obj', 'track_city.mtl', (0.0, -1.0), 58, 'CITY'),
]

def build_track(name, obj, mtl, sdir, pace, title):
    global TRACK_OBJ, START_HINT, START_DIR, TRACK_NAME
    TRACK_OBJ, START_DIR, TRACK_NAME = obj, sdir, name
    START_HINT = None
    print("==== track '%s' (%s)" % (name, obj))
    TV, TF, TM = weld(*load_obj(obj))
    C, WL, WR, RIM_A, RIM_B = build_centreline(TV, TF, TM, CEN_N)

    seg_len = [math.dist((C[i][0], C[i][2]), (C[(i + 1) % CEN_N][0], C[(i + 1) % CEN_N][2]))
               for i in range(CEN_N)]
    print("centreline: %d nodes, lap %.0f units, node spacing %.0f..%.0f"
          % (CEN_N, sum(seg_len), min(seg_len), max(seg_len)))
    print("road reach L %.0f..%.0f  R %.0f..%.0f  (width %.0f..%.0f)"
          % (min(WL), max(WL), min(WR), max(WR),
             min(l + r for l, r in zip(WL, WR)), max(l + r for l, r in zip(WL, WR))))
    print("start node 0 at x %.0f z %.0f" % (C[0][0], C[0][2]))

    b1 = emit('TRK', obj, mtl, None, C=C)

    # ---- per-node data the runtime needs -----------------------------------
    RX, RZ, SLOPE, ROLL, HEAD, NLEN, BEND = [], [], [], [], [], [], []
    for i in range(CEN_N):
        fx_ = C[(i + 1) % CEN_N][0] - C[i - 1][0]
        fz_ = C[(i + 1) % CEN_N][2] - C[i - 1][2]
        L = math.hypot(fx_, fz_) or 1.0
        RX.append(fz_ / L); RZ.append(-fx_ / L)          # unit right of travel
        HEAD.append(math.atan2(fx_ / L, fz_ / L) * 1024 / (2 * math.pi) % 1024)
        NLEN.append(math.dist((C[i][0], C[i][2]),
                              (C[(i + 1) % CEN_N][0], C[(i + 1) % CEN_N][2])))

        # banking, measured across the road rather than assumed
        hi = lo = RIM_A[i]
        for P in (RIM_A[i], RIM_B[i]):
            if (P[0] - C[i][0]) * RX[i] + (P[2] - C[i][2]) * RZ[i] >= 0:
                hi = P
            else:
                lo = P
        span = math.dist((hi[0], hi[2]), (lo[0], lo[2])) or 1.0
        SLOPE.append((hi[1] - lo[1]) / span)             # rise per unit to the right
        ROLL.append(math.atan(SLOPE[-1]) * 1024 / (2 * math.pi))

        ax = C[(i + 1) % CEN_N][0] - C[i][0]; az = C[(i + 1) % CEN_N][2] - C[i][2]
        bx = C[(i + 2) % CEN_N][0] - C[(i + 1) % CEN_N][0]
        bz = C[(i + 2) % CEN_N][2] - C[(i + 1) % CEN_N][2]
        la = math.hypot(ax, az) or 1.0; lb = math.hypot(bx, bz) or 1.0
        BEND.append(math.degrees(math.acos(max(-1.0, min(1.0, (ax*bx + az*bz) / (la*lb))))))

    # A raw per-node bend reading is noisy, and a speed limit that jumps about
    # makes the AI stutter. Smooth it, then carry the minimum backwards a few nodes
    # so the cars slow down BEFORE the corner, not in it.
    #
    # The bend is the angle between two consecutive node chords, so it scales with
    # node length: on this track the nodes are ~42 units instead of the ~25 the
    # original numbers were picked at, and the same corner would read 1.7x tighter.
    # Divide by the node length to get curvature, which is a property of the track,
    # and price that instead. The backward carry is likewise per unit of distance.
    REF_LEN = 25.0
    CURV = [BEND[i] * REF_LEN / max(1.0, NLEN[i]) for i in range(CEN_N)]
    RAW_CURV = CURV[:]
    for _ in range(2):
        CURV = [(CURV[i - 1] + 2 * CURV[i] + CURV[(i + 1) % CEN_N]) / 4 for i in range(CEN_N)]
    # smoothing spreads a short sharp kink over its neighbours and under-reads its
    # apex; the apex is what throws the car wide, so it keeps its raw value
    CURV = [max(a, b) for a, b in zip(CURV, RAW_CURV)]
    # The corner speed is worked out from the handling model itself rather than
    # from a rule of thumb, so it stays right when the car gets faster. Two limits:
    # how fast the car CAN rotate at speed v (full lock fades with speed), and how
    # much it may rotate before the grip budget is spent and it starts to slide.
    # The constants are read out of core.h so the two cannot drift apart.
    import re as _re
    _core = open('core.h').read()
    def _def(name):
        return float(_re.search(r'#define\s+%s\s+(-?\d+)' % name, _core).group(1))
    V_MAX_, STEER_MAX_, STEER_FADE_, GRIP_BUD_ = (_def(n) for n in
        ('V_MAX', 'STEER_MAX', 'STEER_FADE', 'GRIP_BUD'))
    GRIP_OVER = 1.0     # how far past the budget the line is driven: a light drift

    def corner_speed(kappa):
        """Fastest Q8 speed for curvature kappa (1/units)."""
        if kappa < 1e-6:
            return V_MAX_
        best = 0
        for v in range(40, int(V_MAX_) + 1, 4):
            need = v / 256.0 * kappa * 1024 / (2 * math.pi)          # yaw steps per frame
            auth = max(40.0, 256 - v * STEER_FADE_ / V_MAX_)
            can = STEER_MAX_ * auth / 256.0
            if need > can or v * need / 32.0 > GRIP_BUD_ * GRIP_OVER:
                break
            best = v
        return best

    KAPPA = [math.radians(c) / REF_LEN for c in CURV]
    VLIM = [max(30, min(100, int(round(92 * corner_speed(k) / V_MAX_)))) for k in KAPPA]
    for _ in range(3):
        VLIM = [min(VLIM[i], VLIM[(i + 1) % CEN_N] + int(round(12 * NLEN[i] / REF_LEN)))
                for i in range(CEN_N)]

    # Half of these never leave a byte's range, and at 64 nodes every field kept
    # as int16 out of tidiness costs 64 bytes of a part that is 98% full.
    cenw, cenb = [], []
    for i in range(CEN_N):
        cenw += [int(round(C[i][0])), int(round(C[i][2])),
                 int(round(RX[i] * 16384)), int(round(RZ[i] * 16384)),
                 int(round(HEAD[i]))]
        cenb += [int(round(C[i][1])), int(round(WL[i])), int(round(WR[i])),
                 int(round(SLOPE[i] * 256)), int(round(ROLL[i])),
                 VLIM[i], int(round(NLEN[i]))]
    assert all(-128 <= v <= 127 for v in cenb), "a centreline byte field overflowed"

    # the centreline goes to the FX chip too: 17 bytes a node, the five words
    # (x z rightX rightZ heading, little-endian) then the seven bytes
    # (y left right slopeQ8 roll speed% length)
    import struct
    cb = bytearray()
    for i in range(CEN_N):
        cb += struct.pack('<5h', *cenw[i * 5:i * 5 + 5]) + struct.pack('<7b', *cenb[i * 7:i * 7 + 7])
    open('cen_%s.bin' % name, 'wb').write(cb)

    # The outline for the menu: Blender's top view (the engine has x mirrored,
    # so screen x is -x and screen y is z), fitted into a box on the right of
    # the screen. 64 points, then the two ends of the start/finish tick.
    # A circuit taller than it is wide is turned a quarter left to fit.
    BX, BY, BW, BH = 95, 39, 46, 28          # centre and size of the box
    xs = [-c[0] for c in C]; ys = [c[2] for c in C]
    rx, ry = -RX[0], RZ[0]
    if max(ys) - min(ys) > max(xs) - min(xs):
        xs, ys, rx, ry = ys, [-x for x in xs], ry, -rx
    k = min(BW / (max(xs) - min(xs)), BH / (max(ys) - min(ys)))
    cx = (max(xs) + min(xs)) / 2; cy = (max(ys) + min(ys)) / 2
    pts = [(int(round(BX + (x - cx) * k)), int(round(BY + (y - cy) * k))) for x, y in zip(xs, ys)]
    tick = [(int(round(pts[0][0] + d * rx)), int(round(pts[0][1] + d * ry))) for d in (-2.4, 2.4)]
    open('map_%s.bin' % name, 'wb').write(bytes(v for p_ in pts + tick for v in p_))

    print("bank: %.1f deg max | vlim %d..%d | node length %.0f..%.0f"
          % (max(abs(math.degrees(math.atan(s))) for s in SLOPE), min(VLIM), max(VLIM),
             min(NLEN), max(NLEN)))


    return dict(name=name, faces=b1, pace=pace, title=title)

INFO = [build_track(*t) for t in TRACKS]
write_tracks_h(INFO)

CAR_SCALE = WORLD    # same Blender-unit -> world-unit factor as the track
b2 = emit('CAR', CAR_OBJ, CAR_MTL, 'car.h',
          scale=CAR_SCALE, q=CAR_Q, centre=True, forward_flip=True)
b3 = emit('OPP', 'F1-distance-low.obj', 'F1-distance-low.mtl', 'opp.h',
          scale=CAR_SCALE, q=CAR_Q, centre=True, forward_flip=True)

print("models in the program: %d B; tracks on the FX chip" % (b2 + b3))
