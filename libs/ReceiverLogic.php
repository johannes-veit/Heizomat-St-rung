<?php
// Pure protocol and state logic; included verbatim in the Symcon receiver.
function jvhDefault($now) {
    return ['schema'=>1,'boot'=>'','seq'=>0,'ts'=>0,'sig'=>'','retired'=>[],
            'lastSeen'=>0,'created'=>$now,'counter'=>0,'lastAlarm'=>0,
            'alarm'=>false,'armed'=>false,'audio'=>false,'candidate'=>false,'storage'=>false,'pushOK'=>false,'journalOK'=>false,
            'journalReset'=>false,'fw'=>'','remotePushCount'=>0,'count'=>0,'due'=>0,'missed'=>0,
            'offlineSent'=>false,'faultSent'=>false,'retryAt'=>0,'pushResult'=>'Noch keine Nachricht',
            'faultGeneration'=>0,'pushError'=>false,'rxAt'=>0,'rxMono'=>0,
            'lastGapSeconds'=>0,'lastGapAt'=>0,'maxGapSeconds'=>0,'retryKind'=>'','alarmQuiet'=>false];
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
    if (!$p['seq']||!$p['ts']||abs($now-$p['ts'])>180||($p['alarm']&&!$p['armed'])||($p['alarm']&&$p['candidate'])||
        ($p['last_alarm']&&$p['last_alarm']>$p['ts']+180))return null;
    return ['frame'=>$p,'sig'=>$e['sig'],'ack'=>hash_hmac('sha256','ack:'.$e['sig'],$secret)];
}
// Returns new, duplicate or stale. Duplicate is ACKed but cannot refresh heartbeat.
function jvhApply(&$s,$decoded,$now,$timeout=300,$mono=null,$quiet=false,$eventQuiet=false) {
    $p=$decoded['frame'];$sig=$decoded['sig'];
    if ($s['boot']===$p['boot']) {
        if ($p['seq']===$s['seq']&&hash_equals($s['sig'],$sig))return 'duplicate';
        if ($p['seq']<=$s['seq'])return 'stale';
    } else {
        if (in_array($p['boot'],$s['retired'],true)||($s['boot']!==''&&$p['ts']<=$s['ts']))return 'stale';
        if ($s['boot']!=='') {
            $s['retired'][]=$s['boot'];
            // 64 retired boots within the 3-minute replay window is unrealistic;
            // keep history bounded for long service.
            if (count($s['retired'])>64)array_shift($s['retired']);
        }
    }
    if ($quiet)jvhObserveQuiet($s);
    $first=$s['lastSeen']===0;$oldAlarm=$s['alarm'];$oldFault=jvhFault($s);
    $increase=$first?0:max(0,$p['alarms']-$s['counter']);
    $counterReset=!$first&&$p['alarms']<$s['counter'];
    $newAlarm=(bool)$p['alarm'];
    if ($increase>0&&!$quiet&&!$eventQuiet) $s['missed']=min(1000000,$s['missed']+max(0,$increase-($newAlarm?1:0)));
    // A confirmed incident can end between two watchdog ticks or while the
    // external push service is unavailable. Never silently lose its first push.
    if ($oldAlarm&&!$quiet&&!$s['alarmQuiet']&&$s['count']===0&&(!$newAlarm||$increase>0))
        $s['missed']=min(1000000,$s['missed']+1);
    if ($newAlarm&&(!$oldAlarm||$increase>0)) {
        $s['count']=0;$s['due']=$now;$s['retryAt']=0;$s['retryKind']='';
        $s['alarmQuiet']=$quiet;
    } elseif (!$newAlarm) {$s['count']=0;$s['due']=0;$s['alarmQuiet']=false;}
    else $s['alarmQuiet']=$quiet;
    $s['boot']=$p['boot'];$s['seq']=$p['seq'];$s['ts']=max($s['ts'],$p['ts']);$s['sig']=$sig;
    // Keep signed snapshot time for diagnostics/replay. Connectivity measures
    // a separate, local arrival clock. Only a new authenticated sequence resets it.
    if (!$first) {
        $gap=jvhAge($s,$now,$mono);
        if ($gap>=90) {
            $s['lastGapSeconds']=$gap;$s['lastGapAt']=$now;
            $s['maxGapSeconds']=max($s['maxGapSeconds'],$gap);
        }
    }
    $s['lastSeen']=min($now,$p['ts']);
    $s['rxAt']=$now;$s['rxMono']=$mono??0;
    $s['offlineSent']=false;
    if ($s['retryKind']==='offline') {$s['retryAt']=0;$s['retryKind']='';}
    $s['counter']=$p['alarms'];$s['lastAlarm']=$p['last_alarm'];$s['alarm']=$newAlarm;$s['armed']=(bool)$p['armed'];
    $s['audio']=(bool)$p['audio'];$s['candidate']=(bool)$p['candidate'];$s['storage']=(bool)$p['storage'];
    $s['pushOK']=(bool)$p['push_ok'];$s['journalOK']=(bool)$p['journal_ok']&&!$counterReset;
    $s['journalReset']=$s['journalReset']||$counterReset;
    $s['journalOK']=$s['journalOK']&&!$s['journalReset'];
    $s['fw']=$p['fw'];$s['remotePushCount']=$p['push_count'];
    if (!jvhFault($s))$s['faultSent']=false;
    elseif ($first||!$oldFault) {
        $s['faultGeneration']=($s['faultGeneration']+1)%2147483647;
        $s['faultSent']=false;
    }
    return 'new';
}
function jvhAge($s,$now,$mono=null) {
    if (!$s['lastSeen'])return 0;
    if ($mono!==null&&$s['rxMono']>0) return max(0,$mono-$s['rxMono']);
    return max(0,$now-($s['rxAt']?:$s['lastSeen']));
}
function jvhOffline($s,$now,$timeout,$mono=null) {
    return $s['lastSeen']>0&&jvhAge($s,$now,$mono)>=$timeout;
}
// On migration or monotonic reset (host reboot), grant one full observation
// interval, not an instant false outage. Persist once; normal ticks never reset it.
function jvhNormalizeReception(&$s,$mono) {
    if (!$s['lastSeen']||$mono<=0)return false;
    if ($s['rxMono']>0&&$mono>=$s['rxMono'])return false;
    $s['rxMono']=$mono;
    if ($s['retryKind']==='offline') {$s['retryAt']=0;$s['retryKind']='';}
    return true;
}
// Quiet hours are not a delivery queue for resolved incidents. Keep the
// source event counter and last alarm for diagnostics, but do not replay a
// missed/cleared alarm solely because a quiet interval has ended.
function jvhObserveQuiet(&$s) {
    $changed=false;
    if ($s['missed']>0) {$s['missed']=0;$changed=true;}
    if ($s['alarm']&&!$s['alarmQuiet']) {$s['alarmQuiet']=true;$changed=true;}
    if ($s['retryKind']==='missed') {$s['retryAt']=0;$s['retryKind']='';$changed=true;}
    return $changed;
}
function jvhQuietMinutes($value) {
    if (!is_string($value)||!preg_match('/^(?:[01][0-9]|2[0-3]):[0-5][0-9]$/D',$value))return null;
    return (int)substr($value,0,2)*60+(int)substr($value,3,2);
}
function jvhQuietAt($now,$start,$end,$enabled=true) {
    if (!$enabled)return false;
    $a=jvhQuietMinutes($start);$b=jvhQuietMinutes($end);
    // Invalid/equal endpoints fail open; never mute all day accidentally.
    if ($a===null||$b===null||$a===$b)return false;
    $local=(new DateTimeImmutable('@'.$now))->setTimezone(new DateTimeZone('Europe/Berlin'));
    $m=(int)$local->format('G')*60+(int)$local->format('i');
    return $a<$b?($m>=$a&&$m<$b):($m>=$a||$m<$b);
}
function jvhFault($s) {return !$s['armed']||!$s['audio']||!$s['storage']||!$s['pushOK']||!$s['journalOK'];}
function jvhInterval($n) {return $n<3?300:($n<10?1800:3600);}
function jvhNormalizeClock(&$s,$now) {
    $changed=false;
    // A wall-clock correction must not suppress a reserved retry for hours.
    if ($s['retryAt']>$now+60) {$s['retryAt']=$now+60;$changed=true;}
    $maxWait=$s['count']?jvhInterval($s['count']):0;
    if ($s['alarm']&&$s['due']>$now+$maxWait) {
        $s['due']=$now+$maxWait;$changed=true;
    }
    return $changed;
}
function jvhNextPush($s,$now,$timeout,$mono=null,$quiet=false) {
    if ($quiet)return null;
    if (!$s['lastSeen']||$now<$s['retryAt'])return null;
    $offline=jvhOffline($s,$now,$timeout,$mono);
    if ($s['alarm']&&$now>=$s['due'])return ['kind'=>'alarm','title'=>'HEIZOMAT STOERUNG','text'=>$offline?'Letzter bestaetigter Zustand: STOERUNG. Lebenszeichen fehlen; Anlage vor Ort pruefen.':'Heizomat-Stoerung erkannt bzw. noch nicht zurueckgesetzt.'];
    if ($offline&&!$s['offlineSent'])return ['kind'=>'offline','title'=>'HEIZOMAT OFFLINE','text'=>'Keine aktuellen Lebenszeichen. M5Stack, Strom, Internet oder Symcon Connect pruefen.'];
    if ($s['missed']>0&&!$offline)return ['kind'=>'missed','title'=>'HEIZOMAT NACHMELDUNG','text'=>$s['missed'].' weitere Stoerung(en) seit dem letzten empfangenen Zustand. Anlage pruefen.'];
    if (!$offline&&jvhFault($s)&&!$s['faultSent'])return ['kind'=>'fault','title'=>'HEIZOMAT UEBERWACHUNG','text'=>'Ueberwachung beeintraechtigt (Scharfschaltung, Mikrofon, Speicher, Pushover oder Symcon-Journal).'];
    return null;
}
function jvhPushResult(&$s,$job,$ok,$now) {
    if (!$ok){$s['pushError']=true;$s['retryAt']=$now+60;$s['retryKind']=$job['kind'];$s['pushResult']='Versand nicht bestaetigt; Wiederholung in 60 s';return;}
    $s['pushError']=false;$s['retryAt']=0;$s['retryKind']='';$s['pushResult']='Symcon hat Push-Auftrag angenommen';
    if ($job['kind']==='alarm') {
        $s['count']=min(4294967295,$s['count']+1);$s['due']=$now+jvhInterval($s['count']);
    } elseif ($job['kind']==='offline')$s['offlineSent']=true;
    elseif ($job['kind']==='missed')$s['missed']=0;
    elseif ($job['kind']==='fault')$s['faultSent']=true;
}
// A push can be slow. Its result must only affect the reservation it was
// created for, never a new alarm or a cleared incident received in the meantime.
function jvhReserve(&$s,$now,$timeout,$mono=null,$quiet=false) {
    $job=jvhNextPush($s,$now,$timeout,$mono,$quiet);
    if ($job===null)return null;
    $job['reservedAt']=$now+60;
    $job['counter']=$s['counter'];$job['lastAlarm']=$s['lastAlarm'];
    $job['count']=$s['count'];$job['due']=$s['due'];$job['missed']=$s['missed'];
    $job['lastSeen']=$s['lastSeen'];$job['rxAt']=$s['rxAt'];$job['rxMono']=$s['rxMono'];$job['seq']=$s['seq'];$job['boot']=$s['boot'];$job['faultGeneration']=$s['faultGeneration'];
    $s['retryAt']=$job['reservedAt'];$s['retryKind']=$job['kind'];
    return $job;
}
function jvhSameReception($s,$job) {
    return $s['lastSeen']===$job['lastSeen']&&$s['rxAt']===$job['rxAt']&&
        $s['rxMono']===$job['rxMono']&&$s['seq']===$job['seq']&&$s['boot']===$job['boot'];
}
// Re-check after releasing the receiver lock and resolving the destination.
// A fresh heartbeat or the start of quiet hours cancels an unsent job.
function jvhCanSend($s,$job,$now,$timeout,$mono=null,$quiet=false) {
    if ($quiet||$s['retryAt']!==$job['reservedAt']||$s['retryKind']!==$job['kind'])return false;
    if ($job['kind']==='offline')return !$s['offlineSent']&&jvhSameReception($s,$job)&&jvhOffline($s,$now,$timeout,$mono);
    if ($job['kind']==='alarm')return $s['alarm']&&$s['counter']===$job['counter']&&
        $s['lastAlarm']===$job['lastAlarm']&&$s['count']===$job['count']&&$s['due']===$job['due'];
    if ($job['kind']==='fault')return !jvhOffline($s,$now,$timeout,$mono)&&jvhFault($s)&&
        !$s['faultSent']&&$s['faultGeneration']===$job['faultGeneration'];
    return $job['kind']==='missed'&&$s['missed']>0;
}
function jvhCancel(&$s,$job) {
    if ($s['retryAt']!==$job['reservedAt']||$s['retryKind']!==$job['kind'])return false;
    $s['retryAt']=0;$s['retryKind']='';return true;
}
function jvhComplete(&$s,$job,$ok,$now,$timeout,$mono=null) {
    // The state lock is reacquired after sending. Heartbeats may have updated
    // this state meanwhile; discard results that refer to a superseded incident.
    if ($s['retryAt']!==$job['reservedAt']||$s['retryKind']!==$job['kind'])return false;
    $kind=$job['kind'];
    if ($kind==='alarm' && (!$s['alarm']||$s['counter']!==$job['counter']||
        $s['lastAlarm']!==$job['lastAlarm']||$s['count']!==$job['count']||$s['due']!==$job['due'])) {
        $s['retryAt']=0;$s['retryKind']='';return false;
    }
    if (($kind==='offline'&&(!jvhOffline($s,$now,$timeout,$mono)||!jvhSameReception($s,$job)))||
        ($kind==='fault'&&(!jvhFault($s)||jvhOffline($s,$now,$timeout,$mono)||$s['faultGeneration']!==$job['faultGeneration']))) {
        $s['retryAt']=0;$s['retryKind']='';return false;
    }
    if ($kind==='missed'&&$ok) {
        // Preserve additional missed incidents received while the push ran.
        $s['missed']=max(0,$s['missed']-$job['missed']);
        $s['pushError']=false;$s['retryAt']=0;$s['retryKind']='';$s['pushResult']='Symcon hat Push-Auftrag angenommen';
    } else jvhPushResult($s,$job,$ok,$now);
    return true;
}
function jvhStatus($s,$now,$timeout,$mono=null) {
    if (!$s['lastSeen'])return 'WARTE AUF ERSTES LEBENSZEICHEN';
    if (jvhOffline($s,$now,$timeout,$mono))return $s['alarm']?'OFFLINE - letzter Zustand STOERUNG':'OFFLINE - aktueller Zustand unbekannt';
    if ($s['alarm'])return 'HEIZOMAT STOERUNG';
    if (jvhFault($s))return 'UEBERWACHUNG BEEINTRAECHTIGT';
    if ($s['candidate'])return 'VERDACHT - Ton wird geprueft';
    return 'KEIN BESTAETIGTER STOERUNGSTON';
}
