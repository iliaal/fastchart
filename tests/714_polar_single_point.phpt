--TEST--
PolarChart draws a series of one point and lists it in the legend
--EXTENSIONS--
fastchart
--FILE--
<?php

$svg = (new FastChart\PolarChart(600, 400))
    ->setSeries([['label' => 'SOLE', 'data' => [[45, 10]]]])
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
    ->renderSvg();
echo "legend: ", str_contains($svg, '>SOLE<') ? "yes" : "no", "\n";
echo "marker: ", str_contains($svg, 'fill="#1F77B4"') ? "yes" : "no", "\n";

?>
--EXPECT--
legend: yes
marker: yes
