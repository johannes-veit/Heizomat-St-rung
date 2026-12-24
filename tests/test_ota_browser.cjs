const fs=require('fs'),vm=require('vm'),assert=require('assert');
const src=fs.readFileSync(__dirname+'/../libs/firmware/HeizomatMonitor/HeizomatMonitor.ino','utf8');
const code=src.match(/R"HEIZOTA\(<script>([\s\S]*?)<\/script>\)HEIZOTA"/)[1];
async function scenario(kind){
 let time=0,send=0,reads=0,submit;
 const els={
  otaForm:{action:'/ota?csrf=test',addEventListener:(n,fn)=>submit=fn},
  otaFile:{files:[{size:1163024,name:'HEIZOMAT_v0.2.5-RC1_OTA.bin'}]},
  otaButton:{disabled:false},otaResult:{textContent:''}
 };
 const ctx={document:{getElementById:k=>els[k]},AbortController,FormData:class{},Date:{now:()=>time},
  setTimeout:(fn,delay)=>{if(delay===2000){time+=delay;fn();}return 1;},clearTimeout:()=>{},
  fetch:async(url,opt)=>{
   if(url.startsWith('/ota?')){
    send++;if(kind==='reject')return {ok:false,status:409};if(kind==='uncertain')throw Error('connection lost');return {ok:true};
   }
   reads++;
   let value={version:'0.2.4-RC1',boot:'before',slot:65536,armed:1,ready:1,allowed:kind==='blocked'?0:1};
   if(reads>1&&kind!=='old'){
    value={version:kind==='wrong'?'0.2.6-RC1':'0.2.5-RC1',boot:'after',slot:3407872,armed:1,ready:kind==='unhealthy'?0:1,allowed:1};
   }
   return {ok:true,json:async()=>value};
  }
 };
 vm.runInNewContext(code,ctx);
 await submit({preventDefault(){}});
 assert.equal(els.otaButton.disabled,false);
 assert.equal(send,kind==='blocked'?0:1);
 return els.otaResult.textContent;
}
(async()=>{
 for(const kind of ['success','uncertain'])assert.match(await scenario(kind),/betriebsbereit/);
 assert.match(await scenario('reject'),/abgelehnt/);
 assert.match(await scenario('blocked'),/nicht freigegeben/);
 for(const kind of ['old','wrong','unhealthy'])assert.match(await scenario(kind),/nicht eindeutig/);
 console.log('PASS: OTA browser: successful restart, lost HTTP response with confirmed boot, rejected upload, blocked start, old/wrong/unhealthy firmware; no automatic reflash.');
})().catch(e=>{console.error(e);process.exitCode=1;});
