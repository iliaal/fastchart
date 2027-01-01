--TEST--
A vertical line is placed correctly on an axis with an infinite span
--EXTENSIONS--
fastchart
--FILE--
<?php

$svg = (new FastChart\BubbleChart(600, 400))
    ->setPoints([[-8.5e307, 1, 1], [8.5e307, 2, 1]])
    ->addVerticalLine(0)
    ->setPlotRect(100, 50, 500, 350)
    ->renderSvg();
preg_match('~<line x1="(\d+)" y1="\d+" x2="\d+" y2="\d+" stroke="#\w+" stroke-dasharray~', $svg, $m);
echo "line at x=", $m[1] ?? 'none', "\n";

?>
--EXPECT--
line at x=300
