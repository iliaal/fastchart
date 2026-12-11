--TEST--
Marker setter and PopulationPyramid series errors name the PHP class and method that threw
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\LineChart;
use FastChart\PopulationPyramid;
use FastChart\ScatterChart;

$over = ['data' => array_fill(0, 257, 1)];  // one row over the 256-row cap
$cases = [];
foreach ([LineChart::class, ScatterChart::class] as $class) {
    foreach ([$class::MARKER_NONE - 1, $class::MARKER_PLUS + 1] as $style) {
        $cases[] = [fn() => (new $class())->setMarkerStyle($style), "$class::setMarkerStyle()"];
    }
    foreach ([0, 33] as $size) {
        $cases[] = [fn() => (new $class())->setMarkerSize($size), "$class::setMarkerSize()"];
    }
}
$cases[] = [fn() => (new PopulationPyramid())->setLeftSeries($over), 'FastChart\PopulationPyramid::setLeftSeries()'];
$cases[] = [fn() => (new PopulationPyramid())->setRightSeries($over), 'FastChart\PopulationPyramid::setRightSeries()'];
foreach ($cases as [$call, $prefix]) {
    try {
        $call();
        echo "$prefix: no error\n";
    } catch (ValueError $e) {
        $msg = $e->getMessage();
        echo str_starts_with($msg, $prefix . ' ') ? "ok   " : "BAD  ", $msg, "\n";
    }
}
// The bounds themselves are accepted.
(new LineChart())->setMarkerStyle(LineChart::MARKER_PLUS)->setMarkerSize(1)->setMarkerSize(32);
(new ScatterChart())->setMarkerStyle(ScatterChart::MARKER_NONE)->setMarkerSize(32);
(new PopulationPyramid())->setLeftSeries(['data' => array_fill(0, 256, 1)])
    ->setRightSeries(['data' => array_fill(0, 256, 1)]);
echo "bounds ok\n";
?>
--EXPECT--
ok   FastChart\LineChart::setMarkerStyle() expects a MARKER_* class constant
ok   FastChart\LineChart::setMarkerStyle() expects a MARKER_* class constant
ok   FastChart\LineChart::setMarkerSize() expects a value in [1, 32]
ok   FastChart\LineChart::setMarkerSize() expects a value in [1, 32]
ok   FastChart\ScatterChart::setMarkerStyle() expects a MARKER_* class constant
ok   FastChart\ScatterChart::setMarkerStyle() expects a MARKER_* class constant
ok   FastChart\ScatterChart::setMarkerSize() expects a value in [1, 32]
ok   FastChart\ScatterChart::setMarkerSize() expects a value in [1, 32]
ok   FastChart\PopulationPyramid::setLeftSeries() accepts at most 256 values; got 257
ok   FastChart\PopulationPyramid::setRightSeries() accepts at most 256 values; got 257
bounds ok
