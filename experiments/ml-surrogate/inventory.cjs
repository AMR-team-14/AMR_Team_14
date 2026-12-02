// Catalog retained Git snapshots and local result artifacts without changing Git refs.
const fs = require('node:fs');
const path = require('node:path');
const {execFileSync} = require('node:child_process');
const repo = path.resolve(process.env.AMR_REPO || path.join(__dirname,'../..'));
const L = require(path.join(repo, 'experiments/common/five-case/lib.cjs'));
const out = path.resolve(process.env.AMR_OUT || 'benchmark-output');
fs.mkdirSync(out,{recursive:true});
const cases = [1,2,3,4,5];
const git = (...args) => execFileSync('git', args, {cwd:repo, maxBuffer: 128 << 20,
  env:{...process.env,GIT_NO_LAZY_FETCH:'1'},stdio:['ignore','pipe','ignore']});
const audit = {refs:{},sources:{}, archive:[], errors:{}};
const pool = cases.map(() => new Map());
const bitsToCase = new Map(cases.map(c => [L.caseInput(c).p.edges.length,c]));
const archiveVariants = new Map();
const oldLabels = new Map();
function hashRank(key) {
  let h = 2166136261;
  for (let i=0;i<key.length;i++) h = Math.imul(h ^ key.charCodeAt(i),16777619);
  return h >>> 0;
}
function shape(nodes, depth = Infinity) {
  const byId = new Map(nodes.map(n => [n.id,n]));
  function visit(id, left) {
    if (!id || left === 0) return '-';
    const n = byId.get(id);
    return `${n.f}:${n.mx}(${visit(n.lo,left-1)},${visit(n.hi,left-1)})`;
  }
  return visit(1, depth);
}
function noteError(source) { audit.errors[source] = (audit.errors[source] || 0) + 1; }
const geometry = new Map();
function canonical(c, design) {
  const k = c + ':' + design.dir;
  if (!geometry.has(k)) geometry.set(k, L.geometry(c,design.dir));
  const g = geometry.get(k);
  const nodes = design.nodes.map(n => {
    if (n.f === 'qo') return {...n,th:Math.floor(n.th)};
    if (n.f !== 'de' && n.f !== 'dl') return n;
    const distances = g[n.f];
    let i = distances.length - 1;
    while (i >= 0 && distances[i] > n.th) i--;
    return {...n,th:i < 0 ? -1 : distances[i]};
  });
  return L.candidate(c,{...design,nodes});
}
function add(text, source, cost = null, origin = null) {
  try {
    const d = L.parseDesign(text);
    const c = bitsToCase.get(d.dir.length);
    if (!c) return;
    const a = canonical(c,d);
    const map = pool[c-1];
    const existing = map.get(a.sha);
    const category = source.split(':')[0];
    audit.sources[category] ||= {rows:0, unique:0};
    audit.sources[category].rows++;
    if (!existing) {
      const nodes = a.design.nodes;
      map.set(a.sha,{id:a.sha,case:c,text:a.text,shape:shape(nodes),family:shape(nodes,2),source,
        cost,origin,dir:d.dir,fleet:d.fleet,nodes});
      audit.sources[category].unique++;
    } else if (Number.isFinite(cost) && !Number.isFinite(existing.cost)) {
      existing.cost = cost;
    }
  } catch { noteError(source.split(':')[0]); }
}
function notationTree(note) {
  const tokens = note.match(/(?:urg|w|de|dl|qo)\((?:min|max),[^)]+\)|[\[\],-]/g) || [];
  let i = 0;
  const nodes = [];
  function parse() {
    const t = tokens[i++];
    if (t === '-') return 0;
    const m = /^(\w+)\((min|max),(.+)\)$/.exec(t || '');
    if (!m) throw Error('bad notation');
    const n = {id:nodes.length+1,f:m[1],mx:m[2],th:Number(m[3]),lo:0,hi:0};
    nodes.push(n);
    if (tokens[i] === '[') {
      i++; n.lo = parse();
      if (tokens[i++] !== ',') throw Error('missing comma');
      n.hi = parse();
      if (tokens[i++] !== ']') throw Error('missing closing bracket');
    }
    return n.id;
  }
  parse();
  if (i !== tokens.length) throw Error('extra tokens');
  return nodes;
}
const refs = git('for-each-ref','--format=%(refname:short)','refs/remotes/origin').toString().trim().split('\n');
const seen = new Set();
const keyPaths = /(^|\/)(best|candidates)\/|(?:answer|ans|cand|best)[^\/]*\.csv$/i;
const rawPaths = /five-case\/raw\/.*\.jsonl$/;
const jobPaths = /five-case\/jobs\/.*\.jsonl$/;
const jobs = new Map();
const results = new Map();
// A filtered checkout has branch trees but may defer data blobs. Prefetch only selected files.

const legacyPath = path => /^experiments\/(?:case1\/original|common\/(?:F01-fleet-survey|T00-smoke))\/.*\/results\/(?:meta.json|summary.csv)$/.test(path)
  || /^experiments\/common\/(?:F01-fleet-survey|T00-smoke)\/results\/(?:meta.json|summary.csv)$/.test(path);
const relevant = f => (f.endsWith('.csv') && keyPaths.test(f)
  && !/\/(index|summary|results)\.csv$/.test(f)) || rawPaths.test(f) || jobPaths.test(f);
const cachePath = 'experiments/common/five-case/team/scores.json';
const snapshots = new Map(refs.filter(ref=>!ref.endsWith('/ml-surrogate-benchmark'))
  .map(ref=>[ref,git('ls-tree','-rz',ref).toString().split('\0').filter(entry=>{
    const f = entry.split('\t')[1];
    return f && (relevant(f) || (ref==='origin/jsm' && (legacyPath(f)||f===cachePath)));
  })]));
if (process.env.AMR_FETCH === '1') {
  const objects = new Set();
  for (const [ref, rows] of snapshots) for (const entry of rows) {
    const [left,f] = entry.split('\t');
    objects.add(left.split(' ')[2]);
  }
  const ids = [...objects];
  for (let i=0;i<ids.length;i+=200) execFileSync('git',
    ['-c','fetch.negotiationAlgorithm=noop','fetch','--no-tags','--no-write-fetch-head','--filter=blob:none','origin','--stdin'],
    {cwd:repo,input:ids.slice(i,i+200).join('\n')+'\n',stdio:['pipe','ignore','inherit']});
}
const cache = JSON.parse(git('show','origin/jsm:experiments/common/five-case/team/scores.json'));
for (const a of Object.values(cache.answers)) add(a.text,'cache:team/scores.json',a.s500?.cost ?? a.public?.cost ?? null);
for (const c of cases) for (const kind of ['robust','dashboard']) {
  const f = `best/case${c}-${kind}.csv`;
  add(fs.readFileSync(path.join(repo,f),'utf8'),'local:'+f);
}
const localObjects = process.env.AMR_FETCH === '1' ? null : new Set(
  git('cat-file','--batch-all-objects','--unordered','--batch-check=%(objectname)').toString().trim().split('\n'));
for (const [ref, rows] of snapshots) {
  audit.refs[ref] = {commit:git('rev-parse',ref).toString().trim(),paths:rows.length};
  for (const entry of rows) {
    const [left,f] = entry.split('\t');
    const id = left.split(' ')[2];
    const csv = f.endsWith('.csv') && keyPaths.test(f) && !/\/(index|summary|results)\.csv$/.test(f);
    const raw = rawPaths.test(f);
    const job = jobPaths.test(f);
    if ((!csv && !raw && !job) || seen.has(id)) continue;
    seen.add(id);
    if (localObjects && !localObjects.has(id)) {noteError('unavailable-blob');continue;}
    let content;
    try { content = git('cat-file','blob',id).toString(); }
    catch { noteError(csv?'missing-csv-blob':'missing-search-log'); continue; }
    if (csv) {
      if (/^dir,[01]+\r?\n/.test(content)) add(content,'branch:'+ref+':'+f);
    } else {
      for (const line of content.split('\n')) {
        if (!line) continue;
        try {
          const r = JSON.parse(line);
          if (job) {
            const text = r.text ?? r.transplant ?? (typeof r.design==='string' ? r.design : r.design?.nodes ? L.designText(r.design) : null);
            if (text?.startsWith('dir,')) jobs.set(r.id,{text,ref,f,job:r});
            continue;
          }
          if (r.id && r.out?.status === 'done' && Object.hasOwn(r.out,'score')) results.set(r.id,r.out.score);
          for (const x of r.out?.results || r.results || []) if (x.text)
            add(x.text,'search:'+ref+':'+f,x.score ?? null,r.id);
        } catch { noteError(job?'job-log-parse':'search-log-parse'); }
      }
    }
  }
  console.log(ref, pool.map(x=>x.size).join('/'));
}
for (const [id,{text,ref,f,job}] of jobs) {
  if (results.has(id)) add(text,'job:'+ref+':'+f,results.get(id),{
    job:id, first:job.start ?? job.first_seed ?? job.firstSeed ?? null, count:job.seed_count ?? job.count ?? null,
  });
}
const jsm = 'origin/jsm';
const entries = git('ls-tree','-r','--name-only',jsm).toString().split('\n');
const summaries = entries.filter(f=>f.endsWith('/results/summary.csv') && /^(experiments\/case1\/original\/|experiments\/common\/(F01-fleet-survey|T00-smoke)\/)/.test(f));
let archivedRows = 0;
for (const file of summaries) {
  const base = file.slice(0,-'summary.csv'.length);
  let meta, contents;
  try {
    meta = JSON.parse(git('show',jsm+':'+base+'meta.json'));
    contents = git('show',jsm+':'+file).toString();
  } catch { noteError('missing-legacy-summary'); continue; }
  const counts = {file,engine:meta.engineCommit,seeds:meta.seeds,rows:0};

  const dir = L.caseInput(1).p.fixedDir;
  for (const line of contents.split('\n')) {
    const match = /^[^,]+,"([^"]+)",\d+,(\d+),(\d+),([^,]*),/.exec(line);
    if (!match) { if (line && !line.startsWith('tree,')) noteError('legacy-row-parse'); continue; }
    counts.rows++; archivedRows++;
    try {
      const nodes = notationTree(match[1]);
      const fleet = +match[2];
      const cost = +match[3] === 0 && match[4] ? +match[4] : null;
      const design = {dir,fleet,nodes};
      const family = shape(nodes,2);
      let group = archiveVariants.get(family);
      if (!group) archiveVariants.set(family,group = {best:new Map(),spread:new Map(),worst:null});
      const retain = () => ({text:L.designText(design),cost,file,meta});
      const prev = group.best.get(fleet);
      if (!prev || (cost ?? Infinity) < (prev.cost ?? Infinity)) group.best.set(fleet,retain());
      const structuralKey = shape(nodes);
      const current = group.spread.get(structuralKey);
      if (current) {
        if ((cost ?? Infinity) < (current.cost ?? Infinity)) group.spread.set(structuralKey,retain());
      } else {
        const rank = hashRank(structuralKey);
        if (!group.worst || rank < group.worst.rank || group.spread.size < 24) {
          group.spread.set(structuralKey,retain());
          if (group.spread.size > 24) group.spread.delete(group.worst.key);
          group.worst = null;
          for (const key of group.spread.keys()) {
            const keyRank = hashRank(key);
            if (!group.worst || keyRank > group.worst.rank) group.worst = {key,rank:keyRank};
          }
        }
      }
    } catch { noteError('legacy-notation'); }
  }
  audit.archive.push(counts);
  if (audit.archive.length%20===0) console.log('archive files',audit.archive.length,'rows',archivedRows,'families',archiveVariants.size);
}
for (const {best,spread} of archiveVariants.values()) {
  for (const item of [...best.values(),...spread.values()]) {
    add(item.text,'legacy:'+item.file,item.cost,{engine:item.meta.engineCommit,seeds:item.meta.seeds});
    if (item.cost !== null) {
      try {
        const a = canonical(1,L.parseDesign(item.text));
        oldLabels.set(a.sha,{cost:item.cost,engine:item.meta.engineCommit,seeds:item.meta.seeds});
      } catch { /* add already audited the invalid candidate */ }
    }
  }
}
audit.archiveRows = archivedRows;
audit.legacyFamiliesBeforeValidation = archiveVariants.size;
audit.legacyScenarioEvaluations = audit.archive.reduce((sum,a) => {
  const values = String(a.seeds).match(/\d+/g).map(Number);
  return sum + a.rows * (values.length === 2 ? values[1]-values[0]+1 : values.length);
}, 0);
audit.archiveCompressedFiles = entries.filter(f=>f.endsWith('/raw.jsonl.gz')).length;
audit.available = pool.map(m=>({retained:m.size,families:new Set([...m.values()].map(x=>x.family)).size,
  structures:new Set([...m.values()].map(x=>x.shape)).size}));
const suffix = '';
fs.writeFileSync(path.join(out,'inventory'+suffix+'.json'),JSON.stringify(audit,null,2)+'\n');
fs.writeFileSync(path.join(out,'pool'+suffix+'.json'),JSON.stringify(pool.map(m=>[...m.values()]))+'\n');
fs.writeFileSync(path.join(out,'old-labels.json'),JSON.stringify(Object.fromEntries(oldLabels))+'\n');
console.log('inventory complete',audit.available, 'legacy rows',archivedRows);
