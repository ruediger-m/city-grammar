# PROTOTYPE. One picture of several variants: python shot.py out.png columns pixels metres id:seed[:x:y:m] ... [key=value]
import sys,json,subprocess,urllib.parse,os,pathlib,tempfile
out,cols,px,m=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),float(sys.argv[4]); L=[]; Q={}
for a in sys.argv[5:]:
    if '=' in a and '{' not in a: k,v=a.split('=',1); Q[k]=json.loads(v) if v[:1] in '[{0123456789tf' else v; continue
    p=a.split(':',5); z={'ref':p[0][1:],'seed':0} if a[0]=='@' else {'id':p[0],'seed':int(p[1])}
    if len(p)>3 and p[2]: z['x'],z['y']=float(p[2]),float(p[3])
    if len(p)>4 and p[4]: z['m']=float(p[4])
    if len(p)>5: z['v3']=json.loads(p[5].replace(';',',')); z['cap']=z['v3'].get('cap','')
    L.append(z)
Q.update(list=L,px=px,m=m); rows=-(-len(L)//cols); url=(pathlib.Path(__file__).parent/'shot.html').resolve().as_uri()+'#'+urllib.parse.quote(json.dumps(Q))
subprocess.run([r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe','--headless=new','--disable-gpu','--hide-scrollbars','--allow-file-access-from-files',f'--user-data-dir={tempfile.gettempdir()}/cg-edge-shot-{os.getpid()}','--virtual-time-budget=60000',f'--window-size={cols*px+(cols-1)*6+30},{rows*(px+58)+(rows-1)*6+100}',f'--screenshot={os.path.abspath(out)}',url],stderr=subprocess.DEVNULL,timeout=170)
from PIL import Image,ImageChops
im=Image.open(out).convert('RGB'); b=ImageChops.difference(im,Image.new('RGB',im.size,'#fff')).getbbox(); im.crop((0,0,cols*px+(cols-1)*6,min(im.size[1],b[3]+8))).save(out)
