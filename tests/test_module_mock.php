<?php
// Lifecycle/locking simulation with a small SDK double. This is not a real
// SymBox runtime; CI checks module behavior, not Symcon's UI or device transport.
define('VARIABLE_PRESENTATION_WEB_CONTENT','web');
define('VARIABLE_PRESENTATION_LEGACY','legacy');
class IPSModuleStrict {
    public $InstanceID=100,$values=[],$attrs=[],$props=[],$timers=[],$status=0,$writes=[],$failStateWrite=false;
    public function Create():void{}
    public function ApplyChanges():void{}
    protected function ProcessHookData():void{}
    protected function RegisterPropertyBoolean($k,$v){$this->props[$k]??=$v;}
    protected function RegisterPropertyString($k,$v){$this->props[$k]??=$v;}
    protected function ReadPropertyBoolean($k){return $this->props[$k];}
    protected function ReadPropertyString($k){return $this->props[$k];}
    protected function RegisterPropertyInteger($k,$v){$this->props[$k]??=$v;}
    protected function RegisterAttributeString($k,$v){$this->attrs[$k]??=$v;}
    protected function RegisterAttributeBoolean($k,$v){$this->attrs[$k]??=$v;}
    protected function RegisterAttributeInteger($k,$v){$this->attrs[$k]??=$v;}
    protected function ReadPropertyInteger($k){return $this->props[$k];}
    protected function ReadAttributeString($k){return $this->attrs[$k];}
    protected function ReadAttributeBoolean($k){return $this->attrs[$k];}
    protected function ReadAttributeInteger($k){return $this->attrs[$k];}
    protected function WriteAttributeString($k,$v){if($k==='State'&&$this->failStateWrite)throw new RuntimeException('test storage failure');$this->attrs[$k]=$v;}
    protected function WriteAttributeBoolean($k,$v){$this->attrs[$k]=$v;}
    protected function WriteAttributeInteger($k,$v){$this->attrs[$k]=$v;}
    protected function RegisterVariableString($k,$n,$p,$o){return $this->reg($k,'');}
    protected function RegisterVariableBoolean($k,$n,$p,$o){return $this->reg($k,false);}
    protected function RegisterVariableInteger($k,$n,$p,$o){return $this->reg($k,0);}
    private function reg($k,$v){if(array_key_exists($k,$this->values))return false;$this->values[$k]=$v;return true;}
    protected function RegisterTimer($k,$i,$s){$this->timers[$k]=$i;}
    protected function SetTimerInterval($k,$i){$this->timers[$k]=$i;}
    protected function RegisterHook($name){return $GLOBALS['allowHook'];}
    protected function GetIDForIdent($k){return 12345;}
    protected function SetStatus($s){$this->status=$s;}
    protected function GetValue($k){return $this->values[$k];}
    protected function SetValue($k,$v){ensure(!isset($GLOBALS['locks']['JVH_RX_100']),'UI must not hold RX lock');$this->values[$k]=$v;$this->writes[]=$k;}
}
function IPS_GetInstanceListByModuleID($id){
    if($id==='{015A6EB8-D6E5-4B93-B496-0D3F77AE9FE1}')return [200];
    if($id==='{9486D575-BE8C-4ED8-B5B5-20930E26DE6F}')return [201];
    if($id==='visu')return $GLOBALS['visus'];
    if($id==='{F5B0CD30-B98C-4580-BD71-432F3018628F}')return $GLOBALS['alarmInstances'];
    return [100];
}
function IPS_GetProperty($id,$name){
    if($id===200)return json_encode($GLOBALS['hooks']);
    return $GLOBALS['alarmProps'][$id][$name]??null;
}
function IPS_GetModuleListByType($type){return ['visu','wfc'];}
function IPS_GetModule($id){return ['Prefix'=>$id==='visu'?'VISU':($id==='wfc'?'WFC':'OTHER')];}
function IPS_GetInstance($id){return ['ModuleInfo'=>['ModuleID'=>in_array($id,$GLOBALS['visus'],true)?'visu':($id===302?'wfc':'mock'),'ModuleName'=>'Mock']];}
function IPS_GetInstanceList(){return [100,200,201,300,301];}
function IPS_InstanceExists($id){return in_array($id,array_merge([100,200,201,302],$GLOBALS['visus'],$GLOBALS['alarmInstances']),true);}
function IPS_GetName($id){return 'Test Kachelvisualisierung';}
function IPS_SetHidden($id,$hidden){}
function CC_GetUrl($id){return 'https://test-123.ipmagic.de/';}
function IPS_SemaphoreEnter($name,$ms){if(isset($GLOBALS['locks'][$name]))return false;$GLOBALS['locks'][$name]=true;return true;}
function IPS_SemaphoreLeave($name){
    unset($GLOBALS['locks'][$name]);
    if($name==='JVH_RX_100'&&isset($GLOBALS['afterRx']))($GLOBALS['afterRx'])();
}
function VISU_PostNotificationEx($target,$title,$text,$icon,$sound,$id){
    ensure($id===0&&$icon==='Alert','notification independent of tile link');
    $GLOBALS['lastTarget']=$target;
    // Prove the active receiver semaphore is released during a real push call.
    if(isset($GLOBALS['locks']['JVH_RX_100']))throw new RuntimeException('receiver locked while pushing');
    ++$GLOBALS['pushCalls'];$GLOBALS['lastTitle']=$title;
    if(isset($GLOBALS['duringPush']))($GLOBALS['duringPush'])();
    return ($GLOBALS['pushOK']??true)?123:false;
}
function ensure($ok,$msg){if(!$ok)throw new RuntimeException($msg);}
$GLOBALS['visus']=[300,301];$GLOBALS['alarmInstances']=[];$GLOBALS['alarmProps']=[];
$GLOBALS['allowHook']=false;$GLOBALS['hooks']=[];$GLOBALS['locks']=[];$GLOBALS['pushCalls']=0;
require __DIR__.'/../JVHeizomat/module.php';
class TestableHeizomat extends JVHeizomat {
    public $body='',$response=[],$wall=null,$mono=null;
    protected function JvhWall():int{return $this->wall??time();}
    protected function JvhMono():int{return $this->mono??(int)floor(hrtime(true)/1000000000);}
    protected function JvhReadHookBody(){return $this->body;}
    protected function JvhReply(int $status,array $payload):void{$this->response=[$status,$payload];}
    public function Request($method,$body){$_SERVER['REQUEST_METHOD']=$method;$this->body=$body;$this->ProcessHookData();return $this->response;}
}
$m=new TestableHeizomat();$m->Create();$m->props['QuietEnabled']=false;ensure($m->status===201,'hook unavailable at startup');
$secret=$m->attrs['Secret'];ensure(strlen($secret)===64,'generated once');
$GLOBALS['allowHook']=true;$m->attrs['HookRetryAt']=0;$m->Tick();
ensure($m->status===102&&$m->timers['Watchdog']===300000,'retry correct');
ensure($m->attrs['Secret']===$secret&&str_starts_with($m->GetPairingCode(),'JVH1|https://test-123.ipmagic.de/hook/jvheizomat|'),'pairing unchanged');
// Auto: no arbitrary routing when multiple visualizations exist.
ensure(!$m->TestPush()&&$GLOBALS['pushCalls']===0,'ambiguous auto target blocked');
$GLOBALS['visus']=[300];
ensure($m->TestPush()&&$GLOBALS['lastTarget']===300,'unique VISU chosen automatically');
$GLOBALS['visus']=[300,301];$GLOBALS['alarmInstances']=[400];
$GLOBALS['alarmProps'][400]=['PushEnabled'=>true,'PushVisualizationID'=>301];
ensure($m->TestPush()&&$GLOBALS['lastTarget']===301,'reuse existing LCN alarm visualization');
$GLOBALS['alarmInstances']=[400,401];$GLOBALS['alarmProps'][401]=['PushEnabled'=>true,'PushVisualizationID'=>300];
ensure(!$m->TestPush(),'conflicting existing notification routes blocked');
$GLOBALS['alarmInstances']=[];$GLOBALS['alarmProps']=[];
$m->props['PushTarget']=302;
ensure(!$m->TestPush(),'legacy WFC not accepted as VISU');
$m->props['PushTarget']=300;
ensure($m->TestPush()&&$GLOBALS['pushCalls']===3,'explicit VISU target selected');

$n=time();$s=jvhDefault($n);$s['lastSeen']=$n;$s['rxAt']=$n;$s['rxMono']=(int)floor(hrtime(true)/1000000000);$s['rxVerified']=true;$s['alarm']=$s['armed']=$s['audio']=$s['storage']=$s['pushOK']=$s['journalOK']=true;$s['counter']=1;$s['lastAlarm']=$n;$s['due']=$n;$s['boot']='0123456789abcdef';$s['seq']=1;$s['ts']=$n;$s['sig']=str_repeat('a',64);
$m->attrs['State']=json_encode($s);
$GLOBALS['duringPush']=function()use($m){
    // Emulate a new event through the receiver while WFC waits.
    ensure(IPS_SemaphoreEnter('JVH_RX_100',1),'receiver accessible');
    $state=json_decode($m->attrs['State'],true);
    $state['counter']=2;$state['lastAlarm']+=1;$state['count']=0;$state['due']=time();$state['retryAt']=0;
    $m->attrs['State']=json_encode($state);IPS_SemaphoreLeave('JVH_RX_100');
};
$m->Tick();unset($GLOBALS['duringPush']);
$s=json_decode($m->attrs['State'],true);
ensure($s['counter']===2&&$s['count']===0,'stale push completion cannot consume new incident');
$m->Tick();$s=json_decode($m->attrs['State'],true);
ensure($s['count']===1&&str_contains($m->values['Tile'],'>Störung<'),'alarm red and push accepted');
// A slow push to a previous target must not consume the incident.
$s['count']=0;$s['due']=time();$s['retryAt']=0;$m->attrs['State']=json_encode($s);
$GLOBALS['duringPush']=function()use($m){$m->props['PushTarget']=301;};
$m->Tick();unset($GLOBALS['duringPush']);
$s=json_decode($m->attrs['State'],true);ensure($s['count']===0&&$s['retryAt']===0,'changed target preserves alarm');
$m->Tick();$s=json_decode($m->attrs['State'],true);ensure($s['count']===1,'new target gets pending alarm');
$s['count']=0;$s['due']=time();$s['retryAt']=0;$m->attrs['State']=json_encode($s);
$m->props['PushTarget']=0;$GLOBALS['alarmInstances']=[400];$GLOBALS['alarmProps'][400]=['PushEnabled'=>true,'PushVisualizationID'=>300];
$GLOBALS['duringPush']=function(){$GLOBALS['alarmProps'][400]['PushVisualizationID']=301;};
$m->Tick();unset($GLOBALS['duringPush']);
$s=json_decode($m->attrs['State'],true);ensure($s['count']===0&&$s['retryAt']===0,'auto route change preserves pending alarm');
$m->Tick();$s=json_decode($m->attrs['State'],true);ensure($s['count']===1&&$GLOBALS['lastTarget']===301,'new automatic route receives pending alarm');
$GLOBALS['alarmInstances']=[];$GLOBALS['alarmProps']=[];$m->props['PushTarget']=301;

// Build 3 state migration must preserve alarm and secret.
unset($s['faultGeneration'],$s['pushError']);$s['alarm']=false;$s['count']=0;$s['due']=0;$m->attrs['State']=json_encode($s);$m->ApplyChanges();
ensure(str_contains($m->values['Tile'],'Keine Störung')&&$m->attrs['Secret']===$secret,'build 3 migration green with old pairing');
$m->props['PushTarget']=0;$m->Tick();ensure(str_contains($m->values['Tile'],'>Störung<')&&!$m->values['SymconPushReady'],'missing target cannot look healthy');
$m->props['PushTarget']=300;$GLOBALS['pushOK']=false;
ensure(!$m->TestPush()&&str_contains($m->values['Tile'],'>Störung<'),'failed test push red');
$GLOBALS['pushOK']=true;
ensure($m->TestPush()&&str_contains($m->values['Tile'],'Keine Störung'),'successful test clears local push fault');
$s=json_decode($m->attrs['State'],true);$start=time();$mono=(int)floor(hrtime(true)/1000000000);
$s['lastSeen']=$s['rxAt']=$start;$s['ts']=$start;$s['rxMono']=$mono;$s['rxVerified']=true;$m->attrs['State']=json_encode($s);
$before=$GLOBALS['pushCalls'];
for($i=10;$i<=290;$i+=10){$m->wall=$start+$i;$m->mono=$mono+$i;$m->Tick();}
ensure($GLOBALS['pushCalls']===$before&&str_contains($m->values['Tile'],'Keine Störung'),'watchdog no premature offline push');
$m->wall=$start+300;$m->mono=$mono+300;$m->Tick();
ensure($GLOBALS['pushCalls']===$before+1&&str_contains($m->values['Tile'],'Verbindung unterbrochen'),'watchdog yellow after five checks');
ensure(str_contains($m->values['NotificationDiagnostic'],'5 Pruefungen'),'push evidence persisted');
$m->wall=null;$m->mono=null;
$GLOBALS['hooks']=[['Hook'=>'/hook/jvheizomat','TargetID'=>999]];$m->attrs['HookRetryAt']=0;$m->Tick();
ensure($m->status===201&&!$m->attrs['HookReady'],'foreign hook never replaced');
ensure($m->attrs['Secret']===$secret,'configuration preserved');
$GLOBALS['hooks']=[];$m->attrs['HookRetryAt']=0;$m->Tick();
ensure($m->status===102&&$m->attrs['HookReady'],'recovers after conflict removed');
$m->attrs['State']='bad JSON';$m->Tick();ensure($m->attrs['StateFault']&&str_contains($m->values['Tile'],'>Störung<'),'corrupt state fails visibly as technical fault');
ensure(empty($GLOBALS['locks']),'all locks released');
// Run the actual hook handler with an injected request and response, not a
// separate implementation. Restore a valid on-disk state to test recovery.
$m->attrs['State']=json_encode(jvhDefault(time()));
$n=time();$p=['v'=>1,'device'=>'heizomat','fw'=>'0.2.5-RC3','boot'=>'0123456789abcdef','seq'=>1,'ts'=>$n,'armed'=>1,'alarm'=>0,'candidate'=>0,'audio'=>1,'storage'=>1,'push_ok'=>1,'journal_ok'=>1,'alarms'=>0,'last_alarm'=>0,'push_count'=>0];
$encoded=base64_encode(json_encode($p));
$signature=hash_hmac('sha256',$encoded,$secret);
$envelope=json_encode(['p'=>$encoded,'sig'=>$signature]);
ensure($m->Request('GET',$envelope)[0]===405,'method check');
ensure($m->Request('POST','{}')[0]===403,'HMAC rejection');
$m->failStateWrite=true;
ensure($m->Request('POST',$envelope)[0]===500&&$m->attrs['StateFault'],'persistence fault no ACK');
$m->failStateWrite=false;
$r=$m->Request('POST',$envelope);
ensure($r[0]===200&&$r[1]['ack']===hash_hmac('sha256','ack:'.$signature,$secret),'verified persistence and signed ACK');
$m->Tick();
ensure(!$m->attrs['StateFault']&&str_contains($m->values['Tile'],'Keine Störung'),'authenticated snapshot resolves transient state fault');
$state=$m->attrs['State'];ensure($m->Request('POST',$envelope)[0]===200&&$m->attrs['State']===$state,'duplicate ACK without state refresh');
ensure(empty($GLOBALS['locks']),'all handler locks released');
echo "PASS: simulated module lifecycle, retry after startup, pairing preservation, push target, receiver not blocked during push, stale completion, watchdog and hook conflict.\n";

// Integration with deterministic clock and real signed webhook calls.
function feed($m,&$p,$wall,$mono,$over=[]){
    $m->wall=$wall;$m->mono=$mono;
    $p=array_replace($p,['seq'=>$p['seq']+1,'ts'=>$wall],$over);
    $b=base64_encode(json_encode($p));
    $sig=hash_hmac('sha256',$b,$m->attrs['Secret']);
    ensure($m->Request('POST',json_encode(['p'=>$b,'sig'=>$sig]))[0]===200,'signed mock heartbeat');
}
$n=(new DateTimeImmutable('2026-12-27 04:45:00',new DateTimeZone('Europe/Berlin')))->getTimestamp();$mono=10000;
$m->props['QuietEnabled']=true;$m->props['QuietStart']='04:45';$m->props['QuietEnd']='05:30';
$m->attrs['State']=json_encode(jvhDefault($n));$p['seq']=0;
feed($m,$p,$n,$mono);$before=$GLOBALS['pushCalls'];
for($i=10;$i<=2690;$i+=10){$m->wall=$n+$i;$m->mono=$mono+$i;$m->Tick();}
ensure($GLOBALS['pushCalls']===$before&&str_contains($m->values['Tile'],'Verbindung unterbrochen'),'quiet offline yellow but silent');
$m->wall=$n+2700;$m->mono=$mono+2700;$m->Tick();
ensure($GLOBALS['pushCalls']===$before&&json_decode($m->attrs['State'],true)['offlineQuiet'],'persistent quiet outage permanently muted at 05:30');
$m->Tick();ensure($GLOBALS['pushCalls']===$before,'no catch-up push per quiet outage');
feed($m,$p,$n+2701,$mono+2701);$m->Tick();
ensure($GLOBALS['pushCalls']===$before&&str_contains($m->values['Tile'],'Keine Störung'),'recovery without stale push');

// A recovered connection precisely between reservation and transmission
// must cancel the push in the actual module (not just pure helper).
$m->props['QuietEnabled']=false;$start=$n+3600;$baseMono=$mono+3600;
feed($m,$p,$start,$baseMono);
for($i=10;$i<=290;$i+=10){$m->wall=$start+$i;$m->mono=$baseMono+$i;$m->Tick();}
$before=$GLOBALS['pushCalls'];
$GLOBALS['afterRx']=function()use($m,&$p,$start,$baseMono){
    $state=json_decode($m->attrs['State'],true);
    if($state['retryKind']!=='offline')return;
    unset($GLOBALS['afterRx']);
    feed($m,$p,$start+300,$baseMono+300);
};
$m->wall=$start+300;$m->mono=$baseMono+300;$m->Tick();
ensure(!isset($GLOBALS['afterRx'])&&$GLOBALS['pushCalls']===$before,'fresh webhook between reservation and send prevents push');
$m->Tick();ensure(str_contains($m->values['Tile'],'Keine Störung'),'recovered green');
// Brief technical warning and historical counter updates cannot trigger an automatic push.
feed($m,$p,$start+360,$baseMono+360,['push_ok'=>0]);$m->Tick();
feed($m,$p,$start+420,$baseMono+420,['push_ok'=>1,'alarms'=>1,'last_alarm'=>$start+390]);$m->Tick();
ensure($GLOBALS['pushCalls']===$before,'no technical transient or retrospective auto-push');
feed($m,$p,$start+480,$baseMono+480,['alarm'=>1,'alarms'=>2,'last_alarm'=>$start+480]);$m->Tick();
ensure($GLOBALS['pushCalls']===$before+1&&$GLOBALS['lastTitle']==='HEIZOMAT STOERUNG','genuine stack alarm immediate');
feed($m,$p,$start+540,$baseMono+540,['alarm'=>0]);$m->Tick();
ensure($GLOBALS['pushCalls']===$before+1&&str_contains($m->values['Tile'],'Keine Störung'),'alarm clears, no extra push');
ensure(empty($GLOBALS['locks']),'quiet paths release locks');
echo "PASS: full module integration, five checks, preflight recovery, quiet, real alarm and transient states.\n";

// Build 7 regression: confirmed outage while quiet, watchdog paused, quiet
// ends. Tile and push must use the SAME stored confirmed episode.
$m->props['QuietEnabled']=true;$m->props['QuietStart']='04:45';$m->props['QuietEnd']='05:30';
$m->attrs['State']=json_encode(jvhDefault($n));$p['seq']=0;$p['alarm']=0;$p['alarms']=0;$p['last_alarm']=0;
feed($m,$p,$n,20000);
$before=$GLOBALS['pushCalls'];
for($i=10;$i<=300;$i+=10){$m->wall=$n+$i;$m->mono=20000+$i;$m->Tick();}
ensure(str_contains($m->values['Tile'],'Verbindung unterbrochen')&&$GLOBALS['pushCalls']===$before,'confirmed quiet outage');
$m->wall=$n+2700;$m->mono=22700;$m->Tick();
ensure($GLOBALS['pushCalls']===$before&&str_contains($m->values['Tile'],'Verbindung unterbrochen'),'offline latch stays visible but never replays after watchdog stall');
$m->Tick();ensure($GLOBALS['pushCalls']===$before,'no push after timer pause');
$m->attrs['HookReady']=false;
feed($m,$p,$n+2710,22710);
$m->Tick();
ensure($m->attrs['HookReady']&&str_contains($m->values['Tile'],'Keine Störung'),'authenticated POST repairs stale hook flag; tile clears');
$m->attrs['HookReady']=false;$m->attrs['HookRetryAt']=$m->wall+30;$m->Tick();
ensure(str_contains($m->values['Tile'],'Keine Störung')&&$m->values['Online'],'cached registration hint cannot override recent signed reception');
echo "PASS: canonical offline after watchdog stall and quiet end without push; authenticated hook recovery.\n";

// Five-minute periodic watchdog, no fast healthy polling. First missing
// heartbeat triggers a deadline check, then four real 60 s follow-ups.
$m->props['QuietEnabled']=false;$m->attrs['State']=json_encode(jvhDefault($n));$p['seq']=0;$p['alarm']=0;$p['alarms']=0;$p['last_alarm']=0;
feed($m,$p,$n,30000);ensure($m->timers['Watchdog']===300000&&$m->timers['LinkDeadline']===65000&&$m->timers['Reception']===1000,'receipt arms only local deadline and first event');
$m->Reception();ensure($m->timers['Reception']===0,'reception event is one-shot');
feed($m,$p,$n+60,30060);ensure($m->timers['Reception']===0&&$m->timers['LinkDeadline']===65000,'healthy heartbeat does not trigger a fast poll');
$before=$GLOBALS['pushCalls'];
for($i=65;$i<=245;$i+=60){$m->wall=$n+60+$i;$m->mono=30060+$i;$m->LinkDeadline();ensure($GLOBALS['pushCalls']===$before,'no early deadline push');}
$m->wall=$n+365;$m->mono=30365;$m->LinkDeadline();
ensure($GLOBALS['pushCalls']===$before+1&&str_contains($m->values['Tile'],'Verbindung unterbrochen'),'five spaced deadline checks at 305s');
feed($m,$p,$n+366,30366);$m->Reception();ensure(str_contains($m->values['Tile'],'Keine Störung')&&$m->timers['LinkDeadline']===65000,'reconnection re-arms quiet deadline and refreshes');
feed($m,$p,$n+370,30370,['alarm'=>1,'alarms'=>1,'last_alarm'=>$n+370]);
ensure($m->timers['Reception']===1000,'real alarm schedules event, not five-minute polling delay');
$m->Reception();ensure($GLOBALS['pushCalls']===$before+2,'real alarm immediately handled');
echo "PASS: sparse watchdog, one-shot events, missing-heartbeat deadline and immediate alarm.\n";

// Local detailed diagnostics, unchanged generic HTTP response and no secret output.
$m->Request('POST','{}');$d=$m->GetReceiveDiagnostic();
ensure(str_contains($d,'Envelope')&&!str_contains($d,$secret)&&str_contains($d,'Offline-Push bereits angenommen'),'safe live diagnostic');
ensure($m->response===[403,['error'=>'authentication']],'generic response unchanged');
echo "PASS: sanitized live receiver diagnostic.\n";

// Build 11: first missing heartbeat during overnight quiet, proof only after 06:00.
$m->props['QuietEnabled']=true;$m->props['QuietStart']='22:00';$m->props['QuietEnd']='06:00';
$end=(new DateTimeImmutable('2026-12-27 06:00:00',new DateTimeZone('Europe/Berlin')))->getTimestamp();
$m->attrs['State']=json_encode(jvhDefault($end-180));$p['seq']=0;$p['alarm']=0;$p['alarms']=0;$p['last_alarm']=0;
feed($m,$p,$end-180,40000);$before=$GLOBALS['pushCalls'];
for($i=60;$i<=300;$i+=60){$m->wall=$end-180+$i;$m->mono=40000+$i;$m->Tick();}
ensure($GLOBALS['pushCalls']===$before&&str_contains($m->values['Tile'],'Verbindung unterbrochen'),'06:00 crossing does not release quiet offline');
feed($m,$p,$end+121,40301);$m->Tick();
for($i=60;$i<=300;$i+=60){$m->wall=$end+121+$i;$m->mono=40301+$i;$m->Tick();}
ensure($GLOBALS['pushCalls']===$before+1&&$GLOBALS['lastTitle']==='HEIZOMAT OFFLINE','new outage after recovered connection does send');
ensure($m->attrs['Secret']===$secret,'pairing preserved');
echo "PASS: overnight quiet crossing, new episode and unchanged pairing.\n";
