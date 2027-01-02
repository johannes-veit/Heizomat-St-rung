<?php
// Pure protocol and state logic; included verbatim in the Symcon receiver.
function jvhDefault($now) {
    return ['schema'=>1,'boot'=>'','seq'=>0,'ts'=>0,'sig'=>'','retired'=>[],
            'lastSeen'=>0,'created'=>$now,'counter'=>0,'lastAlarm'=>0,
            'alarm'=>false,'armed'=>false,'audio'=>false,'candidate'=>false,'storage'=>false,'pushOK'=>false,'journalOK'=>false,
            'journalReset'=>false,'fw'=>'','remotePushCount'=>0,'count'=>0,'due'=>0,'missed'=>0,
            'offlineSent'=>false,'faultSent'=>false,'offlineQuiet'=>false,'faultQuiet'=>false,'faultStartWall'=>0,'retryAt'=>0,'pushResult'=>'Noch keine Nachricht',
            'faultGeneration'=>0,'pushError'=>false,'rxAt'=>0,'rxMono'=>0,
            'lastGapSeconds'=>0,'lastGapAt'=>0,'maxGapSeconds'=>0,'retryKind'=>'','alarmQuiet'=>false,
            'linkChecks'=>0,'linkFirst'=>0,'linkLast'=>0,'linkLatched'=>false,'rxVerified'=>false,
            'faultMask'=>0,'faultFirst'=>0,'faultLast'=>0,'faultSampleAt'=>0,'faultSamples'=>0,
            'lastPushKind'=>'','lastPushAt'=>0,'lastPushEvidence'=>'',
            'logicVersion'=>10,'retryAlarmAt'=>0,'retryOfflineAt'=>0,'retryFaultAt'=>0,'lastAttemptAt'=>0,'lastAttemptKind'=>'','lastAttemptResult'=>'',
            'lastWatchdogAt'=>0,'lastWatchdogMono'=>0,'maxWatchdogGap'=>0];
}
function jvhDecode($body,$secret,$now,&$reason=null) {
    // Detailed rejection reason is LOCAL only; the HTTP response stays generic.
    // Never log a body, signature, key or unverified payload values.
    $reason='Empfaenger-Schluessel ungueltig';
    if (!preg_match('/^[a-f0-9]{64}$/D',$secret))return null;
    $reason='Request-Body fehlt oder zu gross';
    if (!is_string($body)||strlen($body)>2048)return null;
    $e=json_decode($body,true);
    $reason='JSON-Envelope oder Signaturformat ungueltig';
    if (!is_array($e)||count($e)!==2||!isset($e['p'],$e['sig'])||!is_string($e['p'])||!is_string($e['sig'])||
        strlen($e['p'])>700||!preg_match('/^[a-f0-9]{64}$/D',$e['sig'])) return null;
    $reason='HMAC-Signatur stimmt nicht ueberein';
    if (!hash_equals(hash_hmac('sha256',$e['p'],$secret),$e['sig'])) return null;
    $reason='Signierter Payload: Base64 ungueltig';
    $raw=base64_decode($e['p'],true);
    if ($raw===false||strlen($raw)>512||base64_encode($raw)!==$e['p'])return null;
    $reason='Signierter Payload: Schema/Geraet/Firmware/Boot ungueltig';
    $p=json_decode($raw,true);
    if (!is_array($p)||count($p)!==16||($p['v']??null)!==1||($p['device']??'')!=='heizomat'||
        !is_string($p['boot']??null)||!preg_match('/^[a-f0-9]{16}$/D',$p['boot'])||
        !is_string($p['fw']??null)||!preg_match('/^[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}(?:-RC[0-9]{1,3})?$/D',$p['fw']))return null;
    foreach (['seq','ts','alarms','last_alarm','push_count'] as $k) {
        $reason='Signierter Payload: Zahlenfeld '.$k.' ungueltig';
        if (!isset($p[$k])||!is_int($p[$k])||$p[$k]<0||$p[$k]>4294967295)return null;
    }
    foreach (['armed','alarm','candidate','audio','storage','push_ok','journal_ok'] as $k) {
        $reason='Signierter Payload: Statusfeld '.$k.' ungueltig';
        if (!isset($p[$k])||!is_int($p[$k])||($p[$k]!==0&&$p[$k]!==1))return null;
    }
    $reason='Signierter Payload: Sequenz, Zeit oder Alarmstatus ungueltig';
    if (!$p['seq']||!$p['ts']||($p['alarm']&&!$p['armed'])||($p['alarm']&&$p['candidate']))return null;
    if(abs($now-$p['ts'])>180){
        // HMAC already verified: only now disclose a bounded signed clock offset locally.
        $reason='Signierter Zeitstempel ausserhalb 180 s; Stack minus Symcon: '.($p['ts']-$now).' s';return null;
    }
    // last_alarm is historical metadata, not the signed snapshot's freshness.
    $reason='OK';
    return ['frame'=>$p,'sig'=>$e['sig'],'ack'=>hash_hmac('sha256','ack:'.$e['sig'],$secret)];
}
// Returns new, duplicate or stale. Duplicate is ACKed but cannot refresh heartbeat.
function jvhApply(&$s,$decoded,$now,$timeout=300,$mono=null,$quiet=false,$eventQuiet=false) {
    $p=$decoded['frame'];$sig=$decoded['sig'];
    // A verified large receiver wall-clock rollback can make the old high-water
    // timestamp impossible in the new time domain. Only discard it when it is
    // outside the authentication window; boot history and sequence checks stay.
    $clockRollback=$mono!==null&&$s['rxMono']>0&&$mono>=$s['rxMono']&&$s['rxAt']>0&&
        $s['rxAt']+($mono-$s['rxMono'])-$now>360&&$s['ts']>$now+180;
    $watermark=$clockRollback?0:$s['ts'];
    if ($s['boot']===$p['boot']) {
        if ($p['seq']===$s['seq']&&hash_equals($s['sig'],$sig))return 'duplicate';
        if ($p['seq']<=$s['seq'])return 'stale';
    } else {
        if (in_array($p['boot'],$s['retired'],true)||($s['boot']!==''&&$p['ts']<=$watermark))return 'stale';
        if ($s['boot']!=='') {
            $s['retired'][]=$s['boot'];
            // 64 retired boots within the 3-minute replay window is unrealistic;
            // keep history bounded for long service.
            if (count($s['retired'])>64)array_shift($s['retired']);
        }
    }
    if ($quiet)jvhObserveQuiet($s);
    $first=$s['lastSeen']===0;$oldAlarm=$s['alarm'];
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
        $s['alarmQuiet']=$quiet||$eventQuiet;$s['retryAlarmAt']=0;
    } elseif (!$newAlarm) {$s['count']=0;$s['due']=0;$s['alarmQuiet']=false;$s['retryAlarmAt']=0;}
    else $s['alarmQuiet']=$s['alarmQuiet']||$quiet||$eventQuiet;
    $s['boot']=$p['boot'];$s['seq']=$p['seq'];$s['ts']=max($watermark,$p['ts']);$s['sig']=$sig;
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
    $s['rxAt']=$now;$s['rxMono']=$mono??0;$s['rxVerified']=true;
    $s['offlineSent']=false;$s['offlineQuiet']=false;$s['retryOfflineAt']=0;
    jvhResetLink($s);$s['linkLatched']=false;
    if ($s['retryKind']==='offline') {$s['retryAt']=0;$s['retryKind']='';}
    $s['counter']=$p['alarms'];$s['lastAlarm']=$p['last_alarm'];$s['alarm']=$newAlarm;$s['armed']=(bool)$p['armed'];
    $s['audio']=(bool)$p['audio'];$s['candidate']=(bool)$p['candidate'];$s['storage']=(bool)$p['storage'];
    $s['pushOK']=(bool)$p['push_ok'];$s['journalOK']=(bool)$p['journal_ok'];
    $s['journalReset']=$s['journalReset']||$counterReset;
    $s['fw']=$p['fw'];$s['remotePushCount']=$p['push_count'];
    if(jvhFault($s)&&!$s['faultStartWall'])$s['faultStartWall']=min($now,$p['ts']);
    jvhObserveFault($s,$mono??$now);
    return 'new';
}
function jvhAge($s,$now,$mono=null) {
    if (!$s['lastSeen'])return 0;
    if ($mono!==null&&$s['rxMono']>0) return max(0,$mono-$s['rxMono']);
    return max(0,$now-($s['rxAt']?:$s['lastSeen']));
}
// The device normally sends every 60 s. A watchdog check is an observation
// of missing authenticated heartbeats, not an active ping into the other VLAN.
const JVH_CHECK_INTERVAL=60;
const JVH_CHECK_MAX_GAP=300;
const JVH_REQUIRED_CHECKS=5;
const JVH_MIN_OFFLINE=300;
const JVH_FRESH=120;
function jvhTimeout($timeout) {return max(JVH_MIN_OFFLINE,min(900,$timeout));}
function jvhResetLink(&$s) {
    $changed=$s['linkChecks']!==0||$s['linkFirst']!==0||$s['linkLast']!==0;
    $s['linkChecks']=0;$s['linkFirst']=0;$s['linkLast']=0;
    return $changed;
}
function jvhObserveLink(&$s,$now,$timeout,$mono=null) {
    $t=$mono??$now;
    if (!$s['lastSeen']||jvhAge($s,$now,$mono)<JVH_CHECK_INTERVAL)return jvhResetLink($s);
    if($s['linkLatched'])return false;
    // After shutdown, a large clock step, or a watchdog stall, one sample
    // must not stand in for multiple checks. Restart the observation series.
    if (!$s['linkChecks']||$t<$s['linkLast']||$t-$s['linkLast']>JVH_CHECK_MAX_GAP) {
        $s['linkChecks']=1;$s['linkFirst']=$t;$s['linkLast']=$t;return true;
    }
    if ($t-$s['linkLast']<JVH_CHECK_INTERVAL) {
        if(!$s['linkLatched']&&jvhLinkProof($s,$now,$timeout,$mono)){$s['linkLatched']=true;return true;}
        return false;
    }
    $s['linkChecks']=min(JVH_REQUIRED_CHECKS,$s['linkChecks']+1);
    $s['linkLast']=$t;
    if(jvhLinkProof($s,$now,$timeout,$mono))$s['linkLatched']=true;
    return true;
}
function jvhLinkProof($s,$now,$timeout,$mono=null) {
    $t=$mono??$now;
    return $s['lastSeen']>0&&jvhAge($s,$now,$mono)>=jvhTimeout($timeout)&&
        $s['linkChecks']>=JVH_REQUIRED_CHECKS&&$s['linkLast']-$s['linkFirst']>=(JVH_REQUIRED_CHECKS-1)*JVH_CHECK_INTERVAL&&
        $t>=$s['linkLast']&&$t-$s['linkLast']<=JVH_CHECK_MAX_GAP;
}
function jvhOffline($s,$now,$timeout,$mono=null) {
    // Exactly the same confirmed episode drives the tile, online flag and push.
    // Once confirmed, a delayed watchdog cannot undo a real ongoing outage.
    return $s['lastSeen']>0&&$s['linkLatched']&&jvhAge($s,$now,$mono)>=jvhTimeout($timeout);
}
function jvhDisplayOffline($s,$now,$timeout,$mono=null) {
    return jvhOffline($s,$now,$timeout,$mono);
}
function jvhFresh($s,$now,$mono=null) {
    return $s['rxVerified']&&$s['lastSeen']>0&&jvhAge($s,$now,$mono)+max(0,$s['rxAt']-$s['lastSeen'])<JVH_FRESH&&
        ($mono===null||($s['rxMono']>0&&$mono>=$s['rxMono']));
}
// On migration or monotonic reset (host reboot), grant one full observation
// interval, not an instant false outage. Persist once; normal ticks never reset it.
function jvhNormalizeReception(&$s,$mono) {
    if (!$s['lastSeen']||$mono<=0)return false;
    if ($s['rxMono']>0&&$mono>=$s['rxMono'])return false;
    $s['rxMono']=$mono;$s['rxVerified']=false;
    jvhResetLink($s);$s['linkLatched']=false;
    jvhResetFault($s);
    if ($s['retryKind']==='offline'||$s['retryKind']==='fault') {$s['retryAt']=0;$s['retryKind']='';}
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
// Check the complete incident interval, including a quiet window missed by
// a delayed watchdog or host restart. Check minute boundaries in absolute
// time (DST-safe). Any valid daily window occurs within at most 26 hours.
function jvhQuietBetween($from,$now,$start,$end,$enabled=true) {
    $a=jvhQuietMinutes($start);$b=jvhQuietMinutes($end);
    if(!$enabled||$a===null||$b===null||$a===$b||$from<=0||$from>$now)return false;
    $from=max($from,$now-26*3600);
    if(jvhQuietAt($from,$start,$end,true)||jvhQuietAt($now,$start,$end,true))return true;
    for($t=(intdiv($from,60)+1)*60;$t<$now;$t+=60)
        if(jvhQuietAt($t,$start,$end,true))return true;
    return false;
}
// Quiet is a permanent notification veto for this episode, not a pause.
// Diagnostics and qualification are completely independent of this veto.
function jvhObserveQuietPolicy(&$s,$now,$mono,$start,$end,$enabled=true) {
    $changed=false;
    $overlap=fn($from)=>jvhQuietBetween($from,$now,$start,$end,$enabled);
    if(jvhQuietAt($now,$start,$end,$enabled))$changed=jvhObserveQuiet($s);
    if($s['lastSeen']>0){
        if($s['alarm']&&!$s['alarmQuiet']&&$overlap($s['lastAlarm']?:($s['rxAt']?:$s['lastSeen']))){
            $s['alarmQuiet']=true;$changed=true;
        }
        // The first missing expected heartbeat, not the later confirmed
        // offline threshold, defines the beginning of a connection episode.
        $rx=$s['rxAt']?:$s['lastSeen'];
        $missingAt=min($rx,$now-jvhAge($s,$now,$mono))+JVH_CHECK_INTERVAL;
        if(!$s['offlineQuiet']&&$overlap($missingAt)){
            $s['offlineQuiet']=true;$changed=true;
        }
        if(jvhFault($s)&&!$s['faultQuiet']){
            $t=$mono??$now;
            $faultAt=$s['faultStartWall']?:($s['faultFirst']>0&&$t>=$s['faultFirst']?max(1,$now-($t-$s['faultFirst'])):$rx);
            if($overlap($faultAt)){$s['faultQuiet']=true;$changed=true;}
        }
    }
    foreach(['alarm'=>'alarmQuiet','offline'=>'offlineQuiet','fault'=>'faultQuiet'] as $kind=>$flag){
        if(!$s[$flag])continue;
        $key=jvhRetryKey($kind);
        if($s[$key]!==0){$s[$key]=0;$changed=true;}
        if($s['retryKind']===$kind){$s['retryAt']=0;$s['retryKind']='';$changed=true;}
    }
    return $changed;
}
function jvhFaultBits($s) {
    return (!$s['armed']?1:0)|(!$s['audio']?2:0)|(!$s['storage']?4:0)|(!$s['pushOK']?8:0)|(!$s['journalOK']?16:0);
}
function jvhFault($s) {return jvhFaultBits($s)!==0;}
function jvhResetFault(&$s) {
    $s['faultMask']=0;$s['faultFirst']=0;$s['faultLast']=0;$s['faultSampleAt']=0;$s['faultSamples']=0;
}
function jvhObserveFault(&$s,$t) {
    $bits=jvhFaultBits($s);
    if (!$bits) {
        jvhResetFault($s);$s['faultSent']=false;$s['faultQuiet']=false;$s['faultStartWall']=0;$s['retryFaultAt']=0;
        if ($s['retryKind']==='fault') {$s['retryAt']=0;$s['retryKind']='';}
        return;
    }
    $common=$bits&$s['faultMask'];
    // Count only new signed samples. A gap without data cannot prove a
    // continuously present technical fault; a changing fault must share a bit.
    if (!$common||$t<$s['faultLast']||$t-$s['faultLast']>JVH_FRESH) {
        jvhResetFault($s);
        $s['faultMask']=$bits;$s['faultFirst']=$t;$s['faultLast']=$t;$s['faultSampleAt']=$t;$s['faultSamples']=1;
        $s['faultGeneration']=($s['faultGeneration']+1)%2147483647;
        $s['faultSent']=false;$s['retryFaultAt']=0;
        if ($s['retryKind']==='fault') {$s['retryAt']=0;$s['retryKind']='';}
        return;
    }
    $s['faultMask']=$common;$s['faultLast']=$t;
    if ($t-$s['faultSampleAt']>=50) {
        $s['faultSamples']=min(6,$s['faultSamples']+1);
        $s['faultSampleAt']=$t;
    }
}
function jvhFaultConfirmed($s,$now,$mono=null) {
    return jvhFresh($s,$now,$mono)&&$s['faultSamples']>=5&&
        $s['faultLast']-$s['faultFirst']>=JVH_MIN_OFFLINE&&($s['faultMask']&jvhFaultBits($s))!==0;
}
function jvhFaultText($mask) {
    $r=[];
    foreach ([1=>'nicht scharf',2=>'Mikrofon',4=>'Speicher',8=>'Pushover',16=>'Symcon-Journal'] as $bit=>$name)
        if ($mask&$bit)$r[]=$name;
    return implode(', ',$r);
}
function jvhInterval($n) {return $n<3?300:($n<10?1800:3600);}
function jvhNormalizeClock(&$s,$now) {
    $changed=false;
    // A wall-clock correction must not suppress a reserved retry for hours.
    if ($s['retryAt']>$now+60) {$s['retryAt']=$now+60;$changed=true;}
    foreach(['retryAlarmAt','retryOfflineAt','retryFaultAt'] as $key)if($s[$key]>$now+60){$s[$key]=$now+60;$changed=true;}
    $maxWait=$s['count']?jvhInterval($s['count']):0;
    if ($s['alarm']&&$s['due']>$now+$maxWait) {
        $s['due']=$now+$maxWait;$changed=true;
    }
    return $changed;
}
function jvhRetryKey($kind) {return ['alarm'=>'retryAlarmAt','offline'=>'retryOfflineAt','fault'=>'retryFaultAt'][$kind]??null;}
function jvhRetryReady($s,$kind,$now) {
    // A previous failed technical notification must not block an offline or alarm job.
    $key=jvhRetryKey($kind);
    return ($key===null||$now>=$s[$key])&&($s['retryKind']!==$kind||$now>=$s['retryAt']);
}
function jvhWatchdog(&$s,$now,$mono) {
    if($s['lastWatchdogMono']>0&&$mono>=$s['lastWatchdogMono'])
        $s['maxWatchdogGap']=max($s['maxWatchdogGap'],$mono-$s['lastWatchdogMono']);
    $s['lastWatchdogAt']=$now;$s['lastWatchdogMono']=$mono;
}
function jvhNextPush($s,$now,$timeout,$mono=null,$quiet=false) {
    if ($quiet)return null;
    if (!$s['lastSeen'])return null;
    $offline=jvhOffline($s,$now,$timeout,$mono);
    if ($s['alarm']&&!$s['alarmQuiet']&&jvhFresh($s,$now,$mono)&&$now>=$s['due']&&jvhRetryReady($s,'alarm',$now))return ['kind'=>'alarm','title'=>'HEIZOMAT STOERUNG','text'=>'Heizomat-Stoerung erkannt bzw. noch nicht zurueckgesetzt.'];
    if ($offline&&!$s['offlineSent']&&!$s['offlineQuiet']&&jvhRetryReady($s,'offline',$now))return ['kind'=>'offline','title'=>'HEIZOMAT OFFLINE','text'=>'Seit mindestens '.jvhTimeout($timeout).' s kein neues signiertes Lebenszeichen; '.JVH_REQUIRED_CHECKS.' getrennte Pruefungen fehlgeschlagen. M5Stack, Strom, Internet oder Symcon Connect pruefen.'];
    // Resolved incidents remain in diagnostic counters, never a new push.
    if (!$offline&&jvhFaultConfirmed($s,$now,$mono)&&!$s['faultSent']&&!$s['faultQuiet']&&jvhRetryReady($s,'fault',$now))return ['kind'=>'fault','title'=>'HEIZOMAT UEBERWACHUNG','text'=>'Ueberwachung seit mindestens 5 Minuten beeintraechtigt: '.jvhFaultText($s['faultMask']).'.'];
    return null;
}
function jvhPushResult(&$s,$job,$ok,$now) {
    $key=jvhRetryKey($job['kind']);
    if($key!==null)$s[$key]=$ok?0:$now+60;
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
    $job['lastSeen']=$s['lastSeen'];$job['rxAt']=$s['rxAt'];$job['rxMono']=$s['rxMono'];$job['seq']=$s['seq'];$job['boot']=$s['boot'];$job['faultGeneration']=$s['faultGeneration'];$job['faultMask']=$s['faultMask'];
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
    if ($job['kind']==='offline')return !$s['offlineSent']&&!$s['offlineQuiet']&&jvhSameReception($s,$job)&&jvhOffline($s,$now,$timeout,$mono);
    if ($job['kind']==='alarm')return jvhFresh($s,$now,$mono)&&$s['alarm']&&!$s['alarmQuiet']&&$s['counter']===$job['counter']&&
        $s['lastAlarm']===$job['lastAlarm']&&$s['count']===$job['count']&&$s['due']===$job['due'];
    if ($job['kind']==='fault')return !jvhOffline($s,$now,$timeout,$mono)&&jvhFaultConfirmed($s,$now,$mono)&&
        !$s['faultSent']&&!$s['faultQuiet']&&$s['faultGeneration']===$job['faultGeneration']&&$s['faultMask']===$job['faultMask'];
    return false;
}
function jvhEvidence($s,$job,$now,$timeout,$mono=null) {
    $age=jvhAge($s,$now,$mono);
    if ($job['kind']==='offline')return 'Empfangsluecke '.$age.' s; '.$s['linkChecks'].' Pruefungen ueber '.($s['linkLast']-$s['linkFirst']).' s; Schwelle '.jvhTimeout($timeout).' s';
    if ($job['kind']==='fault')return jvhFaultText($s['faultMask']).'; '.$s['faultSamples'].' signierte Stichproben ueber '.($s['faultLast']-$s['faultFirst']).' s';
    return 'Aktiver, vom Stack bestaetigter Alarm #'.$s['counter'].'; Lebenszeichen '.$age.' s alt';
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
    if (($kind==='offline'&&(!jvhSameReception($s,$job)||(!$ok&&!jvhOffline($s,$now,$timeout,$mono))))||
        ($kind==='fault'&&(!jvhFault($s)||jvhOffline($s,$now,$timeout,$mono)||$s['faultGeneration']!==$job['faultGeneration']||$s['faultMask']!==$job['faultMask']))) {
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
    if (jvhDisplayOffline($s,$now,$timeout,$mono))return $s['alarm']?'OFFLINE - letzter Zustand STOERUNG':'OFFLINE - aktueller Zustand unbekannt';
    if ($s['alarm'])return 'HEIZOMAT STOERUNG';
    if (jvhFaultConfirmed($s,$now,$mono))return 'UEBERWACHUNG BEEINTRAECHTIGT';
    if (jvhFault($s))return 'TECHNISCHER STATUS WIRD GEPRUEFT';
    if ($s['linkChecks'])return 'LEBENSZEICHEN UEBERFAELLIG - PRUEFUNG LAEUFT';
    if ($s['candidate'])return 'VERDACHT - Ton wird geprueft';
    return 'KEIN BESTAETIGTER STOERUNGSTON';
}
