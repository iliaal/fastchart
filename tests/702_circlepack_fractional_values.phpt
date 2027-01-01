--TEST--
CirclePacking draws fractional leaf values at different sizes
--EXTENSIONS--
fastchart
--FILE--
<?php

$svg = (new FastChart\CirclePacking(600, 400))
    ->setHierarchy(['children' => [['value' => 0.05], ['value' => 0.25], ['value' => 0.7]]])
    ->renderSvg();
preg_match_all('~<circle[^>]* r="(\d+)" fill="#~', $svg, $m);
$r = array_map('intval', $m[1]);
sort($r);
[$small, $mid, $big] = $r;
echo "area follows value: ",
    abs($mid ** 2 / $small ** 2 - 5) < 0.6 && abs($big ** 2 / $small ** 2 - 14) < 1.5 ? "yes" : "no ($small $mid $big)", "\n";

?>
--EXPECT--
area follows value: yes
