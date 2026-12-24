"""Export rest-geometry batches for the live solver, never the study's playback clip.

Run from CylinderWorks: PYTHONPATH=/tmp/cw-cad-py python3 scripts/study/mobile.py
Requires the study dependencies and g++/OpenMP. Mesh names are native joint IDs.
"""
from collections import defaultdict
import ctypes as ct
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from assembly import ASSETS, HERE, Assembly, cad, geometry, write_glb, zturn
from castings import M, Y, Z, barrel, case, head, union
from model import DEG, bottom, train


def joint(name):
    if name=='Crankshaft': return 'crank'
    if name=='Connecting rod' or name.startswith('Big end'): return 'rod'
    if name in ('Piston','Gudgeon pin') or name.startswith('Ring '): return 'piston'
    if name.startswith('16T'): return 'driver'
    if name.startswith('32T'): return 'driven'
    if name.startswith('Camshaft'): return 'cam'
    if name.startswith(('Rocker spindle','Spindle stop')): return 'spindle'
    if name.startswith(('intake |','exhaust |')):
        side,item=name.split(' | ')
        if item=='cam': return 'cam'
        group={'rocker':'rocker','Pushrod + lifter':'follower','Collar':'follower',
               'return spring':'spring','Keeper':'valve','Retainer':'valve',
               'Valve':'valve','Insert':'valve'}[item]
        return side+'_'+group
    return 'housing'


def merge(items):
    p,n,f=zip(*items)
    offsets=np.cumsum([0]+[len(a) for a in p[:-1]])
    return np.vstack(p),np.vstack(n),np.vstack([a+offset for a,offset in zip(f,offsets)])


class Mobile:
    def __init__(self):
        self.batches=defaultdict(lambda:defaultdict(list))

    def add(self,name,body,material,pos=None,turn=None,scale=None):
        key=joint(name)
        # Crank mechanism at 0 deg, valve train closed at compression TDC.
        k=360 if key.startswith(('intake_', 'exhaust_')) else 0
        mesh=geometry(body) if isinstance(body,M) else body
        if scale is not None: assert np.allclose(scale[k],1)
        if turn is not None: mesh=zturn(mesh,turn[k])
        p,n,f=mesh
        if pos is not None: p=p+(pos[k] if np.ndim(pos)==2 else pos)
        self.batches[key][material].append((p,n,f))

    def export(self,bake):
        doc=Assembly(DEG,6)
        # Discard the study writer's time accessor; only local rest geometry remains.
        doc.doc.pop('animations'); doc.doc['accessors'].clear(); doc.doc['bufferViews'].clear(); doc.blob.clear()
        for key,materials in self.batches.items():
            items=[merge(group) for group in materials.values()]
            p,n,f=merge(items)
            vertices=np.ascontiguousarray(np.c_[p,n],np.float32)
            indices=np.ascontiguousarray(f,np.int32)
            visibility=np.ones(len(p),np.float32)
            if not key.startswith('gas_'):
                bake(vertices.ctypes.data,len(p),indices.ctypes.data,len(f),visibility.ctypes.data)
            offset=0
            for mat,item in zip(materials,items):
                doc.add(key,item,mat)
                length=len(item[0])
                attrs=doc.doc['meshes'][-1]['primitives'][0]['attributes']
                attrs['_AO']=doc.pack(visibility[offset:offset+length],'SCALAR')
                offset+=length
        doc.doc['buffers']=[dict(byteLength=len(doc.blob))]
        write_glb(ASSETS/'cutaway.glb',doc.doc,doc.blob)
        print(len(self.batches),'joints,',len(doc.doc['meshes']),'batches,',len(doc.blob),'bytes')


def build():
    s=Mobile()
    st=cad('asm_static')
    crown=bottom(s,st,cad('asm_cam_train'))
    train(s,st,crown)
    case(s); barrel(s); plug=head(s)
    # Translucent charge bounded by the moving crown and fixed chamber roof;
    # ports include a small curtain around each stem, following signed flow.
    proxies={'charge':Y(0,100,29.72,n=56),
             'spark':Y(plug-5.1,plug-3.3,.72,-17.8,n=10),
             'kernel':M.sphere(1,24),'flame':M.sphere(1,40)}
    for side,z,a,b in [('inlet',15,15,55),('outlet',-15,-55,-15)]:
        proxies[side]=union([Z(a,b,8.3,0,222,32),M.sphere(8.3,32).translate((0,222,z)),
                             Y(202,222,8.3,0,z,n=32)])
    for key,body in proxies.items(): s.batches['gas_'+key]['ceramic'].append(geometry(body))
    with tempfile.TemporaryDirectory() as d:
        lib=Path(d)/'ao.so'
        subprocess.run(['g++','-O3','-std=c++17','-shared','-fPIC','-fopenmp',
                        str(HERE/'occlusion.cpp'),'-o',str(lib)],check=True)
        bake=ct.CDLL(str(lib)).bake
        bake.argtypes=[ct.c_void_p,ct.c_int,ct.c_void_p,ct.c_int,ct.c_void_p]
        bake.restype=None
        s.export(bake)


if __name__=='__main__': build()
