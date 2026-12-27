<?php
// Pure HTML/CSS; the palette and slow pulse match JVGaragentor/JVSchiebetor.
// No JS, network requests, user input, or external assets in the tile.
function jvhTile($s, $now, $timeout, $receiverReady = true, $localPushReady = true, $mono = null) {
    // Connection loss takes precedence over a previously confirmed alarm.
    // The alarm is retained independently, never silently reset by the tile.
    if (jvhOffline($s,$now,$timeout,$mono)||($receiverReady&&!$s['lastSeen'])) {
        $text='Verbindung unterbrochen'; $color='#f3d893'; $extra='box-shadow:0 0 13px #e7ba6166;';
    } elseif (!$receiverReady || $s['alarm'] || jvhFaultConfirmed($s,$now,$mono) || !$localPushReady) {
        $text='Störung'; $color='#efaaa7'; $extra='box-shadow:0 0 13px #dc777788;animation:jvhHeatAlarm 1.6s ease-in-out infinite;';
    } else {
        $text='Keine Störung'; $color='#9de1ba'; $extra='box-shadow:0 0 13px #68bb8b88;';
    }
    return '<style>@keyframes jvhHeatAlarm{0%,100%{background:#f9d5d0;box-shadow:0 0 5px #e9a5a133}50%{background:#ec9992;box-shadow:0 0 15px #dc777799}}'
        .'@media(prefers-reduced-motion:reduce){.jvhHeatTile{animation:none!important}}</style>'
        .'<div class="jvhHeatTile" role="status" style="box-sizing:border-box;width:100%;min-height:84px;'
        .'height:100%;display:flex;align-items:center;justify-content:center;text-align:center;'
        .'border-radius:6px;padding:12px;font:600 18px/1.3 Arial,Helvetica,sans-serif;'
        .'color:#080808;background-color:'.$color.';'.$extra.'">'.$text.'</div>';
}
