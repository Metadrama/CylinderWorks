"""Millimetre workbench. Unlike the app's primitive-only loader the study uses SI glTF nodes."""
from pathlib import Path
import sys
import numpy as np
from manifold3d import Manifold as Solid

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from bake_assembly import ASSETS, read_glb, read_accessor, write_glb

# sRGB appearance, metallic, roughness, optional emission
palette = {
    'casting': ('738499', .65, .46), 'fins': ('a5b4c0', .74, .34),
    'section': ('e35a32', .30, .34), 'cut2t': ('8a4a3b', .25, .52), 'crank': ('738097', .81, .32),
    'steel': ('cbd6dc', .79, .24), 'dark': ('394556', .72, .29),
    'piston': ('e1e6eb', .7, .29), 'bronze': ('db9653', .74, .32),
    'brass': ('ecbb69', .73, .27), 'intake': ('2ebcda', .48, .29),
    'exhaust': ('eb6445', .53, .32), 'ceramic': ('fbfaf4', .0, .20),
    'spark': ('b4eaff', .0, .35, [.65,.88,1]), 'fire': ('ff8326', .0, .55,[1,.30,.035]),
    'core': ('ffdda1', .0, .55,[1,.77,.40]),
    # Runtime-parametric two-stroke: the sleeve and head casting are rebuilt
    # from the configured geometry, so they carry their own material names.
    'liner_steel': ('cbd6dc', .79, .24), 'head_fins': ('a5b4c0', .74, .34),
    'liner_section': ('e35a32', .30, .34), 'head_section': ('e35a32', .30, .34)
}


def cad(name):
    j, b = read_glb(ASSETS / (name+'.glb'))
    parts=[]
    for p in j['meshes'][0]['primitives']:
        def read(key):
            return read_accessor(j,b,p['attributes'][key],3).astype(float)
        pts, normals = 100*read('POSITION'),read('NORMAL')
        faces = read_accessor(j,b,p['indices'],1).reshape(-1,3).copy()
        parts.append((pts,normals,faces))
    return parts


def translate(mesh,delta):
    p,n,f=mesh
    return p+delta,n,f


def zturn(mesh,t):
    c,s=np.cos(t),np.sin(t)
    r=np.array([[c,s,0],[-s,c,0],[0,0,1]])
    p,n,f=mesh
    return p@r,n@r,f


def geometry(solid):
    assert not solid.is_empty(), solid.status()
    m=solid.calculate_normals(32).to_mesh()
    return m.vert_properties[:,:3],m.vert_properties[:,3:6],m.tri_verts


class Assembly:
    def __init__(self, degrees, duration):
        self.anim=dict(name='720 CA | uniform angle | slowed',channels=[],samplers=[])
        self.doc=dict(asset=dict(version='2.0',generator='CylinderWorks | section study'),
                      scene=0,scenes=[dict(nodes=[])],nodes=[],meshes=[],materials=[],
                      bufferViews=[],accessors=[],animations=[self.anim])
        self.blob=bytearray()
        self.time=self.pack(degrees*duration/720.,'SCALAR',bounds=True)
        for name,(hexcode,metal,rough,*emit) in palette.items():
            rgb=[(n/255.)**2.2 for n in bytes.fromhex(hexcode)]
            pbr=dict(baseColorFactor=rgb+[1.],metallicFactor=metal,roughnessFactor=rough)
            mat=dict(name=name,pbrMetallicRoughness=pbr,doubleSided=True)
            if emit: mat['emissiveFactor']=emit[0]
            self.doc['materials'].append(mat)

    def pack(self, raw, kind, index=False, bounds=False):
        arr=np.asarray(raw,dtype='<u4' if index else '<f4')
        assert np.isfinite(arr).all()
        acc=dict(type=kind,componentType=5125 if index else 5126,count=len(arr),
                 bufferView=len(self.doc['bufferViews']))
        if bounds:
            a=arr.reshape(len(arr),-1)
            acc.update(min=a.min(axis=0).tolist(),max=a.max(axis=0).tolist())
        self.doc['bufferViews'].append(dict(buffer=0,byteOffset=len(self.blob),byteLength=arr.nbytes))
        self.blob.extend(arr.tobytes())
        self.doc['accessors'].append(acc)
        return len(self.doc['accessors'])-1

    def add(self,name,body,material,pos=None,turn=None,scale=None):
        p,n,f=geometry(body) if isinstance(body,Solid) else body
        n=n/np.maximum(1e-12,np.linalg.norm(n,axis=1,keepdims=True))
        assert len(f) and f.max()<len(p) and np.linalg.norm(n,axis=1).min()>.999
        attributes=dict(POSITION=self.pack(p*.001,'VEC3',bounds=True),NORMAL=self.pack(n,'VEC3'))
        prim=dict(attributes=attributes,indices=self.pack(f.ravel(),'SCALAR',True),material=list(palette).index(material))
        node_id=len(self.doc['nodes'])
        node=dict(mesh=node_id,name=name)
        self.doc['meshes'].append(dict(name=name,primitives=[prim]))
        self.doc['nodes'].append(node)
        self.doc['scenes'][0]['nodes'].append(node_id)
        if turn is not None:
            t=np.asarray(turn)*.5
            turn=np.stack([0*t,0*t,np.sin(t),np.cos(t)],axis=-1)
        for key,raw in [('rotation',turn),('translation',pos),('scale',scale)]:
            if raw is None: continue
            values=np.asarray(raw,dtype=float)
            if key=='translation': values=values*.001
            if values.ndim==1:
                node[key]=values.tolist()
                continue
            assert len(values)==self.doc['accessors'][self.time]['count']
            node[key]=values[0].tolist()
            channel=dict(sampler=len(self.anim['samplers']),target=dict(node=node_id,path=key))
            output=self.pack(values,'VEC4' if key=='rotation' else 'VEC3')
            self.anim['samplers'].append(dict(input=self.time,output=output,interpolation='LINEAR'))
            self.anim['channels'].append(channel)

    def save(self,path):
        self.doc['buffers']=[dict(byteLength=len(self.blob))]
        write_glb(path,self.doc,self.blob)
        print(path,len(self.doc['nodes']),'nodes,',len(self.anim['channels']),'tracks')
