#!/usr/bin/env python3
"""Bake the engine's remaining assembly parts into runtime GLBs.

Source: assets/3d/Assem1.glb (SOLIDWORKS assembly, CAD metres, node transforms).
The three animated parts already have canonical GLBs (crankshaft, connecting_rod,
piston). Everything else is baked here into the app's world frame:

    app = 10 * U @ world_cad
    M0 = [[0,-s,-c],[0,c,-s],[1,0,0]]    CAD: crank axis X, bore +Y
    U  = Rz(-theta) @ M0                 rotates the tilted CAD bore upright
    theta = atan2(0.22, 0.9755) = 12.709 deg

M0 alone reproduces the crankshaft exactly (affine error 7e-9) but leaves the
bore ~6.6 deg off vertical and the piston at x=-0.37; the canonical piston is
upright at x=0 and the slider-crank code moves the piston along x=0, so the
assembly frame is U (NN-matched against the canonical piston: mean error 3 mm).

Outputs (merged, one mesh + N primitives each):
  asm_static.glb      cover, rocker shaft, rocker arms, pushrods, valves,
                      retainers, spring retainers               (fixed to block)
  asm_wrist_pin.glb   wrist pin                                (rides piston)
  asm_driving_gear.glb crank gear                              (spins with crank)
  asm_cam_train.glb   camshaft + cam gear + propeller          (one shaft: half
                      crank speed, opposite direction)

Run from the repo root:  python3 scripts/bake_assembly.py
"""
import json

import struct
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "assets" / "3d"

THETA = np.arctan2(0.22, 0.9755)
_c, _s = np.cos(THETA), np.sin(THETA)
M0 = np.array([[0.0, -_s, -_c], [0.0, _c, -_s], [1.0, 0.0, 0.0]])
RZ = np.array([[_c, _s, 0.0], [-_s, _c, 0.0], [0.0, 0.0, 1.0]])
U = RZ @ M0
SCALE = 10.0

GROUPS = {
    "asm_static": [
        "cover-1", "SHAFT-1", "rocker arm-3", "rocker arm-5",
        "rod-1", "rod-2",
        "VALVE-1", "retainer-1", "valve spring retainer-1",
        "VALVE-1#2", "retainer-1#2", "valve spring retainer-1#2",
    ],
    "asm_wrist_pin": ["pin-1"],
    "asm_driving_gear": ["driving gear-1"],
    "asm_cam_train": ["camshaft-1", "gear-1", "propeller-1"],
}
ANIMATED = {"crankshaft-1", "connecting rod-1", "piston-1"}


def read_glb(path):
    data = Path(path).read_bytes()
    magic, ver, length = struct.unpack("<III", data[:12])
    assert magic == 0x46546C67, path
    off = 12
    chunks = []
    while off < length:
        clen, ctype = struct.unpack("<II", data[off:off + 8])
        chunks.append((ctype, data[off + 8:off + 8 + clen]))
        off += 8 + clen
    return json.loads(chunks[0][1]), bytes(chunks[1][1]) if len(chunks) > 1 else b""


def write_glb(path, j, binary):
    jb = json.dumps(j, separators=(",", ":")).encode("utf-8")
    jb += b" " * ((4 - len(jb) % 4) % 4)
    bb = bytes(binary) + b"\0" * ((4 - len(binary) % 4) % 4)
    out = bytearray()
    out += struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(jb) + 8 + len(bb))
    out += struct.pack("<II", len(jb), 0x4E4F534A)
    out += jb
    out += struct.pack("<II", len(bb), 0x004E4942)
    out += bb
    Path(path).write_bytes(bytes(out))


def read_accessor(j, binary, idx, components):
    acc = j["accessors"][idx]
    bv = j["bufferViews"][acc["bufferView"]]
    start = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    dtype = {5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}[acc["componentType"]]
    return np.frombuffer(binary, dtype=dtype, count=acc["count"] * components, offset=start).reshape(acc["count"], components)


def quat_to_mat(q):
    x, y, z, w = q
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ])


def node_local(n):
    if "matrix" in n:
        return np.array(n["matrix"], dtype=float).reshape(4, 4).T
    m = np.eye(4)
    if "rotation" in n:
        m[:3, :3] = quat_to_mat(n["rotation"])
    if "scale" in n:
        m[:3, :3] = m[:3, :3] @ np.diag(n["scale"])
    if "translation" in n:
        m[:3, 3] = n["translation"]
    return m


def world_matrices(j):
    nodes = j["nodes"]
    out = {}

    def walk(i, parent):
        m = parent @ node_local(nodes[i])
        out[i] = m
        for c in nodes[i].get("children", []):
            walk(c, m)

    roots = {c for n in nodes for c in n.get("children", [])}
    for i in range(len(nodes)):
        if i not in roots:
            walk(i, np.eye(4))
    return out


def main():
    j, binary = read_glb(ASSETS / "Assem1.glb")
    nodes = j["nodes"]
    W = world_matrices(j)

    # Collect primitives per part name; repeated names get a #n suffix.
    parts = {}
    seen = {}
    for i, n in enumerate(nodes):
        if "mesh" not in n:
            continue
        raw = n["name"]
        seen[raw] = seen.get(raw, 0) + 1
        key = raw if seen[raw] == 1 else f"{raw}#{seen[raw]}"
        prims = []
        mat = W[i]
        T = U @ mat[:3, :3]
        P = U @ mat[:3, 3] * SCALE
        for prim in j["meshes"][n["mesh"]]["primitives"]:
            attrs = prim["attributes"]
            pos = read_accessor(j, binary, attrs["POSITION"], 3).astype(np.float64)
            pos_app = (pos @ T.T + U @ mat[:3, 3]) * SCALE
            nrm = None
            if "NORMAL" in attrs:
                nrm = read_accessor(j, binary, attrs["NORMAL"], 3).astype(np.float64) @ T.T
                nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-8)
            idx = read_accessor(j, binary, prim["indices"], 1).reshape(-1) if "indices" in prim else None
            material = None
            if "material" in prim:
                sm = j["materials"][prim["material"]]
                pbr = sm.get("pbrMetallicRoughness", {})
                material = {
                    "name": sm.get("name", "material"),
                    "pbrMetallicRoughness": {
                        "baseColorFactor": pbr.get("baseColorFactor", [1.0, 1.0, 1.0, 1.0]),
                        "metallicFactor": pbr.get("metallicFactor", 1.0),
                        "roughnessFactor": pbr.get("roughnessFactor", 1.0),
                    },
                }
            prims.append({"pos": pos_app, "nrm": nrm, "idx": idx, "mat": material})
        parts[key] = prims

    missing = [p for g in GROUPS.values() for p in g if p not in parts]
    assert not missing, f"missing parts: {missing}"

    for out_name, names in GROUPS.items():
        out = {
            "asset": {"version": "2.0", "generator": "bake_assembly.py"},
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"name": out_name, "mesh": 0}],
            "meshes": [{"name": out_name, "primitives": []}],
            "materials": [],
            "accessors": [],
            "bufferViews": [],
            "buffers": [{"byteLength": 0}],
        }
        buf = bytearray()

        def add_view(data, target):
            while len(buf) % 4:
                buf.append(0)
            out["bufferViews"].append({"buffer": 0, "byteOffset": len(buf), "byteLength": len(data), "target": target})
            buf.extend(data)
            return len(out["bufferViews"]) - 1

        total_pts = 0
        all_pos = []
        for name in names:
            for pr in parts[name]:
                pos = pr["pos"]
                all_pos.append(pos)
                total_pts += len(pos)
                pv = add_view(np.ascontiguousarray(pos, dtype=np.float32).tobytes(), 34962)
                out["accessors"].append({
                    "bufferView": pv, "componentType": 5126, "count": len(pos), "type": "VEC3",
                    "min": pos.min(0).astype(float).tolist(), "max": pos.max(0).astype(float).tolist(),
                })
                attrs = {"POSITION": len(out["accessors"]) - 1}
                if pr["nrm"] is not None:
                    nv = add_view(np.ascontiguousarray(pr["nrm"], dtype=np.float32).tobytes(), 34962)
                    out["accessors"].append({
                        "bufferView": nv, "componentType": 5126, "count": len(pr["nrm"]), "type": "VEC3",
                    })
                    attrs["NORMAL"] = len(out["accessors"]) - 1
                new_prim = {"attributes": attrs}
                if pr["idx"] is not None:
                    iv = add_view(np.ascontiguousarray(pr["idx"], dtype=np.uint32).tobytes(), 34963)
                    out["accessors"].append({
                        "bufferView": iv, "componentType": 5125, "count": len(pr["idx"]), "type": "SCALAR",
                    })
                    new_prim["indices"] = len(out["accessors"]) - 1
                    new_prim["mode"] = 4
                if pr["mat"] is not None:
                    new_prim["material"] = len(out["materials"])
                    out["materials"].append(pr["mat"])
                out["meshes"][0]["primitives"].append(new_prim)

        while len(buf) % 4:
            buf.append(0)
        out["buffers"][0]["byteLength"] = len(buf)
        write_glb(ASSETS / f"{out_name}.glb", out, buf)
        P = np.vstack(all_pos)
        print(f"wrote {out_name}.glb  parts={len(names):2d} verts={total_pts:6d} "
              f"bbox={np.round(P.min(0), 2)} .. {np.round(P.max(0), 2)}")

    # Rotor axes, from the parts that spin: fit the cam shaft line (its bbox
    # centre in XY) and print so the C++ constants can be checked.
    for group, label in [("asm_cam_train", "cam train"), ("asm_driving_gear", "driving gear")]:
        P = np.vstack([pr["pos"] for n in GROUPS[group] for pr in parts[n]])
        print(f"{label:14s} bbox centre xy=({(P[:,0].min()+P[:,0].max())/2:.4f}, "
              f"{(P[:,1].min()+P[:,1].max())/2:.4f}) z=[{P[:,2].min():.2f},{P[:,2].max():.2f}]")


if __name__ == "__main__":
    main()
