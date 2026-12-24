<?php
// Pure, static HTML/CSS. No client-side JS or external assets.
function jvhTile($s, $now, $timeout, $receiverReady = true) {
    // A confirmed fault never turns green merely because communication stopped.
    // The requested third state represents any unavailable/unreliable link.
    if (!$receiverReady || !$s['lastSeen'] || jvhOffline($s,$now,$timeout)) {
        $text='Verbindung unterbrochen'; $color='#d9a400'; $animation='';
    } elseif ($s['alarm'] || jvhFault($s)) {
        $text='Störung'; $color='#c82020'; $animation='animation:jvhHeatAlarm 1.6s ease-in-out infinite;';
    } else {
        $text='Keine Störung'; $color='#218743'; $animation='';
    }
    return '<style>@keyframes jvhHeatAlarm{0%,100%{background-color:#a80f18}50%{background-color:#ee4444}}'
        .'@media(prefers-reduced-motion:reduce){.jvhHeatTile{animation:none!important}}</style>'
        .'<div class="jvhHeatTile" role="status" style="box-sizing:border-box;width:100%;min-height:84px;'
        .'height:100%;display:flex;align-items:center;justify-content:center;text-align:center;'
        .'border-radius:8px;padding:12px;font-size:18px;font-weight:600;line-height:1.3;'
        .'color:'.($color==='#d9a400'?'#222':'#fff').';background-color:'.$color.';'.$animation.'">'.$text.'</div>';
}
