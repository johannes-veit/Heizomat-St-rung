<?php
require __DIR__.'/../libs/ReceiverLogic.php';
function ck($v,$msg){if(!$v)throw new RuntimeException($msg);}
function incoming($p,$key,$now){
    $b=base64_encode(json_encode($p,JSON_UNESCAPED_SLASHES));
    return jvhDecode(json_encode(['p'=>$b,'sig'=>hash_hmac('sha256',$b,$key)]),$key,$now);
}
$key=str_repeat('a',64);$now=1798000060;
$p=['v'=>1,'device'=>'heizomat','fw'=>'0.2.5-RC2','boot'=>'0123456789abcdef','seq'=>1,'ts'=>$now,'armed'=>1,'alarm'=>1,'candidate'=>0,'audio'=>1,'storage'=>1,'push_ok'=>1,'journal_ok'=>1,'alarms'=>1,'last_alarm'=>$now,'push_count'=>0];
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
