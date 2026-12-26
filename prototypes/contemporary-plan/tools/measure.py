# PROTOTYPE. Share built on and Main Buildings per hectare inside hand-drawn outlines, in metres from the picture's top left corner
import json,math,sys
from PIL import Image,ImageDraw
from render import P,GARAGE,area
A={'freiham':{'Block 1':[(363,558),(472,513),(522,650),(402,678)],'Block 2':[(408,682),(528,660),(568,765),(420,800)],'Block 3 (mixed)':[(508,492),(610,455),(640,610),(565,632)],'Block 4 (freestanding)':[(622,440),(765,412),(785,555),(662,590)]},
'bahnstadt':{'south strip, with streets':[(165,320),(215,255),(580,540),(525,610)]},'loretto':{},
'karlsdorf':{'north-west, with streets':[(355,235),(620,350),(520,620),(170,640),(160,450),(320,330)]}}
for n,Z in A.items():
    la,lo=P[n]; kx=111320*math.cos(math.radians(la)); E=json.load(open(f'{sys.argv[1]}/{n}.json',encoding='utf8'))['elements']; im=Image.open(f'reference/{n}-black.png').convert('L')
    for k,p in Z.items():
        m=Image.new('L',im.size,0); ImageDraw.Draw(m).polygon([(x*2,y*2) for x,y in p],fill=255); t=b=0
        for a,c in zip(m.tobytes(),im.tobytes()):
            if a: t+=1; b+=c<128
        cnt=0; big=[]
        for e in E:
            if e.get('tags',{}).get('building') and 'geometry' in e and e['tags']['building'] not in GARAGE:
                r=[(450+(q['lon']-lo)*kx,450-(q['lat']-la)*111200) for q in e['geometry']]; x=sum(q[0] for q in r)/len(r); y=sum(q[1] for q in r)/len(r)
                if area(r)>45 and 0<x<900 and 0<y<900 and m.getpixel((int(x*2),int(y*2))): cnt+=1; big.append(area(r))
        big.sort(); print(n,k,f'{t/4e4:.2f} ha, built {100*b/t:.0f} %, {cnt} buildings, {cnt/(t/4e4):.0f} per ha, middle footprint {big[len(big)//2]:.0f} m2')
