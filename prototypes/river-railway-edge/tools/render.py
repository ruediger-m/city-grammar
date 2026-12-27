# PROTOTYPE. Draws the real places from OpenStreetMap data: python render.py <folder with json> <name> ...
import json,math,sys
from PIL import Image,ImageDraw,ImageFont
from places import P
S,M=1,2000; AA=3; Z=S*AA; W=M*Z
C={'land':'#efe9dc','street':'#ffffff','green':'#cfdcb4','field':'#e6e3c4','front':'#8c3f2f','public':'#4c5b78','shed':'#c9b99a','tree':'#8fae72','water':'#b9d0dc'}
ROAD={'primary':16,'secondary':14,'tertiary':12,'residential':9,'unclassified':9,'living_street':8,'service':4,'pedestrian':7,'footway':2,'path':2,'cycleway':2.5,'track':3}
GARAGE={'garage','garages','carport','shed','hut','roof','service','greenhouse','kiosk'}
PUB={'school','kindergarten','church','chapel','university','public','civic','hospital','sports_hall','sports_centre','train_station','government'}
def area(r): return abs(sum(a[0]*b[1]-b[0]*a[1] for a,b in zip(r,r[1:]+r[:1])))/2
def run(folder,n):
    la,lo=P[n]; kx=111320*math.cos(math.radians(la)); xy=lambda q:((q['lon']-lo)*kx,(q['lat']-la)*110574 if 0 else (q['lat']-la)*111200)
    px=lambda r:[(W/2+x*Z,W/2-y*Z) for x,y in r]
    E=json.load(open(f'{folder}/{n}.json',encoding='utf8'))['elements']; out=[]
    for e in E:
        t=e.get('tags',{})
        if 'geometry' in e: out.append((t,[[xy(q) for q in e['geometry'] if q]],[]))
        elif e['type']=='relation':
            rs={'outer':[], 'inner':[]}
            for m in e.get('members',[]):
                if m.get('geometry') and m.get('role') in rs: rs[m['role']].append([xy(q) for q in m['geometry'] if q])
            j=[]
            for role in ('outer','inner'):
                segs=rs[role]; rings=[]
                while segs:
                    r=segs.pop(0); go=True
                    while go and math.dist(r[0],r[-1])>.01:
                        go=False
                        for i,s in enumerate(segs):
                            if math.dist(s[0],r[-1])<.01: r=r+s[1:]
                            elif math.dist(s[-1],r[-1])<.01: r=r+s[::-1][1:]
                            else: continue
                            segs.pop(i); go=True; break
                    rings.append(r)
                j.append(rings)
            out.append((t,j[0],j[1]))
    for style in ('parts',):
        blk=style=='black'; im=Image.new('RGB',(W,W),'#fff' if blk else C['land']); d=ImageDraw.Draw(im)
        def poly(rs,col,line=None):
            for r in rs:
                if len(r)>2: d.polygon(px(r),fill=col); line and d.line(px(r+r[:1]),fill=line,width=AA)
        if not blk:
            for t,o,i in out:
                lu,le,na=t.get('landuse'),t.get('leisure'),t.get('natural')
                if lu in('farmland','meadow','orchard','vineyard','farmyard','plant_nursery'): poly(o,C['field'])
            for t,o,i in out:
                lu,le,na=t.get('landuse'),t.get('leisure'),t.get('natural')
                if lu in('grass','forest','village_green','allotments','cemetery','recreation_ground') or le in('park','garden','playground','pitch') or na in('wood','scrub','grassland'): poly(o,C['green'])
                if na=='water' or lu=='basin': poly(o,C['water']); poly(i,C['land'])
            for t,o,i in out:
                h=t.get('highway','').replace('_link','')
                if h in ROAD and t.get('tunnel') is None:
                    w=float(ROAD[h])
                    for r in o:
                        q=px(r); d.line(q,fill='#fff',width=int(w*Z),joint='curve')
                        for a in (q[0],q[-1]): d.ellipse([a[0]-w*Z/2,a[1]-w*Z/2,a[0]+w*Z/2,a[1]+w*Z/2],fill='#fff')
        if not blk:
            for t,o,i in out: # flowing water without an area
                if t.get('waterway') in('river','stream','canal','ditch') and t.get('tunnel') is None and t.get('waterway')!='river':
                    for r in o: d.line(px(r),fill=C['water'],width=int({'canal':8,'stream':3,'ditch':2}[t['waterway']]*Z),joint='curve')
            for t,o,i in out: # bridges again, above the water
                h=t.get('highway','').replace('_link','')
                if h in ROAD and t.get('bridge') not in(None,'no'):
                    for r in o: d.line(px(r),fill='#fff',width=int(ROAD[h]*Z),joint='curve')
            for t,o,i in out:
                if t.get('railway') in('rail','light_rail','subway','disused') and t.get('tunnel') in(None,'no'):
                    e=t.get('embankment') in('yes','both'); b=t.get('bridge') not in(None,'no')
                    for r in o: d.line(px(r),fill='#b9b2a6',width=int(4.4*Z))
            for t,o,i in out:
                if t.get('railway') in('rail','light_rail','subway') and t.get('tunnel') in(None,'no'):
                    for r in o: d.line(px(r),fill='#5b554c',width=int(1.1*Z))
            for t,o,i in out:
                if t.get('railway')=='platform' and t.get('area')!='no':
                    for r in o:
                        if len(r)>3 and r[0]==r[-1]: d.polygon(px(r),fill='#d8d2c6')
        for e in E:
            if not blk and e['type']=='node' and e.get('tags',{}).get('natural')=='tree':
                x,y=px([xy(e)])[0]; k=2.6*Z; d.ellipse([x-k,y-k,x+k,y+k],fill=C['tree'])
        for t,o,i in out:
            b=t.get('building')
            if not b or b=='no' or t.get('location')=='underground' or t.get('layer','0').startswith('-'): continue
            k='shed' if b in GARAGE or sum(map(area,o))<45 else 'public' if b in PUB or t.get('amenity') in('school','kindergarten','place_of_worship','community_centre') else 'front'
            poly(o,'#1d1d1d' if blk else C[k],None if blk else '#5a3528'); poly(i,'#fff' if blk else C['land'])
        im=im.resize((M*S,M*S),Image.LANCZOS); d=ImageDraw.Draw(im); f=ImageFont.load_default(20); s='© OpenStreetMap contributors'; w=d.textlength(s,font=f)
        d.rectangle([M*S-w-16,M*S-32,M*S,M*S],fill='#ffffff'); d.text((M*S-w-8,M*S-29),s,fill='#222',font=f); im.quantize(64).save(f'{sys.argv[2]}/{n}.png')
if __name__=='__main__':
    for n in sys.argv[3:]: run(sys.argv[1],n)
