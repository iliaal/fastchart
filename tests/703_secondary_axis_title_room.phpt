--TEST--
A secondary axis title does not overlap wide right-axis labels
--EXTENSIONS--
fastchart
--FILE--
<?php

/* [text => [x, y, font-size, anchor]] of a native-text SVG. */
function texts(FastChart\Chart $c): array {
    $svg = $c->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->renderSvg();
    preg_match_all('~<text x="([^"]+)" y="([^"]+)"[^>]*?font-size="([^"]+)"(?:[^>]*?text-anchor="(\w+)")?[^>]*>([^<]*)</text>~', $svg, $m, PREG_SET_ORDER);
    $out = [];
    foreach ($m as $t) $out[$t[5]] = [(float)$t[1], (float)$t[2], (float)$t[3], $t[4]];
    return $out;
}

function chart(array $right, bool $title): FastChart\LineChart {
    $c = (new FastChart\LineChart(600, 400))
        ->setSeries([['data' => [10, 20, 30]], ['data' => $right, 'axis' => 'right']])
        ->setSecondaryYAxis(true);
    return $title ? $c->setSecondaryYAxisTitle('RIGHT') : $c;
}
$wide = [1000000, 1400000, 1200000];
$moved = texts(chart($wide, false))['1400000'][0] - texts(chart($wide, true))['1400000'][0];
echo "wide labels make room: ", $moved >= 15 ? "yes" : "no ($moved)", "\n";
$narrow = [1, 2, 3];
echo "narrow labels stay: ",
    texts(chart($narrow, false))['3.0'][0] === texts(chart($narrow, true))['3.0'][0] ? "yes" : "no", "\n";

?>
--EXPECT--
wide labels make room: yes
narrow labels stay: yes
