--TEST--
Forced axis ticks off the step grid keep their own decimals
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

$c = (new FastChart\LineChart(400, 300))
    ->setSeries([1, 2, 3])
    ->setCategoryLabels(['a', 'b', 'c'])
    ->setYAxisRange(0.5, 4.5, 1);
echo implode(' ', array_diff(array_keys(texts($c)), ['a', 'b', 'c'])), "\n";

?>
--EXPECT--
0.5 1.5 2.5 3.5 4.5
