--TEST--
Numeric axis tick labels stay inside the canvas when they are wide
--EXTENSIONS--
fastchart
gd
--SKIPIF--
<?php
require_once __DIR__ . '/_codecs.inc';
fc_require_codecs('Png');
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{AreaChart, BarChart, BoxPlot, BubbleChart, Chart, LineChart, ParetoChart, ScatterChart, StockChart, Waterfall};

const W = 560;

/** Which canvas edges have ink within two pixels of them. */
function inkAtEdges(Chart $chart): string {
    $image = imagecreatefromstring($chart->setBackgroundColor(0xFFFFFF)->renderPng());
    $edges = [];
    foreach (['left' => [0, 1], 'right' => [W - 2, W - 1]] as $edge => $columns) {
        foreach ($columns as $x) {
            for ($y = 0; $y < imagesy($image); $y++) {
                if ((imagecolorat($image, $x, $y) & 0xFFFFFF) !== 0xFFFFFF) {
                    $edges[$edge] = $edge;
                }
            }
        }
    }
    return $edges ? 'clipped ' . implode(' and ', $edges) : 'inside';
}
/** Left and right pixel of the plot area. */
function plot(Chart $chart): array {
    preg_match('/<rect x="([1-9]\d*)" y="\d+" width="(\d+)"/', $chart->renderSvg(), $m);
    return [(int)$m[1], $m[1] + $m[2] - 1];
}
function line(float ...$values): LineChart {
    return (new LineChart(W, 300))->setSeries([['data' => $values]]);
}

$big = [120000000, 380000000, 500000000];
$series = [['data' => $big]];
$rows = [];
for ($i = 0; $i < 5; $i++) {
    $rows[] = [1700000000 + $i * 86400, 2e8 + $i * 1e6, 2.1e8, 1.9e8, 2.05e8, 100];
}
$charts = [
    'line' => line(...$big),
    'line format' => line(1000, 250000)->setYAxisLabelFormat('$%.2f'),
    'line negative' => line(-120000000, 50000000),
    'line log' => line(1, 1e10)->setYAxisScale(Chart::SCALE_LOG),
    'line range' => line(1, 2)->setYAxisRange(0, 9000000000, 3000000000),
    'line title' => line(1, 9e9)->setYAxisTitle('Revenue'),
    'line large font' => line(...$big)->setFontSize(16),
    'line right axis' => (new LineChart(W, 300))->setSecondaryYAxis(true)
        ->setSeries([['data' => [1, 2, 3]], ['data' => $big, 'axis' => 'right']]),
    'area' => (new AreaChart(W, 300))->setSeries($series),
    'area right axis' => (new AreaChart(W, 300))->setSecondaryYAxis(true)
        ->setSeries([['data' => [1, 2, 3]], ['data' => $big, 'axis' => 'right']]),
    'bar' => (new BarChart(W, 300))->setSeries($series),
    'horizontal bar' => (new BarChart(W, 300))->setOrientation(BarChart::BAR_HORIZONTAL)
        ->setSeries($series)->setXAxisLabelFormat('$%.2f'),
    'scatter y' => (new ScatterChart(W, 300))->setPoints([[1, 1e8], [2, 5e8]]),
    'scatter x' => wideX(),
    'bubble' => (new BubbleChart(W, 300))->setPoints([[1, 1e8, 3], [2, 5e8, 5]]),
    'waterfall' => (new Waterfall(W, 300))->setBars([['label' => 'a', 'value' => 5e8], ['label' => 'b', 'value' => -1e8]]),
    'box plot' => (new BoxPlot(W, 300))->setBoxes([['min' => 1e8, 'q1' => 2e8, 'median' => 3e8, 'q3' => 4e8, 'max' => 5e8]]),
    'pareto' => (new ParetoChart(W, 300))->setBars([['label' => 'a', 'value' => 5e8], ['label' => 'b', 'value' => 1e8]]),
    'stock' => (new StockChart(W, 300))->setOhlcv($rows),
];
foreach ($charts as $name => $chart) {
    echo str_pad($name, 16), inkAtEdges($chart), "\n";
}

function wideX(): ScatterChart {
    return (new ScatterChart(W, 300))->setPoints([[8e8, 1], [9e8, 5]])->setXAxisLabelFormat('about $%.2f USD');
}
$usual = plot(line(1, 5));
$same = [
    'labels that fit' => line(100000, 500000),
    'hidden y axis' => line(...$big)->setYAxisVisible(false),
    'hidden x axis' => wideX()->setXAxisVisible(false),
    'no labels' => line(...$big)->setTickMode(Chart::TICK_POINTS),
    'no x labels' => wideX()->setTickMode(Chart::TICK_POINTS),
];
foreach ($same as $name => $chart) {
    echo $name, ' keep the layout: ', plot($chart) === $usual ? 'yes' : 'no', "\n";
}
$pareto = static fn(float $max) => (new ParetoChart(W, 300))->setBars([['label' => 'a', 'value' => $max]]);
echo 'hidden pareto axis keeps the layout: ', plot($pareto(5e8)->setYAxisVisible(false)) === plot($pareto(5)) ? 'yes' : 'no', "\n";
echo 'plot rectangle wins: ', plot(line(...$big)->setPlotRect(30, 20, 500, 250))[0] === 30 ? 'yes' : 'no', "\n";

// Labels wider than a third of the canvas leave the plot a usable width.
[$x0, $x1] = plot(line(1, 5)->setYAxisLabelFormat(str_repeat('wide ', 40) . '%.0f'));
echo 'plot keeps its room: ', $x0 < W / 2 && $x1 - $x0 > W / 3 ? 'yes' : 'no', "\n";
$tiny = (new LineChart(120, 90))->setSeries([1, 5e8]);
echo 'tiny canvas keeps the layout: ', plot($tiny) === plot($tiny->setTickMode(Chart::TICK_POINTS)) ? 'yes' : 'no', "\n";

// Measuring the labels doesn't count toward the per-render text limit.
$svg = line(1, 5)->setYAxisLabelFormat(str_repeat('x', 8000) . '%.0f')->setStrict(true)
    ->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
echo 'long labels drawn: ', preg_match_all('/x\d<\/text>/', $svg), "\n";
?>
--EXPECT--
line            inside
line format     inside
line negative   inside
line log        inside
line range      inside
line title      inside
line large font inside
line right axis inside
area            inside
area right axis inside
bar             inside
horizontal bar  inside
scatter y       inside
scatter x       inside
bubble          inside
waterfall       inside
box plot        inside
pareto          inside
stock           inside
labels that fit keep the layout: yes
hidden y axis keep the layout: yes
hidden x axis keep the layout: yes
no labels keep the layout: yes
no x labels keep the layout: yes
hidden pareto axis keeps the layout: yes
plot rectangle wins: yes
plot keeps its room: yes
tiny canvas keeps the layout: yes
long labels drawn: 5
