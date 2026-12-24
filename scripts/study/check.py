"""Independent landmark checks on decoded, animated GLB nodes, not a collision certificate."""
import numpy as np
from render import Scene, rotation
from model import OUT

scene=Scene(OUT.with_suffix('.glb'),0)
metrics=np.loadtxt(OUT.with_suffix('.csv'),delimiter=',',skiprows=1)
assert metrics.shape==(721,9) and np.all(np.isfinite(metrics))
assert np.array_equal(metrics[:,0],np.arange(721))
keys={}
for index,path,t,v in scene.channels:
    assert np.allclose(t*120,np.arange(721),atol=.0001)
    assert np.isfinite(v).all()
    if path=='rotation':
        assert np.allclose(np.linalg.norm(v,axis=1),1)
        assert np.allclose(rotation(v[0]),rotation(v[-1]),atol=1e-5)
    else:
        assert np.allclose(v[0],v[-1],atol=1e-5)
    keys[index,path]=v

nodes={n['name']:i for i,n in enumerate(scene.nodes)}
meshes={i:p.astype(float)*1000 for i,p,_,_ in scene.parts}


def transform(name,k,local=None):
    i=nodes[name]
    def channel(path,default):
        if (i,path) in keys: return keys[i,path][k]
        return scene.nodes[i].get(path,default)
    if local is None: local=meshes[i]
    return (np.asarray(local)*channel('scale',[1]*3))@rotation(channel('rotation',[0,0,0,1])).T+np.array(channel('translation',[0,0,0]))*1000


def check():
    err=[]; clear=[]
    for k,row in enumerate(metrics):
        _,crown,vol,iv,ip,ev,ep,p,rpm=row
        assert .05<p<100 and 900<rpm<1500
        pin=transform('Crankshaft',k,[.46650719,39.99727978,0])
        big=transform('Connecting rod',k,[0,0,0])
        wrist=transform('Gudgeon pin',k,[0,158.95862877,0])
        small=transform('Connecting rod',k,[-.52643468,120.39884107,0])
        top=transform('Piston',k,[0,37.99864054,0])[1]
        err.extend([np.linalg.norm(pin-big),np.linalg.norm(small-wrist),abs(top-crown)])
        for name,lift,travel in [('intake',iv,ip),('exhaust',ev,ep)]:
            valve=transform(name+' | Valve',k)
            rocker=transform(name+' | rocker',k)
            follower=transform(name+' | Pushrod + lifter',k)
            cam=transform(name+' | cam',k)
            face=valve[:,1].min()
            clear.append(face-top)
            err.extend([abs(face+lift-204.88267),abs(valve[:,1].max()-rocker[rocker[:,0]<9,1].min()),
                        abs(cam[:,1].max()-follower[:,1].min()),abs(cam[:,1].max()-84-travel)])
    print(len(scene.nodes),'nodes;',len(keys),'tracks;',len(scene.faces),'triangles')
    print('721 poses; max landmark residual (mm)',max(err),'min valve/crown axial gap (mm)',min(clear))
    assert max(err)<.002 and min(clear)>6.3
    print('Simulated pressure range (bar abs)',metrics[:,7].min(),metrics[:,7].max())
    print('Nominal swept cc',np.ptp(metrics[:,2]))
    assert abs(np.ptp(metrics[:,2])-226.19467)<.0001


if __name__=='__main__':
    check()
