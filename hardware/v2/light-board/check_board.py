"""Rebuild the copper from the exported Gerbers and check it against the netlist."""
import sys, math, importlib.util, csv, collections
from shapely.geometry import Polygon, Point, LineString, box
from shapely.ops import unary_union
from shapely.strtree import STRtree
from shapely import affinity
from gerbonara import GerberFile, ExcellonFile
from gerbonara.utils import MM
sp=importlib.util.spec_from_file_location('mb',sys.argv[1]); mb=importlib.util.module_from_spec(sp); sp.loader.exec_module(mb)
out=sys.argv[2]; G=out+'/gerbers/field-lights.'
from gerbonara import graphic_primitives as gp
def prim(p):
    if isinstance(p,gp.Circle): return Point(p.x,p.y).buffer(p.r,32)
    if isinstance(p,gp.Line): return LineString([(p.x1,p.y1),(p.x2,p.y2)]).buffer(p.width/2,16)
    if isinstance(p,gp.Rectangle): return affinity.rotate(box(p.x-p.w/2,p.y-p.h/2,p.x+p.w/2,p.y+p.h/2),p.rotation,use_radians=True)
    if isinstance(p,gp.ArcPoly): return Polygon(p.outline)
    raise SystemExit('unknown '+repr(p))
def layer(ext):
    acc=None; run=[]; pol=True
    def flush():
        nonlocal acc,run
        if run:
            u=unary_union(run); acc=(u if acc is None else acc.union(u)) if pol else acc.difference(u); run=[]
    for o in GerberFile.open(G+ext).objects:
        for p in o.to_primitives(MM):
            if p.polarity_dark!=pol: flush(); pol=p.polarity_dark
            run.append(prim(p))
    flush(); return acc
top,bot,tm,bm=layer('GTL'),layer('GBL'),layer('GTS'),layer('GBS'); paste=unary_union([layer('GTP'),layer('GBP')])
drl=[(o.x,o.y,o.tool.diameter) for o in ExcellonFile.open(G+'DRL').objects]
polys=[('t',g) for g in getattr(top,'geoms',[top])]+[('b',g) for g in getattr(bot,'geoms',[bot])]
print('copper islands top/bottom',sum(l=='t' for l,_ in polys),sum(l=='b' for l,_ in polys),'holes',len(drl))
par=list(range(len(polys)))
def find(i):
    while par[i]!=i: i=par[i]
    return i
T={l:([i for i,(k,_) in enumerate(polys) if k==l]) for l in 'tb'}; tree={l:STRtree([polys[i][1] for i in T[l]]) for l in 'tb'}
def at(l,p): return [T[l][j] for j in tree[l].query(p) if polys[T[l][j]][1].contains(p)]
bad=[]
for x,y,d in drl:
    a,b=at('t',Point(x,y)),at('b',Point(x,y))
    if len(a)!=1 or len(b)!=1: bad.append(('via not on copper',x,y)); continue
    par[find(a[0])]=find(b[0])
nets=collections.defaultdict(set); owner=collections.defaultdict(set)
legs=[(n,r,p,x,y,d,d,l) for n,r,p,x,y,d,_ in mb.holes for l in('top','bot')]
for net,ref,pin,x,y,w,h,ly in mb.pads+legs:
    a=at(ly[0],Point(mb.fx(x),mb.fy(y)))
    if not a: bad.append(('pad no copper',ref,pin)); continue
    r=find(a[0]); nets[net].add(r); owner[r].add(net if net else f'NC:{ref}.{pin}')
for n,s in nets.items():
    if n and len(s)>1: bad.append(('OPEN',n,len(s)))
for r,s in owner.items():
    if len(s)>1: bad.append(('SHORT',s))
print('nets',len([n for n in nets if n]),'pads',len(mb.pads))
fl=[i for i in range(len(polys)) if find(i) not in owner]; print('floating copper',[ (polys[i][0],[round(v,1) for v in polys[i][1].bounds]) for i in fl][:8])
for l in 'tb':
    m=9; w=None; geoms=[polys[i][1] for i in T[l]]
    for i,g in enumerate(geoms):
        for j in tree[l].query(g.buffer(.4)):
            if j>i:
                d=g.distance(geoms[j])
                if d<m: m=d; w=[round(v,2) for v in g.representative_point().coords[0]]
    from shapely.ops import nearest_points
    print('min copper gap',l,round(m,3))
    for i,g in enumerate(geoms):
        for j in tree[l].query(g.buffer(.4)):
            if j>i and g.distance(geoms[j])<.149:
                p=nearest_points(g,geoms[j])[0]; n=lambda k:sorted(owner.get(find(T[l][k]),['?']))[0]
                bad.append(('gap',round(g.distance(geoms[j]),3),n(i),n(j),(round(p.x+mb.X0,2),round(mb.YBOT-p.y,2))))
    # necks: anything lost by opening with a .18 mm brush
    u={'t':top,'b':bot}[l]; e=u.difference(u.buffer(-.09).buffer(.0905)); 
    big=[g for g in getattr(e,'geoms',[e]) if g.area>.02]; print('  thin copper spots',len(big),[[round(v,1) for v in g.bounds] for g in big[:4]])
bd=Polygon([(mb.fx(x),mb.fy(y)) for x,y in mb.OUT])
print('copper to edge',round(min(top.distance(bd.exterior),bot.distance(bd.exterior)),3),'inside',bd.contains(top) and bd.contains(bot))
h=[(x,y) for x,y,_ in drl]; mh=min(math.dist(a,b) for i,a in enumerate(h) for b in h[i+1:]); print('min hole pitch',round(mh,3))
bad+=[('holes close',round(math.dist(a,b),2),(round(a[0]+mb.X0,2),round(mb.YBOT-a[1],2)),(round(b[0]+mb.X0,2),round(mb.YBOT-b[1],2))) for i,a in enumerate(h) for b in h[i+1:] if math.dist(a,b)<.55]
vt=[(x,y) for x,y in h if paste.distance(Point(x,y))<.15]; print('holes in/near solder pads',len(vt),vt[:5])
for l,mk in(('t',tm),('b',bm)):
    mg=list(mk.geoms); mt=STRtree(mg); print('min mask web',l,round(min((g.distance(mg[j]) for i,g in enumerate(mg) for j in mt.query(g.buffer(.5)) if j>i),default=9),3))
    # A mask opening may only expose one net.
    for g in mg:
        hit={find(T[l][j]) for j in tree[l].query(g) if polys[T[l][j]][1].intersects(g)}
        if len(hit)>1: bad.append(('mask exposes 2 nets',l,g.centroid.coords[0]))
body={'LED-SMD_4P-L1.6-W1.5':(1.6,1.5),'C0402':(1,.5),'R0402':(1,.5),'C0805':(2,1.25),'SOT-23-5':(2.9,2.9),'CONN-1.25-4P-SMD-RA':(10.95,6.0),'JST-XH-3P-SMD-RA':(13.2,10.6),'SMA':(6.5,3),'CAP-SMD-D6.3':(9.1,6.6),'DC-JACK-PJ-102AH':(9,14.4)}
TALL={'CONN-1.25-4P-SMD-RA':3.6,'JST-XH-3P-SMD-RA':6.0,'SMA':2.4,'CAP-SMD-D6.3':5.9,'DC-JACK-PJ-102AH':11,'SOT-23-5':1.45,'C0805':1.45}  # height, mm
B=[]
for c in mb.comps:
    w,hh=body[c['pkg']]; 
    if c['rot'] in(90,270): w,hh=hh,w
    oy={'DC-JACK-PJ-102AH':6.5}.get(c['pkg'],0)
    b=box(c['x']-w/2,c['y']+oy-hh/2,c['x']+w/2,c['y']+oy+hh/2); B.append((c['ref'],b,c['layer']))
    if c['layer']=='bot':
        under=[q for q in mb.CUTS[1:] if box(*q[1:5]).intersects(b)]
        if not unary_union([box(*q[1:5]) for q in under]).buffer(1e-6).contains(b): bad.append(('outside pocket',c['ref'],b.bounds))
        elif min(q[5] for q in under)<mb.BASE and min(q[5] for q in under)-mb.CUTS[0][5]-TALL.get(c['pkg'],.6)<.5: bad.append(('too tall for pocket',c['ref']))
    elif b.intersects(box(0,0,270,121)): bad.append(('under turf',c['ref'],round(b.intersection(box(0,0,270,121)).area,3)))
# The turf leaves a 5 mm gap round the field, and every LED must sit wholly inside it.
gap=box(-5,-5,275,125).difference(box(0,0,270,120)); led=[(r,b) for r,b,l in B if r.startswith('LED')]
bad+=[('LED not in the gap',r) for r,b in led if not gap.contains(b)]
print('LEDs in the gap',sum(gap.contains(b) for _,b in led),'of',len(led),'closest to an edge',round(min(b.distance(gap.boundary) for _,b in led),2),'mm')
cl=min(((a.distance(b),r,q) for i,(r,a,l) in enumerate(B) for q,b,m in B[i+1:] if l==m),key=lambda t:t[0]); print('closest parts',cl)
rows=list(csv.DictReader(open(out+'/3-placement.csv'))); bom=[r for l in csv.DictReader(open(out+'/2-bom.csv')) for r in l['Designator'].split(',')]
print('BOM==placement',sorted(bom)==sorted(r['Designator'] for r in rows),len(rows))
# Every ground point must be one connected piece of copper, and so must every 5 V point.
def same(name,pts):
    r={find(at(l,Point(mb.fx(x),mb.fy(y)))[0]) for l,x,y in pts}
    print(name,'points',len(pts),'joined' if len(r)==1 else 'NOT JOINED')
    if len(r)!=1: bad.append((name,'not joined'))
    return r
al=mb.pads+legs
g=same('ground',[(p[7][0],p[3],p[4]) for p in al if p[0]=='GND']); v=same('5 V',[(p[7][0],p[3],p[4]) for p in al if p[0]=='5V'])
if g&v: bad.append(('5 V touches ground',))
for ref in ('J1','J2','J4','D1','C301','C302','C303','U1','U2'):
    print('  ',ref,{p[2]:p[0] for p in al if p[1]==ref})
print('   J3',{p[2]:p[0] for p in al if p[1]=='J3'})
# Screws: clear of copper, parts, labels and the board's edge.
cu=unary_union([top,bot]); npth=[(o.x,o.y,o.tool.diameter) for o in ExcellonFile.open(G[:-1]+'-NPTH.DRL').objects]
if sorted((round(x,2),round(y,2)) for x,y,_ in npth)!=sorted((round(mb.fx(x),2),round(mb.fy(y),2)) for x,y in mb.SCREWS): bad.append(('screw holes missing',))
sil=unary_union([LineString([(mb.fx(x),mb.fy(y)) for x,y in p]).buffer(w/2) for w,p in mb.silk+mb.silkbot])
for x,y in mb.SCREWS:
    head=Point(mb.fx(x),mb.fy(y)).buffer(3)          # 6 mm head
    if cu.intersects(head): bad.append(('screw touches copper',x,y))
    if sil.intersects(head): bad.append(('label under screw',x,y))
    if not bd.contains(head): bad.append(('screw too near edge',x,y))
    r=mb.HEADPOCKET[0]/2                              # the head must hide inside a case wall, 1 mm from its face or more
    if not (y+r<=mb.WALLS[0]-1 or y-r>=mb.WALLS[1]+1): bad.append(('screw not under a wall',x,y))
    for r,b,l in B:
        if b.distance(Point(x,y))<3.5: bad.append(('part too near screw',r,x,y))
    for n,x0,y0,x1,y1,d in mb.CUTS[1:]:
        if box(x0,y0,x1,y1).distance(Point(x,y))<mb.PILOT/2+1.5: bad.append(('screw has no plastic',n,x,y))
print('screws',len(mb.SCREWS))
# Labels: nothing printed on a pad, under a part, off the board or over another label.
def ink(l): return [LineString([(mb.fx(x),mb.fy(y)) for x,y in p]).buffer(w/2) for w,p in l]
for l,sk,mk in(('t',mb.silk,tm),('b',mb.silkbot,bm)):
    u=unary_union(ink(sk)); hit=u.intersection(mk)
    if hit.area>.001: bad.append(('label on a pad',l,[round(v,1) for v in hit.bounds]))
    if not bd.contains(u): bad.append(('label off board',l))
real={'J2':(10.2,4.2,-.5),'J3':(10.2,4.2,-.5),'J4':(10.9,7,-1.8)}
L=[(t,box(x-(2.5*len(t)-.9)*h/8,y-h,x+(2.5*len(t)-.9)*h/8,y)) for t,x,y,h in mb.labels]
P=[]
for c in mb.comps:
    if c['layer']=='bot':
        if c['ref'] in real: w,h,o=real[c['ref']]; P.append((c['ref'],box(c['x']-w/2,c['y']+o-h/2,c['x']+w/2,c['y']+o+h/2)))
        else: P.append((c['ref'],[b for r,b,l in B if r==c['ref']][0]))
for i,(t,b) in enumerate(L):
    for q,e in L[i+1:]+P:
        if b.intersection(e).area>.01: bad.append(('label overlap',t,q))
print('labels',len(L),'smallest',min(h for *_,h in mb.labels),'mm')
print('PROBLEMS' if bad else 'NO PROBLEMS',len(bad)); [print('  ',b) for b in bad[:25]]
