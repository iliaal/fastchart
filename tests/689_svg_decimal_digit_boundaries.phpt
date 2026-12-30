--TEST--
SVG coordinates, polygons and glyph paths use canonical decimal numbers across digit boundaries
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require __DIR__ . '/_font_candidates.inc';
if (fc_pick_font() === '') echo "skip no system font found\n";
?>
--FILE--
<?php
require __DIR__ . '/_font_candidates.inc';
$font = fc_pick_font();
$fail = 0;
function check(bool $ok, string $what): void {
    global $fail;
    if (!$ok && $fail++ < 10) echo "FAIL: $what\n";
}
function canonical(string $w): bool {
    return preg_match('/^(0|-?(?:[1-9][0-9]*|0(?=\.))(?:\.[0-9]*[1-9])?)$/', $w) === 1;
}

/* Native text places annotations at exactly the requested coordinates. */
$values = [-16384, -10000, -9999, -1000, -101, -100, -99, -10, -9, -1, 0];
foreach ([1, 2, 3, 8, 9, 10, 11, 19, 20, 98, 99, 100, 101, 109, 110, 190, 199,
          200, 505, 990, 999, 1000, 1001, 1010, 1099, 1100, 1999, 2000, 4096,
          9876, 9999, 10000, 10001, 10010, 10100, 10999, 11000, 12345, 16384] as $v) {
    $values[] = $v;
}
mt_srand(689);
for ($i = 0; $i < 60; $i++) $values[] = mt_rand(-100, 16384);

$c = (new FastChart\LineChart(16384, 16384))->setFontPath($font)
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->setSeries([1, 2]);
foreach ($values as $i => $v) {
    $c->addTextAnnotation('N' . $i, $v, $values[count($values) - 1 - $i]);
}
preg_match_all('/<text x="([^"]*)" y="([^"]*)"[^>]*>N([0-9]+)<\/text>/', $c->renderSvg(), $m, PREG_SET_ORDER);
check(count($m) === count($values), 'annotation count ' . count($m));
foreach ($m as $t) {
    $i = (int)$t[3];
    $x = (string)$values[$i];
    $y = (string)$values[count($values) - 1 - $i];
    check($t[1] === $x && $t[2] === $y, "annotation $i: {$t[1]},{$t[2]} want $x,$y");
}

/* Integer point lists must agree with the independent per-point primitives
 * and with evenly spaced categorical coordinates. */
$data = [0, 1, 7, 3, 12, 15, 4, 9, 2, 10, 6, 16];
function pointList(string $s): array {
    $out = [];
    foreach (explode(' ', $s) as $p) {
        $xy = explode(',', $p);
        check(count($xy) === 2 && canonical($xy[0]) && canonical($xy[1]), "point $p");
        $out[] = $p;
    }
    return $out;
}
foreach ([120, 640, 1200, 4096, 9999, 10000, 10001, 16384] as $w) {
    $h = (int)max(100, $w - 37);
    $line = (new FastChart\LineChart($w, $h))->setFontPath($font)
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->setSeries($data)->renderSvg();
    preg_match('/<polyline points="([^"]*)"/', $line, $pl);
    check(isset($pl[1]), "polyline $w");
    $points = pointList($pl[1] ?? '');
    preg_match_all('/<circle cx="([^"]*)" cy="([^"]*)"/', $line, $circles, PREG_SET_ORDER);
    $want = [];
    foreach ($circles as $ci) $want[] = $ci[1] . ',' . $ci[2];
    check($points === $want && count($points) === count($data), "polyline vs markers $w");

    $area = (new FastChart\AreaChart($w, $h))->setFontPath($font)
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->setSeries($data)->renderSvg();
    $grad = (new FastChart\AreaChart($w, $h))->setFontPath($font)
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->setSeries($data)
        ->setGradientFill(0xFF0000, 0x00FF00)->renderSvg();
    preg_match('/<polygon points="([^"]*)"/', $area, $ap);
    preg_match('/<polygon points="([^"]*)" fill="url\(/', $grad, $gp);
    check(isset($ap[1]) && isset($gp[1]) && $ap[1] === $gp[1], "gradient polygon $w");
    $poly = pointList($ap[1] ?? '');
    foreach ($points as $j => $p) {
        check(($poly[$j] ?? null) === $p, "area vs line $w point $j");
    }

    /* The maximum and minimum data values sit at proportional heights. */
    $n = count($points);
    if ($n === count($data)) {
        $xy = array_map(fn($p) => array_map('floatval', explode(',', $p)), $points);
        for ($j = 0; $j < $n; $j++) {
            $ex = $xy[0][0] + $j * ($xy[$n - 1][0] - $xy[0][0]) / ($n - 1);
            check(abs($xy[$j][0] - $ex) <= 1.5, "x spacing $w point $j");
            $ey = $xy[0][1] + ($data[$j] / 16) * ($xy[count($data) - 1][1] - $xy[0][1]);
            check(abs($xy[$j][1] - $ey) <= 1.5, "y spacing $w point $j");
        }
        /* The lowest and highest values lie near the plot edges. */
        check($xy[0][1] > $h * 0.6 && $xy[0][1] <= $h, "baseline $w");
        check($xy[$n - 1][1] >= 0 && $xy[$n - 1][1] < $h / 4, "top $w");
    }
}

/* A small radar chart draws its outer grid ring past the canvas edge, so
 * integer point lists carry negative coordinates. Each ring vertex is also
 * a spoke end written by the separate decimal formatter. */
$radar = (new FastChart\RadarChart(50, 50))->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
    ->setSeries(range(1, 22))->renderSvg();
preg_match_all('/<polygon points="([^"]*)" fill="none"/', $radar, $rings);
$outer = $rings[1][3] ?? '';
check($outer === '25,-11 36,-9 46,-4 55,3 61,13 64,24 64,34 61,45 55,55 46,62 36,67 25,69 '
    . '14,67 4,62 -5,55 -11,45 -14,34 -14,24 -11,13 -5,3 4,-4 14,-9', "radar outer ring $outer");
preg_match_all('/<line x1="25" y1="[^"]*" x2="([^"]*)" y2="([^"]*)"/', $radar, $spokes, PREG_SET_ORDER);
$ends = [];
foreach ($spokes as $s) $ends[] = $s[1] . ',' . $s[2];
check(pointList($outer) === $ends, 'radar ring vs spokes');

/* Translucent area fills write decimal color channels. */
foreach ([0x000000, 0x00090A, 0x0963FF, 0x0A64FE, 0xFF0100, 0x7F8081, 0xFFFFFF] as $rgb) {
    $svg = (new FastChart\AreaChart(640, 320))->setSeries([['data' => [1, 3]], ['data' => [2, 5]]])
        ->setStacked(false)->setSeriesColors([$rgb, $rgb])->renderSvg();
    $want = sprintf('rgba(%d,%d,%d,', ($rgb >> 16) & 255, ($rgb >> 8) & 255, $rgb & 255);
    check(strpos($svg, 'fill="' . $want) !== false, sprintf('color %06X', $rgb));
}

/* Glyph coordinates are multiples of 1/64. Recover each multiple and
 * format it independently with PHP's decimal conversion. */
$digits = [];
$checked = 0;
foreach ([7, 12, 23, 64, 137, 200] as $size) {
    $svg = (new FastChart\LineChart(16384, 400))->setFontPath($font)->setFontSize($size)
        ->setTitle(str_repeat('Hamburgefonstiv 0123456789 ', $size >= 137 ? 6 : 2))
        ->setSeries([1, 2, 3])->renderSvg();
    preg_match_all('/<path d="([^"]*)"/', $svg, $paths);
    foreach ($paths[1] as $d) {
        preg_match_all('/-?[0-9]+(?:\.[0-9]+)?/', $d, $nums);
        foreach ($nums[0] as $num) {
            $n = (int)round((float)$num * 64);
            $a = abs($n);
            $q = intdiv(25 * $a, 16);
            $rem = (25 * $a) % 16;
            if ($rem > 8 || ($rem === 8 && ($q & 1))) $q++;
            $int = (string)intdiv($q, 100);
            $frac = $q % 100;
            $want = ($q === 0 || $n >= 0 ? '' : '-') . $int;
            if ($frac !== 0) $want .= '.' . rtrim(($frac < 10 ? '0' : '') . $frac, '0');
            $checked++;
            $digits[strlen($int)] = true;
            check($num === $want, "glyph $num want $want");
        }
    }
}
ksort($digits);
echo "glyph integer digit counts: ", implode(',', array_keys($digits)), "\n";
echo "glyph coordinates checked: ", $checked > 1000 ? "yes" : "no", "\n";
echo "failures: $fail\n";
?>
--EXPECT--
glyph integer digit counts: 1,2,3,4,5
glyph coordinates checked: yes
failures: 0
