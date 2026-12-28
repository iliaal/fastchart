--TEST--
ParetoChart and VectorChart axes label the values their gridlines mark
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{Chart, LineChart, ParetoChart, VectorChart};

const GRID = 0x12AB34;

/** [label, gridline pixel] of each 'y' or 'x' tick; no label is ''. */
function ticks(Chart $chart, string $axis): array {
    $svg = $chart->setGridColor(GRID)->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
    // The shared axis draws a tick mark between a gridline and its label.
    preg_match_all('/<line x1="(\d+)" y1="(\d+)" x2="(\d+)" y2="(\d+)" stroke="#12AB34"[^>]*\/>'
        . '(?:\s*<line [^>]*stroke="#333333"[^>]*\/>)?(?:\s*<text [^>]*>([^<]*)<)?/', $svg, $rows, PREG_SET_ORDER);
    $ticks = [];
    foreach ($rows as $row) {
        if ($axis === ($row[2] === $row[4] ? 'y' : 'x')) {
            $ticks[] = [$row[5] ?? '', (int)$row[$axis === 'y' ? 2 : 1]];
        }
    }
    return $ticks;
}
function labels(Chart $chart, string $axis = 'y'): string {
    return implode(' ', array_map(static fn($t) => $t[0] === '' ? '-' : $t[0], ticks($chart, $axis)));
}
/** Label => gridline pixel. */
function axis(Chart $chart, string $axis): array {
    return array_column(ticks($chart, $axis), 1, 0);
}
function pareto(float ...$values): ParetoChart {
    return (new ParetoChart(600, 400))->setBars(array_map(
        static fn($v) => ['label' => 'bar', 'value' => $v], $values));
}
function vectors(array ...$points): VectorChart {
    return (new VectorChart(900, 400))->setVectors(array_map(
        static fn($p) => ['x' => $p[0], 'y' => $p[1], 'dx' => $p[2] ?? 1, 'dy' => $p[3] ?? 0], $points));
}

echo "pareto\n";
foreach ([[4, 2], [3, 1], [0.4, 0.2], [7, 3], [13, 6], [50, 20], [1300, 600]] as $values) {
    echo '  max ', $values[0], ': ', labels(pareto(...$values)), "\n";
}
echo '  interval: ', labels(pareto(4, 2)->setYAxisRange(0, 6, 2)), "\n";
echo '  forced max off the tick grid: ', labels(pareto(40, 20)->setYAxisRange(null, 45)), "\n";
echo '  the same with an interval: ', labels(pareto(40, 20)->setYAxisRange(null, 45, 15)), "\n";
echo '  forced min: ', labels(pareto(50, 20)->setYAxisRange(25, 100, 25)), "\n";
echo '  forced negative range: ', labels(pareto(4, 2)->setYAxisRange(-10, -5)), "\n";
echo '  value format: ', labels(pareto(4, 2)->setValueFormat('%.1f')), "\n";
echo '  axis format: ', labels(pareto(4, 2)->setValueFormat('%.1f')->setYAxisLabelFormat('$%.2f')), "\n";

// A bar, its gridline and a threshold line at one value share a pixel. The
// 338 px plot puts the values 3 and 1 on half pixels.
$bars = array_map(static fn($v) => ['value' => $v], [4, 3, 1]);
$chart = (new ParetoChart(600, 402))->setBars($bars)->setBorderColor(0xCC00CC);
$ticks = axis($chart, 'y');
preg_match_all('/<rect x="\d+" y="(\d+)"[^>]*fill="none" stroke="#CC00CC"/', $chart->renderSvg(), $m);
preg_match('/y1="(\d+)"[^>]*stroke="#FF0000"/',
    $chart->addHorizontalLine(3, 'x', 0xFF0000)->renderSvg(), $line);
echo '  bars on gridlines: ',
    array_map('intval', array_slice($m[1], 1)) === [$ticks[4], $ticks[3], $ticks[1]]
    && (int)$line[1] === $ticks[3] ? 'yes' : 'no', "\n";

echo "vector\n";
foreach (['timestamps' => [1700000000, 1700003600], 'large' => [1000001, 1000005],
          'tenths' => [-0.5, 0.5], 'integers' => [0, 10]] as $name => [$from, $to]) {
    $chart = vectors([$from, $from], [$to, $to]);
    echo "  $name y: ", labels($chart), "\n  $name x: ", labels($chart, 'x'), "\n";
}
echo '  axis formats: ', labels(vectors([0, 0], [2, 2])->setYAxisLabelFormat('y%.1f')), ' / ',
    labels(vectors([0, 0], [2, 2])->setXAxisLabelFormat('x%.1f'), 'x'), "\n";

// Each arrow starts where the gridlines of its coordinates cross, and an
// outward arrow at the edge of the data stays inside the frame.
function arrows(VectorChart $chart): array {
    preg_match_all('/<line x1="(\d+)" y1="(\d+)" x2="(\d+)" y2="(\d+)" stroke="#1F77B4"/',
        $chart->renderSvg(), $m, PREG_SET_ORDER);
    return array_map(static fn($r) => array_map('intval', array_slice($r, 1)), $m);
}
$points = [[0, 0, -1, 0], [2, 8], [10, 4], [6, 10, 0, 1], [4, 0, 0, -1]];
$chart = vectors(...$points);
$x = axis($chart, 'x');
$y = axis($chart, 'y');
$aligned = array_map(static fn($p) => [$x[$p[0]], $y[$p[1]]], $points);
$arrows = arrows($chart);
echo '  arrows on gridlines: ',
    array_map(static fn($a) => array_slice($a, 0, 2), $arrows) === $aligned ? 'yes' : 'no', "\n";
preg_match('/<rect x="(\d+)" y="(\d+)" width="(\d+)" height="(\d+)" fill="none"/', $chart->renderSvg(), $f);
$inside = array_filter($arrows, static fn($a) => $a[2] >= $f[1] && $a[2] < $f[1] + $f[3]
    && $a[3] >= $f[2] && $a[3] < $f[2] + $f[4]);
echo '  arrows in frame: ', count($inside) === count($points) ? 'yes' : 'no', "\n";
[$low, $high] = arrows(vectors([0, 0], [10, 10])->setPlotRect(100, 100, 112, 112));
echo '  tiny plot keeps its direction: ', $low[0] < $high[0] && $low[1] > $high[1] ? 'yes' : 'no', "\n";

// Wide Y labels move the plot instead of running off the canvas.
$left = static fn(float $max): int => min(axis(vectors([0, 0], [1, $max]), 'x'));
echo '  margin grows: ', $left(5e12) > $left(50) && $left(50) === $left(5) ? 'yes' : 'no', "\n";

$hidden = vectors([0, 0], [1, 5e12])->setYAxisVisible(false);
echo '  hidden labels take no room: ', min(axis($hidden, 'x')) === $left(5) ? 'yes' : 'no', "\n";

// X labels that would overlap are skipped; their gridlines stay.
$row = array_column(ticks((new VectorChart(300, 400))->setVectors(
    [['x' => 0, 'y' => 0, 'dx' => 1, 'dy' => 0], ['x' => 5e12, 'y' => 1, 'dx' => 1, 'dy' => 0]]), 'x'), 0);
echo '  crowded x labels skipped: ', count($row) === 6 && $row[0] === '0' && $row[1] === '' ? 'yes' : 'no', "\n";

// Labels of $digits digits on ticks 0, 2, 4 and 6. Each canvas labels every
// n-th tick; the result is the narrowest tick spacing that fits all labels.
function narrowest(int $digits): int {
    for ($width = 300; ; $width++) {
        $x = ticks((new VectorChart($width, 300))->setYAxisVisible(false)
            ->setXAxisLabelFormat(str_repeat('0', $digits - 1) . '%.0f')
            ->setVectors([['x' => 0, 'y' => 0, 'dx' => 1, 'dy' => 0], ['x' => 6, 'y' => 1, 'dx' => 1, 'dy' => 0]]), 'x');
        $labeled = array_keys(array_filter($x, static fn($tick) => $tick[0] !== ''));
        $stride = $labeled[1] ?? 4;
        if (count($x) !== 4 || $labeled !== array_values(array_filter(range(0, 3), static fn($i) => $i % $stride === 0))) {
            echo "  uneven labels at width $width: ", json_encode($labeled), "\n";
        }
        if ($stride === 1) return $x[1][1] - $x[0][1];
    }
}
// Twice the spacing for n digits less the spacing for 2n leaves the gap.
echo '  gap between x labels: ', 2 * narrowest(6) - narrowest(12) >= 4 ? 'yes' : 'no', "\n";

// Whole numbers this large have uneven ticks: some are 3 apart, some 2 or 1.
$need = narrowest(16);
$close = [];
foreach (range(400, 2000, 50) as $width) {
    $x = ticks((new VectorChart($width, 300))->setYAxisVisible(false)->setXAxisLabelFormat('%.0f')
        ->setVectors([['x' => 4503599627370488, 'y' => 0, 'dx' => 1, 'dy' => 0],
            ['x' => 4503599627370503, 'y' => 1, 'dx' => 1, 'dy' => 0]]), 'x');
    $at = array_column(array_filter($x, static fn($tick) => $tick[0] !== ''), 1);
    for ($i = 1; $i < count($at); $i++) {
        if ($at[$i] - $at[$i - 1] < $need) $close[$width] = $at[$i] - $at[$i - 1];
    }
}
echo '  uneven x ticks keep the gap: ', $close ? json_encode($close) . " under $need" : 'yes', "\n";

echo "shared axis\n";
echo '  zero tick: ', labels((new LineChart(600, 400))->setSeries([-0.5, 0.5])), "\n";
echo '  forced zero tick: ', labels((new LineChart(600, 400))->setSeries([-0.5, 0.5])
    ->setYAxisRange(-0.6, 0.6, 0.2)->setYAxisLabelFormat('%g')), "\n";
foreach ([[0, 45], [0, 45, 15], [5, 45, 10], [5, 45]] as $range) {
    echo '  range ', implode(', ', $range), ': ',
        labels((new LineChart(600, 400))->setSeries([10, 40])->setYAxisRange(...$range)), "\n";
}
?>
--EXPECT--
pareto
  max 4: 0 1 2 3 4
  max 3: 0 1 2 3
  max 0.4: 0.0 0.1 0.2 0.3 0.4
  max 7: 0 2 4 6 8
  max 13: 0.0 2.5 5.0 7.5 10.0 12.5 15.0
  max 50: 0 10 20 30 40 50
  max 1300: 0 250 500 750 1000 1250 1500
  interval: 0 2 4 6
  forced max off the tick grid: 0 10 20 30 40
  the same with an interval: 0 15 30 45
  forced min: 0 25 50 75 100
  forced negative range: 0 1 2 3 4
  value format: 0.0 1.0 2.0 3.0 4.0
  axis format: $0.00 $1.00 $2.00 $3.00 $4.00
  bars on gridlines: yes
vector
  timestamps y: 1700000000 1700001000 1700002000 1700003000 1700004000
  timestamps x: 1700000000 1700001000 1700002000 1700003000 1700004000
  large y: 1000001 1000002 1000003 1000004 1000005
  large x: 1000001 1000002 1000003 1000004 1000005
  tenths y: -0.6 -0.4 -0.2 0.0 0.2 0.4 0.6
  tenths x: -0.6 -0.4 -0.2 0.0 0.2 0.4 0.6
  integers y: 0 2 4 6 8 10
  integers x: 0 2 4 6 8 10
  axis formats: y0.0 y0.5 y1.0 y1.5 y2.0 / x0.0 x0.5 x1.0 x1.5 x2.0
  arrows on gridlines: yes
  arrows in frame: yes
  tiny plot keeps its direction: yes
  margin grows: yes
  hidden labels take no room: yes
  crowded x labels skipped: yes
  gap between x labels: yes
  uneven x ticks keep the gap: yes
shared axis
  zero tick: -0.6 -0.4 -0.2 0.0 0.2 0.4 0.6
  forced zero tick: -0.6 -0.4 -0.2 0 0.2 0.4 0.6
  range 0, 45: 0 10 20 30 40
  range 0, 45, 15: 0 15 30 45
  range 5, 45, 10: 5 15 25 35 45
  range 5, 45: 10 20 30 40
