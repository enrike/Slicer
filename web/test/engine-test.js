// The engine of web/index.html (scripts `model` and `worklet`) in Node, and that the page carries the repository's sound and presets.
//   node web/test/engine-test.js
const h=require('fs').readFileSync(__dirname+'/../index.html','utf8'),get=(id)=>h.match(new RegExp('<script[^>]*id="'+id+'">([\\s\\S]*?)</script>'))[1];
const SR=48000;let Proc,out=[];const env={sampleRate:SR,AudioWorkletProcessor:class{constructor(){this.port={postMessage:m=>out.push(m)}}},registerProcessor:(n,c)=>Proc=c};
const api=new Function(...Object.keys(env),get('model')+get('worklet')+';return {computeSlice,layerSt,yToSt,stToY,snapScale,snapHarm,layerGain}')(...Object.values(env));
let bad=0;const ok=(c,m,x='')=>{console.log(c?'OK  ':'FAIL',m,x);if(!c)bad++};
const base=()=>({nodes:[{x:.2,y:.5},{x:.3,y:.5},{x:.5,y:.5}],clipStart:0,clipEnd:1,pitchB:-12,pitchT:12,micro:true,grid:0,scale:6,layers:1,reverse:false,invertPan:false,bounce:true,boxSpeed:0,masterDb:0,limiter:true,mute:Array(8).fill(false),play:true});
function mk(p,ch,sr=SR){const e=new Proc();e.on({t:'params',p});e.on({t:'sample',id:1,ch,sr});e.on({t:'active',id:1});e.on({t:'boxes',seq:1,b:[{i:0,x:0,y:0,vx:0,vy:0}]});return e}
const run=(e,n)=>{const L=new Float32Array(n),R=new Float32Array(n);for(let o=0;o<n;o+=128)e.process([],[[L.subarray(o,o+128),R.subarray(o,o+128)]]);return[L,R]};
const N=48000,ramp=Float32Array.from({length:N},(_,i)=>i/N),lat=144-1;
{ // the loop: with a ramp each value says where in the file it was read
  const p=base(),s=api.computeSlice(p,0),e=mk(p,[ramp]);const[L]=run(e,128*750),g=.45,v=[...L.subarray(40000)].map(x=>x/g);
  ok(Math.abs(Math.min(...v)-s.st)<2e-3&&Math.abs(Math.max(...v)-(s.st+s.L))<2e-3,'loop points',[Math.min(...v),Math.max(...v),s.st,s.st+s.L].map(x=>x.toFixed(3)).join(' '));
  const jumps=[];for(let i=1;i<v.length;i++)if(v[i]<v[i-1]-.1)jumps.push(i);ok(Math.abs(jumps[1]-jumps[0]-s.L*N)<2,'loop length in samples',jumps[1]-jumps[0]+' / '+(s.L*N).toFixed(1));
  p.reverse=true;e.on({t:'params',p:{...p}});const[r]=run(e,128*400);const w=[...r.subarray(30000)].map(x=>x/g);ok(w[5]<w[2]&&Math.min(...w)>s.st-2e-3&&Math.max(...w)<s.st+s.L+2e-3,'reverse: backwards, same slice');
}
{ const sine=Float32Array.from({length:N*2},(_,i)=>Math.sin(2*Math.PI*200*i/N)),f=(y,x={})=>{const p=Object.assign(base(),x);p.nodes[0].x=0;p.nodes[1].x=1;p.nodes[2].y=y;const[L]=run(mk(p,[sine],x.sr||SR),128*750);let z=0,a=L.subarray(48000);for(let i=1;i<a.length;i++)if(a[i-1]<0&&a[i]>=0)z++;return z};
  ok(f(0)===400,'pitch +12 st doubles 200 Hz',f(0));ok(f(1)===100,'pitch -12 st halves it',f(1));ok(Math.abs(f(.29,{grid:2})-200*2**(5/12))<=2,'scale: 5.04 st goes to 5',f(.29,{grid:2}));ok(Math.abs(f(.5,{sr:44100})-200*44100/48000)<=1,'a 44.1 kHz sample keeps its speed');
}
{ // pan, invert, mute, stop, limiter
  const one=new Float32Array(N).fill(.5),p=base();let e=mk(p,[one]),[L,R]=run(e,24064);ok(Math.abs(L[24000]-.225)<1e-3&&Math.abs(R[24000])<1e-3,'box at the left: only left, gain 0.45');
  e.on({t:'params',p:{...p,invertPan:true}});[L,R]=run(e,24064);ok(Math.abs(R[24000]-.225)<1e-3&&Math.abs(L[24000])<1e-3,'invert pan');
  e.on({t:'params',p:{...p,play:false}});[L,R]=run(e,4096);let j=0;for(let i=1;i<4096;i++)j=Math.max(j,Math.abs(L[i]-L[i-1]));ok(L[4000]===0&&j<.003,'stop: silence, no click','step '+j.toFixed(5));
  e=mk({...p,masterDb:6},[new Float32Array(N).fill(1),new Float32Array(N).fill(1)].map(a=>a.map((_,i)=>Math.sin(i*.05)*4)));[L,R]=run(e,48000);ok(Math.max(...L.map(Math.abs),...R.map(Math.abs))<=1,'limiter: never over 0 dB');
  ok(e.lim.low<1,'... and it tells it');e.on({t:'params',p:{...p,play:false,masterDb:6}});run(e,4096+256);e.lim.low=1;run(e,1024-128);ok(e.lim.low===1,'limiter: in silence it tells nothing');
  e=mk(p,[new Float32Array(N).map((_,i)=>i%7?.3:i%2?NaN:Infinity)]);[L,R]=run(e,48000);ok([...L,...R].every(isFinite)&&L.some(x=>x!==0),'a broken file: only finite numbers come out');
}
{ // the slice moves away: the playhead goes after it, without a click; everything at once for a while: finite numbers
  const flat=new Float32Array(N).fill(.5),p=base(),e=mk(p,[flat]);run(e,24064);const q=structuredClone(p);q.nodes[0].x=.8;q.nodes[1].x=.05;e.on({t:'params',p:q});const[L]=run(e,9600);let j=0;for(let i=1;i<9600;i++)j=Math.max(j,Math.abs(L[i]-L[i-1]));const s=api.computeSlice(q,0),pos=e.v[0].pos/N;ok(pos>=s.st&&pos<=s.st+s.L&&j<.002,'relocated into the new slice without a click','step '+j.toFixed(5));
  let fin=true;const t0=Date.now();const z=mk({...base(),layers:8,boxSpeed:1},[ramp,ramp]);for(let k=0;k<200;k++){const r=()=>Math.random();z.on({t:'params',p:{...base(),layers:8,nodes:[0,1,2].map(()=>({x:r(),y:r()})),clipStart:r()*.9,clipEnd:r(),pitchB:Math.round(r()*72-36),pitchT:Math.round(r()*72-36),grid:k%4,scale:k%16,reverse:r()>.5,bounce:r()>.5,boxSpeed:r()}});const[a,b]=run(z,12800);fin=fin&&a.every(isFinite)&&b.every(isFinite)}
  ok(fin,'200 random states, 8 layers: all numbers finite');const sec=200*12800/SR;console.log('INFO 8 layers:',((Date.now()-t0)/10/sec).toFixed(2),'% of a core');
}
{ const fs=require('fs'),R=__dirname+'/../../',pr=JSON.parse(get('presets')),names=fs.readdirSync(R+'presets').map(f=>f.replace('.json','')).sort();
  ok(JSON.stringify(Object.keys(pr))===JSON.stringify(names)&&names.every(n=>JSON.stringify(pr[n])===JSON.stringify(JSON.parse(fs.readFileSync(R+'presets/'+n+'.json')))),'the presets are those of presets/');
  ok(get('snake').trim()===fs.readFileSync(R+'Resources/snake.flac').toString('base64'),'the sound is Resources/snake.flac'); }
console.log(bad?bad+' FAILURES':'ALL OK');process.exit(bad);
