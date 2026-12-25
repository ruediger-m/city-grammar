// Checks many seeds: street front closed? buildings overlapping? outside their block? usage: check.cjs from to
const G=require('../generator.js'),C=require('../clipper.js');const [,,A,Z]=process.argv;
const inside=(p,q)=>{let c=false;for(let i=0,j=p.length-1;i<p.length;j=i++)if((p[i][1]>q[1])!==(p[j][1]>q[1])&&q[0]<(p[j][0]-p[i][0])*(q[1]-p[i][1])/(p[j][1]-p[i][1])+p[i][0])c=!c;return c;};
const toC=p=>p.map(q=>({X:Math.round(q[0]*1000),Y:Math.round(q[1]*1000)}));
const uni=(ps)=>{const c=new C.Clipper(),o=new C.Paths();c.AddPaths(ps,0,true);c.Execute(1,o,1,1);return o.reduce((s,p)=>s+C.Clipper.Area(p),0)/1e6;};
const diff=(a,b)=>{const c=new C.Clipper(),o=new C.Paths();c.AddPaths(a,0,true);c.AddPaths(b,1,true);c.Execute(2,o,1,1);return o.reduce((s,p)=>s+C.Clipper.Area(p),0)/1e6;};
const cfg={};for(const st of['grid','sectors','star'])for(const r of['pairs','law','middle','chance'])cfg[st+'/'+r]={streets:st,rear:r};
cfg.rows={streets:'sectors',rear:'comb',lotW:8,garden:3,blockL:170,blockD:80,wingW:3.8,wingL:7,cornerW:1.6,size:430};cfg.berlin={streets:'sectors',rear:'law',blockL:230,blockD:112};
for(const [n,o] of Object.entries(cfg)){let open=0,front=0,over=0,out=0,mains=[],cov=[],worst='',w=0,err=0,big=0;
 for(let s=+A;s<=+Z;s++){let p;try{p=G.generate({seed:s,...o});}catch(e){err++;worst+=' ERR'+s+e.message;continue;}
  mains.push(p.stats.main);cov.push(p.stats.cover);const F=p.buildings.filter(b=>b.k==='front');
  for(const b of p.blocks){if(b.kind==='square'||b.p.length<3)continue;big=Math.max(big,G.area(b.p));const lots=p.lots.filter(l=>l.id.startsWith(b.id+'/')).map(l=>l.p);const fs=F.filter(f=>f.lot&&f.lot.startsWith(b.id+'/')).map(f=>f.r[0]);let bad=0;
   b.p.forEach((a,i)=>{const e=b.p[(i+1)%b.p.length],L=Math.hypot(e[0]-a[0],e[1]-a[1]),u=[(e[0]-a[0])/L,(e[1]-a[1])/L],g=(o.garden||0)+1.5;for(let t=14;t<L-14;t+=1){front++;const q=[a[0]+u[0]*t-u[1]*g,a[1]+u[1]*t+u[0]*g];if(!fs.some(f=>inside(f,q))){open++;bad++;}}});
   if(bad>w){w=bad;worst=`seed ${s} block ${b.id} ${bad} m`;}}
  const all=p.buildings.filter(b=>b.k!=='public').map(b=>toC(b.r[0]));over+=all.reduce((t,q)=>t+Math.abs(C.Clipper.Area(q)),0)/1e6-uni(all);out+=diff(all,p.blocks.filter(b=>b.p.length>2).map(b=>toC(b.p)));}
 const m=a=>[Math.min(...a),Math.max(...a)].map(x=>+x.toFixed(2)).join('-');console.log(n.padEnd(16),'open front',(100*open/front).toFixed(2)+'%','overlap m2',over.toFixed(0),'outside m2',out.toFixed(0),'main',m(mains),'built',m(cov),'biggest block',Math.round(big),'| worst',worst,err?'errors '+err:'');}
