--TEST--
PolarChart: rose wedges follow fractional bearings; near-full arcs stay visible
--EXTENSIONS--
fastchart
--FILE--
<?php
function roseShapes(array $points, int $size = 400): array {
    $svg = (new FastChart\PolarChart($size, $size))
        ->setStyle(FastChart\PolarChart::STYLE_ROSE)
        ->setMaxRadius(1)
        ->setSeries([['data' => $points, 'color' => 0x123456]])
        ->renderSvg();
    preg_match_all('/<(path|circle) (?:d="([^"]+)")?[^>]*fill="#123456"\/>/', $svg, $m, PREG_SET_ORDER);
    return $m;
}

function evenBearings(int $count): array {
    return array_map(fn(int $i) => [$i * 360 / $count, 1], range(0, $count - 1));
}

/* Every wedge edge of a 16-point wind rose lies on its own bearing. */
$off = 0;
foreach (roseShapes(evenBearings(16)) as $i => $shape) {
    preg_match('/L([\d.]+),([\d.]+) A160,160 0 0,1 ([\d.]+),([\d.]+)/', $shape[2], $m);
    foreach ([[$m[1], $m[2], ($i + 1) * 22.5], [$m[3], $m[4], $i * 22.5]] as [$x, $y, $bearing]) {
        $dx = abs($x - (200 + 160 * cos(deg2rad($bearing))));
        $dy = abs($y - (204 - 160 * sin(deg2rad($bearing))));
        if (!($dx <= 0.051 && $dy <= 0.051)) $off++;
    }
}
echo "16-point rose edges off their bearing: $off\n";

/* 1024 is the per-series point cap. */
foreach ([360, 480, 720, 1024] as $count) {
    echo "$count bearings: ", count(roseShapes(evenBearings($count))), " wedges\n";
}

/* Accumulated steps can land a hair past a full turn. That closing bearing
 * repeats the first one, on either side of it. */
foreach ([360 + 1e-10, 360 - 1e-10] as $closing) {
    $shapes = roseShapes([[0, 1], [90, 1], [180, 1], [270, 1], [$closing, 1]]);
    echo 'rounded duplicate: ', count($shapes), ' wedges, ',
        count(array_filter($shapes, fn($s) => $s[1] === 'circle')), " discs\n";
}

/* Bearings are taken modulo 360 before the gap is measured. */
foreach ([
    'more than a turn apart' => [[[-350, 1], [350, 1]], [[10, 1], [350, 1]]],
    'largest floats' => [
        [[PHP_FLOAT_MAX, 1], [-PHP_FLOAT_MAX, 1]],
        [[fmod(PHP_FLOAT_MAX, 360), 1], [fmod(-PHP_FLOAT_MAX, 360), 1]],
    ],
] as $name => [$points, $reduced]) {
    $shapes = roseShapes($points);
    echo "$name: ", count($shapes) === 2 && $shapes === roseShapes($reduced) ? "same\n" : "differs\n";
}

/* SVG skips an arc whose endpoints print the same, so a wedge that wraps
 * all but 0.01 degrees is drawn as the circle. */
foreach (['0.01 degree' => [0, 359.99], '0.1 degree east' => [0, 359.9], '0.1 degree north' => [90, 89.9]] as $name => [$from, $to]) {
    echo "notch of $name: ", implode(' + ', array_column(roseShapes([[$from, 1], [$to, 1]]), 1)), "\n";
}

/* The radial bar track sweeps 359.9 degrees at each ring radius. */
$svg = (new FastChart\BarChart(300, 200))
    ->setOrientation(FastChart\BarChart::BAR_RADIAL)
    ->setSeries([['data' => [11, 12, 13, 14]], ['data' => [11, 12, 13, 14]]])
    ->renderSvg();
preg_match_all('/<path d="M([\d.,]+) A([\d.]+),[\d.]+ 0 1,1 ([\d.,]+)"/', $svg, $m, PREG_SET_ORDER);
echo 'invisible radial arcs: ', count(array_filter($m, fn($a) => $a[1] === $a[3])), "\n";
echo 'full tracks: ', preg_match_all('/<circle [^>]*r="(17|25)" fill="none" stroke="rgba\(216,212,204/', $svg), "\n";
?>
--EXPECT--
16-point rose edges off their bearing: 0
360 bearings: 360 wedges
480 bearings: 480 wedges
720 bearings: 720 wedges
1024 bearings: 1024 wedges
rounded duplicate: 4 wedges, 0 discs
rounded duplicate: 4 wedges, 0 discs
more than a turn apart: same
largest floats: same
notch of 0.01 degree: circle + path
notch of 0.1 degree east: path + path
notch of 0.1 degree north: path + path
invisible radial arcs: 0
full tracks: 2
