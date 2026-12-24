<?php
// Pure protocol and state logic; included verbatim in the Symcon receiver.
function jvhDefault($now) {
    return ['schema'=>1,'boot'=>'','seq'=>0,'ts'=>0,'sig'=>'','retired'=>[],
            'lastSeen'=>0,'created'=>$now,'counter'=>0,'lastAlarm'=>0,
            'alarm'=>false,'armed'=>false,'audio'=>false,'candidate'=>false,'storage'=>false,'pushOK'=>false,'journalOK'=>false,
            'journalReset'=>false,'fw'=>'','remotePushCount'=>0,'count'=>0,'due'=>0,'missed'=>0,
            'offlineSent'=>false,'faultSent'=>false,'retryAt'=>0,'pushResult'=>'Noch keine Nachricht'];
}
function jvhDecode($body,$secret,$now) {
    if (!is_string($body)||strlen($body)>2048||!preg_match('/^[a-f0-9]{64}$/D',$secret)) return null;
    $e=json_decode($body,true);
    if (!is_array($e)||count($e)!==2||!isset($e['p'],$e['sig'])||!is_string($e['p'])||!is_string($e['sig'])||
        strlen($e['p'])>700||!preg_match('/^[a-f0-9]{64}$/D',$e['sig'])) return null;
    if (!hash_equals(hash_hmac('sha256',$e['p'],$secret),$e['sig'])) return null;
    $raw=base64_decode($e['p'],true);
    if ($raw===false||strlen($raw)>512||base64_encode($raw)!==$e['p'])return null;
    $p=json_decode($raw,true);
    if (!is_array($p)||count($p)!==16||($p['v']??null)!==1||($p['device']??'')!=='heizomat'||
        !is_string($p['boot']??null)||!preg_match('/^[a-f0-9]{16}$/D',$p['boot'])||
        !is_string($p['fw']??null)||!preg_match('/^[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}(?:-RC[0-9]{1,3})?$/D',$p['fw']))return null;
    foreach (['seq','ts','alarms','last_alarm','push_count'] as $k)
        if (!isset($p[$k])||!is_int($p[$k])||$p[$k]<0||$p[$k]>4294967295)return null;
    foreach (['armed','alarm','candidate','audio','storage','push_ok','journal_ok'] as $k)
        if (!isset($p[$k])||!is_int($p[$k])||($p[$k]!==0&&$p[$k]!==1))return null;
    if (!$p['seq']||abs($now-$p['ts'])>180||($p['alarm']&&!$p['armed'])||($p['alarm']&&$p['candidate'])||
        ($p['last_alarm']&&$p['last_alarm']>$p['ts']+180))return null;
    return ['frame'=>$p,'sig'=>$e['sig'],'ack'=>hash_hmac('sha256','ack:'.$e['sig'],$secret)];
}
// Returns new, duplicate or stale. Duplicate is ACKed but cannot refresh heartbeat.
function jvhApply(&$s,$decoded,$now) {
    $p=$decoded['frame'];$sig=$decoded['sig'];
    if ($s['boot']===$p['boot']) {
        if ($p['seq']===$s['seq']&&hash_equals($s['sig'],$sig))return 'duplicate';
        if ($p['seq']<=$s['seq']||$p['ts']<$s['ts'])return 'stale';
    } else {
        if (in_array($p['boot'],$s['retired'],true)||($s['boot']!==''&&$p['ts']<=$s['ts']))return 'stale';
        if ($s['boot']!=='') {
            $s['retired'][]=$s['boot'];
            // 64 retired boots within the 3-minute replay window is unrealistic;
            // keep history bounded for long service.
            if (count($s['retired'])>64)array_shift($s['retired']);
        }
    }
    $first=$s['lastSeen']===0;$oldAlarm=$s['alarm'];
    $increase=$first?0:max(0,$p['alarms']-$s['counter']);
    $counterReset=!$first&&$p['alarms']<$s['counter'];
    $newAlarm=(bool)$p['alarm'];
    if ($increase>0) $s['missed']=min(1000000,$s['missed']+max(0,$increase-($newAlarm?1:0)));
    if ($newAlarm&&(!$oldAlarm||$increase>0)) {$s['count']=0;$s['due']=$now;$s['retryAt']=0;}
    elseif (!$newAlarm) {$s['count']=0;$s['due']=0;}
    $s['boot']=$p['boot'];$s['seq']=$p['seq'];$s['ts']=$p['ts'];$s['sig']=$sig;$s['lastSeen']=$now;
    $s['counter']=$p['alarms'];$s['lastAlarm']=$p['last_alarm'];$s['alarm']=$newAlarm;$s['armed']=(bool)$p['armed'];
    $s['audio']=(bool)$p['audio'];$s['candidate']=(bool)$p['candidate'];$s['storage']=(bool)$p['storage'];
    $s['pushOK']=(bool)$p['push_ok'];$s['journalOK']=(bool)$p['journal_ok']&&!$counterReset;
    $s['journalReset']=$s['journalReset']||$counterReset;
    $s['journalOK']=$s['journalOK']&&!$s['journalReset'];
    $s['fw']=$p['fw'];$s['remotePushCount']=$p['push_count'];
    $s['offlineSent']=false;
    if ($s['armed']&&$s['audio']&&$s['storage']&&$s['pushOK']&&$s['journalOK'])$s['faultSent']=false;
    return 'new';
}
function jvhOffline($s,$now,$timeout) {
    // Don't report connection loss before the first successful pairing.
    return $s['lastSeen']>0&&($now<$s['lastSeen']||$now-$s['lastSeen']>=$timeout);
}
function jvhFault($s) {return !$s['armed']||!$s['audio']||!$s['storage']||!$s['pushOK']||!$s['journalOK'];}
function jvhInterval($n) {return $n<3?300:($n<10?1800:3600);}
function jvhNextPush($s,$now,$timeout) {
    if (!$s['lastSeen']||$now<$s['retryAt'])return null;
    $offline=jvhOffline($s,$now,$timeout);
    if ($s['alarm']&&$now>=$s['due'])return ['kind'=>'alarm','title'=>'HEIZOMAT STOERUNG','text'=>$offline?'Letzter bestaetigter Zustand: STOERUNG. Lebenszeichen fehlen; Anlage vor Ort pruefen.':'Heizomat-Stoerung erkannt bzw. noch nicht zurueckgesetzt.'];
    if ($offline&&!$s['offlineSent'])return ['kind'=>'offline','title'=>'HEIZOMAT OFFLINE','text'=>'Keine aktuellen Lebenszeichen. M5Stack, Strom, Internet oder Symcon Connect pruefen.'];
    if ($s['missed']>0&&!$offline)return ['kind'=>'missed','title'=>'HEIZOMAT NACHMELDUNG','text'=>$s['missed'].' weitere Stoerung(en) seit dem letzten empfangenen Zustand. Anlage pruefen.'];
    if (!$offline&&jvhFault($s)&&!$s['faultSent'])return ['kind'=>'fault','title'=>'HEIZOMAT UEBERWACHUNG','text'=>'Ueberwachung beeintraechtigt (Scharfschaltung, Mikrofon, Speicher, Pushover oder Symcon-Journal).'];
    return null;
}
function jvhPushResult(&$s,$job,$ok,$now) {
    if (!$ok){$s['retryAt']=$now+60;$s['pushResult']='Versand nicht bestaetigt; Wiederholung in 60 s';return;}
    $s['retryAt']=0;$s['pushResult']='Symcon hat Push-Auftrag angenommen';
    if ($job['kind']==='alarm') {
        $s['count']=min(4294967295,$s['count']+1);$s['due']=$now+jvhInterval($s['count']);
    } elseif ($job['kind']==='offline')$s['offlineSent']=true;
    elseif ($job['kind']==='missed')$s['missed']=0;
    elseif ($job['kind']==='fault')$s['faultSent']=true;
}
function jvhStatus($s,$now,$timeout) {
    if (!$s['lastSeen'])return 'WARTE AUF ERSTES LEBENSZEICHEN';
    if (jvhOffline($s,$now,$timeout))return $s['alarm']?'OFFLINE - letzter Zustand STOERUNG':'OFFLINE - aktueller Zustand unbekannt';
    if ($s['alarm'])return 'HEIZOMAT STOERUNG';
    if (jvhFault($s))return 'UEBERWACHUNG BEEINTRAECHTIGT';
    if ($s['candidate'])return 'VERDACHT - Ton wird geprueft';
    return 'KEIN BESTAETIGTER STOERUNGSTON';
}
