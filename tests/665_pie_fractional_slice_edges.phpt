--TEST--
PieChart: slices, rings, shadows and hot-spots follow fractional angles
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\PieChart;

/* Fill color, start and end point of each wedge, in drawing order. */
function wedges(string $svg): array {
    preg_match_all('/<path d="M([\d.]+),([\d.]+) L([\d.]+),([\d.]+) A([\d.]+),\S+ 0 [01],1 ([\d.]+),([\d.]+) Z" fill="([^"]+)"/',
        $svg, $m, PREG_SET_ORDER);
    return $m;
}

function offAngle(array $w, int $edge, float $deg): bool {
    $dx = abs($w[3 + 3 * $edge] - ($w[1] + $w[5] * cos(deg2rad($deg))));
    $dy = abs($w[4 + 3 * $edge] - ($w[2] + $w[5] * sin(deg2rad($deg))));
    return !($dx <= 0.051 && $dy <= 0.051);
}

function slices(array $values): array {
    return array_map(fn($v, $i) => ['value' => $v, 'color' => 0x100000 + $i], $values, array_keys($values));
}

/* Counts wedges whose drawn edges miss the angles their values give. */
function offEdges(array $wedges, array $values, float $base, float $span, float $under = 0.0): string {
    $off = 0;
    $at = $base;
    foreach ($values as $i => $value) {
        $end = $at + $span * $value / array_sum($values);
        $off += offAngle($wedges[$i], 0, $at)
            || offAngle($wedges[$i], 1, min($end + $under, $base + $span));
        $at = $end;
    }
    return count($wedges) . " wedges, $off off";
}

/* The 0.2% slice starts and ends inside one whole degree. */
$values = [5005, 20, 1500, 3475];
$pie = fn() => (new PieChart(400, 400))->setSlices(slices($values));
echo 'full pie: ', offEdges(wedges($pie()->renderSvg()), $values, -90, 360), "\n";
echo 'partial pie: ', offEdges(wedges($pie()->setStartAngle(10.5)->setEndAngle(200.25)->renderSvg()),
    $values, -79.5, 189.75), "\n";

/* Each ring wedge runs one degree under the next; the last one closes the
 * turn without covering the first. The outer ring is drawn first. */
$inner = [7, 11, 13];
$rings = wedges((new PieChart(400, 400))->setRings([slices($inner), slices($values)])->renderSvg());
echo 'outer ring: ', offEdges(array_slice($rings, 0, 4), $values, -90, 360, 1), "\n";
echo 'inner ring: ', offEdges(array_slice($rings, 4), $inner, -90, 360, 1), "\n";

/* The angles before the last value sum to just over a full turn; its wedge
 * must stay empty instead of covering the ring. */
$svg = (new PieChart(400, 400))->setRings([slices([36, 17, 1, 1e-300])])->renderSvg();
echo 'discs in the last color: ', preg_match_all('/<circle [^>]*fill="#100003"/', $svg), "\n";

/* A shadow is its slice moved by the shadow offset. */
$all = wedges($pie()->setDropShadow(5, 7)->renderSvg());
$same = 0;
foreach (array_chunk($all, 2) as [$shadow, $slice]) {
    $moved = true;
    foreach ([1 => 5, 7, 5, 7, 0, 5, 7] as $i => $shift) {
        $moved = $moved && round($shadow[$i] - $slice[$i], 1) === (float)$shift;
    }
    $same += $moved && $shadow[8] !== $slice[8];
}
echo 'shadows matching their slice: ', $same, ' of ', count($all) / 2, "\n";

/* Neighbouring hot-spots share an edge instead of overlapping. */
$mapped = $pie()->setImageMap(array_fill(0, 4, ['href' => '/s']));
$mapped->renderSvg();
preg_match_all('/coords="([^"]+)"/', $mapped->getImageMap(), $m);
$polys = array_map(fn($c) => array_chunk(explode(',', $c), 2), $m[1]);
$shared = 0;
foreach ($polys as $i => $poly) {
    $shared += end($poly) === $polys[($i + 1) % count($polys)][1];
}
echo 'shared hot-spot edges: ', $shared, ' of ', count($polys), "\n";
?>
--EXPECT--
full pie: 4 wedges, 0 off
partial pie: 4 wedges, 0 off
outer ring: 4 wedges, 0 off
inner ring: 3 wedges, 0 off
discs in the last color: 0
shadows matching their slice: 4 of 4
shared hot-spot edges: 4 of 4
