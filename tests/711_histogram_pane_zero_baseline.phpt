--TEST--
An indicator histogram is measured from zero
--EXTENSIONS--
fastchart
--FILE--
<?php

$c = (new FastChart\StockChart(600, 400));
$rows = [];
foreach ([0, 0, 600, 3400] as $i => $p) $rows[] = [1700000000 + $i * 86400, $p, $p, $p, $p];
$svg = $c->setOhlcv($rows)->addMACD(2, 3, 2)->renderSvg();
preg_match('~width="\d+" height="(\d+)" fill="#2CA02C"~', $svg, $m);
/* The only bar is 200 on an axis that ends at 600. */
echo "bar height over 10 px: ", $m[1] > 10 ? "yes" : "no ($m[1])", "\n";

?>
--EXPECT--
bar height over 10 px: yes
