# PROTOTYPE. Reads the real places from the public Overpass API: python fetch.py <empty folder> [name ...]
import urllib.request,urllib.parse,json,sys,math,os,time
from places import P
SP=sys.argv[1]; names=sys.argv[2:] or list(P); H=1010
def get(n):
    f=f'{SP}/{n}.json'
    if os.path.exists(f): return 'cached'
    la,lo=P[n]; dy=H/111320; dx=dy/math.cos(math.radians(la)); b=f'{la-dy},{lo-dx},{la+dy},{lo+dx}'
    s=f'[out:json][timeout:90];(way["building"]({b});relation["building"]({b});way["highway"]({b});way["landuse"]({b});way["leisure"]({b});way["natural"]({b});relation["natural"="water"]({b});way["waterway"]({b});node["natural"="tree"]({b});way["railway"]({b});node["railway"]({b});way["amenity"]({b}););out geom;'
    for h in ['overpass-api.de','overpass.private.coffee','overpass-api.de','overpass.private.coffee']:
        try:
            r=urllib.request.Request(f'https://{h}/api/interpreter',data=urllib.parse.urlencode({'data':s}).encode(),headers={'User-Agent':'throwaway-map-prototype/0.1'})
            d=urllib.request.urlopen(r,timeout=100).read(); j=json.loads(d)
            if not j['elements']: raise ValueError('empty')
            open(f,'wb').write(d); return len(j['elements'])
        except Exception as e: err=str(e); time.sleep(6)
    return err
for n in names: print(n,get(n),flush=True); time.sleep(1)
