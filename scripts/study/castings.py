"""Construct the sectioned stationary parts. Dimensions in mm; design, not recovered CAD."""
import numpy as np
from manifold3d import Manifold as M, OpType
from assembly import geometry

CROWN=198.40
FACE=204.88267
ROOF=FACE+2
DECK=199.4
SPRING=248.0
CUT=np.array([.60,0,-.80])


def union(parts):
    return M.batch_boolean(list(parts),OpType.Add)


def box(x,y,z,w,h,d):
    return M.cube((w,h,d),True).translate((x,y,z))


def Y(a,b,r,x=0,z=0,top=-1,n=96):
    return M.cylinder(b-a,r,top,n).rotate((-90,0,0)).translate((x,a,z))


def Z(a,b,r,x=0,y=0,n=96):
    return M.cylinder(b-a,r,-1,n).translate((x,y,a))


def washer(a,b,r,i,x=0,z=0):
    return Y(a,b,r,x,z)-Y(a-1,b+1,i,x,z)


def cut(scene,name,body,material,offset=0,normal=CUT):
    p,n,f=geometry(body.trim_by_plane(normal,offset))
    mask=np.max(np.abs(p[f]@normal-offset),axis=1)<.0001
    for sel,tag,color in [(~mask,'',material),(mask,' | cut','section')]:
        if not sel.any(): continue
        ix,ids=np.unique(f[sel].ravel(),return_inverse=True)
        scene.add(name+tag,(p[ix],n[ix],ids.reshape(-1,3)),color)


def case(scene):
    # Keep the rear bearing plate. Remove the front half up to the joint line.
    def outline(a,b,r,cam,neck,top):
        return union([Z(a,b,r),Z(a,b,cam,65,72),
                      box(0,top/2,(a+b)/2,2*neck,top,b-a),
                      box(57,59,(a+b)/2,54,40,b-a)])
    shell=outline(-56,0,87,27,46,94)-outline(-48,2,81,21,40,87)
    shell+=Z(-60,-55,34)+Z(-59,-55,18,65,72)
    shell-=Z(-62,-45,22.65)+Z(-61,-45,10.1,65,72)
    shell-=Y(80,97,34.1)
    shell-=union(Y(84,105,10.25,65,z) for z in (-15,15))
    shell+=box(0,-85,-25,89,10,48)
    shell+=box(0,-91,-25,99,4,54)
    flange=outline(-4,0,91,31,49,94)-outline(-5,1,85,25,43,88)
    flange-=Y(77,96,34.1)+Y(84,105,10.25,65,-15)
    angles=np.radians([0,-27,-60,-90,-120,-153,-180,-217])
    flange+=union(Z(-7,0,6.5,87*np.cos(t),87*np.sin(t),40) for t in angles)
    holes=union(Z(-12,2,2.6,87*np.cos(t),87*np.sin(t),28) for t in angles)
    scene.add('Crankcase | rear casting and flange',(shell+flange)-holes,'casting')
    scene.add('Main bearing',Z(-75,-60,26)-Z(-76,-59,15.1),'bronze')
    scene.add('Main carrier',Z(-72,-60,32)-Z(-73,-59,26),'casting')
    scene.add('Cam bush',Z(-67,-59,15,65,72)-Z(-68,-58,10.1,65,72),'bronze')
    # Machined section across both lifter guides, joined to cam housing.
    for z in [-15,15]:
        guide=washer(98,124,13,10.15,65,z)
        cut(scene,'Tappet guide '+str(z),guide,'casting',.6*65-.8*z+1)
    bridge=box(65,96,0,26,4,55)-union(Y(93,100,10.15,65,z) for z in [-15,15])
    scene.add('Tappet deck',bridge,'casting')


def barrel(scene):
    cut(scene,'Honed liner',washer(87,DECK,34,30),'steel')
    outer=Y(94,DECK-.5,39)+Y(94,101,47)+Y(DECK-7,DECK-.5,46)
    cut(scene,'Cylinder barrel',outer-Y(90,201,34),'casting')
    rings=[]
    for i,y in enumerate(np.linspace(106,187,12)):
        r=50-abs(5.5-i)*.72
        rings.append(Y(y,y+1.9,r,top=r-.75))
    cut(scene,'Barrel | twelve tapered fins',union(rings)-Y(102,192,39),'fins')
    cut(scene,'Head gasket',washer(DECK-.5,DECK,45,34),'dark')


def chamber():
    # Two deep side pockets keep the CAD seat elevations but supply the extra
    # clearance implied by v0.2's compression ratio. Count the plug electrode,
    # valve discs and piston edge bevel; omit crevices and running clearances.
    target=np.pi*30**2*80/7.5
    bevel=np.pi*(30**2-(30**2+30*29+29**2)/3)
    disc=2*np.pi*11**2*2
    electrode=np.pi*(2.6**2*2+.9**2*1.8)+1.5*1.5*5+1.5*1.5*4.6-1.5**3
    base=np.pi*30**2*(ROOF-CROWN)+bevel-disc-electrode
    def relief(h):
        return union(Y(ROOF,ROOF+h,10.15,x,0,top=9.3,n=96) for x in [-17.8,17.8])
    height=(target-base)/relief(1).volume()
    print('Pocket height mm, ideal closed cc:',height,(base+relief(height).volume())/1000)
    assert height>5 and height<15
    return relief(height),ROOF+height


def plug(scene,y):
    x=-17.8
    # Terminal, porcelain ribs, wrench hex, crush washer and exposed thread crests.
    scene.add('Spark plug | insulator',union([Y(248,271,4.9,x),Y(271,274,4.9,x,top=3.7)]+
              [Y(t,t+1.6,5.6,x,top=5.2) for t in range(255,270,3)]),'ceramic')
    scene.add('Spark plug | terminal',Y(274,278,2.5,x)+Y(277,281,3.3,x),'steel')
    scene.add('Spark plug | hex',Y(241,244,9,x)+Y(244,251,9,x,n=6),'steel')
    thread=union([Y(y,241,5.4,x)]+[Y(t,t+.75,6,x,top=5.5) for t in np.arange(y+1,240,1.25)])
    scene.add('Spark plug | shell',thread,'dark')
    scene.add('Nose',Y(y-2,y,2.6,x),'ceramic')
    scene.add('Centre electrode',Y(y-3.8,y-2,.9,x),'steel')
    scene.add('Ground strap',box(x+3.5,y-2.675,0,1.5,5.35,1.5)+box(x+1.75,y-5.35,0,5,1.5,1.5),'dark')


def head(scene):
    pockets,plug_y=chamber()
    core=Y(DECK,241,40)+Y(DECK,205,46)+Y(235,241,44)
    core+=union(Y(t,t+2.3,47,top=46) for t in range(209,235,6))
    core+=box(34,237,0,28,8,72)
    core-=Y(DECK-1,ROOF,30)+pockets+Y(plug_y,250,6,-17.8)
    for sign in [-1,1]:
        z=sign*15
        # Radius 9 throat / radius 11 valve, matching the CAD conical back face.
        core-=Y(ROOF-.1,211,13,0,z)+Y(210,225,9,0,z)+Y(224,242,4.6,0,z)
        start,end=((-56,-15) if z<0 else (15,56))
        core+=Z(start,end,12.5,0,222) - Y(204,230,9,0,z)
        core-=Z(start-1,end+1,9,0,222)+M.sphere(9,48).translate((0,222,z))
        core-=Y(224,242,4.6,0,z)
        seat=Y(ROOF,211,13,0,z)-(Y(ROOF,ROOF+1,11,0,z,top=9)+Y(ROOF+1,212,9,0,z))
        if z>0:
            cut(scene,'Intake seat',seat,'bronze',normal=np.array([1.,0,0]))
        else:
            scene.add('Exhaust seat',seat,'bronze')
        scene.add('Guide '+str(z),washer(229,255,4.6,2.55,0,z),'bronze')
        scene.add('Spring pedestal '+str(z),washer(241,246,13,4.6,0,z),'casting')
        scene.add('Spring seat '+str(z),washer(246,SPRING,12,4.6,0,z),'dark')
    # Stepped head section exposes the intake passage and plug boss.
    retained=core-box(-40,222,36,80,62,72)
    p,n,f=geometry(retained)
    on_x=np.max(abs(p[f,0]),axis=1)<.0001
    on_z=np.max(abs(p[f,2]),axis=1)<.0001
    scene.add('Ported head',(p,n,f[~(on_x|on_z)]),'casting')
    scene.add('Head | cut',(p,n,f[on_x|on_z]),'section')
    for z in [-31,31]:
        # Outer pedestals carried by the unsectioned head rail.
        tower=box(40,268,z,15,48,10)+Z(z-5,z+5,10,40,300)+box(40,295,z,16,10,10)
        tower-=Z(z-6,z+6,5.1,40,300)
        scene.add('Rocker pedestal '+str(z),tower,'casting')
        scene.add('Pedestal foot '+str(z),box(40,241,z,19,6,12),'dark')
    scene.add('Head | rocker rail',box(40,236,0,16,8,74)-Y(230,245,40),'casting')
    plug(scene,plug_y)
    return plug_y
