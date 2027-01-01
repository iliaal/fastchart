--TEST--
A single candle gets one centred date label; candles a second apart keep both
--EXTENSIONS--
fastchart
--FILE--
<?php

$svg = (new FastChart\StockChart(400, 300))
    ->setOhlcv([[1700000000, 10, 12, 9, 11]])
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
    ->setPlotRect(100, 20, 300, 250)
    ->renderSvg();
preg_match('~<rect x="(\d+)" y="\d+" width="(\d+)" height="\d+" fill="#2CA02C"~', $svg, $m);
echo "body centre: ", $m[1] + intdiv($m[2], 2), "\n";
echo "date labels: ", substr_count($svg, '>2023-11-14<'), "\n";

$svg = (new FastChart\StockChart(400, 300))
    ->setOhlcv([[1, 10, 12, 9, 11], [2, 11, 13, 10, 12]])
    ->setXAxisLabelFormat("second %.0f")
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
    ->renderSvg();
preg_match_all('~>(second \d+)<~', $svg, $m);
echo "two candles: ", implode(', ', $m[1]), "\n";

?>
--EXPECT--
body centre: 200
date labels: 1
two candles: second 1, second 2
