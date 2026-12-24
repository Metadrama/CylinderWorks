"""Build the offline animated, true-scale CylinderWorks inspection model."""
import io
import subprocess
import tempfile
import numpy as np
from manifold3d import Manifold as M, CrossSection
from assembly import Assembly, HERE, cad, translate, zturn
from castings import Z, Y, FACE, CROWN, SPRING, case, barrel, head, washer

DEG=np.arange(721,dtype=float)
THETA=np.radians(DEG)
OUT=HERE.parents[2]/'CylinderWorks-Cutaway'
R,L=40.,120.4
PIVOT=np.array([40.,300.,0.])
CAM=np.array([65.,72.,0.])


def xyz(x,y,z):
    return np.stack(np.broadcast_arrays(x,y,z),axis=-1)


def cycle():
    # The native solver now uses the same 40 mm throw and 120.4 mm rod as the study.
    core=HERE.parents[1]/'native/engine/core'
    with tempfile.TemporaryDirectory() as d:
        subprocess.run(['g++','-O2','-std=c++17',HERE/'trace.cpp',core/'cold_start.cpp',
                        '-o',d+'/trace'],check=True)
        data=np.loadtxt(io.BytesIO(subprocess.check_output([d+'/trace'])))
    fire=data[1:,0][(np.diff(data[:,3])==1)&(data[1:,0]>=0)]
    assert len(fire)==1 and 345<fire[0]<385
    print('First observed fire CA:',fire[0])
    return np.interp(DEG,data[:,0],data[:,1]),np.interp(DEG,data[:,0],data[:,2]),fire[0]


def bottom(s,st,cam):
    # Align the actual cylindrical axes, not the bounding boxes of the rebakes.
    pin=xyz(-R*np.sin(THETA),R*np.cos(THETA),0)
    height=pin[:,1]+np.sqrt(L**2-pin[:,0]**2)
    tilt=np.arctan2(pin[:,0],height-pin[:,1])
    assert np.max(abs(np.linalg.norm(xyz(0,height,0)-pin,axis=1)-L))<1e-9
    s.add('Crankshaft',cad('crankshaft')[0],'crank',turn=THETA+np.radians(.66823747))
    rod=translate(cad('connecting_rod')[0],[-.51110892,-.07796495,0])
    s.add('Connecting rod',rod,'steel',pin,tilt-np.radians(.2505198))
    for i in (0,1):
        cap=translate(st[i],[-9.25411098,-38.91479596,0])
        s.add(['Big end bolts','Big end cap'][i],cap,['dark','steel'][i],pin,tilt-np.radians(4.408181))
    s.add('Piston',cad('piston')[0],'piston',xyz(0,height+.00135908,0))
    s.add('Gudgeon pin',cad('asm_wrist_pin')[0],'dark',xyz(0,height-158.95862877,0))
    for y in [28.5,31.5,34.5]:
        s.add('Ring '+str(y),washer(y+.06,y+1.44,29.99,25.2),'dark',xyz(0,height,0))
    # Re-index to the centre of the tooth/gap. Cam lobes are timed separately.
    s.add('16T driver',cad('asm_driving_gear')[0],'brass',turn=THETA+np.radians(13.37672868))
    s.add('32T driven',translate(cam[1],-CAM),'bronze',CAM,-THETA/2-np.radians(6.937474))
    s.add('Camshaft | replacement blank',Z(-125,65,10),'steel',CAM,-THETA/2)
    return height+38


def lift_law(degrees,start):
    u=np.minimum(1.,((degrees-start)%720)/225.)
    return 5*np.sin(np.pi*u)**2


def rise(lift):
    # Match both ends of the CAD travel (~3.70 per 6). A small mid-lift
    # correction keeps the support curve convex for a translating flat tappet.
    return .61*lift+.04*4*(lift/5)*(1-lift/5)


def lobe(start,z):
    # The upward normal rotates CCW in the clockwise cam frame. A support
    # function h yields the boundary h*n + h'*t, not the polar curve r=h.
    a=np.linspace(0,2*np.pi,720,endpoint=False)
    h=12+rise(lift_law(np.degrees(2*a),start))
    dh=(np.roll(h,-1)-np.roll(h,1))/(2*a[1])
    assert np.abs(dh).max()<5
    n=np.c_[-np.sin(a),np.cos(a)]
    profile=h[:,None]*n+dh[:,None]*np.c_[-np.cos(a),-np.sin(a)]
    body=M.extrude(CrossSection([profile]),15).translate((0,0,z-7.5))
    vertices=body.to_mesh().vert_properties[:,:2]
    check=np.radians(DEG/2)
    contact=(np.c_[-np.sin(check),np.cos(check)]@vertices.T).max(axis=1)
    err=np.max(np.abs(contact-12-rise(lift_law(DEG,start))))
    print('Max cam support residual mm:',err)
    assert err<.003
    return body-Z(z-8,z+8,10)


def coil(height):
    # Swept round wire. Duplicate no seam vertices. End centres one wire radius
    # from the faces. Pitch stays larger than wire diameter at full lift.
    t=np.linspace(0,12*np.pi,313)
    radial=xyz(np.cos(t),0,np.sin(t))
    axis=xyz(-np.sin(t)*11.15,(height-2.6)/(12*np.pi),np.cos(t)*11.15)
    side=np.cross(axis,radial);side/=np.linalg.norm(side,axis=1)[:,None]
    c=radial*11.15+xyz(0,1.3+t*(height-2.6)/(12*np.pi),0)
    u=np.linspace(0,2*np.pi,14,endpoint=False)
    n=radial[:,None]*np.cos(u)[:,None]+side[:,None]*np.sin(u)[:,None]
    p=c[:,None]+1.3*n
    f=[]
    for i in range(len(t)-1):
        for j in range(14):
            a=i*14+j; b=i*14+(j+1)%14
            f.extend([[a,b,a+14],[a+14,b,b+14]])
    for j in range(1,13):
        k=(len(t)-1)*14
        f.extend([[0,j+1,j],[k,k+j,k+j+1]])
    return p.reshape(-1,3),n.reshape(-1,3),np.array(f)


def rocker_angles(rocker,lifts):
    # Invert the actual tessellated pad's downward support. The stem is only
    # 4 mm across at its top, so check the contact also stays on its face.
    pad=rocker[0][rocker[0][:,0]<9]-PIVOT
    t=np.linspace(-.001,.14,800)
    y=pad[:,0]*np.sin(t[:,None])+pad[:,1]*np.cos(t[:,None])+300
    x=pad[:,0]*np.cos(t[:,None])-pad[:,1]*np.sin(t[:,None])+40
    assert abs(x[np.arange(len(t)),y.argmin(axis=1)]).max()<2
    return np.interp(lifts,FACE+80-y.min(axis=1),t)


def train(s,st,crown):
    # Retain the journal diameters; shorten unused extensions outside the pedestals.
    s.add('Rocker spindle',Z(-42,42,5,40,300)+Z(-4.98,4.98,7,40,300),'crank')
    for z in (-38,36):
        s.add('Spindle stop '+str(z),Z(z,z+2,7,40,300)-Z(z-1,z+3,5,40,300),'brass')
    # Use the neutral CAD rocker, follower and valve on both stations. The other
    # copy in the export is already nearly 6 mm open.
    columns=[]
    for name,z,start in [('intake',15,710),('exhaust',-15,505)]:
        lift=lift_law(DEG,start)
        shift=z-15
        travel=rise(lift)
        turn=rocker_angles(st[4],lift)
        gap=FACE-lift-crown
        print(name,'min valve/piston axial gap mm:',gap.min(),'max rocker deg:',np.degrees(turn.max()))
        assert gap.min()>6 and gap[360]>6.4
        columns.extend([lift,travel])
        s.add(name+' | cam',lobe(start,z),'brass',CAM,-THETA/2)
        for i,item in enumerate(['Pushrod + lifter','Collar']):
            s.add(name+' | '+item,st[7+i],name if not i else 'steel',xyz(0,travel,shift))
        s.add(name+' | rocker',translate(st[4],-PIVOT),'steel',PIVOT+[0,0,shift],turn)
        for i,item in enumerate(['Valve','Keeper','Retainer','Insert']):
            s.add(name+' | '+item,st[9+i],name if not i else 'crank',xyz(0,-lift,shift))
        length=FACE+78-SPRING
        s.add(name+' | return spring',coil(length),'steel',[0,SPRING,z],scale=xyz(1,1-lift/length,1))
    return columns


def ignition(s,pressure,fire,crown,plug_y):
    # One solver-confirmed cycle only. This is an event marker, not CFD.
    on=np.where((DEG>=345)&(DEG<=fire),1.,1e-5)
    s.add('Event | ignition gap',Y(-.4,.4,.39,n=12),'spark',[-17.8,plug_y-4.2,0],scale=xyz(on,on,on))
    # Park the invisible markers at the same position at both loop endpoints.
    span=np.where(DEG>600,DEG-720,DEG)-fire
    phase=np.clip(span/40,0,1)
    brightness=np.sqrt(np.clip(pressure/pressure.max(),0,1))
    envelope=np.clip((120-span)/55,0,1)*brightness
    # Connect the spark-gap marker to the chamber through the relief pocket.
    kernel=np.clip(span/7,0,1)*np.clip((36-span)/15,0,1)
    s.add('Event | kernel',M.sphere(1,32),'core',xyz(-17.8,np.maximum(205,plug_y-4.3-np.maximum(span,0)*.62),0),
          scale=xyz(5,7,5)*kernel[:,None]+.0001)
    for i,(mat,radius) in enumerate([('fire',1.),('core',.72)]):
        radius_xy=(3+23*phase)*radius*np.maximum(envelope,.04)
        top=204.-.5*i
        bottom=crown+1.
        half=(top-bottom)*.48*np.minimum(phase*5+.25,1)*envelope*radius
        loc=xyz(-17*(1-phase),top-half,2+i*7)
        dims=xyz(radius_xy,half,radius_xy*.72)
        dims[(span<8)|(span>=120)]=.0001
        marker=M.sphere(1,64).to_mesh()
        p=marker.vert_properties.copy()
        x,y,z=p.T
        size=1+.047*np.cos(10*x+5*z)*np.sin(8*z-3*y)+.035*np.sin(16*x-4*y)
        from manifold3d import Mesh
        blob=M(Mesh(p*size[:,None],marker.tri_verts))
        s.add('Event | '+mat,blob,mat,loc,scale=dims)


def build():
    st,cam=cad('asm_static'),cad('asm_cam_train')
    s=Assembly(DEG,6)
    pressure,rpm,fire=cycle()
    crown=bottom(s,st,cam)
    lifts=train(s,st,crown)
    case(s);barrel(s);plug_y=head(s)
    ignition(s,pressure,fire,crown,plug_y)
    s.save(OUT.with_suffix('.glb'))
    volume=np.pi*.9*(80/7.5+CROWN-crown)
    np.savetxt(OUT.with_suffix('.csv'),np.column_stack([DEG,crown,volume,*lifts,pressure,rpm]),
               delimiter=',',fmt='%.6f',comments='',header='crank_deg,crown_mm,ideal_volume_cc,intake_mm,intake_follower_mm,exhaust_mm,exhaust_follower_mm,sim_bar_abs,sim_instant_rpm')


if __name__=='__main__':
    build()
