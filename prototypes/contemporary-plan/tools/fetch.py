# PROTOTYPE. Reads the real places from the public Overpass API: python fetch.py <empty folder>
import urllib.request,urllib.parse,json,sys,math,os,time
from concurrent.futures import ThreadPoolExecutor
SP=sys.argv[1]
P={'bahnstadt':(49.4003,8.6695),'loretto':(48.5106,9.0640),'karlsdorf':(49.1425,8.5422),'freiham':(48.1455,11.4060)}
def get(n):
    f=f'{SP}/{n}.json'
    if os.path.exists(f): return n,'cached'
    la,lo=P[n]; dy=460/111320; dx=dy/math.cos(math.radians(la)); b=f'{la-dy},{lo-dx},{la+dy},{lo+dx}'
    s=f'[out:json][timeout:25];(way["building"]({b});relation["building"]({b});way["building:part"]({b});way["highway"]({b});way["landuse"]({b});relation["landuse"]({b});way["leisure"]({b});way["natural"]({b});node["natural"="tree"]({b});way["railway"]({b});way["amenity"]({b}););out geom;'
    for t,h in enumerate(['overpass-api.de','overpass-api.de','overpass.private.coffee']):
        try:
            r=urllib.request.Request(f'https://{h}/api/interpreter',data=urllib.parse.urlencode({'data':s}).encode(),headers={'User-Agent':'throwaway-map-prototype/0.1'})
            d=urllib.request.urlopen(r,timeout=30).read(); j=json.loads(d); open(f,'wb').write(d); return n,len(j['elements'])
        except Exception as e: err=str(e); time.sleep(4)
    return n,err
with ThreadPoolExecutor(2) as ex:
    for r in ex.map(get,P): print(*r,flush=True)
