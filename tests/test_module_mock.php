<?php
// Lifecycle/locking simulation with a small SDK double. This is not a real
// SymBox runtime; CI checks module behavior, not Symcon's UI or device transport.
define('VARIABLE_PRESENTATION_WEB_CONTENT','web');
define('VARIABLE_PRESENTATION_LEGACY','legacy');
class IPSModuleStrict {
    public $InstanceID=100,$values=[],$attrs=[],$props=[],$timers=[],$status=0,$writes=[];
    public function Create():void{}
    public function ApplyChanges():void{}
    protected function ProcessHookData():void{}
    protected function RegisterPropertyInteger($k,$v){$this->props[$k]??=$v;}
    protected function RegisterAttributeString($k,$v){$this->attrs[$k]??=$v;}
    protected function RegisterAttributeBoolean($k,$v){$this->attrs[$k]??=$v;}
    protected function RegisterAttributeInteger($k,$v){$this->attrs[$k]??=$v;}
    protected function ReadPropertyInteger($k){return $this->props[$k];}
    protected function ReadAttributeString($k){return $this->attrs[$k];}
    protected function ReadAttributeBoolean($k){return $this->attrs[$k];}
    protected function ReadAttributeInteger($k){return $this->attrs[$k];}
    protected function WriteAttributeString($k,$v){$this->attrs[$k]=$v;}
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
    protected function SetValue($k,$v){$this->values[$k]=$v;$this->writes[]=$k;}
}
function IPS_GetInstanceListByModuleID($id){
    if($id==='{015A6EB8-D6E5-4B93-B496-0D3F77AE9FE1}')return [200];
    if($id==='{9486D575-BE8C-4ED8-B5B5-20930E26DE6F}')return [201];
    return [100];
}
function IPS_GetProperty($id,$name){return json_encode($GLOBALS['hooks']);}
function IPS_GetInstance($id){return ['ModuleInfo'=>['ModuleID'=>'mock','ModuleName'=>$id===300?'WebFront Configurator':'Other']];}
function IPS_GetInstanceList(){return [100,200,201,300];}
function IPS_GetName($id){return 'Test WebFront';}
function IPS_SetHidden($id,$hidden){}
function CC_GetUrl($id){return 'https://test-123.ipmagic.de/';}
function IPS_SemaphoreEnter($name,$ms){if(isset($GLOBALS['locks'][$name]))return false;$GLOBALS['locks'][$name]=true;return true;}
function IPS_SemaphoreLeave($name){unset($GLOBALS['locks'][$name]);}
function WFC_PushNotification($target,$title,$text,$sound,$id){
    // Prove the active receiver semaphore is released during a real push call.
    if(isset($GLOBALS['locks']['JVH_RX_100']))throw new RuntimeException('receiver locked while pushing');
    ++$GLOBALS['pushCalls'];
    if(isset($GLOBALS['duringPush']))($GLOBALS['duringPush'])();
    return true;
}
function ensure($ok,$msg){if(!$ok)throw new RuntimeException($msg);}
$GLOBALS['allowHook']=false;$GLOBALS['hooks']=[];$GLOBALS['locks']=[];$GLOBALS['pushCalls']=0;
require __DIR__.'/../JVHeizomat/module.php';
$m=new JVHeizomat();$m->Create();ensure($m->status===201,'hook unavailable at startup');
$secret=$m->attrs['Secret'];ensure(strlen($secret)===64,'generated once');
$GLOBALS['allowHook']=true;$m->attrs['HookRetryAt']=0;$m->Tick();
ensure($m->status===102&&$m->timers['Watchdog']===10000,'retry correct');
ensure($m->attrs['Secret']===$secret&&str_starts_with($m->GetPairingCode(),'JVH1|https://test-123.ipmagic.de/hook/jvheizomat|'),'pairing unchanged');
$m->props['PushTarget']=300;
ensure($m->TestPush()&&$GLOBALS['pushCalls']===1,'target selected');
$n=time();$s=jvhDefault($n);$s['lastSeen']=$n;$s['alarm']=$s['armed']=$s['audio']=$s['storage']=$s['pushOK']=$s['journalOK']=true;$s['counter']=1;$s['lastAlarm']=$n;$s['due']=$n;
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
$s['lastSeen']=time()-180;$m->attrs['State']=json_encode($s);$m->Tick();
ensure(str_contains($m->values['Tile'],'Verbindung unterbrochen'),'watchdog yellow');
$GLOBALS['hooks']=[['Hook'=>'/hook/jvheizomat','TargetID'=>999]];$m->ApplyChanges();
ensure($m->status===201&&!$m->attrs['HookReady'],'foreign hook never replaced');
ensure($m->attrs['Secret']===$secret,'configuration preserved');
ensure(empty($GLOBALS['locks']),'all locks released');
echo "PASS: simulated module lifecycle, retry after startup, pairing preservation, push target, receiver not blocked during push, stale completion, watchdog and hook conflict.\n";
