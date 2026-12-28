--TEST--
Automatic ticks remain distinct when a nice step is smaller than an endpoint ULP
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$svg = (new FastChart\LineChart(400, 300))->setSeries([1, 2])
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->renderSvg();
if (!str_contains($svg, '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\Chart;

foreach ([
    'positive offset' => [1e15, 1e15 + 0.25],
    'negative offset' => [-1e15, -1e15 + 0.25],
    'positive tiny offset' => [1e-300, 1.0000000000000002e-300],
    'negative tiny offset' => [-1.0000000000000002e-300, -1e-300],
    'positive rounded bounds' => [1e-306, 1.0000000000000002e-306],
    'negative rounded bounds' => [-1.0000000000000002e-306, -1e-306],
    'pow2 unit crossing' => [1.0 - 2 * 1.1102230246251565e-16, 1.0 + 2 * 2.220446049250313e-16],
    'pow2 large crossing' => [1125899906842624.0 - 0.25, 1125899906842624.0 + 0.5],
] as $name => [$min, $max]) {
    $svg = (new FastChart\LineChart(600, 400))
        ->setPlotRect(200, 20, 550, 350)
        ->setSeries([$min, $min + ($max - $min) / 2, $max])
        ->setSvgTextMode(Chart::SVG_TEXT_NATIVE)
        ->setYAxisLabelFormat('tick:%.17g')->renderSvg();
    preg_match_all('/<text\b[^>]*\by="([^"]+)"[^>]*>tick:([^<]*)<\/text>/', $svg, $m);
    $ys = array_map('floatval', $m[1]);
    $values = array_map('floatval', $m[2]);
    echo $name, ': ';
    echo count($values) === 2 && $values[0] <= $min && $values[1] >= $max
        && $values[1] > $values[0] && $values[1] - $values[0] <= 4 * ($max - $min)
        && $ys[0] - $ys[1] === 330.0 ? "OK\n" : "FAIL\n";
}

$svg = (new FastChart\LineChart(600, 400))
    ->setPlotRect(200, 20, 550, 350)
    ->setSeries([1.78e308, 1.797e308])
    ->setSvgTextMode(Chart::SVG_TEXT_NATIVE)
    ->setYAxisLabelFormat('tick:%.17g')->renderSvg();
preg_match_all('/<text\b[^>]*\by="([^"]+)"[^>]*>tick:([^<]*)<\/text>/', $svg, $m);
$ys = array_map('floatval', $m[1]);
$values = array_map('floatval', $m[2]);
$strict = count($values) >= 2 && !preg_match('/(?:nan|inf)/i', implode(',', $m[2]));
for ($i = 1; $i < count($values); $i++) {
    $strict = $strict && $values[$i] > $values[$i - 1];
}
echo 'near DBL_MAX: ', $strict && $values[0] <= 1.78e308 && end($values) >= 1.797e308
    && $ys[0] - end($ys) === 330.0 ? "OK\n" : "FAIL\n";
?>
--EXPECT--
positive offset: OK
negative offset: OK
positive tiny offset: OK
negative tiny offset: OK
positive rounded bounds: OK
negative rounded bounds: OK
pow2 unit crossing: OK
pow2 large crossing: OK
near DBL_MAX: OK
