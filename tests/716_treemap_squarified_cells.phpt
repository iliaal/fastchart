--TEST--
Treemap lays each row along the shorter side
--EXTENSIONS--
fastchart
--FILE--
<?php

$items = array_map(fn($v) => ['value' => $v], [6, 6, 4, 3, 2, 2, 1]);
$svg = (new FastChart\Treemap(600, 400))->setItems($items)->renderSvg();
preg_match_all('~<rect x="\d+" y="\d+" width="(\d+)" height="(\d+)" fill="#(?!FFFFFF)~', $svg, $m, PREG_SET_ORDER);
$worst = max(array_map(fn($r) => max($r[1] / $r[2], $r[2] / $r[1]), $m));
echo count($m), " cells, worst aspect ", $worst < 3 ? "under 3" : round($worst, 1), "\n";

?>
--EXPECT--
7 cells, worst aspect under 3
