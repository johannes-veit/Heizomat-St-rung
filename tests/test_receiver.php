<?php
require __DIR__.'/../libs/ReceiverLogic.php';
function ck($v,$msg){if(!$v)throw new RuntimeException($msg);}
function incoming($p,$key,$now){
    $b=base64_encode(json_encode($p,JSON_UNESCAPED_SLASHES));
    return jvhDecode(json_encode(['p'=>$b,'sig'=>hash_hmac('sha256',$b,$key)]),$key,$now);
}
$key=str_repeat('a',64);$now=1798000060;
$p=['v'=>1,'device'=>'heizomat','fw'=>'0.2.5-RC3','boot'=>'0123456789abcdef','seq'=>1,'ts'=>$now,'armed'=>1,'alarm'=>1,'candidate'=>0,'audio'=>1,'storage'=>1,'push_ok'=>1,'journal_ok'=>1,'alarms'=>1,'last_alarm'=>$now,'push_count'=>0];
$s=jvhDefault($now);$r=incoming($p,$key,$now);ck($r!==null,'valid HMAC');
ck(jvhApply($s,$r,$now)==='new','new alarm');ck(jvhApply($s,$r,$now+5)==='duplicate'&&$s['lastSeen']===$now,'duplicate does not extend heartbeat');
ck(incoming($p,$key,$now+181)===null,'expired');ck(jvhDecode('{"p":"abc","sig":"'.str_repeat('f',64).'"}',$key,$now)===null,'tampered');
$t=$now;$expected=[0,5,10,40,70,100,130,160,190,220,280,340];
foreach($expected as $min){$t=$now+$min*60;$job=jvhNextPush($s,$t,180);ck($job['kind']==='alarm','scheduled');jvhPushResult($s,$job,true,$t);ck((jvhNextPush($s,$t+1,180)['kind']??'none')!=='alarm','not repeated');}
$p['seq']=2;$p['ts']=$t;$p['alarm']=0;$p['alarms']=3;$p['last_alarm']=$t;
$r=incoming($p,$key,$t);ck(jvhApply($s,$r,$t)==='new','recovery');ck(!$s['alarm']&&$s['count']===0&&$s['missed']===2,'offline history');
ck(jvhNextPush($s,$t,180)['kind']==='missed','missed notice');
$p['boot']='fedcba9876543210';$p['seq']=1;$p['ts']=$t+1;
ck(jvhApply($s,incoming($p,$key,$t+1),$t+1)==='new','new boot');
$p['boot']='0123456789abcdef';$p['seq']=999;$p['ts']=$t+2;
ck(jvhApply($s,incoming($p,$key,$t+2),$t+2)==='stale','retired boot denied');
ck(jvhOffline($s,$t+181,180),'loss detected');
echo "PASS: real PHP receiver HMAC, replay, schedule, missed alarms, reboot and offline.\n";
// A delayed but newly authenticated frame proves connectivity at reception.
// Keep snapshot time separately; duplicates cannot refresh reception.
$n=1800000000;
$p=['v'=>1,'device'=>'heizomat','fw'=>'0.2.5-RC3','boot'=>'0123456789abcdef','seq'=>1,'ts'=>$n,'armed'=>1,'alarm'=>0,'candidate'=>0,'audio'=>1,'storage'=>1,'push_ok'=>1,'journal_ok'=>1,'alarms'=>0,'last_alarm'=>0,'push_count'=>0];
$s=jvhDefault($n);
ck(jvhApply($s,incoming($p,$key,$n+179),$n+179)==='new','delayed frame');
ck($s['lastSeen']===$n&&$s['rxAt']===$n+179&&!jvhOffline($s,$n+180,180),'delayed valid frame restores connection at receipt');
$s['offlineSent']=true;$p['seq']=2;$p['ts']=$n+1;
ck(jvhApply($s,incoming($p,$key,$n+181),$n+181)==='new'&&!$s['offlineSent'],'new authenticated sequence resets offline episode');
$p['seq']=3;$p['ts']=$n+182;
ck(jvhApply($s,incoming($p,$key,$n+182),$n+182)==='new'&&!$s['offlineSent'],'fresh frame restores online');
$p['seq']=4;$p['ts']=$n+183;$p['alarm']=1;$p['alarms']=1;$p['last_alarm']=$n+183;
jvhApply($s,incoming($p,$key,$n+183),$n+183);
$job=jvhReserve($s,$n+183,180);ck($job['kind']==='alarm','reserve first alarm');
$p['seq']=5;$p['ts']=$n+184;$p['alarm']=0;
jvhApply($s,incoming($p,$key,$n+184),$n+184);
ck($s['missed']===1,'short confirmed alarm retains unsent notification');
$p['seq']=6;$p['ts']=$n+185;$p['alarm']=1;$p['alarms']=2;$p['last_alarm']=$n+185;
jvhApply($s,incoming($p,$key,$n+185),$n+185);
ck(!jvhComplete($s,$job,true,$n+186,180)&&$s['count']===0,'stale completion cannot mark new alarm sent');
$job=jvhReserve($s,$n+186,180);
$p['seq']=7;$p['ts']=$n+187;
jvhApply($s,incoming($p,$key,$n+187),$n+187);
ck(jvhComplete($s,$job,true,$n+188,180)&&$s['count']===1,'heartbeat while push runs preserves completion');
$p['seq']=8;$p['ts']=$n+189;$p['alarm']=0;
jvhApply($s,incoming($p,$key,$n+189),$n+189);
$job=jvhReserve($s,$n+189,180);ck($job['kind']==='missed','reserve missed incident');
$s['missed']+=2;
ck(jvhComplete($s,$job,true,$n+190,180)&&$s['missed']===2,'new missed events survive external call');
// Recovery during outage alert: an old alert must not suppress the next outage.
$s['missed']=0;
$job=jvhReserve($s,$n+369,180);ck($job['kind']==='offline','reserve offline');
$p['seq']=9;$p['ts']=$n+370;
jvhApply($s,incoming($p,$key,$n+370),$n+370);
ck(!jvhComplete($s,$job,true,$n+371,180)&&!$s['offlineSent'],'recovery during offline push');
echo "PASS: independent snapshot and reception clocks, offline deduplication, short incident, concurrent receiver/push and new incident isolation.\n";
// Subsequent NTP correction in same boot, newer authenticated sequence
// accepted; high-water timestamp for cross-boot replay prevention retained.
$p['seq']=10;$p['ts']=$n+360;
ck(jvhApply($s,incoming($p,$key,$n+371),$n+371)==='new','newer sequence within time window after clock correction');
ck($s['ts']===$n+370&&$s['lastSeen']===$n+360,'retains replay watermark and conservative freshness');
$p['seq']=11;$p['ts']=$n+372;$p['audio']=0;
jvhApply($s,incoming($p,$key,$n+372),$n+372);
$job=jvhReserve($s,$n+372,180);ck($job['kind']==='fault','fault reservation');
$p['seq']=12;$p['ts']=$n+373;$p['audio']=1;
jvhApply($s,incoming($p,$key,$n+373),$n+373);
$p['seq']=13;$p['ts']=$n+374;$p['audio']=0;
jvhApply($s,incoming($p,$key,$n+374),$n+374);
ck(!jvhComplete($s,$job,true,$n+375,180)&&!$s['faultSent'],'old fault completion cannot silence new fault');
// An old offline alert cannot acknowledge a distinct subsequent outage.
$p['seq']=14;$p['ts']=$n+376;$p['audio']=1;
jvhApply($s,incoming($p,$key,$n+376),$n+376);
$job=jvhReserve($s,$n+556,180);ck($job['kind']==='offline','first outage');
$p['seq']=15;$p['ts']=$n+557;
jvhApply($s,incoming($p,$key,$n+557),$n+557);
ck(!jvhComplete($s,$job,true,$n+737,180)&&!$s['offlineSent'],'old outage completion must not silence new outage');
$s['alarm']=true;$s['count']=0;$s['due']=$n+99999;$s['retryAt']=$n+99999;
ck(jvhNormalizeClock($s,$n+738)&&$s['retryAt']===$n+798&&$s['due']===$n+738,'bounded retry after clock rollback');
echo "PASS: clock adjustment, independent fault generations and separate outage completion.\n";

// Receive-clock tolerance is independent of wall-clock jumps and sender timestamps.
$n=(new DateTimeImmutable('2026-12-27 04:45:00',new DateTimeZone('Europe/Berlin')))->getTimestamp();
$p=['v'=>1,'device'=>'heizomat','fw'=>'0.2.5-RC4','boot'=>'0123456789abcdef','seq'=>1,'ts'=>$n,'armed'=>1,'alarm'=>0,'candidate'=>0,'audio'=>1,'storage'=>1,'push_ok'=>1,'journal_ok'=>1,'alarms'=>0,'last_alarm'=>0,'push_count'=>0];
$s=jvhDefault($n);$mono=10000;
jvhApply($s,incoming($p,$key,$n),$n,300,$mono);
ck(!jvhOffline($s,$n+5000,300,$mono+299),'forward wall correction not offline');
ck(!jvhOffline($s,$n-5000,300,$mono+299),'backward wall correction not offline');
ck(jvhOffline($s,$n-5000,300,$mono+300),'exact 300 seconds continuous silence');
ck(!jvhOffline($s,$n+359,360,$mono+359)&&jvhOffline($s,$n+360,360,$mono+360),'configured 360 second boundary');
ck(jvhApply($s,incoming($p,$key,$n+60),$n+60,300,$mono+60)==='duplicate'&&$s['rxMono']===$mono,'duplicates never reset timer');
$p['seq']=2;$p['ts']=$n+280;
jvhApply($s,incoming($p,$key,$n+280),$n+280,300,$mono+280);
ck(!jvhOffline($s,$n+500,300,$mono+500)&&$s['lastGapSeconds']===280,'recovery within tolerance; diagnostic gap');
$job=jvhReserve($s,$n+580,300,$mono+580);
ck($job['kind']==='offline'&&jvhCanSend($s,$job,$n+580,300,$mono+580),'real outage eligible');
$p['seq']=3;$p['ts']=$n+581;
jvhApply($s,incoming($p,$key,$n+581),$n+581,300,$mono+581);
ck(!jvhCanSend($s,$job,$n+581,300,$mono+581)&&$s['retryAt']===0,'recovery cancels unsent offline job');
ck(jvhNormalizeReception($s,10)&&!jvhOffline($s,$n+6000,300,10),'monotonic reset gets bounded grace');
ck(!jvhNormalizeReception($s,11)&&jvhOffline($s,$n+6000,300,310),'grace is not repeatedly extended');

// Configurable daily window: start inclusive, end exclusive, midnight and DST.
ck(!jvhQuietAt($n-1,'04:45','05:30')&&jvhQuietAt($n,'04:45','05:30'),'quiet start');
ck(jvhQuietAt($n+2699,'04:45','05:30')&&!jvhQuietAt($n+2700,'04:45','05:30'),'quiet end');
ck(jvhQuietAt($n,'22:00','06:00')&&!jvhQuietAt($n,'06:00','22:00'),'overnight window');
ck(!jvhQuietAt($n,'04:45','04:45')&&!jvhQuietAt($n,'25:00','06:00')&&!jvhQuietAt($n,'04:45','05:30',false),'invalid/equal/disabled fail open');
$summer=(new DateTimeImmutable('2026-07-01 05:02:00',new DateTimeZone('Europe/Berlin')))->getTimestamp();
ck(jvhQuietAt($summer,'04:45','05:30'),'summer time local');
$s=jvhDefault($n);$p['seq']=1;$p['ts']=$n;$p['alarm']=0;$p['alarms']=0;$p['last_alarm']=0;
jvhApply($s,incoming($p,$key,$n),$n,300,1000,true,false);
ck(jvhNextPush($s,$n+600,300,1600,true)===null,'offline silent in quiet');
ck(jvhNextPush($s,$n+2700,300,3700,false)['kind']==='offline','persistent offline eligible after quiet');
$p['seq']=2;$p['ts']=$n+1000;
jvhApply($s,incoming($p,$key,$n+1000),$n+1000,300,2000,true,false);
$p['seq']=3;$p['ts']=$n+2699;
jvhApply($s,incoming($p,$key,$n+2699),$n+2699,300,3699,true,false);
ck(jvhNextPush($s,$n+2700,300,3700,false)===null,'recovered offline not sent after quiet');
$p['seq']=4;$p['ts']=$n+2700;$p['alarm']=1;$p['alarms']=1;$p['last_alarm']=$n+2700;
jvhApply($s,incoming($p,$key,$n+2700),$n+2700,300,3700,false,false);
$job=jvhReserve($s,$n+2700,300,3700,false);
ck($job['kind']==='alarm'&&!jvhCanSend($s,$job,$n+2700,300,3700,true),'quiet boundary cancels reserved alarm');
ck(jvhCancel($s,$job)&&$s['count']===0,'cancel does not consume push interval');
$s=jvhDefault($n);$p['seq']=1;$p['ts']=$n;$p['alarm']=1;$p['alarms']=1;$p['last_alarm']=$n;
jvhApply($s,incoming($p,$key,$n),$n,300,1000,true,true);
ck(jvhNextPush($s,$n+600,300,1600,true)===null,'real alarm quiet');
ck(jvhNextPush($s,$n+2700,300,3700,false)['kind']==='alarm','persistent alarm after quiet');
$p['seq']=2;$p['ts']=$n+2699;$p['alarm']=0;
jvhApply($s,incoming($p,$key,$n+2699),$n+2699,300,3699,true,true);
ck(jvhNextPush($s,$n+2700,300,3700,false)===null&&$s['missed']===0,'quiet-only resolved alarm no retrospective push');
echo "PASS: monotonic tolerance, recovery, configurable quiet hours, persistent and resolved events.\n";

// A notification pending before the quiet interval must not be replayed
// merely because it recovered during the interval.
$s=jvhDefault($n);$p['seq']=1;$p['ts']=$n-1;$p['alarm']=1;$p['alarms']=1;$p['last_alarm']=$n-1;
jvhApply($s,incoming($p,$key,$n-1),$n-1,300,999,false,false);
$s['missed']=2;
ck(jvhObserveQuiet($s)&&$s['missed']===0&&$s['alarmQuiet'],'quiet cancels stale retrospective notifications');
$p['seq']=2;$p['ts']=$n+2699;$p['alarm']=0;
jvhApply($s,incoming($p,$key,$n+2699),$n+2699,300,3699,true,false);
ck(jvhNextPush($s,$n+2700,300,3700,false)===null,'alarm from before quiet resolved inside quiet is not pushed afterwards');
echo "PASS: quiet does not accumulate retrospective notifications.\n";
