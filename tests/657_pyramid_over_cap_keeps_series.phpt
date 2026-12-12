--TEST--
PopulationPyramid keeps the previous series when an over-cap set*Series() throws
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\PopulationPyramid;

$chart = (new PopulationPyramid())->setCategories(['0-9', '10-19', '20-29'])
    ->setLeftSeries(['label' => 'Men', 'data' => [5, 7, 9]])
    ->setRightSeries(['label' => 'Women', 'data' => [6, 8, 4]]);
$before = $chart->renderSvg();
$over = ['label' => 'Over', 'data' => array_fill(0, 257, 1)];  // one row over the 256-row cap
foreach (['setLeftSeries', 'setRightSeries'] as $method) {
    try {
        $chart->$method($over);
        echo "$method: no exception\n";
    } catch (ValueError $e) {
        echo $e->getMessage(), "\n";
    }
    echo $method, ': ', $chart->renderSvg() === $before ? 'series kept' : 'series changed', "\n";
}
?>
--EXPECT--
FastChart\PopulationPyramid::setLeftSeries() accepts at most 256 values; got 257
setLeftSeries: series kept
FastChart\PopulationPyramid::setRightSeries() accepts at most 256 values; got 257
setRightSeries: series kept
