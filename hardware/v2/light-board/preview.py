"""Draw the board from the exported Gerbers: folder, png, area (x0 y0 x1 y1), px per mm, make_board.py, then "parts" and/or "bottom"."""
import sys
from gerbonara import GerberFile, ExcellonFile
from gerbonara.utils import MM
from PIL import Image, ImageDraw
bot='bottom' in sys.argv; parts='parts' in sys.argv
out,png,x0,y0,x1,y1,s=sys.argv[1],sys.argv[2],*map(float,sys.argv[3:8]); S=3; G=out+'/gerbers/field-lights.'
W,H=int((x1-x0)*s),int((y1-y0)*s); P=lambda x,y:((x-x0)*s*S,(y1-y)*s*S)
def mask(ext):
    im=Image.new('L',(W*S,H*S)); d=ImageDraw.Draw(im)
    for o in GerberFile.open(G+ext).objects:
        for p in o.to_primitives(MM):
            f=255 if p.polarity_dark else 0; n=type(p).__name__
            if n=='Circle': (a,b)=P(p.x,p.y); r=p.r*s*S; d.ellipse([a-r,b-r,a+r,b+r],fill=f)
            elif n=='Line':
                a,b=P(p.x1,p.y1),P(p.x2,p.y2); w=p.width*s*S; d.line([a,b],fill=f,width=max(1,round(w)))
                for c in(a,b): d.ellipse([c[0]-w/2,c[1]-w/2,c[0]+w/2,c[1]+w/2],fill=f)
            elif n=='Rectangle': a,b=P(p.x-p.w/2,p.y+p.h/2),P(p.x+p.w/2,p.y-p.h/2); d.rectangle([*a,*b],fill=f)
            else: d.polygon([P(*q) for q in p.outline],fill=f)
    return im
import importlib.util; sp=importlib.util.spec_from_file_location('mb',sys.argv[8]); mb=importlib.util.module_from_spec(sp); sp.loader.exec_module(mb)
im=Image.new('RGB',(W*S,H*S),(245,245,247)); d=ImageDraw.Draw(im)
d.polygon([P(mb.fx(x),mb.fy(y)) for x,y in mb.OUT],fill=(12,72,44))
cu,sm,sk=(mask(e) for e in (('GBL','GBS','GBO') if bot else ('GTL','GTS','GTO')))
im.paste((22,104,62),(0,0),cu); im.paste((196,176,120),(0,0),sm); im.paste((205,205,205),(0,0),Image.composite(cu,Image.new('L',cu.size),sm)); im.paste((240,240,240),(0,0),sk)
for o in ExcellonFile.open(G+'DRL').objects:
    a,b=P(o.x,o.y); r=o.tool.diameter/2*s*S; d.ellipse([a-r,b-r,a+r,b+r],fill=(20,20,20))
for q in mb.SCREWS:
    a,b=P(mb.fx(q[0]),mb.fy(q[1])); r=mb.SCREWHOLE/2*s*S; d.ellipse([a-r,b-r,a+r,b+r],fill=(245,245,247))
if parts:
    for c in mb.comps:
        if (c['layer']=='bot')!=bot: continue
        oy=0; k=c['pkg']
        w,h,col={'L':(1.6,1.5,(250,250,244)),'C':(1,.5,(176,132,90)),'R':(1,.5,(30,30,30)),'U':(1.6,2.9,(28,28,30)),'J':(10.2,4.2,(238,232,214)),'D':(4.6,3,(28,28,30))}[c['ref'][0]]
        if k=='C0805': w,h=2,1.25
        if k=='CAP-SMD-D6.3': w,h,col=6.6,6.6,(190,192,198)
        if k=='JST-XH-3P-SMD-RA': w,h,oy=10.9,7,-1.8
        if k=='CONN-1.25-4P-SMD-RA': oy=-.5
        if k=='DC-JACK-PJ-102AH': w,h,oy,col=9,14.4,6.5,(28,28,30)
        if c['rot'] in(90,270): w,h=h,w
        x,y=mb.fx(c['x']),mb.fy(c['y']+oy); d.rectangle([*P(x-w/2,y+h/2),*P(x+w/2,y-h/2)],fill=col,outline=(90,90,90))
im=im.resize((W,H),Image.LANCZOS)
if bot: im=im.transpose(Image.FLIP_LEFT_RIGHT)  # as seen from underneath
im.save(png)
