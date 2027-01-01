--TEST--
Horizontal bar value labels sit beyond the bar tip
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

$c = (new FastChart\BarChart(600, 400))
    ->setSeries([900, -300])
    ->setYAxisRange(-1000, 1000)
    ->setOrientation(FastChart\BarChart::BAR_HORIZONTAL)
    ->setShowValues(true);
$t = texts($c);
preg_match_all('~<rect x="(\d+)" y="\d+" width="(\d+)" height="\d+" fill="#1F77B4"~', $c->renderSvg(), $m);
[$pos, $neg] = [0, 1];
echo "positive: ", $t['900'][3] === '' && $t['900'][0] >= $m[1][$pos] + $m[2][$pos] ? "past tip" : "no", "\n";
echo "negative: ", $t['-300'][3] === 'end' && $t['-300'][0] <= $m[1][$neg] ? "past tip" : "no", "\n";

/* No room past the tip: the label moves inside the bar, on the canvas. */
$t = texts($c->setShowValues(true, '%g units in stock'));
echo "no room: ", $t['900 units in stock'][3] === 'end' ? "inside" : "no", "\n";

?>
--EXPECT--
positive: past tip
negative: past tip
no room: inside
