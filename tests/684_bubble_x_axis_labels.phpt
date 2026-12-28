--TEST--
BubbleChart numbers its X axis: values, positions, format, switches and margins
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{BubbleChart, Chart, ScatterChart};

function bubble(array $points): BubbleChart {
    return (new BubbleChart(640, 400))->setPoints($points)->setSvgTextMode(Chart::SVG_TEXT_NATIVE);
}
/** Numbers under the plot, as text => center. Y labels are right-aligned, so they don't match. */
function labels(Chart $chart): array {
    preg_match_all('/<text x="(\d+)"[^>]*text-anchor="middle">([^<]+)</', $chart->renderSvg(), $m);
    return array_combine($m[2], array_map('intval', $m[1]));
}
function show(string $name, array $labels): void {
    echo $name, ': ', $labels ? implode(' | ', array_keys($labels)) : 'none', "\n";
}

$points = [[0, 10, 4], [4, 20, 9], [10, 15, 1]];
show('default', labels(bubble($points)));
show('format', labels(bubble($points)->setXAxisLabelFormat('%.1f h')));
show('negative', labels(bubble([[-50, 1, 1], [50, 2, 2]])));
show('one x value', labels(bubble([[5, 1, 1], [5, 2, 2]])));
show('log y', labels(bubble([[1, 1, 1], [9, 1000, 2]])->setYAxisScale(Chart::SCALE_LOG)));

// The number, its gridline and a bubble at that value share one X position.
$chart = bubble($points);
$at = labels($chart);
$svg = $chart->renderSvg();
foreach ($points as [$x]) {
    if (!isset($at[$x])) { echo "x = $x: no number\n"; continue; }
    $bubble = preg_match('/<circle cx="' . $at[$x] . '"/', $svg);
    $grid = preg_match('/<line x1="' . $at[$x] . '" y1="\d+" x2="' . $at[$x] . '"/', $svg);
    echo "x = $x: ", $bubble && $grid ? 'aligned' : 'off', "\n";
}

show('hidden axis', labels(bubble($points)->setXAxisVisible(false)));
show('no ticks', labels(bubble($points)->setTickMode(Chart::TICK_NONE)));
show('tick marks only', labels(bubble($points)->setTickMode(Chart::TICK_POINTS)));
show('thumbnail', labels(bubble($points)->setThumbnailMode(true)));

// The layout leaves room for wide numbers, as ScatterChart does.
$wide = 'about %.2f working hours';
$scatter = (new ScatterChart(640, 400))->setPoints([[-1, 10], [11, 20]])
    ->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->setXAxisLabelFormat($wide);
$bubble = labels(bubble($points)->setXAxisLabelFormat($wide));
echo 'wide labels: ', $bubble && $bubble === labels($scatter) ? 'same as scatter' : 'differ', "\n";

// The numbers count toward the 64 KB of axis text per render: two axes of 8 labels fill it exactly.
foreach ([12 => 'at the limit', 88 => 'one byte over'] as $x => $name) {
    $chart = bubble([[$x, 12, 1], [$x + 10, 22, 2]])
        ->setYAxisLabelFormat(str_repeat('y', 1188) . '%.0f')
        ->setXAxisLabelFormat(str_repeat('x', 7000) . '%.0f');
    echo $name, ': ', count(labels($chart)), " numbers\n";
    try {
        $chart->setStrict(true)->renderSvg();
        echo "strict: drawn\n";
    } catch (ValueError $e) {
        echo 'strict: ', $e->getMessage(), "\n";
    }
}

// The zero shelf marks x = 0 as well as y = 0.
$svg = bubble([[-50, 10, 1], [50, 20, 2]])->setZeroShelf(true)->renderSvg();
$zero = labels(bubble([[-50, 10, 1], [50, 20, 2]]))[0] ?? 'missing';
preg_match_all('/<line x1="' . $zero . '" y1="(\d+)" x2="' . $zero . '" y2="(\d+)" stroke="#333333"/', $svg, $m);
// A tick mark at 0 is a few pixels long, the shelf is as high as the plot.
$heights = array_map(fn($y1, $y2) => $y2 - $y1, $m[1], $m[2]);
echo 'zero shelf: ', $heights && max($heights) > 200 ? 'at 0' : 'none', "\n";
?>
--EXPECT--
default: -2 | 0 | 2 | 4 | 6 | 8 | 10 | 12
format: -2.0 h | 0.0 h | 2.0 h | 4.0 h | 6.0 h | 8.0 h | 10.0 h | 12.0 h
negative: -60 | -40 | -20 | 0 | 20 | 40 | 60
one x value: 4.4 | 4.6 | 4.8 | 5.0 | 5.2 | 5.4 | 5.6
log y: 0 | 2 | 4 | 6 | 8 | 10
x = 0: aligned
x = 4: aligned
x = 10: aligned
hidden axis: none
no ticks: none
tick marks only: none
thumbnail: none
wide labels: same as scatter
at the limit: 8 numbers
strict: drawn
one byte over: 7 numbers
strict: FastChart: axis tick labels exceed the 65536-byte per-render text limit
zero shelf: at 0
