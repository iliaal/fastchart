--TEST--
Multi-line axis titles, X labels and rotated words keep every line, in reading order
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{ArcDiagram, AreaChart, BarChart, BoxPlot, Chart, GanttChart, LineChart, ScatterChart, StockChart, Waterfall, WordCloud};

const W = 480;
const H = 320;

/** Bounds of every drawn line of text: [left, top, right, bottom]. */
function ink(Chart $chart): array {
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_PATHS)->renderSvg();
    preg_match_all('/<g transform="translate\((\S+) ([^ )]+)\)(?: rotate\((\S+?)\)(?: translate\((\S+) 0\))?)?" [^>]*><\w+ d="([^"]+)"/', $svg, $texts, PREG_SET_ORDER);
    $boxes = [];
    foreach ($texts as [, $x, $y, $angle, $shift, $path]) {
        $sin = sin(deg2rad((float)$angle));
        $cos = cos(deg2rad((float)$angle));
        preg_match_all('/(-?[\d.]+) (-?[\d.]+)/', $path, $points, PREG_SET_ORDER);
        $xs = $ys = [];
        foreach ($points as [, $px, $py]) {
            $px += (float)$shift;
            $xs[] = $x + $px * $cos - $py * $sin;
            $ys[] = $y + $px * $sin + $py * $cos;
        }
        $boxes[] = [min($xs), min($ys), max($xs), max($ys)];
    }
    return $boxes;
}
function clipped(Chart $chart, int $least): string {
    $boxes = ink($chart);
    if (count($boxes) < $least) return 'text missing';
    $edges = [];
    foreach ($boxes as [$left, $top, $right, $bottom]) {
        if (!($left >= 0)) $edges['left'] = 'left';
        if (!($right <= W)) $edges['right'] = 'right';
        if (!($bottom <= H)) $edges['bottom'] = 'bottom';
    }
    return $edges ? 'clipped ' . implode(' and ', $edges) : 'inside';
}
/** Where line "two" starts, seen from line "one". */
function second(Chart $chart, string $one, string $two): string {
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
    $at = [];
    foreach ([$one, $two] as $text) {
        if (!preg_match('/<text x="(\S+)" y="(\S+)"[^>]*>' . $text . '</', $svg, $m)) return 'missing';
        $at[] = [(float)$m[1], (float)$m[2]];
    }
    $way = [];
    if ($at[1][0] > $at[0][0] + 5) $way[] = 'right';
    if ($at[1][0] < $at[0][0] - 5) $way[] = 'left';
    if ($at[1][1] > $at[0][1] + 5) $way[] = 'below';
    return implode(' ', $way);
}
function line(string $x = 'x', string $y = 'y'): LineChart {
    return (new LineChart(W, H))->setSeries([['data' => [1, 5, 3]]])->setXAxisTitle($x)->setYAxisTitle($y);
}
function right(string $title): LineChart {
    return line()->setSeries([['data' => [1, 5]], ['data' => [1e5, 9e5], 'axis' => 'right']])
        ->setSecondaryYAxis(true)->setSecondaryYAxisTitle($title);
}
/** How many pairs of lines of text cover the same pixels. */
function touching(Chart $chart): int {
    $boxes = ink($chart);
    $touching = 0;
    foreach ($boxes as $i => $a) {
        foreach (array_slice($boxes, $i + 1) as $b) {
            $touching += min($a[2], $b[2]) - max($a[0], $b[0]) > 1 && min($a[3], $b[3]) - max($a[1], $b[1]) > 1;
        }
    }
    return $touching;
}
/** Where a line of text is anchored: [x, y]. */
function anchor(Chart $chart, string $text): array {
    preg_match('/<text x="(\S+)" y="(\S+)"[^>]*>' . $text . '</', $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
    return [(float)$m[1], (float)$m[2]];
}
/** Position and size of the plot area. */
function plot(Chart $chart): array {
    preg_match('/<rect x="([1-9]\d*)" y="(\d+)" width="(\d+)" height="(\d+)"/', $chart->renderSvg(), $m);
    return array_map(intval(...), array_slice($m, 1));
}

echo "-- titles\n";
foreach (["Aa\nBb", "Aa\nmid\nBb"] as $title) {
    echo 'x: ', second(line(x: $title), 'Aa', 'Bb'), ', ', clipped(line(x: $title), 10), "\n";
    echo 'y: ', second(line(y: $title), 'Aa', 'Bb'), ', ', clipped(line(y: $title), 10), "\n";
    echo 'right: ', second(right($title), 'Aa', 'Bb'), ', ', clipped(right($title), 10), "\n";
}
/* The right-hand title's lines stay clear of wide tick labels. */
foreach (["Aa\nBb", "Aa\nmid\nBb"] as $title) {
    foreach (['%.0f', '%.0f USD'] as $format) {
        $boxes = ink(right($title)->setFontSize(16)->setYAxisLabelFormat($format));
        $lines = array_splice($boxes, -substr_count($title, "\n") - 1);
        echo "right title beside \"$format\": ", min(array_column($lines, 0)) > max(array_column($boxes, 2)) ? 'clear' : 'over the labels', "\n";
    }
}

echo "-- X labels\n";
$names = ["Aa\nBb", "gypsy\nquay", "East\nof\nthe old town"];
$charts = [
    'line' => fn() => line()->setCategoryLabels($names),
    'boxplot' => fn() => (new BoxPlot(W, H))->setBoxes([[1, 2, 3, 4, 5], [1, 2, 3, 4, 5], [1, 2, 3, 4, 5]])->setCategoryLabels($names),
    'waterfall' => fn() => (new Waterfall(W, H))->setBars(array_map(fn($n) => ['label' => $n, 'value' => 5], $names)),
    'scatter' => fn() => (new ScatterChart(W, H))->setPoints([[0, 1], [9, 5]])->setYAxisVisible(false)->setXAxisLabelFormat("%.0f\nkg\nquay"),
    'stock' => fn() => (new StockChart(W, H))->setOhlcv([[0, 10, 14, 8, 11], [864000, 10, 14, 8, 11]])->setXAxisLabelFormat("%.0f\nsec"),
];
/* Short tick labels leave a two-line title more of its room, so it takes less from the plot. */
$taken = fn(float $most) => array_reduce(["Aa", "Aa\nBb"], fn($width, $title) => plot(right($title)
    ->setSeries([['data' => [1, 5]], ['data' => [1, $most], 'axis' => 'right']]))[2] - $width, 0);
echo 'right title beside short labels: ', abs($taken(9)) < abs($taken(9e5)) ? 'takes less' : 'takes as much', "\n";
foreach ([0, 45, 90] as $angle) {
    echo "$angle: ", second($charts['line']()->setXAxisLabelAngle($angle), 'Aa', 'Bb'), "\n";
    foreach ($charts as $name => $make) {
        echo "  $name: ", clipped($make()->setXAxisLabelAngle($angle), 8), "\n";
    }
}
/* The first tick's lines have room on the left. */
foreach (['scatter' => "%.0f\na\nb\nc\nd\ne", 'stock' => "%.0f\na\nb\nc\nd\ne"] as $name => $format) {
    foreach ([45, 90] as $angle) {
        echo "$name with six lines at $angle: ", clipped($charts[$name]()->setXAxisLabelFormat($format)->setXAxisLabelAngle($angle), 12), "\n";
    }
}
/* A rotated label's last line stands at the tick, where a one-line label does. */
foreach ([45, 90] as $angle) {
    $last = fn(string $label) => anchor(line()->setCategoryLabels(['a', $label, 'c'])->setXAxisLabelAngle($angle), 'Bb')[0];
    echo "$angle: last line ", abs($last("Aa\nmid\nBb") - $last('Bb')) <= 1 ? 'at the tick' : 'off the tick', "\n";
}
/* No room is taken for labels that aren't drawn. */
foreach (['tick mode' => fn($c) => $c->setTickMode(Chart::TICK_POINTS), 'hidden axis' => fn($c) => $c->setXAxisVisible(false)] as $name => $set) {
    echo "$name: ", plot($set($charts['line']())) === plot($set(line()->setCategoryLabels(['a', 'b', 'c']))) ? 'same plot' : 'smaller plot', "\n";
}
/* The label with the most lines counts wherever it stands. */
$size = fn(array $names, int $angle = 0) => plot(line()->setCategoryLabels($names)->setXAxisLabelAngle($angle))[3];
echo 'longest label first or last: ', $size(["a\nb\nc", 'a', 'b']) === $size(['a', 'b', "a\nb\nc"]) ? 'same plot' : 'different plot', "\n";
/* At 90 degrees more lines take width, not height. */
echo '90 degrees: ', $size(["a\nb\nc", 'a', 'b'], 90) === $size(['a', 'a', 'b'], 90) ? 'same height' : 'less height', "\n";
/* At 45 degrees short lines fit in the room that a one-line label gets. */
echo '45 degrees: ', $size(["a\nb", 'a', 'b'], 45) === $size(['a', 'a', 'b'], 45) ? 'same height' : 'less height', ', ',
    $size([str_repeat("abc\n", 5) . 'abc', 'a', 'b'], 45) < $size(['a', 'a', 'b'], 45) ? 'less height' : 'same height', " for six lines\n";
echo 'line break at the end: ', $size(["a\n", 'a', 'b']) === $size(['a', 'a', 'b']) ? 'same height' : 'less height', "\n";
/* Many lines leave some of the plot. */
echo 'forty lines: ', plot(line()->setCategoryLabels([str_repeat("a\n", 39) . 'a']))[3] > H / 3 ? 'plot kept' : 'plot lost', "\n";

/* Labels that aren't drawn take no room either: every second one, or more than the data has. */
$plain = plot(line()->setCategoryLabels(['a', 'b', 'c']));
foreach ([0, 45, 90] as $angle) {
    $sizes = array_map(fn($c) => plot($c->setXAxisLabelAngle($angle)), [
        line()->setCategoryLabels(['a', 'b', 'c'])->setXLabelStride(2),
        line()->setCategoryLabels(['a', "b\nb\nb", 'c'])->setXLabelStride(2),
        line()->setCategoryLabels(['a', 'b', 'c', "d\nd\nd"]),
        (new BarChart(W, H))->setSeries([['data' => [1, 5, 3]]])->setXAxisTitle('x')->setYAxisTitle('y')->setCategoryLabels(['a', 'b', 'c', "d\nd\nd"]),
        (new AreaChart(W, H))->setSeries([['data' => [1, 5, 3]]])->setXAxisTitle('x')->setYAxisTitle('y')->setCategoryLabels(['a', 'b', 'c', "d\nd\nd"]),
    ]);
    echo "undrawn labels at $angle: ", count(array_unique(array_column($sizes, 3))) === 1
        && count(array_unique(array_column(array_slice($sizes, 0, 3), 0))) === 1 ? 'same plot' : 'smaller plot', "\n";
}
/* On a short chart, later lines leave the tick labels, row names and titles of the Y axis their room. */
$short = [
    'numbers' => fn(string $b, int $h) => (new LineChart(W, $h))->setSeries([['data' => [10, 20, 15]]])->setCategoryLabels(['a', $b, 'c']),
    'right numbers' => fn(string $b, int $h) => (new LineChart(W, $h))->setSeries([['data' => [0, 1]], ['data' => [10, 21], 'axis' => 'right']])
        ->setSecondaryYAxis(true)->setYAxisRange(0, 1)->setCategoryLabels([$b, 'c']),
    'title' => fn(string $b, int $h) => (new LineChart(W, $h))->setSeries([['data' => [10, 20, 15]]])->setCategoryLabels(['a', $b, 'c'])->setYAxisTitle('Units sold in the year'),
    'right title' => fn(string $b, int $h) => (new LineChart(W, $h))->setSeries([['data' => [1, 5]], ['data' => [1, 9], 'axis' => 'right']])
        ->setSecondaryYAxis(true)->setSecondaryYAxisTitle('Units sold in the year')->setCategoryLabels([$b, 'c']),
    'bar names' => fn(string $b, int $h) => (new BarChart(W, $h))->setSeries([['data' => [1, 5, 3]]])->setOrientation(BarChart::BAR_HORIZONTAL)
        ->setCategoryLabels(["a\nb", "c\nd", "e\nf"])->setXAxisLabelFormat('%.0f' . substr($b, 1)),
    'task names' => fn(string $b, int $h) => (new GanttChart(W, $h))->setTasks(array_map(fn($i) => ['name' => "a\n$i", 'start' => 0, 'end' => 9e5], range(1, 7)))
        ->setXAxisLabelFormat('%.0f' . substr($b, 1)),
];
foreach ($short as $name => $make) {
    $worse = $lower = 0;
    for ($h = 90; $h <= 260; $h++) {
        [$one, $two] = [$make('b', $h), $make("b\nb\nb", $h)];
        $top = fn($chart) => min(array_column(ink($chart), 1)) < 0;
        /* The names and numbers of the Y axis, and the titles, are left or right of the plot. */
        $side = function ($chart) {
            [$x, , $w] = plot($chart);
            $boxes = array_values(array_filter(ink($chart), fn($b) => $b[2] < $x || $b[0] > $x + $w));
            $n = 0;
            foreach ($boxes as $i => $a) foreach (array_slice($boxes, $i + 1) as $b) {
                $n += min($a[2], $b[2]) - max($a[0], $b[0]) > 0 && min($a[3], $b[3]) - max($a[1], $b[1]) > 0;
            }
            return $n;
        };
        $worse += $side($two) > 0 && $side($one) === 0 || $top($two) && !$top($one);
        $lower += plot($two)[3] < plot($one)[3];
    }
    echo "short chart, $name: $worse worse", $lower ? '' : ', no room taken', "\n";
}
/* The first of several rotated names starts inside the left edge. */
foreach (['line' => LineChart::class, 'bar' => BarChart::class] as $name => $class) {
    $cut = 0;
    foreach (["January\n2026", "the old town\nNorth\nx", "a\nb\nc\nd"] as $label) {
        foreach ([2, 4, 9] as $n) {
            foreach ([10, 14] as $size) {
                $chart = (new $class(W, H))->setFontSize($size)->setSeries([['data' => range(1, $n)]])
                    ->setCategoryLabels([$label, ...array_fill(0, $n - 1, 'b')])->setXAxisLabelAngle(45);
                $cut += min(array_column(ink($chart), 0)) < 0;
            }
        }
    }
    echo "first name at 45, $name: $cut cut\n";
}
$left = fn(array $names) => plot(line()->setCategoryLabels($names)->setXAxisLabelAngle(45))[0];
$long = "a very long name of a place that is far away\nb";
echo 'a very long name at 45: ', $left([$long, 'a', 'b']) <= W / 3 ? 'plot kept' : 'plot lost', ', ',
    $left(['a', 'b', $long]) < $left([$long, 'a', 'b']) ? 'less for the last one' : 'as much for the last one', "\n";

echo "-- other rotated text\n";
$arc = (new ArcDiagram(W, H))->setNodes([['label' => "Aa\nBb"], ['label' => 'c']])->setLinks([['from' => 0, 'to' => 1, 'value' => 1]]);
echo 'arc: ', second($arc, 'Aa', 'Bb'), "\n";
/* The last node's label stays inside the right edge, and one above a node stays off it. */
$three = fn(int $side, string $label = "Aa\nmid\nBb") => (new ArcDiagram(W, H))->setFontSize(18)->setOrientation($side)
    ->setNodes([['label' => 'c'], ['label' => $label]])->setLinks([['from' => 0, 'to' => 1, 'value' => 1]]);
foreach (['split' => ArcDiagram::ORIENT_SPLIT, 'down' => ArcDiagram::ORIENT_DOWN] as $name => $side) {
    echo "arc $name: ", clipped($three($side), 4), "\n";
}
echo 'arc with letters below the line: ', clipped($three(ArcDiagram::ORIENT_SPLIT, "a_\na_\na_")->setFontSize(24), 4), "\n";
preg_match_all('/<circle cx="\S+" cy="(\S+)"/', $three(ArcDiagram::ORIENT_DOWN)->renderSvg(), $nodes);
echo 'arc down: last line ', anchor($three(ArcDiagram::ORIENT_DOWN), 'Bb')[1] < (float)$nodes[1][0] ? 'above' : 'below', " its node\n";
/* A label above the first node slides along its own direction into the canvas, with room at the top. */
$first = fn(string $label, float $size, string $title = '') => (new ArcDiagram(W, H))->setFontSize($size)->setOrientation(ArcDiagram::ORIENT_DOWN)->setTitle($title)
    ->setNodes([['label' => $label], ['label' => 'c'], ['label' => 'd']])->setLinks([['from' => 0, 'to' => 1, 'value' => 1], ['from' => 1, 'to' => 2, 'value' => 1]]);
foreach (["LA\n1", "New York\n2026", "a\nb\nc\nd"] as $label) {
    foreach (['', 'Flights'] as $title) {
        $wrong = [];
        for ($size = 8; $size <= 14; $size++) {
            $boxes = ink($first($label, $size, $title));
            if (min(array_column($boxes, 0)) < 0) $wrong['left'] = 1;
            if (min(array_column($boxes, 1)) < 0) $wrong['top'] = 1;
        }
        echo 'arc, first label', $title ? ' under a title' : '', ': ', $wrong ? 'clipped ' . implode(' and ', array_keys($wrong)) : 'inside', "\n";
    }
}
$node = fn(ArcDiagram $chart) => preg_match('/<circle cx="(\S+)" cy="(\S+)"/', $chart->renderSvg(), $m) ? [(float)$m[1], (float)$m[2]] : [0, 0];
$at = function (string $label, float $size, int $of) {
    $labels = ['c', 'c', 'c'];
    $labels[$of] = $label;
    $chart = (new ArcDiagram(W, H))->setFontSize($size)->setOrientation(ArcDiagram::ORIENT_DOWN)
        ->setNodes(array_map(fn($l) => ['label' => $l], $labels))
        ->setLinks([['from' => 0, 'to' => 1, 'value' => 1], ['from' => 1, 'to' => 2, 'value' => 1], ['from' => 2, 'to' => 0, 'value' => 1]]);
    preg_match_all('/<circle cx="(\S+)" cy="(\S+)"/', $chart->renderSvg(), $m, PREG_SET_ORDER);
    $m = array_values(array_unique($m, SORT_REGULAR));
    [$x, $y] = anchor($chart, '2026');
    return [$x - $m[$of][1], $y - $m[$of][2]];
};
[$left, $middle] = [$at("N\nN\n2026", 14, 0), $at("N\nN\n2026", 14, 1)];
echo 'arc, a label that slides: ', $left[0] > $middle[0] + 5 && abs(array_sum($left) - array_sum($middle)) <= 3 ? 'along its direction' : 'elsewhere', "\n";
echo 'arc, one line: ', abs($at('2026', 72, 0)[0] - $at('2026', 72, 1)[0]) <= 1 ? 'at its node' : 'moved', "\n";
$tops = array_map(fn($label) => min(array_column(ink($first($label, 20, 'Flights')), 1)), ["a\nb\nc\nd\ne", 'a']);
echo 'arc, a high label under a title: ', $tops[0] >= $tops[1] ? 'below its top' : 'over it', "\n";
$high = $first(str_repeat("Natural gas\n", 14) . 'a', 20);
echo 'arc, many lines: ', $node($high)[1] <= H / 2 + 10 ? 'arcs kept' : 'arcs lost', ', ', min(array_column(ink($first("Natural gas\nimports", 14)), 1)) >= 0 ? 'inside' : 'clipped', " at the top\n";
/* A lone word is near the middle of the canvas, both of its lines together. */
$lone = ink((new WordCloud(W, H))->setOrientation(WordCloud::ORIENT_HORIZONTAL)->setWords([['text' => "Ag\nAg", 'weight' => 1]]));
$middle = ($lone[0][1] + $lone[1][3]) / 2;
echo 'lone word: ', abs($middle - H / 2) < 11 ? 'centered' : "at $middle", "\n";
$cloud = fn() => (new WordCloud(W, H))->setOrientation(WordCloud::ORIENT_MIXED)->setWords([
    ['text' => "alpha\nbeta", 'weight' => 9], ['text' => "Aa\nmid\nBb", 'weight' => 5],
    ['text' => "delta\nrays", 'weight' => 8], ['text' => 'one', 'weight' => 7],
    ['text' => "north\npole", 'weight' => 7], ['text' => 'two', 'weight' => 6],
]);
echo 'cloud: ', second($cloud(), 'Aa', 'Bb'), ', ', clipped($cloud(), 11), "\n";
echo "overlapping words: ", touching($cloud()), "\n";
?>
--EXPECT--
-- titles
x: below, inside
y: right, inside
right: left, inside
x: below, inside
y: right, inside
right: left, inside
right title beside "%.0f": clear
right title beside "%.0f USD": clear
right title beside "%.0f": clear
right title beside "%.0f USD": clear
-- X labels
right title beside short labels: takes less
0: below
  line: inside
  boxplot: inside
  waterfall: inside
  scatter: inside
  stock: inside
45: right below
  line: inside
  boxplot: inside
  waterfall: inside
  scatter: inside
  stock: inside
90: right
  line: inside
  boxplot: inside
  waterfall: inside
  scatter: inside
  stock: inside
scatter with six lines at 45: inside
scatter with six lines at 90: inside
stock with six lines at 45: inside
stock with six lines at 90: inside
45: last line at the tick
90: last line at the tick
tick mode: same plot
hidden axis: same plot
longest label first or last: same plot
90 degrees: same height
45 degrees: same height, less height for six lines
line break at the end: same height
forty lines: plot kept
undrawn labels at 0: same plot
undrawn labels at 45: same plot
undrawn labels at 90: same plot
short chart, numbers: 0 worse
short chart, right numbers: 0 worse
short chart, title: 0 worse
short chart, right title: 0 worse
short chart, bar names: 0 worse
short chart, task names: 0 worse, no room taken
first name at 45, line: 0 cut
first name at 45, bar: 0 cut
a very long name at 45: plot kept, less for the last one
-- other rotated text
arc: right below
arc split: inside
arc down: inside
arc with letters below the line: inside
arc down: last line above its node
arc, first label: inside
arc, first label under a title: inside
arc, first label: inside
arc, first label under a title: inside
arc, first label: inside
arc, first label under a title: inside
arc, a label that slides: along its direction
arc, one line: at its node
arc, a high label under a title: below its top
arc, many lines: arcs kept, inside at the top
lone word: centered
cloud: right, inside
overlapping words: 0
