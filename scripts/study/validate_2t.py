"""Independent checks on the exported GLB, not the CAD inputs or section faces.

OPENBLAS_NUM_THREADS=1 PYTHONPATH=/tmp/cw-cad-py python3 scripts/study/validate_2t.py
"""
import math
import numpy as np
from manifold3d import Manifold, Mesh
from assembly import ASSETS, read_glb, read_accessor


def batches():
    path = ASSETS / 'cutaway_2t.glb'
    doc, data = read_glb(path)
    result = {}
    for mesh in doc['meshes']:
        name = mesh['name']
        p, = mesh['primitives']
        mat = doc['materials'][p['material']]['name']
        verts = read_accessor(doc, data, p['attributes']['POSITION'], 3) * 1000
        faces = read_accessor(doc, data, p['indices'], 1).reshape(-1, 3)
        assert (name, mat) not in result and np.isfinite(verts).all()
        assert faces.max() < len(verts) and len(faces)
        result[name, mat] = (verts, faces)
    print(path, path.stat().st_size, 'bytes;', len(result), 'batches;',
          sum(len(f) for v, f in result.values()), 'triangles')
    return result


def near(value, expected, tolerance=.001):
    assert np.allclose(value, expected, atol=tolerance, rtol=0), (value, expected)


def extent(a):
    return np.array([a.min(), a.max()])


def solid(batch):
    # Re-weld hard-normal seams. Every moving material must be a solid, not a
    # half shell with a missing cap or a planar approximation to a component.
    v, f = batch
    mesh = Mesh(v.copy(), f.copy()).merge()
    body = Manifold(mesh)
    assert not body.is_empty() and body.volume() > 0, body.status()
    return body


def ray(tris, start, end):
    """All triangle hits on an axis-parallel segment, as mm from origin."""
    diff = np.subtract(end, start)
    axis, = np.flatnonzero(diff)
    a, b = (axis+1) % 3, (axis+2) % 3
    # Barycentric solve in the two coordinates perpendicular to the ray.
    u, v, w = tris.transpose(1, 0, 2)
    v, w = v-u, w-u
    d = start-u
    det = v[:, a]*w[:, b] - v[:, b]*w[:, a]
    sel = np.abs(det) > 1e-8
    v, w, d, det = v[sel], w[sel], d[sel], det[sel]
    s = (d[:, a]*w[:, b] - d[:, b]*w[:, a]) / det
    t = (v[:, a]*d[:, b] - v[:, b]*d[:, a]) / det
    x = u[sel, axis] + v[:, axis]*s + w[:, axis]*t
    lo, hi = sorted((start[axis], end[axis]))
    return np.unique(np.round(x[(s >= -1e-7) & (t >= -1e-7) & (s+t <= 1+1e-7) &
                                (x >= lo) & (x <= hi)], 4))


def clear(tris, start, end):
    hits = ray(tris, start, end)
    assert not len(hits), (start, end, hits)


def check_shell(parts):
    # Reassemble closed housing and port triangles including fins, fastening
    # features and stationary bearing races. No cut-only triangles here.
    shell = np.vstack([v[f] for (key, mat), (v, f) in parts.items()
                       if key in ('housing', 'ports', 'closed_housing', 'closed_ports')]).astype(float)
    for key, mat in (('cut_housing', 'section'), ('cut_housing', 'liner_section'),
                     ('cut_housing', 'head_section'), ('cut_ports', 'section')):
        near(parts[key, mat][0][:, 2], 0)
    for side in (-1, 1):
        # Clear entry from pumping space, riser through deck and fins, turn
        # into bore. Multiple lines near each edge detect partial obstructions.
        for x in (-8.7, .1, 8.7):
            for y in (26.5, 33, 39.5):
                clear(shell, (x, y, side*23), (x, y, side*47.5))
            for z in (34.5, 41, 47.5):
                clear(shell, (x, 33, side*z), (x, 110, side*z))
            for y in (102, 109, 116.8):
                clear(shell, (x, y, side*47.5), (x, y, side*21))
        # Check that both transfer paths *also* have an outer wall.
        near(ray(shell, (0, 84, side*41), (0, 84, side*60)), sorted([side*48, side*52]))
        near(ray(shell, (0, 0, side*35), (0, 0, side*35+side*0) if False else
                 (14, 0, side*35))[0], 13.08)
        for z in (31, 38, 45, 48):
            clear(shell, (0, 0, side*z), (13, 0, side*z))
        clear(shell, (42*side, -44, -43), (42*side, -44, 43))
    for y in (105, 114, 123):
        for z in (-9, .3, 9):
            clear(shell, (20, y, z), (112, y, z))
    for y in (-8, .1, 8):
        for z in (-9, .3, 9):
            clear(shell, (-120, y, z), (-40, y, z))
    near(ray(shell, (10, 159, 0), (10, 168, 0))[0], 165.02134937)
    near(ray(shell, (0, 160, 0), (0, 163, 0)), [160.35, 161.05, 161.95])
    print('Both transfer feeds, risers and windows, intake and header open; both bearing seats clear')
    return shell


def check_ports(parts, crown, radius, rod):
    sleeve = np.vstack([parts[key, 'liner_steel'][0] for key in ('housing', 'closed_housing')])
    radii = np.hypot(sleeve[:, 0], sleeve[:, 2])
    inner = sleeve[(sleeve[:, 1] > 43.1) & (sleeve[:, 1] < 159.9) & (abs(radii-27) < .03)]
    for axis, side, width, roof, opens in [(0, 1, 30, 126.80516965, 95),
                                           (2, -1, 18, 117.16306856, 118),
                                           (2, 1, 18, 117.16306856, 118)]:
        window = inner[side*inner[:, axis] > 22]
        bottom, top = extent(window[:, 1])
        near([bottom, top], [101.5, roof])
        near(extent(window[:, 2-axis]), [-width/2, width/2])
        # Invert slider-crank height from measured opening edge.
        y = radius + rod - (crown-top)
        angle = math.degrees(math.acos((y*y + radius*radius - rod*rod)/(2*y*radius)))
        near(angle, opens)
        print(f'{"Exhaust" if axis == 0 else "Transfer"} {side:+}: {width} mm x '
              f'{bottom:.2f}–{top:.3f} mm; open {angle:.2f}°, close {360-angle:.2f}°')
    return np.hypot(inner[:, 0], inner[:, 2]).max()


def check_reed(parts, shell, throw, eye_radius, web_radius):
    v, f = parts['reed', 'intake']
    near(v.min(axis=0), [-45.9, -16, -15])
    near(v.max(axis=0), [-45.1, 16, 15])
    pivot = np.array([-45.5, 0, -15])
    length = np.ptp(v[:, 2])
    # Transform nearby shell triangles into the petal frame. The separating
    # axes are the box axes, triangle normal and edge/axis cross products.
    local = shell[(shell.max(axis=1) > [-46, -17, -16]).all(axis=1) &
                  (shell.min(axis=1) < [-41, 17, 16]).all(axis=1)] - pivot
    half = np.ptp(v, axis=0)/2 - .0001  # allow seat contact at zero lift
    for lift in np.linspace(0, 4, 41):
        s = lift / length
        c = math.sqrt(1-s*s)
        turn = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
        tris = local @ turn - [0, 0, length/2]
        edges = np.roll(tris, 1, axis=1) - tris
        axes = np.concatenate([np.broadcast_to(np.eye(3), tris.shape),
                               np.cross(edges[:, 0], edges[:, 1])[:, None],
                               *(np.cross(edges, a) for a in np.eye(3))], axis=1)
        proj = tris @ axes.transpose(0, 2, 1)
        span = abs(axes) @ half
        assert ((proj.min(axis=1) > span) | (proj.max(axis=1) < -span)).any(axis=1).all(), lift
        opened = (v-pivot) @ turn.T + pivot
        near(opened[v[:, 2] > 14.9, 0].mean(), pivot[0]+lift)
        # Conservative independent phases: even the most inward corner cannot
        # meet the swept OD of the webs or the big end at *any* crank angle.
        gap = -opened[:, 0].max() - max(web_radius, throw+eye_radius)
        assert gap > .04, gap
    print(f'Reed 30 × 32 mm, 0–4 mm: no cage/stop interference, rotating envelope margin ≥{gap:.3f} mm')


def main():
    parts = batches()
    shell = check_shell(parts)
    movers = {name: [solid(batch) for (key, mat), batch in parts.items() if key == name]
              for name in ('crank', 'rod', 'piston', 'reed')}
    for group in movers.values():
        assert group and all(m.bounding_box()[2] < 0 < m.bounding_box()[5] or
                             len(m.decompose()) >= 2 for m in group)
    steel = parts['crank', 'steel'][0]
    pin = steel[steel[:, 1] > 16]
    near(extent(pin[:, 0]), [-11, 11])
    near(extent(pin[:, 2]), [-26.7, 26.7])
    throw = float(extent(pin[:, 1]).mean())
    near(throw, 27.25)
    near(extent(steel[:, 2]), [-77, 77])
    webs = parts['crank', 'crank'][0]
    web_radius = np.hypot(webs[:, 0], webs[:, 1]).max()
    near(web_radius, 40)
    for sign in (-1, 1):
        near(extent(sign*webs[sign*webs[:, 2] > 0, 2]), [13, 27])
        journal = steel[(sign*steel[:, 2] > 28) & (sign*steel[:, 2] < 52)]
        near(extent(journal[abs(journal[:, 0]-13) < .001, 2]*sign), [29, 51])
    wrist = parts['piston', 'steel'][0]
    pin_y = float(extent(wrist[:, 1]).mean())
    length = pin_y - throw
    near(length, 105)
    near(extent(wrist[:, 2]), [-23.6, 23.6])
    near(extent(wrist[:, 0]), [-9.45, 9.45])
    body, faces = parts['piston', 'piston']
    skirt, crown = extent(body[:, 1])
    near([skirt, crown], [98, 160])
    near(ray(body[faces].astype(float), (0, pin_y+11, -17), (0, pin_y+11, 17)), [-10.65, 10.65])
    bore = check_ports(parts, crown, throw, length)
    near(bore, 27)
    rings = parts['piston', 'dark'][0]
    for y in (151.62, 155.62):
        ring = rings[abs(rings[:, 1]-y) < .01]
        near(extent(ring[:, 2]), [-26.94, 26.94])
    for p in (body, rings, wrist):
        assert np.hypot(p[:, 0], p[:, 2]).max() < bore-.05
    rod = parts['rod', 'steel'][0]
    big = rod[abs(rod[:, 2]) > 11]
    near(extent(rod[:, 2]), [-12, 12])
    near(extent(np.hypot(big[:, 0], big[:, 1]-throw)), [11.09, 13.8])
    eye_radius = np.hypot(big[:, 0], big[:, 1]-throw).max()
    check_reed(parts, shell, throw, eye_radius, web_radius)

    # Actual exported end surfaces against wrist pin, split bosses and crankpin.
    # Rotation about the concentric eyes only changes the polygonal faceting.
    rod_body = solid(parts['rod', 'steel'])
    rod_bush = solid(parts['rod', 'bronze'])
    piston_body = solid(parts['piston', 'piston'])
    assert rod_bush.min_gap(solid(parts['piston', 'steel']), .2) > .08
    assert rod_body.min_gap(solid(parts['crank', 'steel']), .2) > .07
    gap = 2.
    for angle in range(361):
        a = math.radians(angle)
        x, y = -throw*math.sin(a), throw*math.cos(a)
        rise = math.sqrt(length*length-x*x)
        tilt = math.atan2(x, rise)
        h = y+rise
        near(math.hypot(x, h-y), length)
        # Axial and radial envelopes for both webs, cheeks, liner and skirt.
        assert skirt+h-pin_y > throw+eye_radius and crown+h-pin_y <= 160.001
        rx = x + rod[:, 0]*math.cos(tilt) - (rod[:, 1]-throw)*math.sin(tilt)
        ry = y + rod[:, 0]*math.sin(tilt) + (rod[:, 1]-throw)*math.cos(tilt)
        assert np.hypot(rx, rod[:, 2])[ry >= 43].max() < bore
        assert np.hypot(rx, ry)[ry < 32].max() < 48
        if angle % 5 == 0:
            relative = rod_body.translate((0, -pin_y, 0)).rotate((0, 0, math.degrees(tilt)))
            gap = min(gap, relative.translate((0, pin_y, 0)).min_gap(piston_body, 1.))
    assert gap > .6, gap
    print(f'{2*bore:.3f} × {2*throw:.3f} mm, {math.pi*bore*bore*2*throw/1000:.3f} cc, '
          f'{length:.3f} mm rod. Web gap 26 mm / eye 24 mm; rod to bosses {gap:.3f} mm')
    print('Two-stroke assembly checks passed')


if __name__ == '__main__':
    main()
