<?php
require_once __DIR__.'/../libs/ReceiverLogic.php';
require_once __DIR__.'/../libs/Tile.php';
function ensure($ok,$msg){if(!$ok)throw new RuntimeException($msg);}
$now=1800000000;
$s=jvhDefault($now);
$yellow=jvhTile($s,$now,180);
ensure(str_contains($yellow,'Verbindung unterbrochen')&&str_contains($yellow,'background-color:#f3d893'),'Unpaired must be yellow');
$s['lastSeen']=$now;$s['rxAt']=$now;$s['rxVerified']=true;$s['armed']=$s['audio']=$s['storage']=$s['pushOK']=$s['journalOK']=true;
$green=jvhTile($s,$now,180);
ensure(str_contains($green,'Keine Störung')&&str_contains($green,'background-color:#9de1ba'),'Healthy green');
ensure(!str_contains($green,'animation:jvhHeatAlarm'),'Green steady');
$s['alarm']=true;
$red=jvhTile($s,$now,180);
ensure(str_contains($red,'>Störung<')&&str_contains($red,'animation:jvhHeatAlarm'),'Alarm red pulsing');
ensure(str_contains($red,'background:#f9d5d0')&&str_contains($red,'background:#ec9992')&&str_contains($red,'1.6s ease-in-out infinite'),'Exact gate pulse palette');
ensure(str_contains($red,'color:#080808')&&str_contains($red,'prefers-reduced-motion'),'Gate text and motion accessibility');
for($i=60;$i<=240;$i+=60)jvhObserveLink($s,$now+$i,300);
ensure(jvhTile($s,$now+299,300)===$red,'Not prematurely offline');
jvhObserveLink($s,$now+300,300);
ensure(jvhTile($s,$now+300,300)===$yellow,'Confirmed timeout yellow even after prior alarm');
ensure(jvhTile($s,$now,180,false)===$red,'Local receiver state fault red, not unproven offline');
jvhResetLink($s);$s['linkLatched']=false;
$s['alarm']=false;$s['audio']=false;
ensure(jvhTile($s,$now,300)===$green,'Transient technical fault not red');
for($i=0;$i<=300;$i+=60){$s['rxAt']=$s['lastSeen']=$now+$i;jvhObserveFault($s,$now+$i);}
ensure(jvhTile($s,$now+300,300)===$red,'Persistent technical fault red');
$s['audio']=true;jvhObserveFault($s,$now+300);$s['lastSeen']=$s['rxAt']=$now;
ensure(jvhTile($s,$now,180)===$green,'Recovery green');
ensure(jvhTile($s,$now,180,true,false)===$red,'Local Symcon push unavailable is red, not falsely green');
for($i=60;$i<=300;$i+=60)jvhObserveLink($s,$now+$i,300);
ensure(jvhTile($s,$now+300,300,true,false)===$yellow,'Connection loss overrides local push fault');
ensure(!str_contains($yellow,'animation:jvhHeatAlarm'),'Yellow steady');
echo "PASS: tile state, CSS pulse, offline cutoff, recovery, receiver unavailable and monitoring fault.\n";
