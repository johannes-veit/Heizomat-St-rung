<?php
require __DIR__.'/../libs/ReceiverLogic.php';
function ck($v,$msg){if(!$v)throw new RuntimeException($msg);}
function incoming($p,$key,$now){
    $b=base64_encode(json_encode($p,JSON_UNESCAPED_SLASHES));
    return jvhDecode(json_encode(['p'=>$b,'sig'=>hash_hmac('sha256',$b,$key)]),$key,$now);
}
$key=str_repeat('a',64);
$n=(new DateTimeImmutable('2026-12-27 04:45:00',new DateTimeZone('Europe/Berlin')))->getTimestamp();
function baseFrame($t) {
    return ['v'=>1,'device'=>'heizomat','fw'=>'0.2.5-RC4','boot'=>'0123456789abcdef','seq'=>0,'ts'=>$t,'armed'=>1,'alarm'=>0,'candidate'=>0,'audio'=>1,'storage'=>1,'push_ok'=>1,'journal_ok'=>1,'alarms'=>0,'last_alarm'=>0,'push_count'=>0];
}
function receive(&$s,&$p,$wall,$mono,$over=[], $quiet=false,$eventQuiet=false) {
    global $key;
    $p=array_replace($p,['seq'=>$p['seq']+1,'ts'=>$wall],$over);
    $r=incoming($p,$key,$wall);
    ck($r!==null,'valid HMAC frame');
    ck(jvhApply($s,$r,$wall,300,$mono,$quiet,$eventQuiet)==='new','new valid receipt');
    return $r;
}
function observe(&$s,$wall,$mono,$secs,$timeout=300) {
    for($i=10;$i<=$secs;$i+=10)jvhObserveLink($s,$wall+$i,$timeout,$mono+$i);
}
$s=jvhDefault($n);$p=baseFrame($n);$m=10000;
$r=receive($s,$p,$n,$m);
ck(jvhApply($s,$r,$n+5,300,$m+5)==='duplicate'&&$s['rxMono']===$m,'duplicate no heartbeat refresh');
ck(incoming($p,$key,$n+181)===null,'expired');
ck(jvhDecode('{"p":"abc","sig":"'.str_repeat('f',64).'"}',$key,$n)===null,'tampered');
$old=$p;receive($s,$p,$n+60,$m+60,['boot'=>'fedcba9876543210','seq'=>1]);
$old['seq']=999;$old['ts']=$n+61;
ck(jvhApply($s,incoming($old,$key,$n+61),$n+61,300,$m+61)==='stale','retired boot denied');
echo "PASS: HMAC, expiry, duplicate, retired boot.\n";

// EXACT watchdog behavior: no timeout-only alert, no accelerated counting.
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m);
ck(jvhNextPush($s,$n+300,300,$m+300)===null,'age alone is not enough');
for($i=0;$i<100;$i++)jvhObserveLink($s,$n+300,300,$m+300);
ck($s['linkChecks']===1&&jvhNextPush($s,$n+300,300,$m+300)===null,'repeated ticks at same instant count once');
observe($s,$n+300,$m+300,230);
ck($s['linkChecks']===4&&jvhNextPush($s,$n+530,300,$m+530)===null,'four separated observations not enough');
jvhObserveLink($s,$n+540,300,$m+540);
ck(jvhNextPush($s,$n+540,300,$m+540)['kind']==='offline','five real observations after a stall');
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m);
observe($s,$n,$m,290);
ck(!jvhOffline($s,$n+299,300,$m+299),'no push below five minutes');
ck(!jvhOffline($s,$n+9999,300,$m+299),'forward NTP not offline');
ck(!jvhOffline($s,$n-9999,300,$m+299),'backward NTP not offline');
jvhObserveLink($s,$n+300,300,$m+300);
ck(jvhOffline($s,$n+300,120,$m+300),'hard minimum 300, even old setting');
ck(!jvhOffline($s,$n+300,360,$m+300),'existing 360 seconds preserved');
observe($s,$n+300,$m+300,60,360);
ck(jvhOffline($s,$n+360,360,$m+360),'configured 360s reached');
$job=jvhReserve($s,$n+360,360,$m+360);
ck($job['kind']==='offline'&&jvhCanSend($s,$job,$n+360,360,$m+360),'verified outage eligible');
ck(str_contains(jvhEvidence($s,$job,$n+360,360,$m+360),'5 Pruefungen'),'evidence includes five tests');
receive($s,$p,$n+361,$m+361);
ck($s['linkChecks']===0&&!$s['linkLatched']&&!$s['offlineSent']&&$s['retryAt']===0,'valid reception cancels every outage test/reservation');
ck(!jvhCanSend($s,$job,$n+361,360,$m+361)&&!jvhComplete($s,$job,true,$n+362,360,$m+362),'recovery cancels unsent/stale completion');
observe($s,$n+361,$m+361,300);
$job=jvhReserve($s,$n+661,300,$m+661);
ck(jvhComplete($s,$job,true,$n+661,300,$m+661),'send one offline push');
observe($s,$n+661,$m+661,600);
ck(jvhNextPush($s,$n+1261,300,$m+1261)===null,'one push per outage');
receive($s,$p,$n+1262,$m+1262);
ck(jvhNextPush($s,$n+1262,300,$m+1262)===null,'restored no retrospective alert');
ck(jvhNormalizeReception($s,10)&&!$s['rxVerified']&&!jvhFresh($s,$n+1263,10),'clock reset grants grace, cannot send cached alarm');
observe($s,$n+1263,10,290);
ck(!jvhOffline($s,$n+1553,300,300),'restart grace less than five minutes');
jvhObserveLink($s,$n+1563,300,310);
ck(jvhOffline($s,$n+1563,300,310),'restart full proof');
echo "PASS: five timed observations, configurable threshold, clock jumps, no duplicates, recovery and restart.\n";

// 24-hour deterministic jitter, loss and restoration before threshold.
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m);
$next=60;mt_srand(7);
for($i=10;$i<=86400;$i+=10){
    if($i===$next){receive($s,$p,$n+$i,$m+$i);$next=$i+10*mt_rand(6,29);}
    jvhObserveLink($s,$n+$i,300,$m+$i);
    ck(jvhNextPush($s,$n+$i,300,$m+$i)===null,'24-hour intermittent loss does not trigger alert at '.$i);
}
echo "PASS: 24-hour intermittent heartbeat gaps of 60-290s.\n";

// Transient technical bits: only the same persistent impairment with 5 min
// of samples qualifies. Delayed or missing telemetry is not a technical proof.
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m);
receive($s,$p,$n+60,$m+60,['push_ok'=>0]);
ck(jvhNextPush($s,$n+60,300,$m+60)===null,'single push_ok failure is not an alarm');
receive($s,$p,$n+120,$m+120,['push_ok'=>1]);
ck($s['faultSamples']===0&&jvhNextPush($s,$n+120,300,$m+120)===null,'recovered push service silent');
for($i=180;$i<=420;$i+=60){
    receive($s,$p,$n+$i,$m+$i,['audio'=>0]);
    ck(jvhNextPush($s,$n+$i,300,$m+$i)===null,'technical issue not yet present 300s');
}
receive($s,$p,$n+480,$m+480,['audio'=>0]);
$job=jvhReserve($s,$n+480,300,$m+480);
ck($job['kind']==='fault'&&str_contains($job['text'],'Mikrofon'),'persistent confirmed microphone fault');
receive($s,$p,$n+481,$m+481,['audio'=>1]);
ck(!jvhCanSend($s,$job,$n+481,300,$m+481)&&!jvhComplete($s,$job,true,$n+481,300,$m+481),'recovery cancels technical warning');
receive($s,$p,$n+540,$m+540,['audio'=>0]);
receive($s,$p,$n+600,$m+600,['audio'=>1,'storage'=>0]);
ck($s['faultSamples']===1,'different fault starts independent qualification');
receive($s,$p,$n+900,$m+900,['storage'=>0]);
ck($s['faultSamples']===1&&jvhNextPush($s,$n+900,300,$m+900)===null,'missing telemetry resets technical proof');
receive($s,$p,$n+960,$m+960,['storage'=>1,'alarms'=>5,'last_alarm'=>$n+900]);
receive($s,$p,$n+1020,$m+1020,['alarms'=>0,'last_alarm'=>0]);
ck($s['journalReset']&&$s['journalOK']&&!jvhFault($s),'historic counter reset not a permanent technical fault');
ck(jvhNextPush($s,$n+1020,300,$m+1020)===null,'historic alarm counter remains diagnostic only');
echo "PASS: transient and persistent faults, changing flags, missing snapshots, historical journal reset.\n";

// Genuine Stack-confirmed alarms remain immediate and retain push cadence
// while they are actively confirmed by fresh signed snapshots.
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m,['alarm'=>1,'alarms'=>1,'last_alarm'=>$n]);
$expected=[0,5,10,40,70,100,130,160,190,220,280,340];
foreach($expected as $min){
    $t=$n+$min*60;$mono=$m+$min*60;
    if($min>0)receive($s,$p,$t,$mono);
    $job=jvhReserve($s,$t,300,$mono);ck($job['kind']==='alarm','scheduled active alarm');
    ck(jvhComplete($s,$job,true,$t,300,$mono),'alarm push accepted');
    ck((jvhNextPush($s,$t+1,300,$mono+1)['kind']??'none')!=='alarm','not repeated');
}
$t=$n+340*60;$mono=$m+340*60;
ck(jvhNextPush($s,$t+3600,300,$mono+3600)===null,'no repeated push on cached old alarm without fresh heartbeat');
receive($s,$p,$t+3600,$mono+3600,['alarm'=>0,'alarms'=>2,'last_alarm'=>$t+3500]);
ck(jvhNextPush($s,$t+3600,300,$mono+3600)===null,'resolved alarm no nachmeldung');
receive($s,$p,$t+3660,$mono+3660,['alarm'=>1,'alarms'=>3,'last_alarm'=>$t+3660]);
$job=jvhReserve($s,$t+3660,300,$mono+3660);
receive($s,$p,$t+3661,$mono+3661,['alarm'=>0]);
ck(!jvhCanSend($s,$job,$t+3661,300,$mono+3661),'pending alarm canceled if actually resolved');
echo "PASS: genuine alarms, cadence, stale-state suppression, no retrospective push.\n";

// Quiet window local times, overnight, recovery and persistent offline.
ck(!jvhQuietAt($n-1,'04:45','05:30')&&jvhQuietAt($n,'04:45','05:30'),'quiet start');
ck(jvhQuietAt($n+2699,'04:45','05:30')&&!jvhQuietAt($n+2700,'04:45','05:30'),'quiet end');
ck(jvhQuietAt($n,'22:00','06:00')&&!jvhQuietAt($n,'06:00','22:00'),'overnight');
ck(!jvhQuietAt($n,'04:45','04:45')&&!jvhQuietAt($n,'25:00','06:00')&&!jvhQuietAt($n,'04:45','05:30',false),'invalid/disabled fail open');
$summer=(new DateTimeImmutable('2026-07-01 05:02:00',new DateTimeZone('Europe/Berlin')))->getTimestamp();
ck(jvhQuietAt($summer,'04:45','05:30'),'DST time');
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m);
observe($s,$n,$m,2700);
ck(jvhNextPush($s,$n+2699,300,$m+2699,true)===null,'quiet no push');
ck(jvhObserveQuietPolicy($s,$n+2700,$m+2700,'04:45','05:30'),'quiet overlap found even without a quiet tick');
ck(jvhOffline($s,$n+2700,300,$m+2700)&&jvhNextPush($s,$n+2700,300,$m+2700,false)===null,'persistent outage after quiet stays silent');
receive($s,$p,$n+2700,$m+2700);
ck(jvhNextPush($s,$n+2700,300,$m+2700,false)===null,'recovery no delayed offline push');
receive($s,$p,$n+2701,$m+2701,['alarm'=>1,'alarms'=>1,'last_alarm'=>$n+2701]);
$job=jvhReserve($s,$n+2701,300,$m+2701);
ck(!jvhCanSend($s,$job,$n+2701,300,$m+2701,true),'quiet starts between reservation and send');
ck(jvhCancel($s,$job)&&$s['count']===0,'cancel does not consume alarm');
$s=jvhDefault($n);$p=baseFrame($n);
receive($s,$p,$n,$m,['alarm'=>1,'alarms'=>1,'last_alarm'=>$n],true,true);
ck(jvhNextPush($s,$n,300,$m,true)===null,'quiet confirmed alarm remains silent');
receive($s,$p,$n+2699,$m+2699,[],true,true);
receive($s,$p,$n+2700,$m+2700,[],false,false);
ck(jvhNextPush($s,$n+2700,300,$m+2700,false)===null,'fresh continuing alarm after quiet stays silent');
receive($s,$p,$n+2700,$m+2700,['alarm'=>0]);
ck(jvhNextPush($s,$n+2700,300,$m+2700,false)===null,'completed quiet alarm silent');
// Overnight window: missing heartbeat before end, confirmation after end.
$end=(new DateTimeImmutable('2026-12-27 06:00:00',new DateTimeZone('Europe/Berlin')))->getTimestamp();
$s=jvhDefault($end-180);$p=baseFrame($end-180);
receive($s,$p,$end-180,$m);
observe($s,$end-180,$m,300);
jvhObserveQuietPolicy($s,$end+120,$m+300,'22:00','06:00');
ck($s['offlineQuiet']&&jvhOffline($s,$end+120,300,$m+300)&&jvhNextPush($s,$end+120,300,$m+300)===null,'late confirmation never replays quiet outage');
receive($s,$p,$end+121,$m+301);
observe($s,$end+121,$m+301,300);
jvhObserveQuietPolicy($s,$end+421,$m+601,'22:00','06:00');
ck(!$s['offlineQuiet']&&jvhNextPush($s,$end+421,300,$m+601)['kind']==='offline','genuine new outage after recovery sends');
// Delayed signed alarm from quiet versus new counter after quiet.
$s=jvhDefault($end-60);$p=baseFrame($end-60);
receive($s,$p,$end+10,$m,['alarm'=>1,'alarms'=>1,'last_alarm'=>$end-30],false,true);
ck(jvhNextPush($s,$end+10,300,$m)===null,'delayed quiet alarm never sends');
receive($s,$p,$end+11,$m+1,['alarm'=>0]);
receive($s,$p,$end+12,$m+2,['alarm'=>1,'alarms'=>2,'last_alarm'=>$end+12]);
ck(jvhNextPush($s,$end+12,300,$m+2)['kind']==='alarm','new alarm after recovery sends');
// Technical fault begins quietly, remains active beyond qualification.
$s=jvhDefault($end-120);$p=baseFrame($end-120);
for($i=0;$i<=360;$i+=60){
    receive($s,$p,$end-120+$i,$m+$i,['audio'=>0]);
    jvhObserveQuietPolicy($s,$end-120+$i,$m+$i,'22:00','06:00');
}
ck($s['faultQuiet']&&jvhFaultConfirmed($s,$end+240,$m+360)&&jvhNextPush($s,$end+240,300,$m+360)===null,'quiet technical fault stays silent');
receive($s,$p,$end+241,$m+361,['audio'=>1]);
for($i=0;$i<=360;$i+=60){
    receive($s,$p,$end+242+$i,$m+362+$i,['audio'=>0]);
    jvhObserveQuietPolicy($s,$end+242+$i,$m+362+$i,'22:00','06:00');
}
ck(!$s['faultQuiet']&&jvhNextPush($s,$end+602,300,$m+722)['kind']==='fault','new technical fault after recovery sends');
ck(!jvhQuietBetween($end,$end+59,'22:00','06:00')&&jvhQuietBetween($end-1,$end,'22:00','06:00'),'exact half-open boundary');
echo "PASS: quiet intervals, no replay, genuine new events, delayed qualification and technical faults.\n";

// A confirmed outage remains an outage despite an arbitrary later watchdog gap.
// This was the direct Build 7 mismatch between yellow tile and automatic push.
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m);observe($s,$n,$m,300);
ck(jvhOffline($s,$n+300,300,$m+300),'latch confirmed');
jvhObserveLink($s,$n+2700,300,$m+2700);
ck(jvhDisplayOffline($s,$n+2700,300,$m+2700)&&jvhNextPush($s,$n+2700,300,$m+2700)['kind']==='offline','one canonical offline condition after stall');
$job=jvhReserve($s,$n+2700,300,$m+2700);
ck(jvhComplete($s,$job,false,$n+2700,300,$m+2700),'failed offline recorded');
ck(jvhNextPush($s,$n+2701,300,$m+2701)===null,'same failed kind retries bounded');
receive($s,$p,$n+2702,$m+2702);
ck(!jvhDisplayOffline($s,$n+2702,300,$m+2702)&&jvhNextPush($s,$n+2702,300,$m+2702)===null,'fresh receipt clears both paths');
$s=jvhDefault($n);$p=baseFrame($n);receive($s,$p,$n,$m);
receive($s,$p,$n-600,$m+60,['boot'=>'fedcba9876543210','seq'=>1]);
ck($s['boot']==='fedcba9876543210'&&$s['ts']===$n-600,'large proven receiver clock rollback permits authenticated new boot');
echo "PASS: canonical offline, late watchdog, bounded retry, large clock rollback recovery.\n";

// A historical alarm timestamp after a clock rollback must not invalidate
// a fresh signed snapshot. Its envelope still has the unchanged 180 s limit.
$s=jvhDefault($n);$p=baseFrame($n);
receive($s,$p,$n,$m,['alarms'=>1,'last_alarm'=>$n+3600]);
ck($s['lastSeen']===$n&&$s['lastAlarm']===$n+3600,'historical timestamp not freshness');
ck(incoming($p,$key,$n+181)===null,'expiry unchanged');
// Alternating failed alarm and technical push attempts cannot defeat the
// independent 60-second retry cooldown for either category.
jvhPushResult($s,['kind'=>'alarm'],false,$n);
jvhPushResult($s,['kind'=>'fault'],false,$n+10);
ck(!jvhRetryReady($s,'alarm',$n+11)&&!jvhRetryReady($s,'fault',$n+11),'independent retry limits');
ck(jvhRetryReady($s,'alarm',$n+60)&&!jvhRetryReady($s,'fault',$n+60),'independent expiry');
echo "PASS: historical alarm time rollback and independent retries.\n";

// Diagnostics must distinguish failures without changing the authentication gate.
$p=baseFrame($n);$p['seq']=1;$b=base64_encode(json_encode($p));$sig=hash_hmac('sha256',$b,$key);$body=json_encode(['p'=>$b,'sig'=>$sig]);
$why=null;
ck(jvhDecode($body,$key,$n,$why)!==null&&$why==='OK','accepted reason');
ck(jvhDecode($body,str_repeat('b',64),$n,$why)===null&&str_contains($why,'HMAC'),'wrong key distinguished');
ck(jvhDecode($body,$key,$n+3600,$why)===null&&str_contains($why,'-3600 s'),'signed clock delta');
ck(jvhDecode($body,str_repeat('b',64),$n+3600,$why)===null&&!str_contains($why,'3600'),'unverified clock never logged');
ck(jvhDecode('{}',$key,$n,$why)===null&&str_contains($why,'Envelope'),'invalid envelope distinguished');
ck(jvhDecode($body,'',$n,$why)===null&&str_contains($why,'Empfaenger-Schluessel'),'bad configured key distinguished');
echo "PASS: local authentication rejection diagnostics; HTTP gate unchanged.\n";
