<?php
declare(strict_types=1);
require_once __DIR__.'/../libs/ReceiverLogic.php';
require_once __DIR__.'/../libs/Tile.php';

class JVHeizomat extends IPSModuleStrict
{
    private const CONNECT = '{9486D575-BE8C-4ED8-B5B5-20930E26DE6F}';
    private const WEBHOOK = '{015A6EB8-D6E5-4B93-B496-0D3F77AE9FE1}';
    private const PATH = '/hook/jvheizomat';
    private const LCN_ALARM = '{F5B0CD30-B98C-4580-BD71-432F3018628F}';

    public function Create(): void
    {
        parent::Create();
        $this->RegisterPropertyInteger('PushTarget',0);
        $this->RegisterPropertyInteger('OfflineSeconds',300);
        $this->RegisterPropertyBoolean('QuietEnabled',true);
        $this->RegisterPropertyString('QuietStart','04:45');
        $this->RegisterPropertyString('QuietEnd','05:30');
        $this->RegisterAttributeString('Secret','');
        $this->RegisterAttributeString('State','');
        $this->RegisterAttributeBoolean('HookReady',false);
        $this->RegisterAttributeBoolean('StateFault',false);
        $this->RegisterAttributeInteger('HookRetryAt',0);
        $this->RegisterAttributeInteger('HookControlID',0);
        $this->RegisterAttributeInteger('HookRepairAt',0);
        $this->RegisterAttributeString('LastHookResult','Noch kein POST empfangen');
        $this->RegisterAttributeInteger('LastHookAt',0);
        $this->RegisterVariableString('Tile','Heizomat',['PRESENTATION'=>VARIABLE_PRESENTATION_WEB_CONTENT,'HTML_TYPE'=>0,'PADDING'=>true],0);
        if ($this->RegisterVariableString('Status','Diagnose: Status',[],10)) IPS_SetHidden($this->GetIDForIdent('Status'),true);
        if ($this->RegisterVariableBoolean('Online','Diagnose: Online',[],20)) IPS_SetHidden($this->GetIDForIdent('Online'),true);
        if ($this->RegisterVariableBoolean('Alarm','Diagnose: Letzter Alarmzustand',[],30)) IPS_SetHidden($this->GetIDForIdent('Alarm'),true);
        if ($this->RegisterVariableBoolean('Armed','Diagnose: Scharf',[],40)) IPS_SetHidden($this->GetIDForIdent('Armed'),true);
        if ($this->RegisterVariableBoolean('Audio','Diagnose: Mikrofon intakt',[],50)) IPS_SetHidden($this->GetIDForIdent('Audio'),true);
        if ($this->RegisterVariableBoolean('Storage','Diagnose: Speicher intakt',[],60)) IPS_SetHidden($this->GetIDForIdent('Storage'),true);
        if ($this->RegisterVariableBoolean('Pushover','Diagnose: Pushover bereit',[],70)) IPS_SetHidden($this->GetIDForIdent('Pushover'),true);
        if ($this->RegisterVariableString('Firmware','Diagnose: Firmware',[],80)) IPS_SetHidden($this->GetIDForIdent('Firmware'),true);
        if ($this->RegisterVariableInteger('LastSeen','Diagnose: Letztes Lebenszeichen',['PRESENTATION'=>VARIABLE_PRESENTATION_LEGACY,'PROFILE'=>'~UnixTimestamp'],90)) IPS_SetHidden($this->GetIDForIdent('LastSeen'),true);
        if ($this->RegisterVariableInteger('AlarmCount','Diagnose: Erkannte Störungen',[],100)) IPS_SetHidden($this->GetIDForIdent('AlarmCount'),true);
        if ($this->RegisterVariableInteger('LastAlarm','Diagnose: Letzte Störung',['PRESENTATION'=>VARIABLE_PRESENTATION_LEGACY,'PROFILE'=>'~UnixTimestamp'],110)) IPS_SetHidden($this->GetIDForIdent('LastAlarm'),true);
        if ($this->RegisterVariableInteger('StackPushCount','Diagnose: Pushover-Zähler',[],120)) IPS_SetHidden($this->GetIDForIdent('StackPushCount'),true);
        if ($this->RegisterVariableInteger('SymconPushCount','Diagnose: Symcon-Push-Zähler',[],130)) IPS_SetHidden($this->GetIDForIdent('SymconPushCount'),true);
        if ($this->RegisterVariableString('PushStatus','Diagnose: Push-Status',[],140)) IPS_SetHidden($this->GetIDForIdent('PushStatus'),true);
        if ($this->RegisterVariableBoolean('SymconPushReady','Diagnose: Symcon Push bereit',[],145)) IPS_SetHidden($this->GetIDForIdent('SymconPushReady'),true);
        if ($this->RegisterVariableString('ConnectionDiagnostic','Diagnose: Lebenszeichen und Ruhezeit',[],150)) IPS_SetHidden($this->GetIDForIdent('ConnectionDiagnostic'),true);
        if ($this->RegisterVariableString('NotificationDiagnostic','Diagnose: Letzter automatischer Push',[],155)) IPS_SetHidden($this->GetIDForIdent('NotificationDiagnostic'),true);
        $this->RegisterTimer('Watchdog',0,'JVH_Tick($_IPS["TARGET"]);');
        $this->RegisterTimer('LinkDeadline',0,'JVH_LinkDeadline($_IPS["TARGET"]);');
        $this->RegisterTimer('Reception',0,'JVH_Reception($_IPS["TARGET"]);');
        $this->WriteAttributeBoolean('HookReady',false);
        $this->WriteAttributeInteger('HookControlID',0);
        if ($this->ReadAttributeString('Secret')==='') {
            $this->WriteAttributeString('Secret',bin2hex(random_bytes(32)));
        }
        if ($this->ReadAttributeString('State')==='') $this->SaveState(jvhDefault(time()));
        // Hook registrations are renewed by Create after a Symcon restart.
        $this->ActivateReceiver();
        $this->SetTimerInterval('Watchdog',300000);
        $this->SetTimerInterval('LinkDeadline',65000);
        $this->Refresh();
    }

    public function ApplyChanges(): void
    {
        parent::ApplyChanges();
        $this->ActivateReceiver();
        $this->SetTimerInterval('Watchdog',300000);
        $this->SetTimerInterval('LinkDeadline',65000);
        $this->Refresh();
    }

    private function ActivateReceiver(bool $repair=false): void
    {
        $lock='JVH_HOOK_REGISTRATION';
        if(!IPS_SemaphoreEnter($lock,1000))return;
        try {
            $ok=false;$control=0;
            try {
                // Check the existing configuration, never overwrite a foreign path.
                $ids=IPS_GetInstanceListByModuleID(self::WEBHOOK);
                if(count($ids)!==1)throw new RuntimeException('WebHook Control fehlt.');
                $control=(int)$ids[0];$own=false;
                $hooks=json_decode(IPS_GetProperty($control,'Hooks'),true);
                if(!is_array($hooks))throw new RuntimeException('WebHook-Konfiguration nicht lesbar.');
                foreach($hooks as $h) {
                    if(($h['Hook']??'')!==self::PATH)continue;
                    if((int)($h['TargetID']??0)!==$this->InstanceID)throw new RuntimeException('WebHook bereits belegt.');
                    $own=true;
                }
                $info=IPS_GetInstance($this->InstanceID);
                $peers=IPS_GetInstanceListByModuleID($info['ModuleInfo']['ModuleID']);
                if($peers&&min($peers)!==$this->InstanceID)throw new RuntimeException('Nur eine JVHeizomat-Instanz pro SymBox.');
                if(!preg_match('/^[a-f0-9]{64}$/D',$this->ReadAttributeString('Secret')))throw new RuntimeException('Kopplungsschlüssel ungültig.');
                // Native transient hooks may not be in the persistent Hooks property.
                // Re-register when the control instance changes or registration failed.
                $known=$this->ReadAttributeBoolean('HookReady')&&$this->ReadAttributeInteger('HookControlID')===$control;
                $ok=$own||(!$repair&&$known)||$this->RegisterHook('jvheizomat');
                // RegisterHook is transient; a failed refresh must not disable
                // a still functioning existing native route. Actual requests
                // prove liveness independently of this registration hint.
                if($repair&&!$ok&&$known)$ok=true;
            } catch(Throwable $e){$ok=false;}
            $this->WriteAttributeBoolean('HookReady',$ok);
            $this->WriteAttributeInteger('HookControlID',$ok?$control:0);
            $this->WriteAttributeInteger('HookRetryAt',$this->JvhWall()+30);
            $this->SetStatus($ok?102:201);
        } finally {IPS_SemaphoreLeave($lock);}
    }

    private function TimeoutSeconds(): int
    {
        return jvhTimeout($this->ReadPropertyInteger('OfflineSeconds'));
    }

    protected function JvhWall(): int {return time();}
    protected function JvhMono(): int {return (int)floor(hrtime(true)/1000000000);}

    private function QuietAt(int $now): bool
    {
        return jvhQuietAt($now,$this->ReadPropertyString('QuietStart'),$this->ReadPropertyString('QuietEnd'),$this->ReadPropertyBoolean('QuietEnabled'));
    }

    private function QuietPolicy(array &$s,int $now,int $mono): bool
    {
        return jvhObserveQuietPolicy($s,$now,$mono,$this->ReadPropertyString('QuietStart'),$this->ReadPropertyString('QuietEnd'),$this->ReadPropertyBoolean('QuietEnabled'));
    }

    private function ReadState(): array
    {
        $s=json_decode($this->ReadAttributeString('State'),true);
        $default=jvhDefault(time());
        if(is_array($s)&&($s['schema']??null)===1) {
            // Build 3/5/6 -> 7: preserve pairing/history; do not treat a cached
            // receipt or preexisting reservation as a verified observation.
            if(!array_key_exists('faultGeneration',$s))$s['faultGeneration']=0;
            if(!array_key_exists('pushError',$s))$s['pushError']=is_string($s['pushResult']??null)&&str_contains($s['pushResult'],'nicht bestaetigt');
            foreach(['rxAt','rxMono','lastGapSeconds','lastGapAt','maxGapSeconds','retryKind','alarmQuiet'] as $key)
                if(!array_key_exists($key,$s))$s[$key]=$default[$key];
            $legacy=!array_key_exists('linkChecks',$s);
            $oldLogic=($s['logicVersion']??0)<8;
            $s['logicVersion']=10;
            foreach(['offlineQuiet','faultQuiet','faultStartWall'] as $key)
                if(!array_key_exists($key,$s))$s[$key]=$default[$key];
            foreach(['logicVersion','retryAlarmAt','retryOfflineAt','retryFaultAt','lastAttemptAt','lastAttemptKind','lastAttemptResult','lastWatchdogAt','lastWatchdogMono','maxWatchdogGap'] as $key)
                if(!array_key_exists($key,$s))$s[$key]=$default[$key];
            if($oldLogic){
                $s['rxMono']=0;$s['rxVerified']=false;
                $s['retryAt']=0;$s['retryKind']='';
                // Requalify once; no ghost episode from an incompatible clock.
                $s['linkChecks']=0;$s['linkFirst']=0;$s['linkLast']=0;$s['linkLatched']=false;
            }
            foreach(['linkChecks','linkFirst','linkLast','linkLatched','rxVerified','faultMask','faultFirst','faultLast','faultSampleAt','faultSamples','lastPushKind','lastPushAt','lastPushEvidence'] as $key)
                if(!array_key_exists($key,$s))$s[$key]=$default[$key];
            if($legacy) {
                $s['rxMono']=0;$s['rxVerified']=false;
                $s['retryAt']=0;$s['retryKind']='';
            }
        }
        if (!is_array($s)||($s['schema']??null)!==1||array_diff_key($default,$s))
            throw new RuntimeException('Empfangszustand beschädigt.');
        foreach($default as $key=>$v) if (gettype($s[$key])!==gettype($v))
            throw new RuntimeException('Empfangszustand beschädigt.');
        foreach(['seq','ts','lastSeen','created','counter','lastAlarm','remotePushCount','count','due','missed','retryAt','faultGeneration','rxAt','rxMono','lastGapSeconds','lastGapAt','maxGapSeconds','retryAlarmAt','retryOfflineAt','retryFaultAt','linkChecks','linkFirst','linkLast','faultMask','faultFirst','faultLast','faultSampleAt','faultSamples','lastPushAt','lastAttemptAt','lastWatchdogAt','lastWatchdogMono','maxWatchdogGap','faultStartWall'] as $key)
            if($s[$key]<0)throw new RuntimeException('Empfangszustand beschädigt.');
        if($s['linkChecks']>JVH_REQUIRED_CHECKS||$s['linkFirst']>$s['linkLast']||$s['faultMask']>31||$s['faultSamples']>6||$s['faultFirst']>$s['faultLast']||$s['faultSampleAt']>$s['faultLast'])
            throw new RuntimeException('Empfangszustand beschädigt.');
        if(!in_array($s['retryKind'],['','alarm','offline','missed','fault'],true))throw new RuntimeException('Empfangszustand beschädigt.');
        if($s['alarm']&&!$s['armed'])throw new RuntimeException('Empfangszustand beschädigt.');
        if($s['lastSeen']&&(!$s['seq']||$s['lastSeen']>$s['ts']||!preg_match('/^[a-f0-9]{16}$/D',$s['boot'])||!preg_match('/^[a-f0-9]{64}$/D',$s['sig'])))
            throw new RuntimeException('Empfangszustand beschädigt.');
        if(count($s['retired'])>64)throw new RuntimeException('Empfangszustand beschädigt.');
        foreach($s['retired'] as $boot)if(!is_string($boot)||!preg_match('/^[a-f0-9]{16}$/D',$boot))throw new RuntimeException('Empfangszustand beschädigt.');
        return $s;
    }

    private function SaveState(array $s,bool $verifiedFrame=false): void
    {
        try {
            $json=json_encode($s,JSON_THROW_ON_ERROR);
            $this->WriteAttributeString('State',$json);
            if ($this->ReadAttributeString('State')!==$json)
                throw new RuntimeException('Persistenz nicht bestätigt.');
            if($verifiedFrame&&$this->ReadAttributeBoolean('StateFault'))$this->WriteAttributeBoolean('StateFault',false);
        } catch(Throwable $e) {
            $this->WriteAttributeBoolean('StateFault',true);
            throw $e;
        }
    }

    private function LockName(): string {return 'JVH_RX_'.$this->InstanceID;}

    private function Paint(array $s,int $now,?int $mono=null,?bool $targetReady=null): void
    {
        $mono=$mono??$this->JvhMono();
        $timeout=$this->TimeoutSeconds();
        $stateFault=$this->ReadAttributeBoolean('StateFault');
        $ready=$this->ReadAttributeBoolean('HookReady')&&!$stateFault;
        // The registration hint is not connection evidence. An authenticated
        // reception (or a qualified absence of it) determines the connection.
        $online=!$stateFault && $s['lastSeen']>0 && !jvhOffline($s,$now,$timeout,$mono);
        $localPushReady=($targetReady??($this->ResolvePushTarget()>0))&&!$s['pushError'];
        $html=jvhTile($s,$now,$timeout,!$stateFault,$localPushReady,$mono);
        if($this->GetValue('Tile')!==$html)$this->SetValue('Tile',$html);
        $status=$stateFault?'Empfangszustand nicht sicher gespeichert':jvhStatus($s,$now,$timeout,$mono).($ready?'':' | Hook-Registrierung prüfen');
        if($online&&!$s['alarm']&&!jvhFaultConfirmed($s,$now,$mono)&&!$localPushReady)$status='SYMCON PUSH NICHT BEREIT – Empfänger/Test prüfen';
        $this->JvhSetChanged('Status',$status);
        $this->JvhSetChanged('Online',$online);
        $this->JvhSetChanged('SymconPushReady',$localPushReady);
        foreach (['Alarm'=>'alarm','Armed'=>'armed','Audio'=>'audio','Storage'=>'storage','Pushover'=>'pushOK',
            'Firmware'=>'fw','AlarmCount'=>'counter','LastAlarm'=>'lastAlarm',
            'StackPushCount'=>'remotePushCount','SymconPushCount'=>'count','PushStatus'=>'pushResult'] as $id=>$key)
            $this->JvhSetChanged($id,$s[$key]);
        $this->JvhSetChanged('LastSeen',$s['rxAt']?:$s['lastSeen']);
        $format=static function(int $ts): string {
            return $ts?(new DateTimeImmutable('@'.$ts))->setTimezone(new DateTimeZone('Europe/Berlin'))->format('d.m.Y H:i:s'):'noch keine';
        };
        // Bounded diagnostics, change on heartbeat/transition only; avoid a write each tick.
        $this->JvhSetChanged('ConnectionDiagnostic',
            'Letzter gültiger Empfang: '.$format($s['rxAt']?:$s['lastSeen']).
            ' | Letzte Lücke ab 90 s: '.$s['lastGapSeconds'].' s, beendet '.$format($s['lastGapAt']).
            ' | Größte Lücke: '.$s['maxGapSeconds'].' s | Toleranz: '.$timeout.' s'.
            ' | Aktuelle Empfangslücke: '.jvhAge($s,$now,$mono).' s'.
            ' | Fehlende Lebenszeichen: '.$s['linkChecks'].'/'.JVH_REQUIRED_CHECKS.
            ' | Technische Prüfung: '.$s['faultSamples'].' Stichproben, '.jvhFaultText($s['faultMask']).
            ' | Historischer Journal-Zählerreset: '.($s['journalReset']?'JA':'nein').
            ' | Watchdog: '.$format($s['lastWatchdogAt']).', max. Abstand '.$s['maxWatchdogGap'].' s'.
            ' | Letzter WebHook: '.$format($this->ReadAttributeInteger('LastHookAt')).' '.$this->ReadAttributeString('LastHookResult').
            ' | Ruhezeit: '.($this->QuietAt($now)?'AKTIV – automatische Symcon-Pushs verworfen':'inaktiv'));
        $this->JvhSetChanged('NotificationDiagnostic',($s['lastPushKind']===''?'Noch kein automatischer Push protokolliert':
            $format($s['lastPushAt']).' | '.$s['lastPushKind'].' | '.$s['lastPushEvidence']).
            ' | Letzter Versuch: '.$format($s['lastAttemptAt']).' '.$s['lastAttemptKind'].' '.$s['lastAttemptResult']);
    }

    private function JvhSetChanged(string $ident, $value): void
    {
        if($this->GetValue($ident)!==$value)$this->SetValue($ident,$value);
    }

    private function Unknown(): void
    {
        if(!$this->ReadAttributeBoolean('StateFault'))$this->WriteAttributeBoolean('StateFault',true);
        $this->JvhSetChanged('Tile',jvhTile(jvhDefault(time()),time(),300,false));
        $this->JvhSetChanged('Status','Empfangszustand nicht verfügbar');
        $this->JvhSetChanged('Online',false);
        $this->JvhSetChanged('SymconPushReady',false);
    }

    private function Refresh(bool $observe=false): void
    {
        if (!IPS_SemaphoreEnter($this->LockName(),1000)) return;
        try {
            $s=$this->ReadState();$mono=$this->JvhMono();$now=$this->JvhWall();
            $changed=jvhNormalizeReception($s,$mono);
            if($observe){
                jvhWatchdog($s,$now,$mono);
                jvhObserveLink($s,$now,$this->TimeoutSeconds(),$mono);
                $changed=true;
            }
            $changed=$this->QuietPolicy($s,$now,$mono)||$changed;
            if($changed)$this->SaveState($s);
        } catch(Throwable $e){$this->WriteAttributeBoolean('StateFault',true);}
        finally{IPS_SemaphoreLeave($this->LockName());}
        $this->PaintCurrent();
    }

    private function PaintCurrent(): void
    {
        // Serialize paints separately; a slow visualization or triggered script
        // must never hold the receiver lock. Take the newest committed snapshot.
        $lock=$this->LockName().'_UI';
        if(!IPS_SemaphoreEnter($lock,1))return;
        try {
            $targetReady=$this->ResolvePushTarget()>0;
            if(!IPS_SemaphoreEnter($this->LockName(),1000))return;
            try{$s=$this->ReadState();$now=$this->JvhWall();$mono=$this->JvhMono();}
            finally{IPS_SemaphoreLeave($this->LockName());}
            try{$this->Paint($s,$now,$mono,$targetReady);}catch(Throwable $e){/* UI must not invalidate committed reception. */}
        } catch(Throwable $e){$this->Unknown();}
        finally{IPS_SemaphoreLeave($lock);}
    }

    protected function JvhReply(int $status,array $payload): void
    {
        http_response_code($status);
        header('Content-Type: application/json');
        header('Cache-Control: no-store');
        echo json_encode($payload);
    }

    protected function JvhReadHookBody()
    {
        return file_get_contents('php://input',false,null,0,2049);
    }

    protected function ProcessHookData(): void
    {
        if (($_SERVER['REQUEST_METHOD']??'')!=='POST') {$this->JvhReply(405,['error'=>'method']);return;}
        $body=$this->JvhReadHookBody();
        $now=$this->JvhWall();
        $this->WriteAttributeInteger('LastHookAt',$now);
        $reason=null;$decoded=jvhDecode($body,$this->ReadAttributeString('Secret'),$now,$reason);
        if (!$decoded) {$this->WriteAttributeString('LastHookResult','POST abgelehnt: '.$reason);$this->JvhReply(403,['error'=>'authentication']);return;}
        if (!IPS_SemaphoreEnter($this->LockName(),1000)) {$this->JvhReply(503,['error'=>'busy']);return;}
        try {
            $s=$this->ReadState();
            $now=$this->JvhWall();$mono=$this->JvhMono();
            if(abs($now-$decoded['frame']['ts'])>180){$this->WriteAttributeString('LastHookResult','POST abgelehnt: Zeitfenster nach Sperre');$this->JvhReply(403,['error'=>'authentication']);return;}
            $before=$s;$wasFault=$this->ReadAttributeBoolean('StateFault');
            $eventTime=$decoded['frame']['last_alarm'];
            $result=jvhApply($s,$decoded,$now,$this->TimeoutSeconds(),$mono,$this->QuietAt($now),$eventTime>0&&jvhQuietBetween($eventTime,$now,$this->ReadPropertyString('QuietStart'),$this->ReadPropertyString('QuietEnd'),$this->ReadPropertyBoolean('QuietEnabled')));
            if($result==='stale'){$this->WriteAttributeString('LastHookResult','POST abgelehnt: alte Sequenz/Boot');$this->JvhReply(409,['error'=>'stale']);return;}
            if($result==='new')$this->QuietPolicy($s,$now,$mono);
            if($result==='new'||$this->ReadAttributeBoolean('StateFault'))$this->SaveState($s,true);
            if(!$this->ReadAttributeBoolean('HookReady')){
                $this->WriteAttributeBoolean('HookReady',true);$this->SetStatus(102);
            }
            $this->WriteAttributeString('LastHookResult',$result==='new'?'Neues signiertes Lebenszeichen':'Wiederholung bestaetigt (kein neues Lebenszeichen)');
            $this->JvhReply(200,['ack'=>$decoded['ack']]);
            // Local one-shot work only on actual changes. Ordinary healthy
            // heartbeats reset the missing-heartbeat deadline without poll traffic.
            if($result==='new'){
                try {
                    $this->SetTimerInterval('LinkDeadline',0);
                    $this->SetTimerInterval('LinkDeadline',65000);
                    $changed=$wasFault||$before['linkChecks']>0||$before['linkLatched']||!$before['lastSeen'];
                    foreach(['alarm','armed','audio','storage','pushOK','journalOK','fw','counter','candidate','faultSamples','faultMask'] as $key)
                        if($before[$key]!==$s[$key])$changed=true;
                    if($changed||jvhNextPush($s,$now,$this->TimeoutSeconds(),$mono,$this->QuietAt($now))!==null)
                        $this->SetTimerInterval('Reception',1000);
                }catch(Throwable $e){/* 5-minute watchdog remains the fallback. */}
            }
        } catch(Throwable $e) {
            $this->WriteAttributeBoolean('StateFault',true);$this->JvhReply(500,['error'=>'state']);
        } finally {IPS_SemaphoreLeave($this->LockName());}
    }

    private function ValidPushTarget(int $target): bool
    {
        if($target<=0)return false;
        try {
            if(!IPS_InstanceExists($target))return false;
            $moduleID=IPS_GetInstance($target)['ModuleInfo']['ModuleID']??'';
            if($moduleID==='')return false;
            $module=IPS_GetModule($moduleID);
            return strtoupper((string)($module['Prefix']??''))==='VISU';
        } catch(Throwable $e){return false;}
    }

    private function PushTargets(): array
    {
        $r=[];
        try {
            // Same native module discovery as the existing LCN alarm module.
            foreach(IPS_GetModuleListByType(6) as $moduleID) {
                if(strtoupper((string)(IPS_GetModule($moduleID)['Prefix']??''))!=='VISU')continue;
                foreach(IPS_GetInstanceListByModuleID($moduleID) as $id)
                    if($this->ValidPushTarget((int)$id))
                        $r[(int)$id]=IPS_GetName($id).' (#'.$id.')';
            }
        } catch(Throwable $e){return [];}
        ksort($r,SORT_NUMERIC);
        return $r;
    }

    private function ResolvePushTarget(): int
    {
        $selected=$this->ReadPropertyInteger('PushTarget');
        if($selected>0)return $this->ValidPushTarget($selected)?$selected:0;
        try {
            // Reuse the already configured, enabled LCN alarm notification route.
            // Read only: never edit another module or its notification recipients.
            $configured=[];
            foreach(IPS_GetInstanceListByModuleID(self::LCN_ALARM) as $id) {
                if(IPS_GetProperty($id,'PushEnabled')!==true)continue;
                $target=(int)IPS_GetProperty($id,'PushVisualizationID');
                if($this->ValidPushTarget($target))$configured[$target]=true;
            }
            if(count($configured)===1)return (int)array_key_first($configured);
            if(count($configured)>1)return 0;
        } catch(Throwable $e){return 0;}
        $targets=$this->PushTargets();
        return count($targets)===1?(int)array_key_first($targets):0;
    }

    private function SendPush(int $target,string $title,string $message,?array $job=null,?string &$evidence=null): ?bool
    {
        if(!$this->ValidPushTarget($target))return false;
        try {
            // Validate after the destination lookup, as close as possible to
            // VISU_PostNotificationEx. Never hold RX during external I/O.
            if($job!==null) {
                if(!IPS_SemaphoreEnter($this->LockName(),1000))return null;
                try {
                    $s=$this->ReadState();$now=$this->JvhWall();$mono=$this->JvhMono();
                    if($this->QuietPolicy($s,$now,$mono))$this->SaveState($s);
                    if(!jvhCanSend($s,$job,$now,$this->TimeoutSeconds(),$mono,$this->QuietAt($now))||
                        ($job['kind']!=='offline'&&$this->ReadAttributeBoolean('StateFault')))
                        return null;
                    $evidence=jvhEvidence($s,$job,$now,$this->TimeoutSeconds(),$mono);
                } finally {IPS_SemaphoreLeave($this->LockName());}
                if($this->QuietAt($this->JvhWall()))return null;
            }
            // No navigation target: works before the tile is linked.
            $result=VISU_PostNotificationEx($target,$title,$message,'Alert','alarm',0);
            return is_int($result)&&$result>0;
        } catch(Throwable $e){return false;}
    }

    public function Reception(): void
    {
        $this->SetTimerInterval('Reception',0);
        $this->Tick();
    }

    public function LinkDeadline(): void
    {
        // First check 65 s after the most recent signed frame; subsequent
        // checks are local and only run while there is no new heartbeat.
        if(!IPS_SemaphoreEnter($this->LockName(),100))return;
        try{
            $s=$this->ReadState();
            if(!$s['lastSeen']){$this->SetTimerInterval('LinkDeadline',0);return;}
            $age=jvhAge($s,$this->JvhWall(),$this->JvhMono());
            if($age<65){$this->SetTimerInterval('LinkDeadline',max(1000,(65-$age)*1000));return;}
            $this->SetTimerInterval('LinkDeadline',60000);
        }catch(Throwable $e){$this->SetTimerInterval('LinkDeadline',60000);}
        finally{IPS_SemaphoreLeave($this->LockName());}
        $this->Tick();
    }

    public function Tick(): void
    {
        $now=$this->JvhWall();
        // Create may run before WebHook Control is ready during kernel startup.
        // Retry registration only when unavailable, and never steal a foreign path.
        $hookCheck=$this->ReadAttributeInteger('HookRetryAt');
        if($now>=$hookCheck||$hookCheck>$now+30)$this->ActivateReceiver();
        $this->Refresh(true);
        // Repair a lost transient registration even when the previous Boolean
        // said ready. Never touch another instance's persistent hook.
        if(IPS_SemaphoreEnter($this->LockName(),100)) {
            try {
                $s=$this->ReadState();
                $repair=$s['lastSeen']>0&&jvhAge($s,$now,$this->JvhMono())>=120&&
                    ($now>=$this->ReadAttributeInteger('HookRepairAt')||$this->ReadAttributeInteger('HookRepairAt')>$now+120);
            } catch(Throwable $e){$repair=false;}
            finally{IPS_SemaphoreLeave($this->LockName());}
            if($repair){$this->WriteAttributeInteger('HookRepairAt',$now+120);$this->ActivateReceiver(true);}
        }
        $pushLock=$this->LockName().'_PUSH';
        // At most one outbound push, while the independent receive lock can
        // continue accepting new alarm/quiet/heartbeat states.
        if(!IPS_SemaphoreEnter($pushLock,1))return;
        try {
            if(!IPS_SemaphoreEnter($this->LockName(),1000))return;
            try {
                $now=$this->JvhWall();$mono=$this->JvhMono();$s=$this->ReadState();
                $clockChanged=jvhNormalizeClock($s,$now);
                $rxChanged=jvhNormalizeReception($s,$mono);
                $quiet=$this->QuietAt($now);
                $quietChanged=$this->QuietPolicy($s,$now,$mono);
                // Clear obsolete retrospective reservations from Build 6.
                $legacyRetry=$s['retryKind']==='missed';
                if($legacyRetry){$s['retryAt']=0;$s['retryKind']='';}
                $job=jvhReserve($s,$now,$this->TimeoutSeconds(),$mono,$quiet);
                if($job!==null&&$job['kind']!=='offline'&&
                    $this->ReadAttributeBoolean('StateFault')) {
                    jvhCancel($s,$job);$job=null;
                }
                if($job===null){if($clockChanged||$rxChanged||$quietChanged||$legacyRetry)$this->SaveState($s);return;}
                $this->SaveState($s);
            } finally {IPS_SemaphoreLeave($this->LockName());}
            $target=$this->ResolvePushTarget();
            $evidence=null;
            $ok=$this->SendPush($target,$job['title'],$job['text'],$job,$evidence);
            $currentTarget=$this->ResolvePushTarget();
            if(!IPS_SemaphoreEnter($this->LockName(),1000))return;
            try {
                $s=$this->ReadState();
                if($ok!==null){
                    $s['lastAttemptAt']=$this->JvhWall();$s['lastAttemptKind']=$job['kind'];
                    $s['lastAttemptResult']=$ok?'Symcon-Auftrag angenommen':($target>0?'Symcon-Auftrag nicht bestaetigt':'Kein eindeutiges Push-Ziel');
                }
                if($ok===true) {
                    $s['lastPushKind']=$job['kind'];$s['lastPushAt']=$this->JvhWall();$s['lastPushEvidence']=$evidence??'Versand bestätigt';
                }
                $this->QuietPolicy($s,$this->JvhWall(),$this->JvhMono());
                if($ok===null) {jvhCancel($s,$job);}
                elseif($target===$currentTarget) {
                    jvhComplete($s,$job,$ok,$this->JvhWall(),$this->TimeoutSeconds(),$this->JvhMono());
                } elseif($s['retryAt']===$job['reservedAt']) {
                    // A push sent to the old visualization must not acknowledge the
                    // pending incident for a newly selected recipient.
                    jvhCancel($s,$job);
                }
                $this->SaveState($s);
            } finally {IPS_SemaphoreLeave($this->LockName());}
            $this->PaintCurrent();
        } catch(Throwable $e){$this->Refresh();}
        finally{IPS_SemaphoreLeave($pushLock);}
    }

    public function TestPush(): bool
    {
        $lock=$this->LockName().'_PUSH';
        if(!IPS_SemaphoreEnter($lock,1))return false;
        try {
            $target=$this->ResolvePushTarget();
            $ok=$this->SendPush($target,'Heizomat – Test','Test der Symcon-Störmeldung.')===true;
            $currentTarget=$this->ResolvePushTarget();
            if(IPS_SemaphoreEnter($this->LockName(),1000)) {
                try{
                    if($target===$currentTarget) {
                        $s=$this->ReadState();$s['pushError']=!$ok;
                        $s['pushResult']=$ok?'Symcon hat Test-Push-Auftrag angenommen':'Symcon Test-Push nicht bestaetigt';
                        $this->SaveState($s);
                    }
                }catch(Throwable $e){$this->WriteAttributeBoolean('StateFault',true);}
                finally{IPS_SemaphoreLeave($this->LockName());}
            }
            $this->PaintCurrent();
            return $ok;
        } finally{IPS_SemaphoreLeave($lock);}
    }

    public function GetReceiveDiagnostic(): string
    {
        $format=static fn(int $t): string=>$t?(new DateTimeImmutable('@'.$t))->setTimezone(new DateTimeZone('Europe/Berlin'))->format('d.m.Y H:i:s'):'noch keine';
        $now=$this->JvhWall();$mono=$this->JvhMono();
        $out=['Symcon-Zeit: '.$format($now),'Letzter POST: '.$format($this->ReadAttributeInteger('LastHookAt')),
            'POST-Ergebnis: '.$this->ReadAttributeString('LastHookResult'),
            'Empfaenger bereit: '.($this->ReadAttributeBoolean('HookReady')?'JA':'NEIN'),
            'Empfangsspeicher fehlerhaft: '.($this->ReadAttributeBoolean('StateFault')?'JA':'NEIN')];
        if(!IPS_SemaphoreEnter($this->LockName(),1000))return implode("\n",$out)."\nEmpfang beschaeftigt";
        try {
            $s=$this->ReadState();
            $out[]='Letzter gueltiger Empfang: '.$format($s['rxAt']?:$s['lastSeen']);
            $out[]='Firmware zuletzt empfangen: '.$s['fw'];
            $out[]='Offline bestaetigt: '.(jvhOffline($s,$now,$this->TimeoutSeconds(),$mono)?'JA':'NEIN');
            $out[]='Offline-Push bereits angenommen fuer diese Episode: '.($s['offlineSent']?'JA':'NEIN');
            $out[]='Push-Ruhezeit aktiv: '.($this->QuietAt($now)?'JA':'NEIN');
            $out[]='Push dauerhaft unterdrueckt (laufende Episode): Alarm '.($s['alarmQuiet']?'JA':'NEIN').' / Offline '.($s['offlineQuiet']?'JA':'NEIN').' / Technik '.($s['faultQuiet']?'JA':'NEIN');
            $out[]='Letzter Push-Versuch: '.$format($s['lastAttemptAt']).' '.$s['lastAttemptKind'].' '.$s['lastAttemptResult'];
        }catch(Throwable $e){$out[]='Empfangszustand nicht lesbar';}
        finally{IPS_SemaphoreLeave($this->LockName());}
        return implode("\n",$out);
    }

    public function GetPairingCode(): string
    {
        if(!$this->ReadAttributeBoolean('HookReady'))return 'WebHook noch nicht aktiv. Konfiguration prüfen.';
        try {
            $ids=IPS_GetInstanceListByModuleID(self::CONNECT);
            if(count($ids)!==1)return 'Symcon Connect fehlt oder ist nicht eindeutig.';
            $url=rtrim(CC_GetUrl($ids[0]),'/').self::PATH;
            if(!preg_match('~^https://[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.ipmagic\.de/hook/jvheizomat$~D',$url))
                return 'Keine gültige aktive Symcon-Connect-HTTPS-Adresse.';
            return 'JVH1|'.$url.'|'.$this->ReadAttributeString('Secret');
        } catch(Throwable $e){return 'Symcon Connect nicht verfügbar.';}
    }

    public function GetConfigurationForm(): string
    {
        $available=$this->PushTargets();
        $auto=$this->ResolvePushTarget();
        $selected=$this->ReadPropertyInteger('PushTarget');
        $label=$auto>0?($available[$auto]??('Instanz #'.$auto)):'Keine eindeutige Kachelvisualisierung';
        $targets=[['caption'=>'Automatisch (bestehende Symcon-App)','value'=>0]];
        foreach($available as $id=>$name)$targets[]=['caption'=>$name,'value'=>$id];
        if($selected>0&&!isset($available[$selected]))$targets[]=['caption'=>'Bisherige Auswahl nicht verfügbar (#'.$selected.')','value'=>$selected];
        return json_encode([
            'elements'=>[
                ['type'=>'Label','caption'=>'Stack sendet über Symcon Connect. Keine VLAN-Freigabe erforderlich.'],
                ['type'=>'Label','caption'=>'Symcon-App Push-Ziel: '.$label],
                ['type'=>'Select','name'=>'PushTarget','caption'=>'Push-Ziel (Automatisch empfohlen)','options'=>$targets],
                ['type'=>'NumberSpinner','name'=>'OfflineSeconds','caption'=>'Verbindungsunterbrechung frühestens nach (Sekunden)','minimum'=>300,'maximum'=>900],
                ['type'=>'Label','caption'=>'Mindestens 5 getrennte, erfolglose Lebenszeichen-Prüfungen im Abstand von 60 s; jedes neue gültige Lebenszeichen setzt die Prüfung zurück. Technische Warnungen erst bei 5 Minuten bestätigter Beeinträchtigung. Keine Nachmeldungen behobener Alarme.'],
                ['type'=>'CheckBox','name'=>'QuietEnabled','caption'=>'Tägliche Push-Ruhezeit aktivieren'],
                ['type'=>'ValidationTextBox','name'=>'QuietStart','caption'=>'Ruhezeit von (HH:MM)','validate'=>'^(?:[01][0-9]|2[0-3]):[0-5][0-9]$'],
                ['type'=>'ValidationTextBox','name'=>'QuietEnd','caption'=>'Ruhezeit bis (HH:MM)','validate'=>'^(?:[01][0-9]|2[0-3]):[0-5][0-9]$'],
                ['type'=>'Label','caption'=>'Ortszeit Deutschland. Auch über Mitternacht. Automatische Symcon-Pushs für Ereignisse in der Ruhezeit werden endgültig verworfen. Auch weiter bestehende Störungen bleiben stumm, bis sie beendet sind. Kachel, Überwachung und Pushover bleiben aktiv. Gleiche oder ungültige Zeiten: keine Ruhezeit.'],
                ['type'=>'Label','caption'=>'Aktuell: '.($this->QuietAt($this->JvhWall())?'Ruhezeit aktiv':'Ruhezeit nicht aktiv')],
                ['type'=>'Label','caption'=>'Visualisierung: Nur Variable „Heizomat“ in die gewünschte Ansicht übernehmen. Diagnosevariablen nicht verlinken.'],
                ['type'=>'Label','caption'=>'Kopplungscode privat halten; einmal in der lokalen Stack-Weboberfläche einfügen.']
            ],
            'actions'=>[
                ['type'=>'Button','caption'=>'Kopplungscode anzeigen','onClick'=>'echo JVH_GetPairingCode($id);'],
                ['type'=>'Button','caption'=>'Test-Push senden','onClick'=>'echo JVH_TestPush($id) ? "Push-Auftrag angenommen" : "Push fehlgeschlagen: Empfänger prüfen";']
            ],
            'status'=>[['code'=>102,'icon'=>'active','caption'=>'Empfänger aktiv'],['code'=>201,'icon'=>'error','caption'=>'WebHook nicht verfügbar oder bereits belegt']]
        ],JSON_UNESCAPED_UNICODE|JSON_THROW_ON_ERROR);
    }
}
