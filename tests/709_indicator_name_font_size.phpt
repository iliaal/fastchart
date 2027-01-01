--TEST--
StockChart indicator pane names use the label font size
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

$rows = [];
for ($i = 0; $i < 30; $i++) {
    $rows[] = [1700000000 + $i * 86400, 100 + $i, 105 + $i, 95 + $i, 102 + $i % 3];
}
$c = (new FastChart\StockChart(600, 400))->setOhlcv($rows)->addRSI(5);
$default = texts($c)['RSI(5)'][2];
$large = texts($c->setLabelFont(null, 30))['RSI(5)'][2];
echo $large > 2 * $default ? "label size used" : "$default $large", "\n";

?>
--EXPECT--
label size used
