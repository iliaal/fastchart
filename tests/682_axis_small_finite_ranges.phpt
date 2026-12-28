--TEST--
Small nonzero linear ranges preserve data positions, including subnormal values
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\Chart;

$smallest = 5e-324;
foreach ([
    'positive' => [1e-13, 2e-13, 3e-13],
    'negative' => [-3e-13, -2e-13, -1e-13],
    'mixed' => [-1e-13, 0.0, 1e-13],
    'subnormal positive' => [$smallest, 2 * $smallest, 3 * $smallest],
    'subnormal negative' => [-3 * $smallest, -2 * $smallest, -$smallest],
    'subnormal mixed' => [-$smallest, 0.0, $smallest],
] as $name => $data) {
    $svg = (new FastChart\LineChart(400, 300))
        ->setPlotRect(50, 20, 350, 250)
        ->setSeries($data)->renderSvg();
    preg_match('/<polyline points="([^"]+)"/', $svg, $match);
    $points = array_map(fn($p) => array_map('intval', explode(',', $p)),
        explode(' ', trim($match[1] ?? '')));
    $ys = array_column($points, 1);
    echo $name, ': ', count($ys) === 3 && $ys[0] > $ys[1] && $ys[1] > $ys[2]
        && $ys[0] - $ys[2] > 100 ? "OK\n" : "FAIL\n";
}

foreach ([[0.1 + 0.2, 0.3], [-0.3, -0.1 - 0.2], [1e-306, 1.0000000000000002e-306]] as $data) {
    $svg = (new FastChart\LineChart(400, 300))
        ->setPlotRect(50, 20, 350, 250)
        ->setSeries($data)->renderSvg();
    preg_match('/<polyline points="([^"]+)"/', $svg, $match);
    $points = array_map(fn($p) => array_map('intval', explode(',', $p)),
        explode(' ', trim($match[1] ?? '')));
    $ys = array_column($points, 1);
    echo 'rounding noise: ', count($ys) === 2 && $ys[0] === $ys[1]
        ? "OK\n" : "FAIL\n";
}

$chart = (new FastChart\ScatterChart(400, 300))
    ->setPlotRect(50, 20, 350, 250)
    ->setPoints([[1e-13, 1e-13, 'href' => '/a'], [3e-13, 3e-13, 'href' => '/b']]);
$chart->renderSvg();
$areas = $chart->getImageMapAreas();
echo 'scatter both axes: ', $areas[1]['coords'][0] - $areas[0]['coords'][0] > 100
    && $areas[0]['coords'][1] - $areas[1]['coords'][1] > 100 ? "OK\n" : "FAIL\n";

foreach ([0.0, $smallest, -$smallest] as $value) {
    $svg = (new FastChart\LineChart(400, 300))->setSeries([$value, $value])->renderSvg();
    echo 'constant finite: ', preg_match('/(?:nan|inf)/i', $svg) ? "FAIL\n" : "OK\n";
}
?>
--EXPECT--
positive: OK
negative: OK
mixed: OK
subnormal positive: OK
subnormal negative: OK
subnormal mixed: OK
rounding noise: OK
rounding noise: OK
rounding noise: OK
scatter both axes: OK
constant finite: OK
constant finite: OK
constant finite: OK
