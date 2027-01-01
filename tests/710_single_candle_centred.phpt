--TEST--
A single candle sits in the middle of the plot under one date label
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

?>
--EXPECT--
body centre: 200
date labels: 1
