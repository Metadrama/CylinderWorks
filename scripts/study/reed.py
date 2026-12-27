"""Original 125-class reed engine, in mm. Rest pose and port edges: geometry_2t.h.

From CylinderWorks: OPENBLAS_NUM_THREADS=1 PYTHONPATH=/tmp/cw-cad-py python3 scripts/study/reed.py
Only exports cutaway_2t.glb. The two views share the mechanism, rear castings,
bearing bridges, mounts and plug. No runtime clipping or animation tracks.
"""
from collections import defaultdict
import ctypes as ct
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from assembly import ASSETS, HERE, Assembly, geometry, write_glb
from castings import M, Y, Z, box, union

R, ROD = 27.25, 105.0
PIN = R + ROD
ROOF = 165.0213493705262
EX_ROOF, TR_ROOF = 126.80516965217087, 117.16306856259735
BOTTOM = 101.5
EX = (BOTTOM + EX_ROOF) / 2
STUDS = [(x, z) for x in (-26, 26) for z in (-26, 26)]


def X(a, b, r, y=0, z=0, top=-1, n=48):
    return M.cylinder(b-a, r, top, n).rotate((0, 90, 0)).translate((a, y, z))


def mirror(part):
    return part.mirror((0, 0, 1))


def pair(part):
    return part + mirror(part)


def merge(items):
    p, n, f = zip(*items)
    offsets = np.cumsum([0] + [len(a) for a in p[:-1]])
    return np.vstack(p), np.vstack(n), np.vstack([a + o for a, o in zip(f, offsets)])


class Mobile2T:
    def __init__(self):
        self.batches = defaultdict(lambda: defaultdict(list))

    def add(self, key, material, solid):
        self.batches[key][material].append(geometry(solid))

    def shell(self, key, material, solid, cut_material='section'):
        # Rear surfaces are shared. In section add only the machined face;
        # in assembly add the front skin instead. Strip *both* internal caps.
        # Use only on castings crossing z=0, never on complete moving parts.
        rear, front = solid.split_by_plane((0, 0, -1), 0)
        for body, group in ((rear, key), (front, 'closed_' + key)):
            p, n, f = geometry(body)
            cap = np.all(np.abs(p[f, 2]) < 1e-4, axis=1)
            for sel, batch, mat in ((~cap, group, material), (cap, 'cut_' + key, cut_material)):
                if not sel.any() or (batch.startswith('cut_') and group != key):
                    continue
                ix, ids = np.unique(f[sel].ravel(), return_inverse=True)
                self.batches[batch][mat].append((p[ix], n[ix], ids.reshape(-1, 3)))

    def export(self):
        doc = Assembly(np.array([360.0]), 1.0)
        doc.doc.pop('animations')
        doc.doc['accessors'].clear()
        doc.doc['bufferViews'].clear()
        doc.blob.clear()
        with tempfile.TemporaryDirectory() as d:
            lib = Path(d) / 'ao.so'
            subprocess.run(['g++', '-O3', '-std=c++17', '-shared', '-fPIC', '-fopenmp',
                            str(HERE / 'occlusion.cpp'), '-o', str(lib)], check=True)
            bake = ct.CDLL(str(lib)).bake
            bake.argtypes = [ct.c_void_p, ct.c_int, ct.c_void_p, ct.c_int, ct.c_void_p]
            bake.restype = None
            for key, materials in self.batches.items():
                items = [merge(group) for group in materials.values()]
                p, n, f = merge(items)
                vertices = np.ascontiguousarray(np.c_[p, n], np.float32)
                indices = np.ascontiguousarray(f, np.int32)
                visibility = np.ones(len(p), np.float32)
                if not key.startswith('gas_'):
                    bake(vertices.ctypes.data, len(p), indices.ctypes.data, len(f),
                         visibility.ctypes.data)
                offset = 0
                for mat, item in zip(materials, items):
                    doc.add(key, item, mat)
                    length = len(item[0])
                    attrs = doc.doc['meshes'][-1]['primitives'][0]['attributes']
                    attrs['_AO'] = doc.pack(visibility[offset:offset + length], 'SCALAR')
                    offset += length
        out = ASSETS / 'cutaway_2t.glb'
        doc.doc['buffers'] = [dict(byteLength=len(doc.blob))]
        write_glb(out, doc.doc, doc.blob)
        print(out, len(self.batches), 'groups,', len(doc.doc['meshes']), 'batches,',
              len(doc.blob), 'bytes')


def rotating_group(s):
    # Built-up crank. Two relieved flywheels, solid counterweight sectors opposite
    # the throw, pressed hollow crankpin, 26 mm between faces for the 24 mm eye.
    web = union([M.cylinder(1, 39, 40, 96).translate((0, 0, 13)), Z(14, 26, 40),
                 M.cylinder(1, 40, 39, 96).translate((0, 0, 26))])
    web -= Z(12, 28, 11.02, 0, R)
    for side in (-1, 1):
        x = side * 22
        web -= Z(12, 28, 8.5, x, 16, 48) + Z(25, 28, 10, x, 16, 48)
        web -= Z(23, 28, 3.2, side * 14, -27, 24)
    s.add('crank', 'crank', pair(web))
    s.add('crank', 'steel', Z(-26.7, 26.7, 11, 0, R) - Z(-28, 28, 5, 0, R, 48))
    s.add('crank', 'bronze', pair(Z(12.12, 12.94, 13.6, 0, R) - Z(12, 13, 11.08, 0, R)))
    # Shoulder and inner running land belong to each module so adjacent
    # modules meet at the shared crankcase boundary. The keyed output, washer,
    # nut and turned nose stay as separate left/right batches drawn once.
    s.add('crank', 'steel', pair(union([Z(27, 29, 15), Z(29, 51, 13)])))
    shaft_end = union([Z(51, 65, 10), Z(65, 76, 7),
                       M.cylinder(1, 7, 6, 48).translate((0, 0, 76))])
    shaft_end -= box(0, 10, 58, 4, 4, 11) + Z(71, 78, 3, n=24)
    s.add('crank_end_right', 'steel', shaft_end)
    s.add('crank_end_left', 'steel', mirror(shaft_end))
    nut = (Z(65, 66.5, 11, n=40) + Z(66.5, 73, 10.6, n=6)) - Z(64, 74, 7.05, n=40)
    s.add('crank_end_right', 'dark', nut)
    s.add('crank_end_left', 'dark', mirror(nut))

    # Forged rod with tapered shoulders and a recessed I-beam, not a through slot.
    big = Z(-12, 12, 13.8, 0, R)
    small = Z(-10, 10, 12.7, 0, PIN)
    beam = M.batch_hull([box(0, R+9, 0, 17, 4, 13), box(0, R+26, 0, 12, 2, 11)])
    beam += M.batch_hull([box(0, R+26, 0, 12, 2, 11), box(0, PIN-10, 0, 10, 5, 10)])
    recess = M.batch_hull([Z(2, 8, 3.7, 0, R+20, 24), Z(2, 8, 2.8, 0, PIN-18, 24)])
    rod = union([big, small, beam]) - pair(recess)
    rod -= Z(-13, 13, 11.09, 0, R) + Z(-11, 11, 10.4, 0, PIN)
    s.add('rod', 'steel', rod)
    s.add('rod', 'bronze', Z(-10, 10, 10.37, 0, PIN) - Z(-11, 11, 9.55, 0, PIN))

    # Retain full skirt on the exhaust side at TDC. Bosses run from the small
    # end to the skirt wall; the pin bore and circlip groove stop inside the
    # wall so the outer skirt stays closed, as on a real piston.
    blank = Y(98, 159.3, 26.8) + Y(159.3, 160, 26.8, top=26.1)
    bosses = pair(Z(10.65, 23, 13, 0, PIN))
    bore = pair(Z(10.6, 24.95, 9.56, 0, PIN))
    body = blank - (Y(97, 155, 23) - bosses) - bore
    for y in (151.5, 155.5):
        body -= Y(y, y+1.8, 28) - Y(y-1, y+3, 24.9)
        ring = Y(y+.12, y+1.68, 26.94) - Y(y, y+2, 25)
        s.add('piston', 'dark', ring - box(-26, y+1, 0, 4, 3, .38))
    s.add('piston', 'piston', body)
    s.add('piston', 'steel', Z(-23.6, 23.6, 9.45, 0, PIN) - Z(-24, 24, 5.4, 0, PIN))
    clip = Z(23.8, 24.7, 9.5, 0, PIN, 48) - Z(23, 25, 8, 0, PIN, 48)
    s.add('piston', 'dark', pair(clip - box(0, PIN-9, 24, 6, 4, 3)))


def passages():
    # One continuous cutting tool through case, deck, duct, fins and sleeve.
    low = box(0, 33, 35, 18, 14, 26)
    riser = box(0, 70, 41, 18, 80, 14)
    top = box(0, (BOTTOM+TR_ROOF)/2, 35, 18, TR_ROOF-BOTTOM, 26)
    return pair(union([low, riser, top]))


def crankcase(s, transfer, studs):
    # Rear drum and a separate skeletal front main-bearing carrier, anchored
    # to both through-bored engine mounts even when the front cover is removed.
    drum = Z(-37, 37, 56) + box(0, 40, 0, 72, 32, 72)
    drum += box(-52, 0, 0, 12, 48, 46)
    drum += pair(box(0, 40, 41, 26, 32, 22))
    cavity = Z(-30, 30, 48) + Y(32, 57, 31.05)
    inlet = box(-50, 0, 0, 22, 35, 35)
    mounts, bridges = [], []
    for x in (-42, 42):
        lug = Z(-39, 39, 10, x, -44, 48)
        mounts.append(lug)
        bridges.append(M.batch_hull([Z(30, 40, 5, x, -44, 32), Z(30, 40, 6, n=32)]))
        bush = Z(-40, 40, 6.6, x, -44, 40) - Z(-41, 41, 4.65, x, -44, 40)
        s.add('housing', 'bronze', bush)
    carrier = union([pair(Z(30, 49, 24)), *mounts, *bridges])
    mount_holes = union(Z(-41, 41, 6.65, x, -44, 40) for x in (-42, 42))
    s.add('housing', 'casting', carrier - mount_holes - Z(-51, 51, 21))
    # Raised machined lip and a removable retainer over each seal.
    lip = Z(49, 50, 23.5, n=64) - Z(48, 51, 21, n=64)
    s.add('housing', 'steel', pair(lip))
    retainer = Z(48.6, 49.4, 19, n=64) - Z(48, 50, 17.7, n=64)
    s.add('housing', 'bronze', pair(retainer - box(0, -18, 49, 4, 6, 2)))
    # Rear wall connects directly to the lugs via cast gussets.
    gussets = union(M.batch_hull([Z(-36, 36, 9, x, -44, 32), Z(-36, 36, 6, n=32)])
                    for x in (-42, 42))
    drum = union([drum, gussets]) - cavity - inlet - transfer - studs - carrier
    s.shell('housing', 'casting', drum)
    # Sealed main bearings: outer race, bronze shield and inner race around
    # each 26 mm journal. Neither the case nor the seal overlaps the shaft.
    for a, b, outer, inner, mat in [(30, 47, 20.98, 19.4, 'steel'), (30, 47, 16, 13.08, 'steel'),
                                     (31, 46.3, 19.38, 16.02, 'bronze'), (47.1, 48.6, 20.9, 13.15, 'dark')]:
        s.add('housing', mat, pair(Z(a, b, outer, n=64) - Z(a-1, b+1, inner, n=64)))
    for angle in (0, 29, 151, 180, 240, 270, 300):
        x, y = 52 * np.cos(np.radians(angle)), 52 * np.sin(np.radians(angle))
        bolt = Z(37, 38, 4, x, y, 24) + Z(38, 41.6, 3.5, x, y, 24)
        bolt -= Z(39, 42, 1.9, x, y, 6)
        s.add('housing', 'dark', mirror(bolt))
        s.add('closed_housing', 'dark', bolt)


def induction(s):
    # Petal seals against the lip; paired inclined limiter rails follow its
    # *open* plane, rather than blocking the first half of its travel.
    seat = box(-51.95, 0, 0, 12.1, 34.9, 34.9) - box(-52, 0, 0, 16, 28, 26)
    s.shell('ports', 'dark', seat)
    s.add('reed', 'intake', box(-45.5, 0, 0, .8, 32, 30))
    for y in (-14, 14):
        rail = box(1.05, y, 14.6, 1, 2.5, 30).rotate((0, np.degrees(np.arcsin(4/30)), 0))
        rail = rail.translate((-45.5, 0, -15)) + box(-44.95, y, -16.15, 2, 3, 1.9)
        s.add('ports', 'steel', rail)
    # Rounded adaptor plate, rubber connector, two band clamps and flared bell.
    plate = M.batch_hull([X(-65, -58, 5, y, z, n=20) for y in (-19, 19) for z in (-18, 18)])
    throat = X(-79, -64.9, 15.5) + box(-61, 0, 0, 10, 28, 26)
    s.shell('ports', 'casting', (plate + X(-76, -65, 20)) - throat)
    for y in (-19, 19):
        bolt = X(-69, -65, 4, y, 18, n=6)
        s.add('ports', 'steel', mirror(bolt))
        s.add('closed_ports', 'steel', bolt)
    boot = X(-98, -76, 19) - X(-99, -75, 15.5)
    s.shell('ports', 'dark', boot)
    for x in (-95, -84):
        s.shell('ports', 'steel', X(x, x+4, 20) - X(x-1, x+5, 19))
        s.add('ports', 'steel', Z(-9, 1, 2.5, x+2, 21, 20))
    bell = X(-116, -98, 25, top=19) + X(-117, -114, 26)
    bell -= X(-117, -98, 22.8, top=15.5)
    s.shell('ports', 'intake', bell)


def cylinder(s, transfer, studs):
    exhaust = box(38, EX, 0, 40, EX_ROOF-BOTTOM, 30)
    sleeve = Y(43, 160, 31) - Y(42, 161, 27) - exhaust - transfer
    s.shell('housing', 'liner_steel', sleeve, 'liner_section')
    # The transfer trunks sit outside the common sleeve. Subtract their outer
    # envelopes from every fin so no bridging strip can close either riser.
    trunk = box(0, 89, 39, 26, 66, 26) - Y(55, 123, 31)
    # Raised sealing lands and stiffening ribs along each transfer casting.
    trunk += box(0, 58, 49, 28, 4, 10) + box(0, 119, 49, 28, 6, 10)
    trunk += union(Y(59, 118, 1.65, x, 52, n=16) for x in (-10, 10))
    trunks = pair(trunk)
    s.add('ports', 'casting', mirror(trunk - transfer))
    s.add('closed_ports', 'casting', trunk - transfer)
    stub = box(42, EX, 0, 24, 35, 38) - Y(90, 140, 31)
    barrel = Y(56, 159, 35.5) + Y(56, 62, 44) + Y(154, 159, 43)
    fins = union(Y(y, y+2.35, r, top=r-.75, n=64)
                 for y, r in zip(range(66, 154, 8), (42, 43, 44, 45, 46, 46, 46, 45, 45, 44, 43)))
    clearance = union([Y(54, 161, 31), studs, trunks, stub, transfer, exhaust])
    s.shell('housing', 'casting', barrel - clearance)
    s.shell('housing', 'fins', fins - clearance - Y(60, 155, 35.5))
    s.shell('housing', 'dark', Y(159, 160, 42) - Y(158, 161, 31) - studs)
    s.shell('ports', 'casting', stub - exhaust)

    # Bolted two-ear exhaust flange, gasket, slip collar and short open header.
    flange = M.batch_hull([X(54, 65, 22, EX), X(54, 65, 6, EX, -27, n=24),
                           X(54, 65, 6, EX, 27, n=24)])
    flange -= pair(X(53, 66, 2.65, EX, 27, n=20)) + X(53, 66, 17.5, EX)
    for a, b, mat in [(54, 59, 'casting'), (59, 60, 'bronze'), (60, 65, 'dark')]:
        s.shell('ports', mat, flange ^ box((a+b)/2, EX, 0, b-a, 60, 70))
    bolt = X(54, 65, 2.5, EX, 27, n=20) + X(65, 69, 4.25, EX, 27, n=6)
    s.add('ports', 'steel', mirror(bolt))
    s.add('closed_ports', 'steel', bolt)
    pipe = X(65, 106, 19.5, EX) + X(65, 77, 21.5, EX) + X(103, 107, 20.25, EX)
    s.shell('ports', 'exhaust', pipe - X(64, 108, 17.5, EX))
    s.shell('ports', 'bronze', X(77, 79, 20.75, EX, top=19.5) - X(76, 80, 19.5, EX))


def head(s, studs):
    deck = Y(160, 167, 43) + Y(167, 184, 37)
    fins = union(Y(y, y+2.5, r, top=r-1, n=64) for y, r in [(168, 48), (173, 47), (178, 46), (183, 44)])
    bosses = union(Y(167, 186, 6.5, x, z, n=28) for x, z in STUDS)
    head = union([deck, fins, bosses, Y(182, 187, 13)]) - studs
    head -= Y(159, ROOF, 27) + Y(164, 188, 6.05, n=48)
    s.shell('housing', 'head_fins', head, 'head_section')
    for x, z in STUDS:
        key = 'housing' if z < 0 else 'closed_housing'
        s.add(key, 'steel', Y(49, 194, 3, x, z, n=20))
        nut = Y(186, 187.5, 6, x, z, n=28) + Y(187.5, 192, 5.75, x, z, n=6)
        s.add(key, 'dark', nut - Y(185, 193, 3.05, x, z, n=20))

    # The gap straddles y=161.5, with the ground strap clear of the TDC crown.
    s.add('housing', 'steel', Y(161.95, 163.7, .9, n=20))
    strap = box(2.1, 160.7, 0, 5.5, .7, 1.3) + box(4.35, 162.65, 0, 1, 4.6, 1.3)
    s.add('housing', 'dark', strap)
    s.add('housing', 'ceramic', Y(163.7, ROOF, 1.6, top=3, n=32))
    thread = Y(ROOF, 187, 5.45, n=40) + union(
        Y(t, t+.8, 6, top=5.5, n=40) for t in np.arange(166, 186, 1.55))
    s.add('housing', 'dark', thread)
    s.add('housing', 'bronze', Y(187, 188.5, 9.5, n=40))
    s.add('housing', 'steel', Y(188.5, 195.5, 9.6, n=6) + Y(195.5, 197, 7, n=36))
    insulator = Y(197, 215, 4.8, n=32) + Y(215, 217, 4.8, top=3.7, n=32)
    insulator += union(Y(t, t+1.7, 5.6, top=5.15, n=32) for t in range(200, 215, 3))
    s.add('housing', 'ceramic', insulator)
    s.add('housing', 'steel', Y(217, 221, 2.6, n=28) + Y(221, 225, 3.3, n=28))


def gases(s):
    # Charge and thermal markers occupy the bore, bounded in mechanism.h.
    # Keep flow proxies inside the connected passages, behind the section face.
    gas = {'charge': Y(0, 100, 26.65, n=56), 'spark': M.sphere(.65, 16),
           'kernel': M.sphere(1, 20), 'flame': M.sphere(1, 36),
           'case': Z(-29, 0, 46.5, n=64).trim_by_plane((1, 0, 0), -41),
           'reed': X(-114, -47, 12).trim_by_plane((0, 0, -1), .25),
           'transfer': union([box(0, 33, -34, 14, 10, 22), box(0, 70, -41, 14, 80, 10),
                              box(0, 109, -32, 14, 12, 28)]),
           'exhaust': X(26, 106, 12, EX).trim_by_plane((0, 0, -1), .25)}
    for key, solid in gas.items():
        s.add('gas_' + key, 'ceramic', solid)


def build():
    s = Mobile2T()
    studs = union(Y(49, 188, 3.22, x, z, n=20) for x, z in STUDS)
    transfer = passages()
    rotating_group(s)
    crankcase(s, transfer, studs)
    induction(s)
    cylinder(s, transfer, studs)
    head(s, studs)
    gases(s)
    s.export()


if __name__ == '__main__':
    build()
