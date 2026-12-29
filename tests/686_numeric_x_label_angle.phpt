--TEST--
setXAxisLabelAngle() rotates numeric X tick labels and leaves room for them
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{BarChart, BubbleChart, Chart, ScatterChart, VectorChart};

const W = 560;
const H = 320;

/** Canvas edges that text comes closer to than one pixel, and the plot if rotated text enters it. */
function clipped(Chart $chart): string {
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_PATHS)->renderSvg();
    preg_match_all('/<g transform="translate\((\S+) ([^ )]+)\)(?: rotate\((\S+)\) translate\((\S+) 0\))?" [^>]*><\w+ d="([^"]+)"/', $svg, $texts, PREG_SET_ORDER);
    if (count($texts) < 2) return 'labels missing';
    $plot = plot($chart);
    $edges = [];
    foreach ($texts as [, $x, $y, $angle, $shift, $path]) {
        $sin = sin(deg2rad((float)$angle));
        $cos = cos(deg2rad((float)$angle));
        preg_match_all('/(-?[\d.]+) (-?[\d.]+)/', $path, $points, PREG_SET_ORDER);
        foreach ($points as [, $px, $py]) {
            $px += (float)$shift;
            $cx = $x + $px * $cos - $py * $sin;
            $cy = $y + $px * $sin + $py * $cos;
            if (!($cx >= 1)) $edges['left'] = 'left';
            if (!($cx <= W - 1)) $edges['right'] = 'right';
            if (!($cy <= H - 1)) $edges['bottom'] = 'bottom';
            if ($angle && !($cy > $plot[1] + $plot[3])) $edges['plot'] = 'plot';
        }
    }
    return $edges ? 'clipped ' . implode(' and ', $edges) : 'inside';
}
/** X tick labels, all formatted with a leading "v": [text, angle, x]. */
function labels(Chart $chart): array {
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
    preg_match_all('/<text x="(\d+)"[^>]*?(?:rotate\((\S+) [^>]*)?>(v[^<]*)</', $svg, $m, PREG_SET_ORDER);
    return array_map(fn($l) => [$l[3], (int)$l[2], (int)$l[1]], $m);
}
/** Position and size of the plot area. */
function plot(Chart $chart): array {
    preg_match('/<rect x="([1-9]\d*)" y="(\d+)" width="(\d+)" height="(\d+)"/', $chart->renderSvg(), $m);
    return array_map(intval(...), array_slice($m, 1));
}
function bar(array $names = ['a', 'b']): BarChart {
    return (new BarChart(W, H))->setOrientation(BarChart::BAR_HORIZONTAL)
        ->setSeries([5e6, 2e7])->setCategoryLabels($names);
}
function vector(int $width = W): VectorChart {
    return (new VectorChart($width, H))->setVectors([
        ['x' => 0, 'y' => 0, 'dx' => 1, 'dy' => 1],
        ['x' => 2e7, 'y' => 5, 'dx' => 1, 'dy' => -1],
    ]);
}
$charts = [
    'scatter' => fn() => (new ScatterChart(W, H))->setPoints([[0, 1], [2e7, 2]]),
    'bubble' => fn() => (new BubbleChart(W, H))->setPoints([[0, 1, 1], [2e7, 2, 1]]),
    'bar' => bar(...),
    'vector' => vector(...),
];

foreach ($charts as $name => $make) {
    $small = fn() => $make()->setFontSize(7)->setXAxisLabelFormat('v%.0f');
    $level = labels($small());
    foreach ([0, 45, 90] as $angle) {
        $new = fn() => $make()->setXAxisLabelFormat('v%.1f')->setXAxisLabelAngle($angle);
        $drawn = labels($small()->setXAxisLabelAngle($angle));
        echo "$name $angle: ",
            count($level) > 2 && array_column($drawn, 0) === array_column($level, 0) ? 'same labels' : 'FAIL', ', ',
            implode(' ', array_unique(array_column($drawn, 1))), ', ',
            clipped($new()), ', ',
            clipped($new()->setFontSize(15)), ', ',
            clipped($new()->setFontSize(15)->setYAxisVisible(false)), "\n";
    }
    /* Labels longer than half the canvas height leave the rest to the plot. */
    foreach ([0, 45, 90] as $angle) {
        [$short, $long, $longer] = array_map(fn($n) => plot($make()
            ->setXAxisLabelFormat('v' . str_repeat('9', $n) . '%.0f')->setXAxisLabelAngle($angle)), [1, 60, 90]);
        $right = fn(array $plot) => W - $plot[0] - $plot[2];
        echo "  long $angle: ", $long === $longer && $long[0] <= W / 3 && $right($long) <= W / 3
            && ($angle === 0 ? $long[3] === $short[3] : $long[3] > H / 4 && $long[3] < $short[3] && $right($long) === $right($short))
            && ($angle !== 90 || $long[0] === $short[0]) ? 'limited' : 'FAIL', "\n";
    }
    echo '  45 past half the height: ', clipped($make()->setFontSize(15)->setXAxisLabelFormat('v%.6f')->setXAxisLabelAngle(45)), "\n";
    echo '  90 large: ', clipped($make()->setFontSize(28)->setYAxisVisible(false)
        ->setXAxisLabelFormat('v%.0e')->setXAxisLabelAngle(90)), "\n";
}

/* Category names of horizontal bars are on the Y axis and take no height. */
$names = [str_repeat('name ', 5), 'b'];
foreach ([45, 90] as $angle) {
    $height = fn(array $n) => plot(bar($n)->setXAxisLabelAngle($angle))[3];
    echo "bar names $angle: ", $height($names) === $height(['a', 'b']) ? 'same height' : 'FAIL', "\n";
}

/* Level VectorChart labels sit inside the plot's width, so it stays. */
$rect = fn(string $format) => plot(vector()->setXAxisLabelFormat($format));
echo 'vector level: ', $rect('%.0f') === $rect('%.30f') ? 'same plot' : 'FAIL', "\n";

/* VectorChart thins labels that don't fit; rotated ones need less room. */
$count = fn(int $width, int $angle) => count(labels(vector($width)->setXAxisLabelFormat('v%.5f')->setXAxisLabelAngle($angle)));
echo 'vector wide: ', $count(W, 0) < $count(W, 45) && $count(W, 45) === $count(W, 90) ? 'more labels rotated' : 'FAIL', "\n";
foreach ([45 => sqrt(2), 90 => 1] as $angle => $spread) {
    $worst = INF;
    $counts = [];
    for ($width = 160; $width <= 900; $width += 5) {
        $at = array_column(labels(vector($width)->setYAxisVisible(false)->setFontSize(24)->setXAxisLabelFormat('v%.0f')->setXAxisLabelAngle($angle)), 2);
        $counts[count($at)] = true;
        for ($i = 1; $i < count($at); $i++) $worst = min($worst, ($at[$i] - $at[$i - 1]) / $spread);
    }
    /* 24 points are 32 pixels, so 40 leaves a gap. A level label is over
     * 100 pixels wide. */
    echo "vector narrow $angle: ", $worst >= 40 && $worst < 64 && count($counts) > 1 ? 'apart' : "FAIL $worst", "\n";
}
foreach ([Chart::TICK_NONE => 0, Chart::TICK_POINTS => 0, Chart::TICK_LABELS => 1, Chart::TICK_BOTH => 1] as $mode => $shown) {
    $svg = vector()->setTickMode($mode)->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
    echo "vector tick mode $mode: ", (int)str_contains($svg, '<text ') === $shown ? 'ok' : 'FAIL', "\n";
}
?>
--EXPECT--
scatter 0: same labels, 0, inside, inside, inside
scatter 45: same labels, -45, inside, inside, inside
scatter 90: same labels, -90, inside, inside, inside
  long 0: limited
  long 45: limited
  long 90: limited
  45 past half the height: inside
  90 large: inside
bubble 0: same labels, 0, inside, inside, inside
bubble 45: same labels, -45, inside, inside, inside
bubble 90: same labels, -90, inside, inside, inside
  long 0: limited
  long 45: limited
  long 90: limited
  45 past half the height: inside
  90 large: inside
bar 0: same labels, 0, inside, inside, inside
bar 45: same labels, -45, inside, inside, inside
bar 90: same labels, -90, inside, inside, inside
  long 0: limited
  long 45: limited
  long 90: limited
  45 past half the height: inside
  90 large: inside
vector 0: same labels, 0, inside, inside, inside
vector 45: same labels, -45, inside, inside, inside
vector 90: same labels, -90, inside, inside, inside
  long 0: limited
  long 45: limited
  long 90: limited
  45 past half the height: inside
  90 large: inside
bar names 45: same height
bar names 90: same height
vector level: same plot
vector wide: more labels rotated
vector narrow 45: apart
vector narrow 90: apart
vector tick mode 0: ok
vector tick mode 2: ok
vector tick mode 1: ok
vector tick mode 3: ok
