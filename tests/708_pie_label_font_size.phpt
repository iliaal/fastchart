--TEST--
Pie slice labels use the label font size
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

$pie = (new FastChart\PieChart(600, 400))->setSlices(['a' => 1, 'b' => 3]);
$default = texts($pie)['25%'][2];
$large = texts($pie->setLabelFont(null, 30))['25%'][2];
echo $large > 2 * $default ? "label size used" : "$default $large", "\n";

?>
--EXPECT--
label size used
