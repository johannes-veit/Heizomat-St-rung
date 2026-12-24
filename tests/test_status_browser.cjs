const fs=require("fs"), vm=require("vm"), assert=require("assert");
const src=fs.readFileSync(__dirname+"/../libs/firmware/HeizomatMonitor/HeizomatMonitor.ino","utf8");
const code=src.match(/R"HEIZHTML\(<script>([\s\S]*?)<\/script>\)HEIZHTML"/)[1];
const els=Object.fromEntries(["heaterStatus","heaterTitle","heaterDetail","heaterTime"].map(k=>[k,{}]));
const intervals=[], events={};
let reply={color:"green",title:"KEINE STÖRUNG",detail:"Überwachung aktiv"};
const ctx={
 document:{hidden:false,getElementById:k=>els[k],addEventListener:(k,fn)=>events[k]=fn},
 navigator:{onLine:true},window:{addEventListener:(k,fn)=>events[k]=fn},
 setInterval:(fn,ms)=>intervals.push({fn,ms}), setTimeout,clearTimeout,AbortController,Date,
 fetch:async()=>{if(reply instanceof Error)throw reply; return {ok:true,json:async()=>reply};}
};
(async()=>{
 vm.runInNewContext(code,ctx);
 const flush=()=>new Promise(r=>setImmediate(r));
 const poll=intervals.find(x=>x.ms===2000).fn;
 await flush();assert.equal(els.heaterTitle.textContent,"KEINE STÖRUNG");
 reply={color:"red",title:"STÖRUNG",detail:"Alarm aktiv"}; await poll();assert.equal(els.heaterTitle.textContent,"STÖRUNG");
 reply=new Error("offline");await poll();assert.equal(els.heaterTitle.textContent,"STATUS NICHT VERFÜGBAR");
 reply={color:"green",title:"KEINE STÖRUNG",detail:"Überwachung aktiv"};await poll();assert.equal(els.heaterTitle.textContent,"KEINE STÖRUNG");
 ctx.navigator.onLine=false;events.offline();assert.equal(els.heaterTitle.textContent,"STATUS NICHT VERFÜGBAR");
 ctx.navigator.onLine=true;await poll();assert.equal(els.heaterTitle.textContent,"KEINE STÖRUNG");
 ctx.document.hidden=true;events.visibilitychange();assert.equal(els.heaterTitle.textContent,"STATUS NICHT VERFÜGBAR");
 ctx.document.hidden=false;events.visibilitychange();await flush();assert.equal(els.heaterTitle.textContent,"KEINE STÖRUNG");
 reply={color:"invalid",title:"wrong",detail:"wrong"};await poll();assert.equal(els.heaterTitle.textContent,"STATUS NICHT VERFÜGBAR");
 console.log("PASS: Browser status rendering, red/green transitions, failure, offline/recovery, visibility, invalid response (mocked transport)");
})().catch(err=>{console.error(err);process.exitCode=1;});
