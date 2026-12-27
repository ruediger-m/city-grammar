# PROTOTYPE. Reads the real places from the public Overpass API: python fetch.py <empty folder>
import urllib.request,urllib.parse,json,sys,math,os,time
from concurrent.futures import ThreadPoolExecutor
SP=sys.argv[1]
P={'naumburg':(51.1523,11.8110),'wittenberge':(52.9985,11.7525),'rixdorf':(52.4742,13.4440),'karlsdorf':(49.1385,8.5440)}
def get(n):
    f=f'{SP}/{n}.json'
    if os.path.exists(f): return n,'cached'
    la,lo=P[n]; dy=860/111320; dx=dy/math.cos(math.radians(la)); b=f'{la-dy},{lo-dx},{la+dy},{lo+dx}'
    s=f'[out:json][timeout:60];(way["building"]({b});relation["building"]({b});way["building:part"]({b});way["highway"]({b});way["landuse"]({b});relation["landuse"]({b});way["leisure"]({b});way["natural"]({b});node["natural"="tree"]({b});way["railway"]({b});way["amenity"]({b}););out geom;'
    for t,h in enumerate(['overpass-api.de','overpass-api.de','overpass.private.coffee']):
        try:
            r=urllib.request.Request(f'https://{h}/api/interpreter',data=urllib.parse.urlencode({'data':s}).encode(),headers={'User-Agent':'throwaway-map-prototype/0.1'})
            d=urllib.request.urlopen(r,timeout=70).read(); j=json.loads(d); open(f,'wb').write(d); return n,len(j['elements'])
        except Exception as e: err=str(e); time.sleep(4)
    return n,err
with ThreadPoolExecutor(1) as ex:
    for r in ex.map(get,P): print(*r,flush=True)
