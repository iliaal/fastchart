--TEST--
Date labels under StockChart and GanttChart, and Pareto percent labels, stay inside the canvas
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{Chart, GanttChart, ParetoChart, StockChart};

const W = 560;
const H = 320;
const START = 1700000000;
const DAY = 86400;

/** Canvas edges that text comes closer to than one pixel. */
function clipped(Chart $chart): string {
    $svg = $chart->renderSvg();
    preg_match('/viewBox="0 0 (\d+) (\d+)"/', $svg, $size);
    preg_match_all('/<g transform="translate\((\S+) ([^ )]+)\)(?: rotate\((\S+)\) translate\((\S+) 0\))?" [^>]*><\w+ d="([^"]+)"/', $svg, $texts, PREG_SET_ORDER);
    if (count($texts) < 4) return 'labels missing';
    $edges = [];
    foreach ($texts as [, $x, $y, $angle, $shift, $path]) {
        $sin = sin(deg2rad((float)$angle));
        $cos = cos(deg2rad((float)$angle));
        preg_match_all('/(-?[\d.]+) (-?[\d.]+)/', $path, $points, PREG_SET_ORDER);
        foreach ($points as [, $px, $py]) {
            $px += (float)$shift;
            $cx = $x + $px * $cos - $py * $sin;
            $cy = $y + $px * $sin + $py * $cos;
            if ($cx < 1) $edges['left'] = 'left';
            if ($cx > $size[1] - 1) $edges['right'] = 'right';
            if ($cy > $size[2] - 1) $edges['bottom'] = 'bottom';
        }
    }
    return $edges ? 'clipped ' . implode(' and ', $edges) : 'inside';
}
/** Position and size of the plot area. */
function plot(Chart $chart): array {
    preg_match('/<rect x="([1-9]\d*)" y="(\d+)" width="(\d+)" height="(\d+)"/', $chart->renderSvg(), $m);
    return array_map(intval(...), array_slice($m, 1));
}
function stock(int $height = H): StockChart {
    $rows = [];
    for ($i = 0; $i <= 60; $i++) {
        $rows[] = [START + $i * DAY, 100 + $i, 102 + $i, 99 + $i, 101 + $i, 100];
    }
    return (new StockChart(W, $height))->setOhlcv($rows);
}
function gantt(string $name = 'Build'): GanttChart {
    return (new GanttChart(W, H))->setTasks([
        ['name' => $name, 'start' => START, 'end' => START + 20 * DAY],
        ['name' => 'QA', 'start' => START + 10 * DAY, 'end' => START + 60 * DAY],
    ]);
}

foreach (['stock' => stock(...), 'gantt' => gantt(...)] as $type => $make) {
    foreach ([0, 45, 90] as $angle) {
        $charts = [
            'dates' => $make(),
            'large font' => $make()->setFontSize(18),
            'weeks' => $make()->setDateAxisStride(Chart::DATE_WEEK),
            'months' => $make()->setDateAxisStride(Chart::DATE_MONTH),
            'format' => $make()->setXAxisLabelFormat('second %.0f'),
        ];
        foreach ($charts as $name => $chart) {
            echo "$type $angle $name: ", clipped($chart->setXAxisLabelAngle($angle)), "\n";
        }
    }
}
$pareto = static fn() => (new ParetoChart(W, H))->setBars([['label' => 'a', 'value' => 5], ['label' => 'b', 'value' => 3]]);
$tall = (new GanttChart(240, 600))->setTasks([['name' => 'A', 'start' => START, 'end' => START + 9 * DAY]]);
echo 'tall gantt 90: ', clipped($tall->setXAxisLabelFormat('second %.0f')->setXAxisLabelAngle(90)), "\n";
echo 'pareto: ', clipped($pareto()), "\n";
echo 'pareto large font: ', clipped($pareto()->setFontSize(20)), "\n";

// Charts whose date labels take no more room keep their layout.
$usual = plot(stock()->setDateAxisStride(Chart::DATE_YEAR));
$same = [
    'labels away from the edges' => stock()->setDateAxisStride(Chart::DATE_WEEK, 2),
    'hidden x axis' => stock()->setXAxisVisible(false),
    'no labels' => stock()->setTickMode(Chart::TICK_POINTS),
];
foreach ($same as $name => $chart) {
    echo $name, ' keep the layout: ', plot($chart) === $usual ? 'yes' : 'no', "\n";
}
$rotated = static fn(string $format) => plot(stock()->setXAxisLabelAngle(90)->setXAxisLabelFormat($format));
$years = plot(stock()->setXAxisLabelAngle(90)->setDateAxisStride(Chart::DATE_YEAR));
echo 'short rotated labels share a layout: ', $rotated('%.0e') === $years ? 'yes' : 'no', "\n";
echo 'rotated labels keep the width: ', $rotated('second %.0f')[2] === $usual[2] ? 'yes' : 'no', "\n";
$thumb = static fn(int $angle) => plot(stock()->setThumbnailMode(true)->setXAxisLabelAngle($angle));
echo 'thumbnail keeps the layout: ', $thumb(90) === $thumb(0) && $thumb(0)[2] > W - 30 ? 'yes' : 'no', "\n";
[$x, , $width] = plot($pareto());
echo 'pareto keeps its right margin: ', $x + $width === W - 60 + 1 ? 'yes' : 'no', "\n";
echo 'hidden pareto axis keeps the layout: ',
    plot($pareto()->setYAxisVisible(false)->setFontSize(20))[2] === plot($pareto()->setYAxisVisible(false))[2] ? 'yes' : 'no', "\n";
echo 'plot rectangle wins: ', plot(stock()->setPlotRect(30, 20, 500, 280))[0] === 30 ? 'yes' : 'no', "\n";

// Task names already keep the first label off the left edge.
$left = static fn(bool $names, int $angle) => plot(gantt()->setShowTaskLabels($names)
    ->setXAxisLabelFormat('about the second %.0f')->setXAxisLabelAngle($angle))[0];
echo 'task names make room: ', $left(false, 0) > $left(true, 0) && $left(true, 0) === plot(gantt())[0] ? 'yes' : 'no', "\n";
echo 'part of the room: ', $left(false, 45) > $left(true, 45) && $left(true, 45) > plot(gantt())[0] ? 'yes' : 'no', "\n";

// Making room for date labels never takes room away, even when the task names
// are wider than the canvas or the canvas is too narrow for both.
$margins = static function (int $width, int $angle, int $size, Closure $make) {
    foreach ([Chart::TICK_POINTS, Chart::TICK_LABELS] as $mode) {
        [$x, $y, $w, $h] = plot($make($width)->setFontSize($size)->setXAxisLabelAngle($angle)->setTickMode($mode));
        $all[] = [$x, $width - $x - $w, H - $y - $h];
    }
    [$without, $with] = $all;
    return array_filter($without, static fn($margin, $side) => $with[$side] < $margin, ARRAY_FILTER_USE_BOTH) === [];
};
$named = static fn(int $length) => static fn(int $width) => (new GanttChart($width, H))->setTasks([
    ['name' => str_repeat('n', $length), 'start' => START, 'end' => START + 20 * DAY],
    ['name' => 'QA', 'start' => START + 10 * DAY, 'end' => START + 60 * DAY],
]);
$candles = static fn(int $width) => (new StockChart($width, H))->setOhlcv([[START, 1, 3, 1, 2, 1], [START + 9 * DAY, 2, 4, 2, 3, 1]]);
foreach ([
    'names wider than the canvas' => [[W], [52, 200], []],
    'narrow canvas' => [[60, 90, 140], [2, 20], [$candles]],
] as $name => [$widths, $lengths, $charts]) {
    $smaller = [];
    foreach ([...array_map($named, $lengths), ...$charts] as $i => $make) {
        foreach ($widths as $width) {
            foreach ([0, 45, 90] as $angle) {
                foreach ([8, 16] as $size) {
                    if (!$margins($width, $angle, $size, $make)) $smaller[] = "$i at $width px, $angle degrees, size $size";
                }
            }
        }
    }
    echo "$name: ", $smaller ? 'smaller margin in ' . implode('; ', $smaller) : 'no margin gets smaller', "\n";
}
// The axis beside such names keeps 10 px, so a label at its start needs no more.
$first = static fn(int $mode) => plot((new GanttChart(240, H))->setTasks([['name' => str_repeat('n', 52), 'start' => 19723 * DAY, 'end' => 19743 * DAY]])
    ->setDateAxisStride(Chart::DATE_YEAR)->setXAxisLabelFormat('%.0f')->setTickMode($mode));
echo 'label at the start of a short axis: ', $first(Chart::TICK_LABELS) === $first(Chart::TICK_POINTS) ? 'same layout' : 'moves the plot', "\n";
// The names themselves run off the left edge.
$last = clipped(gantt(str_repeat('task ', 10))->setFontSize(16)->setXAxisLabelAngle(90));
echo 'last label beside wide names: ', str_contains($last, 'right') ? $last : 'inside', "\n";

// Labels too long for the canvas leave the plot a usable size.
[, , $width] = plot(stock()->setXAxisLabelFormat(str_repeat('wide ', 40) . '%.0f'));
[, , $pareto_width] = plot($pareto()->setFontSize(90));
[, , , $height] = plot(stock(200)->setXAxisLabelFormat(str_repeat('wide ', 40) . '%.0f')->setXAxisLabelAngle(90));
echo 'plot keeps its room: ', $width > W / 2 && $height > 50 && $pareto_width > W / 4 ? 'yes' : "no ($width x $height, $pareto_width)", "\n";

// Measuring the labels doesn't count toward the per-render text limit.
$svg = stock()->setXAxisLabelFormat(str_repeat('x', 8000) . '%.0f')->setStrict(true)
    ->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
echo 'long labels drawn: ', preg_match_all('/x\d+<\/text>/', $svg), "\n";
?>
--EXPECT--
stock 0 dates: inside
stock 0 large font: inside
stock 0 weeks: inside
stock 0 months: inside
stock 0 format: inside
stock 45 dates: inside
stock 45 large font: inside
stock 45 weeks: inside
stock 45 months: inside
stock 45 format: inside
stock 90 dates: inside
stock 90 large font: inside
stock 90 weeks: inside
stock 90 months: inside
stock 90 format: inside
gantt 0 dates: inside
gantt 0 large font: inside
gantt 0 weeks: inside
gantt 0 months: inside
gantt 0 format: inside
gantt 45 dates: inside
gantt 45 large font: inside
gantt 45 weeks: inside
gantt 45 months: inside
gantt 45 format: inside
gantt 90 dates: inside
gantt 90 large font: inside
gantt 90 weeks: inside
gantt 90 months: inside
gantt 90 format: inside
tall gantt 90: inside
pareto: inside
pareto large font: inside
labels away from the edges keep the layout: yes
hidden x axis keep the layout: yes
no labels keep the layout: yes
short rotated labels share a layout: yes
rotated labels keep the width: yes
thumbnail keeps the layout: yes
pareto keeps its right margin: yes
hidden pareto axis keeps the layout: yes
plot rectangle wins: yes
task names make room: yes
part of the room: yes
names wider than the canvas: no margin gets smaller
narrow canvas: no margin gets smaller
label at the start of a short axis: same layout
last label beside wide names: inside
plot keeps its room: yes
long labels drawn: 5
