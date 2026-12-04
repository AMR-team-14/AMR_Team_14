'use strict';
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const {Worker, isMainThread, parentPort} = require('node:worker_threads');
const repo = path.resolve(process.env.AMR_REPO || path.join(__dirname,'../..'));
const out = path.resolve(process.env.AMR_OUT || 'benchmark-output');
const L = require(path.join(repo,'experiments/common/five-case/lib.cjs'));
const S = require(path.join(repo,'experiments/common/five-case/search.cjs'));
const seed = {
  train:[18402001,32], val:[18403001,128], test:[18404001,500], test5:[18404501,5],
  search5:[18405001,5], search500:[18406001,500], final:[18407001,500],
};
const sha = (s) => L.sha(String(s));
const rank = (s) => parseInt(sha(s).slice(0,8),16);
const featureDir = new Map();
function threshold(c,dir) {
  const key = c+':'+dir;
  if (!featureDir.has(key)) {
    const g = L.geometry(c,dir);
    const p = L.caseInput(c).p;
    const sortedStats = xs => [xs[0],xs.reduce((s,x)=>s+x,0)/xs.length,xs[Math.floor((xs.length-1)/2)],
      xs[Math.floor((xs.length-1)*.9)],xs.at(-1)];
    featureDir.set(key,{g,T:S.thresholdSets(c,dir), info:[...sortedStats(g.de),...sortedStats(g.dl),g.sumFD,
      g.flows.reduce((s,f)=>s+f.f*f.d,0)/g.flows.reduce((s,f)=>s+f.f,0),p.nodes.length,p.edges.length]});
  }
  return featureDir.get(key);
}
function treeKey(nodes, depth=9) {
  const lookup = new Map(nodes.map(n=>[n.id,n]));
  function go(i,left) {
    if (!i || !left) return '-';
    const z=lookup.get(i);
    return `${z.f}:${z.mx}(${go(z.lo,left-1)},${go(z.hi,left-1)})`;
  }
  return go(1,depth);
}
function make(c,d) {
  const {g,info}=threshold(c,d.dir);
  const nodes=d.nodes.map(n=>{
    if (n.f==='qo') return {...n,th:Math.floor(n.th)};
    if (n.f!=='de' && n.f!=='dl') return n;
    const k=g[n.f].findLast(x=>x<=n.th);
    return {...n,th:k ?? -1};
  });
  const a=L.candidate(c,{...d,nodes});
  const x=[...[1,2,3,4,5].map(i=>+(i===c)),d.fleet,a.design.nodes.length,...info,
    ...d.dir.split('').map(Number),...Array(76-d.dir.length).fill(-1)];
  for (let i=1;i<=9;i++) {
    const n=a.design.nodes[i-1];
    x.push(...L.FEATS.map(f=>+(n?.f===f)),+(n?.mx==='max'),n?.th??0,n?.lo??0,n?.hi??0);
  }
  return {id:a.sha,c,text:a.text,shape:treeKey(a.design.nodes),family:treeKey(a.design.nodes,2),x};
}
function pick(r,x) {return x[Math.floor(r()*x.length)];}
function mutate(c,parent,dirs,r) {
  const p=L.caseInput(c).p;
  const child={...parent,nodes:S.clone(parent.nodes)};
  const roll=r();
  if (roll<.20) child.fleet=Math.max(p.nMin,Math.min(p.nMax,parent.fleet+pick(r,[-2,-1,1,2])));
  else if (roll<.30 && dirs.length) child.dir=pick(r,dirs);
  else {
    const moves=S.neighbours(child.nodes,p.maxNodes,threshold(c,child.dir).T,r);
    if (moves.length) pick(r,moves).apply(child.nodes);
  }
  return make(c,child);
}
function json(name) {return JSON.parse(fs.readFileSync(path.join(out,name),'utf8'));}
function save(name,data) {fs.writeFileSync(path.join(out,name),JSON.stringify(data)+'\n');}
function sample(c,nTrain,nVal,nTest) {
  const old=json('pool.json')[c-1];
  const oldLabels=json('old-labels.json');
  const r=S.rng(799103+c);
  const p=L.caseInput(c).p;
  const reference=['robust','dashboard'].map(k=>make(c,L.parseDesign(
    fs.readFileSync(path.join(repo,`best/case${c}-${k}.csv`),'utf8'))));
  const source=old.map(o=>({...make(c,L.parseDesign(o.text)),historic:true,cost:o.cost}));
  const anchors=[...new Map([...reference,...source.filter(z=>z.cost!==null)
    .sort((a,b)=>a.cost-b.cost)].map(o=>[o.id,o])).values()].slice(0,80);
  const baseDirs=[...new Set([...source,...reference].map(o=>L.parseDesign(o.text).dir))];
  const testOld=(shape)=>rank('holdout-'+shape)%10<3;
  const split=shape=>{
    const k=rank('scale-v2/'+shape)%20;
    return k<2&&!testOld(shape)?'test':k>=2&&k<4?'val':'train';
  };
  const pools={train:[],val:[],test:[]}, seen=new Set();
  const register=z=>{
    if(seen.has(z.id)) return;
    seen.add(z.id);
    pools[split(z.shape)].push(z);
  };
  source.forEach(register);
  const uniqueHistorical=Object.fromEntries(Object.entries(pools).map(([kind,z])=>[kind,z.length]));
  const dirs=baseDirs.length?baseDirs:[p.fixedDir];
  const minPool={train:nTrain*1.45,val:nVal*2.5,test:nTest*2.5};
  for(let i=0;Object.keys(pools).some(k=>pools[k].length<minPool[k]);i++){
    if(i>=600000) throw Error('Insufficient generated candidates for C'+c);
    const parentPool = r()<0.55 ? anchors : r()<0.65 ? source : pools.train;
    const parent = L.parseDesign(pick(r,parentPool).text);
    if (r()<.18) {
      const dir=pick(r,dirs);
      const fallback=Object.values(S.startTrees(c,dir));
      parent.dir=dir;
      parent.nodes=S.clone(pick(r,fallback));
    }
    const z=mutate(c,parent,dirs,r);
    register(z);
  }
  function choose(list,n,splitName){
    const ordered=[...list].sort((a,b)=>
      +(b.historic===true)-+(a.historic===true)
      || +(b.cost!=null)-+(a.cost!=null) || rank('order/'+a.id)-rank('order/'+b.id));
    const selected=[], ids=new Set(), families=new Set(), shapes=new Set(), variants=new Set();
    for(const key of [
      z=>!families.has(z.family),z=>!shapes.has(z.shape),
      z=>!variants.has(z.shape+z.text.split('\n').slice(0,2).join('|')),()=>true,
    ]) for(const z of ordered){
      if(selected.length===n) return selected;
      if(ids.has(z.id)||!key(z)) continue;
      ids.add(z.id);families.add(z.family);shapes.add(z.shape);
      variants.add(z.shape+z.text.split('\n').slice(0,2).join('|'));
      selected.push(z);
    }
    if(selected.length!==n) throw Error('Sampling shortfall: '+splitName);
    return selected;
  }
  const sets=Object.fromEntries(Object.entries({train:nTrain,val:nVal,test:nTest})
    .map(([k,n])=>[k,choose(pools[k].filter(z=>k!=='train'||!oldLabels[z.id]||rank('old-only/'+z.id)%5!==0),n,k)]));
  const starts=[];
  for (const z of anchors) if (starts.every(a=>a.shape!==z.shape)) {
    starts.push(z);
    if(starts.length===3) break;
  }
  if(starts.length!==3) throw Error('Fewer than three starting structures');
  const oldTrain=pools.train.filter(z=>oldLabels[z.id])
    .map(z=>({x:z.x,id:z.id,...oldLabels[z.id]}));
  save(`sample-${c}.json`,{sets,starts,dirs,reference:reference[0],oldTrain,blocked:source.map(z=>z.id)});
  save(`coverage-${c}.json`,{case:c,uniqueHistorical,archivedAuxiliary:oldTrain.length,
    sets:Object.fromEntries(Object.entries(sets).map(([k,list])=>[k,
      {n:list.length,historic:list.filter(z=>z.historic).length,structures:new Set(list.map(z=>z.shape)).size}]))});
}
function evaluate(row,block) {
  const [first,count]=seed[block];
  const t=performance.now();
  const e=L.evaluate(row.c,L.parseDesign(row.text),first,count);
  return {id:row.id,c:row.c,block,cost:e.score,rejected:e.rejected.length,ms:performance.now()-t};
}
async function parallel(tasks) {
  const scores=new Array(tasks.length);
  let i=0;
  const count=Math.min(tasks.length,Math.max(1,Math.min(3,os.availableParallelism())));
  await Promise.all(Array.from({length:count},()=>new Promise((resolve,reject)=>{
    const w=new Worker(__filename);
    w.on('error',reject);
    w.on('exit',code=>{if(code && code!==1)reject(Error('Evaluator exit '+code));});
    function send(){
      if(i>=tasks.length){w.terminate().then(resolve,reject);return;}
      const j=i++;
      w.postMessage([j,...tasks[j]]);
    }
    w.on('message',([j,s])=>{scores[j]=s;send();});
    send();
  })));
  return scores;
}
if (!isMainThread) {
  parentPort.on('message',([i,row,block])=>parentPort.postMessage([i,evaluate(row,block)]));
} else (async()=>{
  const [mode,a,b,c,d]=process.argv.slice(2);
  if(mode==='sample') sample(+a,+b,+c,+d);
  else if(mode==='label'){
    const {sets}=json(`sample-${a}.json`);
    const tasks=Object.entries(sets).flatMap(([block,rows])=>rows.flatMap((z,i)=>{
      if(i%+c!==+b) return [];
      return block==='test'?[[z,'test'],[z,'test5']]:[[z,block]];
    }));
    save(`score-${a}-${b}.json`,await parallel(tasks));
  } else if(mode==='propose'){
    const {parents,used,dirs,case:which,round,origin}=JSON.parse(fs.readFileSync(0,'utf8'));
    const blocked=new Set(used);
    const r=S.rng(9949+which*17047+origin*37+round);
    const result=[];
    for(let i=0;i<20000&&result.length<20;i++) {
      const z=mutate(which,L.parseDesign(pick(r,parents).text),dirs,r);
      if(blocked.has(z.id)) continue;
      blocked.add(z.id);
      result.push(z);
    }
    if(result.length!==20) throw Error('Could not construct 20 new neighbors');
    process.stdout.write(JSON.stringify(result));
  } else if(mode==='encode'){
    const text=fs.readFileSync(0,'utf8');
    process.stdout.write(JSON.stringify(make(+a,L.parseDesign(text))));
  } else if(mode==='evaluate'){
    const rows=JSON.parse(fs.readFileSync(0,'utf8'));
    process.stdout.write(JSON.stringify(await parallel(rows.map(z=>[z,a]))));
  } else throw Error('Unknown benchmark mode '+mode);
})().catch(error=>{console.error(error);process.exitCode=1;});
