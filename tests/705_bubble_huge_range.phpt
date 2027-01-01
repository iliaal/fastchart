--TEST--
BubbleChart keeps the data range when its width overflows a double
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

$t = texts((new FastChart\BubbleChart(600, 400))->setPoints([[-1e308, 1, 1], [1e308, 2, 1]]));
echo isset($t['-1.2e+308'], $t['1.2e+308']) ? "range kept" : implode(' ', array_keys($t)), "\n";

/* No room to pad these, on either side. */
$t = texts((new FastChart\BubbleChart(600, 400))->setPoints([[1, -1.7e308, 1], [2, 1.7e308, 1]]));
echo isset($t['-1.7e+308'], $t['1.7e+308']) ? "range kept" : implode(' ', array_keys($t)), "\n";

?>
--EXPECT--
range kept
range kept
