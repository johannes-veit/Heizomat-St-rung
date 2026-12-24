<?php
declare(strict_types=1);
require_once __DIR__.'/../libs/ReceiverLogic.php';
require_once __DIR__.'/../libs/Tile.php';

class JVHeizomat extends IPSModuleStrict
{
    private const CONNECT = '{9486D575-BE8C-4ED8-B5B5-20930E26DE6F}';
    private const WEBHOOK = '{015A6EB8-D6E5-4B93-B496-0D3F77AE9FE1}';
    private const PATH = '/hook/jvheizomat';

    public function Create(): void
    {
        parent::Create();
        $this->RegisterPropertyInteger('PushTarget',0);
        $this->RegisterPropertyInteger('OfflineSeconds',180);
        $this->RegisterAttributeString('Secret','');
        $this->RegisterAttributeString('State','');
        $this->RegisterAttributeBoolean('HookReady',false);
        $this->RegisterAttributeInteger('HookRetryAt',0);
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
        $this->RegisterTimer('Watchdog',0,'JVH_Tick($_IPS["TARGET"]);');
        $this->WriteAttributeBoolean('HookReady',false);
        if ($this->ReadAttributeString('Secret')==='') {
            $this->WriteAttributeString('Secret',bin2hex(random_bytes(32)));
        }
        if ($this->ReadAttributeString('State')==='') $this->SaveState(jvhDefault(time()));
        // Hook registrations are renewed by Create after a Symcon restart.
        $this->ActivateReceiver();
        $this->SetTimerInterval('Watchdog',10000);
        $this->Refresh();
    }

    public function ApplyChanges(): void
    {
        parent::ApplyChanges();
        $this->ActivateReceiver();
        $this->SetTimerInterval('Watchdog',10000);
        $this->Refresh();
    }

    private function ActivateReceiver(): void
    {
        $ok=false;
        try {
            // Do not steal a path from another script or instance.
            $ids=IPS_GetInstanceListByModuleID(self::WEBHOOK);
            if(count($ids)!==1) throw new RuntimeException('WebHook Control fehlt.');
            $hooks=json_decode(IPS_GetProperty($ids[0],'Hooks'),true);
            if(!is_array($hooks)) throw new RuntimeException('WebHook-Konfiguration nicht lesbar.');
            foreach($hooks as $h) {
                if(($h['Hook']??'')===self::PATH && (int)($h['TargetID']??0)!==$this->InstanceID)
                    throw new RuntimeException('WebHook bereits belegt.');
            }
            $info=IPS_GetInstance($this->InstanceID);
            $peers=IPS_GetInstanceListByModuleID($info['ModuleInfo']['ModuleID']);
            if ($peers && min($peers)!==$this->InstanceID) throw new RuntimeException('Nur eine JVHeizomat-Instanz pro SymBox.');
            if (!preg_match('/^[a-f0-9]{64}$/D',$this->ReadAttributeString('Secret')))
                throw new RuntimeException('Kopplungsschlüssel ungültig.');
            $ok=$this->ReadAttributeBoolean('HookReady') || $this->RegisterHook('jvheizomat');
        } catch (Throwable $e) {
            $ok=false;
        }
        $this->WriteAttributeBoolean('HookReady',$ok);
        $this->WriteAttributeInteger('HookRetryAt',$ok?0:time()+30);
        $this->SetStatus($ok?102:201);
    }

    private function TimeoutSeconds(): int
    {
        return max(120,min(900,$this->ReadPropertyInteger('OfflineSeconds')));
    }

    private function ReadState(): array
    {
        $s=json_decode($this->ReadAttributeString('State'),true);
        $default=jvhDefault(time());
        if (!is_array($s)||($s['schema']??null)!==1||array_diff_key($default,$s))
            throw new RuntimeException('Empfangszustand beschädigt.');
        foreach($default as $key=>$v) if (gettype($s[$key])!==gettype($v))
            throw new RuntimeException('Empfangszustand beschädigt.');
        return $s;
    }

    private function SaveState(array $s): void
    {
        $json=json_encode($s,JSON_THROW_ON_ERROR);
        $this->WriteAttributeString('State',$json);
        if ($this->ReadAttributeString('State')!==$json)
            throw new RuntimeException('Persistenz nicht bestätigt.');
    }

    private function LockName(): string {return 'JVH_RX_'.$this->InstanceID;}

    private function Paint(array $s,int $now): void
    {
        $timeout=$this->TimeoutSeconds();
        $ready=$this->ReadAttributeBoolean('HookReady');
        $online=$ready && $s['lastSeen']>0 && !jvhOffline($s,$now,$timeout);
        $html=jvhTile($s,$now,$timeout,$ready);
        if($this->GetValue('Tile')!==$html)$this->SetValue('Tile',$html);
        $this->JvhSetChanged('Status',$ready?jvhStatus($s,$now,$timeout):'Empfänger nicht aktiv – Hook prüfen');
        $this->JvhSetChanged('Online',$online);
        foreach (['Alarm'=>'alarm','Armed'=>'armed','Audio'=>'audio','Storage'=>'storage','Pushover'=>'pushOK',
            'Firmware'=>'fw','LastSeen'=>'lastSeen','AlarmCount'=>'counter','LastAlarm'=>'lastAlarm',
            'StackPushCount'=>'remotePushCount','SymconPushCount'=>'count','PushStatus'=>'pushResult'] as $id=>$key)
            $this->JvhSetChanged($id,$s[$key]);
    }

    private function JvhSetChanged(string $ident, $value): void
    {
        if($this->GetValue($ident)!==$value)$this->SetValue($ident,$value);
    }

    private function Unknown(): void
    {
        $this->SetValue('Tile',jvhTile(jvhDefault(time()),time(),180,false));
        $this->SetValue('Status','Empfangszustand nicht verfügbar');
        $this->SetValue('Online',false);
    }

    private function Refresh(): void
    {
        if (!IPS_SemaphoreEnter($this->LockName(),1000)) return;
        try {$this->Paint($this->ReadState(),time());}
        catch(Throwable $e){$this->Unknown();}
        finally{IPS_SemaphoreLeave($this->LockName());}
    }

    private function Reply(int $status,array $payload): void
    {
        http_response_code($status);
        header('Content-Type: application/json');
        header('Cache-Control: no-store');
        echo json_encode($payload);
    }

    protected function ProcessHookData(): void
    {
        if (($_SERVER['REQUEST_METHOD']??'')!=='POST') {$this->Reply(405,['error'=>'method']);return;}
        if (!$this->ReadAttributeBoolean('HookReady')) {$this->Reply(503,['error'=>'receiver']);return;}
        $body=file_get_contents('php://input',false,null,0,2049);
        $now=time();
        $decoded=jvhDecode($body,$this->ReadAttributeString('Secret'),$now);
        if (!$decoded) {$this->Reply(403,['error'=>'authentication']);return;}
        if (!IPS_SemaphoreEnter($this->LockName(),1000)) {$this->Reply(503,['error'=>'busy']);return;}
        try {
            $s=$this->ReadState();
            $result=jvhApply($s,$decoded,$now,$this->TimeoutSeconds());
            if($result==='stale'){$this->Reply(409,['error'=>'stale']);return;}
            if($result==='new')$this->SaveState($s);
            $this->Paint($s,$now);
            $this->Reply(200,['ack'=>$decoded['ack']]);
        } catch(Throwable $e) {
            $this->Unknown();$this->Reply(500,['error'=>'state']);
        } finally {IPS_SemaphoreLeave($this->LockName());}
    }

    private function PushTargets(): array
    {
        $r=[];
        foreach(IPS_GetInstanceList() as $id) {
            $inst=IPS_GetInstance($id);
            if(preg_match('/webfront/i',$inst['ModuleInfo']['ModuleName']??'') &&
                preg_match('/config|konfig/i',$inst['ModuleInfo']['ModuleName']??''))
                $r[(int)$id]=IPS_GetName($id).' (#'.$id.')';
        }
        return $r;
    }

    private function SendPush(string $title,string $message): bool
    {
        $target=$this->ReadPropertyInteger('PushTarget');
        if($target<=0)return false;
        try {if(!isset($this->PushTargets()[$target]))return false;return WFC_PushNotification($target,$title,$message,'alarm',$this->GetIDForIdent('Tile'))===true;}
        catch(Throwable $e){return false;}
    }

    public function Tick(): void
    {
        $now=time();
        // Create may run before WebHook Control is ready during kernel startup.
        // Retry registration only when unavailable, and never steal a foreign path.
        if(!$this->ReadAttributeBoolean('HookReady')&&$now>=$this->ReadAttributeInteger('HookRetryAt'))
            $this->ActivateReceiver();
        $this->Refresh();
        $pushLock=$this->LockName().'_PUSH';
        // At most one outbound push, while the independent receive lock can
        // continue accepting new alarm/quiet/heartbeat states.
        if(!IPS_SemaphoreEnter($pushLock,1))return;
        try {
            if(!IPS_SemaphoreEnter($this->LockName(),1000))return;
            try {
                $now=time();$s=$this->ReadState();
                $job=jvhReserve($s,$now,$this->TimeoutSeconds());
                if($job===null)return;
                $this->SaveState($s);
            } finally {IPS_SemaphoreLeave($this->LockName());}
            $ok=$this->SendPush($job['title'],$job['text']);
            if(!IPS_SemaphoreEnter($this->LockName(),1000))return;
            try {
                $s=$this->ReadState();
                jvhComplete($s,$job,$ok,time(),$this->TimeoutSeconds());
                $this->SaveState($s);
                $this->Paint($s,time());
            } finally {IPS_SemaphoreLeave($this->LockName());}
        } catch(Throwable $e){$this->Unknown();}
        finally{IPS_SemaphoreLeave($pushLock);}
    }

    public function TestPush(): bool
    {
        $lock=$this->LockName().'_PUSH';
        if(!IPS_SemaphoreEnter($lock,1))return false;
        try{return $this->SendPush('Heizomat – Test','Test der Symcon-Störmeldung.');}
        finally{IPS_SemaphoreLeave($lock);}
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
        $targets=[['caption'=>'Bitte eigenen WebFront auswählen','value'=>0]];
        foreach($this->PushTargets() as $id=>$name)$targets[]=['caption'=>$name,'value'=>$id];
        return json_encode([
            'elements'=>[
                ['type'=>'Label','caption'=>'Stack sendet über Symcon Connect. Keine VLAN-Freigabe erforderlich.'],
                ['type'=>'Select','name'=>'PushTarget','caption'=>'Push-Empfänger (WebFront)','options'=>$targets],
                ['type'=>'NumberSpinner','name'=>'OfflineSeconds','caption'=>'Verbindung unterbrochen nach (Sekunden)','minimum'=>120,'maximum'=>900],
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
