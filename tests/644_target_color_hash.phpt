--TEST--
Fastchart preserves distinct and repeated point colors across palette table growth
--EXTENSIONS--
fastchart
--FILE--
<?php
$chart = (new FastChart\ScatterChart(640, 400))
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
$points = $expected = [];
// Red and green vary while blue stays fixed, so packing just the low
// bits into a slot puts many colors in the same probe chain.
foreach ([range(0, 511), range(511, 0, 3)] as $order) {
    foreach ($order as $i) {
        $r = ($i % 32) * 8;
        $g = intdiv($i, 32) * 16;
        $points[] = [$i % 32, intdiv($i, 32), 'color' => ($r << 16) | ($g << 8) | 64];
        $expected[] = sprintf('%02X%02X40', $r, $g);
    }
}
$chart->setPoints($points);
preg_match_all('/<circle\b[^>]*\bfill="#([0-9A-F]{6})"/', $chart->renderSvg(), $matches);
var_dump($matches[1] === $expected);
?>
--EXPECT--
bool(true)
