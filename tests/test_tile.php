<?php
require_once __DIR__.'/../libs/ReceiverLogic.php';
require_once __DIR__.'/../libs/Tile.php';
function ensure($ok,$msg){if(!$ok)throw new RuntimeException($msg);}
$now=1800000000;
$s=jvhDefault($now);
$yellow=jvhTile($s,$now,180);
ensure(str_contains($yellow,'Verbindung unterbrochen')&&str_contains($yellow,'background-color:#f3d893'),'Unpaired must be yellow');
$s['lastSeen']=$now;$s['armed']=$s['audio']=$s['storage']=$s['pushOK']=$s['journalOK']=true;
$green=jvhTile($s,$now,180);
ensure(str_contains($green,'Keine Störung')&&str_contains($green,'background-color:#9de1ba'),'Healthy green');
ensure(!str_contains($green,'animation:jvhHeatAlarm'),'Green steady');
$s['alarm']=true;
$red=jvhTile($s,$now,180);
ensure(str_contains($red,'>Störung<')&&str_contains($red,'animation:jvhHeatAlarm'),'Alarm red pulsing');
ensure(str_contains($red,'background:#f9d5d0')&&str_contains($red,'background:#ec9992')&&str_contains($red,'1.6s ease-in-out infinite'),'Exact gate pulse palette');
ensure(str_contains($red,'color:#080808')&&str_contains($red,'prefers-reduced-motion'),'Gate text and motion accessibility');
ensure(jvhTile($s,$now+179,180)===$red,'Not prematurely offline');
ensure(jvhTile($s,$now+180,180)===$yellow,'Timeout yellow even after prior alarm');
ensure(jvhTile($s,$now,180,false)===$yellow,'Unavailable receiver yellow');
$s['alarm']=false;$s['audio']=false;
ensure(jvhTile($s,$now,180)===$red,'Monitoring fault not green');
$s['audio']=true;
ensure(jvhTile($s,$now,180)===$green,'Recovery green');
ensure(jvhTile($s,$now,180,true,false)===$red,'Local Symcon push unavailable is red, not falsely green');
ensure(jvhTile($s,$now+180,180,true,false)===$yellow,'Connection loss overrides local push fault');
ensure(!str_contains($yellow,'animation:jvhHeatAlarm'),'Yellow steady');
echo "PASS: tile state, CSS pulse, offline cutoff, recovery, receiver unavailable and monitoring fault.\n";
