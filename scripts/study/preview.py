"""Generate an inspection plate and slowed loop from rendered GLB frames."""
from pathlib import Path
from functools import lru_cache
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from model import OUT

views=Path(sys.argv[1])
trace=np.loadtxt(OUT.with_suffix('.csv'),delimiter=',',skiprows=1)
white='#eef4f9'
muted='#9eafc1'
orange='#ff855c'
cyan='#49cde8'
rule='#304051'
base='#111822'


@lru_cache(maxsize=None)
def font(size,style):
    name={'b':'Sans-Bold','m':'SansMono','r':'Sans'}[style]
    return ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVu'+name+'.ttf',size)


def dial(i):
    a=i*5
    _,_,v,intake,_,exhaust,_,p,rpm=trace[a]
    im=Image.new('RGB',(864,800),base)
    with Image.open(views/f'main_{i:04d}.png') as frame:
        im.paste(frame,(0,0))
    d=ImageDraw.Draw(im)
    def label(x,y,msg,sz=16,fill=muted,style='r',anchor='lt'):
        d.text((x,y),msg,fill=fill,font=font(sz,style),anchor=anchor)
    left,right=508,836
    def line(y): d.line((left,y,right,y),fill=rule,width=1)
    label(left,36,'CYLINDERWORKS',22,white,'b')
    label(left,72,'226.19 cc    /    OHV    /    4-STROKE',15,muted,'m')
    line(111)
    k=a//180
    color=[cyan,white,orange,'#ff7059'][k]
    label(left,139,['Intake','Compression','Power','Exhaust'][k],30,color,'b')
    label(right,145,f'{a:03d}°',23,white,'m','rt')
    for j in range(4):
        x=left+j*83
        d.rectangle((x,192,x+78,196),fill=rule)
        if a>=180*j: d.rectangle((x,192,x+78*min((a-180*j)/180,1),196),fill=color)
    label(left,228,'Cylinder pressure',17,white)
    label(right,228,f'{p:.2f} bar abs',17,white,'m','rt')
    def pt(j): return left+j*328/720,371-99*trace[j,7]/trace[:,7].max()
    for j in range(5): d.line((left+82*j,264,left+82*j,371),fill='#253242')
    d.line([pt(j) for j in range(721)],fill='#63768c',width=2)
    if a: d.line([pt(j) for j in range(a+1)],fill=orange,width=3)
    x,y=pt(a)
    d.line((x,264,x,371),fill=white)
    d.ellipse((x-4,y-4,x+4,y+4),fill=orange)
    label(left,385,'0°',13);label(672,385,'360°',13,anchor='mt');label(right,385,'720°',13,anchor='rt')
    line(422)
    for y,txt,lift,tint in [(449,'Intake lift',intake,cyan),(515,'Exhaust lift',exhaust,'#ff7359')]:
        label(left,y,txt,17,tint);label(right,y,f'{lift:.2f} mm',17,white,'m','rt')
        d.rectangle((left,y+29,right,y+34),fill=rule)
        if lift>.001: d.rectangle((left,y+29,left+328*lift/5,y+34),fill=tint)
    for y,key,val in [(586,'Cylinder volume',f'{v:.2f} cc'),(626,'Shaft speed',f'{rpm:.0f} rpm')]:
        label(left,y,key,17,white);label(right,y,val,17,white,'m','rt')
    line(677)
    label(left,705,'SIMULATED  /  1200 RPM TARGET',15,muted,'m')
    label(left,734,'Uniform-angle slow motion',15)
    label(left,759,'Glow marks firing, not flame shape.',15)
    return im


def plate():
    art=Image.new('RGB',(1860,1800),base)
    for file,location in [('hero',(0,120)),('head',(960,120)),('gears',(960,920))]:
        with Image.open(views/(file+'.png')) as view:
            art.paste(view,location)
    d=ImageDraw.Draw(art)
    d.text((56,42),'CylinderWorks',font=font(43,'b'),fill=white,anchor='lt')
    d.text((1800,55),'226.19 cc   /   60 × 80 mm   /   OHV SINGLE',font=font(28,'m'),fill=muted,anchor='rt')
    for x,y,msg in [(45,159,'01   /   SECTION    080°'),(996,159,'02   /   INTAKE    102.5°'),(996,955,'03   /   TIMING    16 : 32')]:
        tag=font(22,'m')
        d.rounded_rectangle((x-13,y-11,x+tag.getlength(msg)+13,y+31),radius=7,fill=base)
        d.text((x,y),msg,font=tag,fill=white,anchor='lt')
    d.line((960,120,960,1720),fill=rule,width=2)
    d.line((960,920,1860,920),fill=rule,width=2)
    d.text((48,1750),'CAD-derived mechanism   /   Reconstructed castings and cam profiles',font=font(24,'r'),fill=muted,anchor='lt')
    d.text((1800,1750),'SECTION STUDY    01',font=font(23,'m'),fill=orange,anchor='rt')
    art.save(OUT.with_suffix('.png'))


if __name__=='__main__':
    if 'test' in sys.argv:
        dial(16).save('/tmp/cw-dial.png')
    else:
        plate()
        frames=[dial(i) for i in range(144)]
        frames[0].save(OUT.with_suffix('.webp'),save_all=True,append_images=frames[1:],
                       quality=89,method=4,duration=[42,41,42]*48,loop=0)
