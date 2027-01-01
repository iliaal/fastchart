--TEST--
NetworkChart nodes stay inside a plot under 48 px
--EXTENSIONS--
fastchart
--FILE--
<?php

$svg = (new FastChart\NetworkChart(200, 200))
    ->setNodes([[], []])
    ->setLinks([[0, 1]])
    ->setPlotRect(50, 50, 70, 70)
    ->renderSvg();
preg_match_all('~<circle cx="(\d+)" cy="(\d+)"~', $svg, $m);
$all = array_merge($m[1], $m[2]);
echo count($all) > 0 && min($all) >= 50 && max($all) <= 70 ? "inside" : implode(' ', $all), "\n";

?>
--EXPECT--
inside
