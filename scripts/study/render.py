"""Offline orthographic GLB studio renderer. Requires numpy, Pillow and g++/OpenMP.

PYTHONPATH=/tmp/cw-cad-py python3 render.py study.glb -o /tmp/render.png
Use --ss 2 --samples 32 for stills, --ss 1 --samples 4 for quick previews.
Flat, opaque indexed triangle meshes; constant PBR factors; LINEAR TRS clips.
"""
import argparse
import ctypes as ct
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import time

os.environ['OPENBLAS_NUM_THREADS'] = '1'
import numpy as np
from PIL import Image


def unit(v):
    n = np.linalg.norm(v)
    if n < 1e-12:
        raise ValueError('Zero-length vector or quaternion')
    return v / n


def rotation(q):
    x, y, z, w = unit(np.asarray(q, dtype=float))
    return np.array([[1-2*(y*y+z*z), 2*(x*y-w*z), 2*(x*z+w*y)],
                     [2*(x*y+w*z), 1-2*(x*x+z*z), 2*(y*z-w*x)],
                     [2*(x*z-w*y), 2*(y*z+w*x), 1-2*(x*x+y*y)]])


def sample(times, values, t, path):
    i = np.searchsorted(times, t, side='right')
    if i == 0 or i == len(times):
        return values[0 if i == 0 else -1]
    u = (t - float(times[i-1])) / float(times[i] - times[i-1])
    a, b = values[i-1], values[i]
    if path == 'rotation':
        d = np.dot(a, b)
        if d < 0:
            b, d = -b, -d
        if d < .9995:
            theta = np.arccos(d)
            return (a*np.sin((1-u)*theta) + b*np.sin(u*theta)) / np.sin(theta)
    return a*(1-u) + b*u


class Scene:
    def __init__(self, path, clip):
        data = path.read_bytes()
        magic, version, size, length, kind = struct.unpack_from('<4sIII4s', data)
        if (magic, version, kind) != (b'glTF', 2, b'JSON') or size != len(data):
            raise ValueError('Expected a glTF 2 binary file')
        doc = json.loads(data[20:20+length])
        binary = memoryview(data)[28+length:]

        def read(index):
            a = doc['accessors'][index]
            view = doc['bufferViews'][a['bufferView']]
            dtype = np.dtype({5121:'u1', 5123:'<u2', 5125:'<u4', 5126:'<f4'}[a['componentType']])
            n = {'SCALAR':1, 'VEC3':3, 'VEC4':4}[a['type']]
            offset = view.get('byteOffset', 0) + a.get('byteOffset', 0)
            stride = view.get('byteStride', dtype.itemsize*n)
            out = np.ndarray((a['count'], n), dtype, binary, offset, (stride, dtype.itemsize))
            return out[:, 0] if n == 1 else out

        self.nodes = doc['nodes']
        self.channels = []
        if doc.get('animations'):
            anim = doc['animations'][clip]
            for channel in anim['channels']:
                s = anim['samplers'][channel['sampler']]
                if s.get('interpolation', 'LINEAR') != 'LINEAR':
                    raise ValueError('Only LINEAR animation supported')
                tgt = channel['target']
                self.channels.append((tgt['node'], tgt['path'], read(s['input']), read(s['output'])))
        mats = []
        for mat in doc.get('materials', []) + [{}]:
            p = mat.get('pbrMetallicRoughness', {})
            mats.append([*p.get('baseColorFactor', [1]*4)[:3], p.get('metallicFactor', 1),
                         p.get('roughnessFactor', 1), *mat.get('emissiveFactor', [0]*3)])
        self.materials = np.asarray(mats, np.float32)
        self.parts = []
        faces = []
        total = 0
        for i, node in enumerate(self.nodes):
            if node.get('children'):
                raise ValueError('Expected a flat scene without child nodes')
            if 'mesh' not in node:
                continue
            for p in doc['meshes'][node['mesh']]['primitives']:
                if p.get('mode', 4) != 4:
                    raise ValueError('Expected triangle primitives')
                pos, normal = (read(p['attributes'][k]) for k in ('POSITION', 'NORMAL'))
                idx = read(p['indices']).astype(np.int32).reshape(-1, 3)
                if len(normal) != len(pos) or idx.min() < 0 or idx.max() >= len(pos):
                    raise ValueError('Invalid mesh indices or normals')
                mid = p.get('material', len(mats)-1)
                if not 0 <= mid < len(mats):
                    raise ValueError('Invalid material')
                faces.append(np.column_stack((idx+total, np.full(len(idx), mid, np.int32))))
                self.parts.append((i, pos, normal, slice(total, total+len(pos))))
                total += len(pos)
        self.faces = np.ascontiguousarray(np.concatenate(faces), np.int32)
        self.vertices = np.empty((total, 6), np.float32)

    def pose(self, t, basis, target, scale):
        nodes = [n.copy() for n in self.nodes]
        for i, path, times, values in self.channels:
            nodes[i][path] = sample(times, values, t, path)
        for i, pos, normal, span in self.parts:
            n = nodes[i]
            if 'matrix' in n:
                matrix = np.reshape(n['matrix'], (4, 4)).T
                rs, tr = matrix[:3, :3], matrix[:3, 3]
            else:
                rs = rotation(n.get('rotation', [0, 0, 0, 1])) * n.get('scale', [1]*3)
                tr = np.asarray(n.get('translation', [0]*3))
            m = basis @ rs
            self.vertices[span, :3] = pos @ (scale*m.T) + basis @ (scale*tr-target)
            self.vertices[span, 3:] = normal @ np.linalg.pinv(m)


def build(folder):
    src = Path(__file__).with_suffix('.cpp')
    lib = Path(folder) / 'render.so'
    subprocess.run(['g++', '-std=c++17', '-O3', '-march=native', '-fopenmp', '-fPIC',
                    '-shared', str(src), '-o', str(lib)], check=True)
    render = ct.CDLL(str(lib)).render
    render.argtypes = [ct.c_void_p]*4 + [ct.c_int]*5 + [ct.c_float]*3
    render.restype = None
    return render


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('glb', type=Path)
    ap.add_argument('-o', '--output', type=Path, default=Path('render.png'))
    ap.add_argument('--camera', type=float, nargs=3, default=[-.47, .20, 1])
    ap.add_argument('--target', type=float, nargs=3, default=[.015, .120, 0])
    ap.add_argument('--frame-height', type=float, default=.34, help='vertical orthographic extent in meters')
    ap.add_argument('--scale', type=float, default=1, help='meters per input unit (use .1 for CAD piston)')
    ap.add_argument('--width', type=int, default=1200)
    ap.add_argument('--height', type=int, default=1400)
    ap.add_argument('--time', type=float, default=0, help='first sample in seconds; clamps at clip ends')
    ap.add_argument('--clip', type=int, default=0, help='zero-based animation index')
    ap.add_argument('--frames', type=int, default=1, help='write output_0000.png, output_0001.png, ...')
    ap.add_argument('--fps', type=float, default=24)
    ap.add_argument('--samples', type=int, default=16, help='AO and soft shadow samples per subpixel')
    ap.add_argument('--ss', type=int, default=1, help='linear supersampling factor')
    ap.add_argument('--ao-radius', type=float, default=.025, help='contact occlusion radius in meters')
    ap.add_argument('--exposure', type=float, default=0, help='exposure adjustment in stops')
    a = ap.parse_args()
    if min(a.width, a.height, a.ss, a.samples, a.frames, a.fps, a.scale, a.frame_height, a.ao_radius) <= 0:
        ap.error('Dimensions, scale, sampling parameters and frame rate must be positive')
    target = np.array(a.target)
    z = unit(a.camera-target)
    x = unit(np.cross([0, 1, 0] if abs(z[1]) < .99999 else [0, 0, 1], z))
    basis = np.stack((x, np.cross(z, x), z))
    scene = Scene(a.glb, a.clip)
    pixels = np.empty((a.height*a.ss, a.width*a.ss, 3), np.uint8)
    print(f'{len(scene.faces):,} triangles; compiling local CPU renderer...', flush=True)
    with tempfile.TemporaryDirectory(prefix='render-', dir='/tmp') as temp:
        render = build(temp)
        for frame in range(a.frames):
            start = time.monotonic()
            t = a.time + frame/a.fps
            scene.pose(t, basis, target, a.scale)
            render(scene.vertices.ctypes.data, scene.faces.ctypes.data, scene.materials.ctypes.data,
                   pixels.ctypes.data, len(scene.vertices), len(scene.faces), pixels.shape[1], pixels.shape[0],
                   a.samples, a.frame_height, a.ao_radius, 2**a.exposure)
            image = Image.fromarray(pixels)
            if a.ss > 1:
                image = image.resize((a.width, a.height), Image.Resampling.LANCZOS)
            path = a.output if a.frames == 1 else a.output.with_name(f'{a.output.stem}_{frame:04d}.png')
            image.save(path, 'PNG', compress_level=3)
            print(f'{path}  t={t:.5f}s  {time.monotonic()-start:.2f}s', flush=True)


if __name__ == '__main__':
    main()
