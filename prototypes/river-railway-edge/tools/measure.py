# PROTOTYPE. Measures rivers, railways and crossings: python measure.py <folder with json> [name ...]
import json,math,sys
from places import P
R=1000
def seg(p,a,b):
    dx,dy=b[0]-a[0],b[1]-a[1]; t=max(0,min(1,((p[0]-a[0])*dx+(p[1]-a[1])*dy)/((dx*dx+dy*dy) or 1))); return math.dist(p,(a[0]+dx*t,a[1]+dy*t))
def cross(a,b,c,d):
    r=(b[0]-a[0],b[1]-a[1]); s=(d[0]-c[0],d[1]-c[1]); k=r[0]*s[1]-r[1]*s[0]
    if abs(k)<1e-9: return None
    q=(c[0]-a[0],c[1]-a[1]); t=(q[0]*s[1]-q[1]*s[0])/k; u=(q[0]*r[1]-q[1]*r[0])/k
    return (a[0]+r[0]*t,a[1]+r[1]*t) if 0<=t<=1 and 0<=u<=1 else None
CAR={'primary','secondary','tertiary','residential','unclassified','living_street','trunk','motorway'}
for n in sys.argv[2:] or P:
    la,lo=P[n]; kx=111320*math.cos(math.radians(la)); xy=lambda q:((q['lon']-lo)*kx,(q['lat']-la)*111200)
    E=json.load(open(f'{sys.argv[1]}/{n}.json',encoding='utf8'))['elements']; W=[(e.get('tags',{}),[xy(q) for q in e['geometry']]) for e in E if e['type']=='way' and 'geometry' in e]
    water=[]
    for e in E:
        t=e.get('tags',{})
        if t.get('natural')!='water': continue
        if 'geometry' in e: water.append([xy(q) for q in e['geometry']])
        for m in e.get('members',[]): 
            if m.get('geometry'): water.append([xy(q) for q in m['geometry'] if q])
    edges=[(a,b) for r in water for a,b in zip(r,r[1:])]
    inb=lambda p:abs(p[0])<R and abs(p[1])<R
    print('==',n)
    names={}
    for t,g in W:
        if t.get('waterway') in('river','canal'):
            for a,b in zip(g,g[1:]):
                m=((a[0]+b[0])/2,(a[1]+b[1])/2); L=math.dist(a,b)
                if not inb(m) or L<3: continue
                nx,ny=-(b[1]-a[1])/L,(b[0]-a[0])/L; ds=[]
                for s in(1,-1):
                    e=(m[0]+nx*s*150,m[1]+ny*s*150); h=[math.dist(m,x) for x in (cross(m,e,c,d) for c,d in edges) if x]
                    if h: ds.append(min(h))
                if len(ds)==2: names.setdefault(t.get('name','?'),[]).append(sum(ds))
    for k,v in names.items():
        v.sort(); print('  river',k,'width',*[round(v[int(len(v)*q)]) for q in(.1,.5,.9)],'n',len(v))
    riv=[(t,g) for t,g in W if t.get('waterway') in('river','canal') and t.get('tunnel') is None]; rails=[(t,g) for t,g in W if t.get('railway') in('rail','light_rail') and t.get('tunnel') in(None,'no') and t.get('service') is None]
    def hits(lines):
        o=[]
        for t,g in W:
            if t.get('highway','').replace('_link','') not in CAR|{'footway','path','cycleway','pedestrian','track'}: continue
            for a,b in zip(g,g[1:]):
                if not(inb(a) or inb(b)): continue
                for lt,l in lines:
                    for c,d in zip(l,l[1:]):
                        x=cross(a,b,c,d)
                        if x and inb(x): o.append((x,t,lt))
        r=[]
        for x,t,lt in o:
            if all(math.dist(x,z[0])>40 for z in r): r.append((x,t,lt))
            elif t['highway'].replace('_link','') in CAR:
                for i,z in enumerate(r):
                    if math.dist(x,z[0])<=40 and z[1]['highway'].replace('_link','') not in CAR: r[i]=(x,t,lt)
        return r
    for lab,l in(('river',riv),('rail',rails)):
        h=hits(l); L=sum(math.dist(a,b) for t,g in l for a,b in zip(g,g[1:]) if inb(a)); car=[z for z in h if z[1]['highway'].replace('_link','') in CAR]
        kind=lambda z:'under' if z[2].get('bridge') not in(None,'no') or z[1].get('tunnel') not in(None,'no') else 'over' if z[1].get('bridge') not in(None,'no') else 'level'
        k={}
        for z in car: k[kind(z)]=k.get(kind(z),0)+1
        # distance to the next crossing
        dd=sorted(min((math.dist(a[0],b[0]) for b in car if b is not a),default=0) for a in car)
        if l: print(f'  {lab}: line {L/1000:.1f} km, cars {len(car)} {k}, foot only {len(h)-len(car)}, next crossing',[round(x) for x in dd])
    # tracks side by side and railway land
    pts=[(m,(b[0]-a[0],b[1]-a[1])) for t,g in rails for a,b in zip(g,g[1:]) for m in[((a[0]+b[0])/2,(a[1]+b[1])/2)] if inb(m) and math.dist(a,b)>8]
    allr=[(t,g) for t,g in W if t.get('railway') in('rail','light_rail')]
    wd=[]
    for m,d in pts[::3]:
        L=math.hypot(*d); nx,ny=-d[1]/L,d[0]/L; h=[]
        for t,g in allr:
            for a,b in zip(g,g[1:]):
                x=cross((m[0]-nx*60,m[1]-ny*60),(m[0]+nx*60,m[1]+ny*60),a,b)
                if x: h.append((x[0]-m[0])*nx+(x[1]-m[1])*ny)
        h=sorted(h); 
        if h: wd.append((len(h),max(h)-min(h)))
    wd.sort(key=lambda z:z[1])
    if wd: print('  tracks side by side',[sorted(z[0] for z in wd)[int(len(wd)*q)] for q in(.1,.5,.9)],'outer tracks apart',[round(wd[int(len(wd)*q)][1]) for q in(.1,.5,.9)],'embankment',sum(1 for t,g in rails if t.get('embankment') in('yes','both')),'bridge ways',sum(1 for t,g in rails if t.get('bridge')),'of',len(rails))
    # buildings next to the water and the track
    B=[(sum(p[0] for p in g)/len(g),sum(p[1] for p in g)/len(g),g) for t,g in W if t.get('building') and t['building'] not in('garage','garages','shed','hut','roof','service','carport')]
    def gaps(lines,half):
        o=[]
        S=[(a,b) for a,b in lines if inb(a)]
        for a,b in S:
            L=math.dist(a,b); k=int(L//25)+1
            for i in range(k):
                q=(a[0]+(b[0]-a[0])*(i+.5)/k,a[1]+(b[1]-a[1])*(i+.5)/k); o.append(min((min(math.dist(q,p) for p in g) for x,y,g in B if abs(x-q[0])<120 and abs(y-q[1])<120),default=999)-half)
        o.sort(); return [round(o[int(len(o)*q)]) for q in(.1,.25,.5,.75)] if o else None
    if edges and riv: print('  bank to next building',gaps([e for e in edges if any(min(seg(e[0],a,b) for a,b in zip(g,g[1:]))<80 for t,g in riv)],0))
    if rails: print('  outer track to next building',gaps([(a,b) for t,g in rails for a,b in zip(g,g[1:])],0))
    st=[xy(e) for e in E if e['type']=='node' and e.get('tags',{}).get('railway')=='station']; 
    if st: print('  station at',[(round(x),round(y)) for x,y in st])
    for t,g in W:
        if t.get('building')=='train_station': print('  station building',round(max(math.dist(a,b) for a in g for b in g)),'m long at',tuple(round(v) for v in g[0]))
