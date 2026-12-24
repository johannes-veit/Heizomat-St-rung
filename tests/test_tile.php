<?php
require_once __DIR__.'/../libs/ReceiverLogic.php';
require_once __DIR__.'/../libs/Tile.php';
function ensure($ok,$msg){if(!$ok)throw new RuntimeException($msg);}
$now=1800000000;
$s=jvhDefault($now);
$yellow=jvhTile($s,$now,180);
ensure(str_contains($yellow,'Verbindung unterbrochen'),'Unpaired must be yellow');
$s['lastSeen']=$now;$s['armed']=$s['audio']=$s['storage']=$s['pushOK']=$s['journalOK']=true;
$green=jvhTile($s,$now,180);
ensure(str_contains($green,'Keine Störung')&&str_contains($green,'background-color:#218743'),'Healthy green');
ensure(!str_contains($green,'animation:jvhHeatAlarm'),'Green steady');
$s['alarm']=true;
$red=jvhTile($s,$now,180);
ensure(str_contains($red,'>Störung<')&&str_contains($red,'animation:jvhHeatAlarm'),'Alarm red pulsing');
ensure(jvhTile($s,$now+179,180)===$red,'Not prematurely offline');
ensure(jvhTile($s,$now+180,180)===$yellow,'Timeout yellow even after prior alarm');
ensure(jvhTile($s,$now,180,false)===$yellow,'Unavailable receiver yellow');
$s['alarm']=false;$s['audio']=false;
ensure(jvhTile($s,$now,180)===$red,'Monitoring fault not green');
$s['audio']=true;
ensure(jvhTile($s,$now,180)===$green,'Recovery green');
echo "PASS: tile state, CSS pulse, offline cutoff, recovery, receiver unavailable and monitoring fault.\n";
