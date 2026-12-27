# PROTOTYPE. Runs check.cjs for several variants at the same time: python checks.py node first last id...
import sys,subprocess,os,concurrent.futures as f
n,a,b,*ids=sys.argv[1:]; here=os.path.dirname(os.path.abspath(__file__))
run=lambda i:subprocess.run([n,here+'/check.cjs',a,b,i],capture_output=True,text=True,encoding='utf8')
with f.ThreadPoolExecutor(max(2,(os.cpu_count() or 4)//2)) as p:
    for r in p.map(run,ids): print((r.stdout+r.stderr[-600:]).strip())
