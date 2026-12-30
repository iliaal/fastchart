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
use FastChart\{ArcDiagram, BoxPlot, Chart, LineChart, ScatterChart, StockChart, Waterfall, WordCloud};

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
/* The plot gives up the same width for each line after the first. */
[$one, $two, $three] = array_map(fn($t) => plot(right($t))[2], ["Aa", "Aa\nBb", "Aa\nmid\nBb"]);
echo 'room on the right: ', $one > $two && $one - $two === $two - $three ? 'ok' : "$one $two $three", "\n";

echo "-- X labels\n";
$names = ["Aa\nBb", "gypsy\nquay", "East\nof\nthe old town"];
$charts = [
    'line' => fn() => line()->setCategoryLabels($names),
    'boxplot' => fn() => (new BoxPlot(W, H))->setBoxes([[1, 2, 3, 4, 5], [1, 2, 3, 4, 5], [1, 2, 3, 4, 5]])->setCategoryLabels($names),
    'waterfall' => fn() => (new Waterfall(W, H))->setBars(array_map(fn($n) => ['label' => $n, 'value' => 5], $names)),
    'scatter' => fn() => (new ScatterChart(W, H))->setPoints([[0, 1], [9, 5]])->setYAxisVisible(false)->setXAxisLabelFormat("%.0f\nkg\nquay"),
    'stock' => fn() => (new StockChart(W, H))->setOhlcv([[0, 10, 14, 8, 11], [864000, 10, 14, 8, 11]])->setXAxisLabelFormat("%.0f\nsec"),
];
foreach ([0, 45, 90] as $angle) {
    echo "$angle: ", second($charts['line']()->setXAxisLabelAngle($angle), 'Aa', 'Bb'), "\n";
    foreach ($charts as $name => $make) {
        echo "  $name: ", clipped($make()->setXAxisLabelAngle($angle), 8), "\n";
    }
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
/* Many lines leave some of the plot. */
echo 'forty lines: ', plot(line()->setCategoryLabels([str_repeat("a\n", 39) . 'a']))[3] > H / 3 ? 'plot kept' : 'plot lost', "\n";

echo "-- other rotated text\n";
$arc = (new ArcDiagram(W, H))->setNodes([['label' => "Aa\nBb"], ['label' => 'c']])->setLinks([['from' => 0, 'to' => 1, 'value' => 1]]);
echo 'arc: ', second($arc, 'Aa', 'Bb'), "\n";
$cloud = fn() => (new WordCloud(W, H))->setOrientation(WordCloud::ORIENT_MIXED)->setWords([
    ['text' => "alpha\nbeta", 'weight' => 9], ['text' => "Aa\nmid\nBb", 'weight' => 5],
    ['text' => "delta\nrays", 'weight' => 8], ['text' => 'one', 'weight' => 7],
    ['text' => "north\npole", 'weight' => 7], ['text' => 'two', 'weight' => 6],
]);
echo 'cloud: ', second($cloud(), 'Aa', 'Bb'), ', ', clipped($cloud(), 11), "\n";
$boxes = ink($cloud());
$touching = 0;
foreach ($boxes as $i => $a) {
    foreach (array_slice($boxes, $i + 1) as $b) {
        $touching += min($a[2], $b[2]) - max($a[0], $b[0]) > 1 && min($a[3], $b[3]) - max($a[1], $b[1]) > 1;
    }
}
echo "overlapping words: $touching\n";
?>
--EXPECT--
-- titles
x: below, inside
y: right, inside
right: left, inside
x: below, inside
y: right, inside
right: left, inside
room on the right: ok
-- X labels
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
tick mode: same plot
hidden axis: same plot
longest label first or last: same plot
90 degrees: same height
forty lines: plot kept
-- other rotated text
arc: right below
cloud: right, inside
overlapping words: 0
