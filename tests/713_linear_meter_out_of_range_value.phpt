--TEST--
LinearMeter prints the real value when it is outside the range
--EXTENSIONS--
fastchart
--FILE--
<?php

$svg = (new FastChart\LinearMeter(500, 150))
    ->setRange(0, 100)
    ->setValue(150)
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
    ->renderSvg();
echo substr_count($svg, '>150<'), "\n";

?>
--EXPECT--
1
