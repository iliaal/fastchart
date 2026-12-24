--TEST--
Explicit numeric axis intervals never label ticks outside the resolved range
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(400, 300))->setSeries([1, 2])
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\Chart;

function ticks(Chart $chart, string $axis, ?float $min, ?float $max, float $step): array
{
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)
        ->setYAxisRange($min, $max, $step)
        ->{'set' . $axis . 'AxisLabelFormat'}('tick:%.17g')
        ->renderSvg();
    preg_match_all('/<text\b[^>]*>tick:([^<]*)<\/text>/', $svg, $matches);
    return array_map('floatval', $matches[1]);
}

$rows = [[1700000000, 5, 9, 1, 6], [1700172800, 6, 10, 2, 8]];
$cases = [
    'Line' => [(new FastChart\LineChart(600, 400))->setSeries([1, 5, 9]), 'Y'],
    'Area' => [(new FastChart\AreaChart(600, 400))->setSeries([1, 5, 9]), 'Y'],
    'Bar' => [(new FastChart\BarChart(600, 400))->setSeries([1, 5, 9]), 'Y'],
    'Horizontal bar' => [(new FastChart\BarChart(600, 400))->setSeries([1, 5, 9])
        ->setOrientation(FastChart\BarChart::BAR_HORIZONTAL), 'X'],
    'Bubble' => [(new FastChart\BubbleChart(600, 400))->setPoints([[1, 5, 2], [2, 9, 3]]), 'Y'],
    'Scatter' => [(new FastChart\ScatterChart(600, 400))->setPoints([[1, 5], [2, 9]]), 'Y'],
    'BoxPlot' => [(new FastChart\BoxPlot(600, 400))->setBoxes([[1, 3, 5, 7, 9]]), 'Y'],
    'Waterfall' => [(new FastChart\Waterfall(600, 400))->setBars([['value' => 5], ['value' => 4]]), 'Y'],
    'Stock' => [(new FastChart\StockChart(600, 400))->setOhlcv($rows), 'Y'],
];
foreach ($cases as $name => [$chart, $axis]) {
    $values = ticks($chart, $axis, 0, 10, 6);
    echo $name, ': ', $values === [0.0, 6.0] ? 'OK' : implode(',', $values), "\n";
}

$line = (new FastChart\LineChart(600, 400))->setSeries([1, 5, 9]);
foreach ([
    'automatic bounds' => [null, null, 6, [0.0, 6.0]],
    'automatic min' => [null, 10, 6, [0.0, 6.0]],
    'automatic max' => [0, null, 6, [0.0, 6.0]],
    'negative' => [-10, 0, 6, [-10.0, -4.0]],
    'coarse' => [0, 10, 20, [0.0, 10.0]],
    'exact' => [0, 10, 5, [0.0, 5.0, 10.0]],
    'stride' => [0, 102, 1, array_map('floatval', range(0, 98, 7))],
    'fractional' => [0, 0.3, 0.1, [0.0, 0.1, 0.2, 0.3]],
    'small step near large offset' => [1e15, 1e15 + 0.25, 0.025, [1e15, 1e15 + 0.25]],
] as $name => [$min, $max, $step, $expected]) {
    $actual = ticks(clone $line, 'Y', $min, $max, $step);
    echo $name, ': ', $actual === $expected ? 'OK' : implode(',', $actual), "\n";
}

$actual = ticks(clone $line, 'Y', 65000, 65000.06, 0.01);
echo 'narrow range at large offset: ',
    count($actual) === 7 && end($actual) === 65000.06 ? 'OK' : implode(',', $actual), "\n";
?>
--EXPECT--
Line: OK
Area: OK
Bar: OK
Horizontal bar: OK
Bubble: OK
Scatter: OK
BoxPlot: OK
Waterfall: OK
Stock: OK
automatic bounds: OK
automatic min: OK
automatic max: OK
negative: OK
coarse: OK
exact: OK
stride: OK
fractional: OK
small step near large offset: OK
narrow range at large offset: OK
