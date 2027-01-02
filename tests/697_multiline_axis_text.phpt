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
use FastChart\{ArcDiagram, AreaChart, BarChart, BoxPlot, Chart, GanttChart, LineChart, MarimekkoChart, ParetoChart, ScatterChart, StockChart, ViolinPlot, Waterfall, WordCloud};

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
/** The same for text at 45 or 90 degrees: compares it across and along its direction. */
function touchingTilted(Chart $chart, int $angle): int {
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_PATHS)->renderSvg();
    preg_match_all('/<g transform="translate\((\S+) (\S+)\) rotate\(-' . $angle . '\)(?: translate\((\S+) 0\))?" [^>]*><\w+ d="([^"]+)"/', $svg, $texts, PREG_SET_ORDER);
    $boxes = [];
    foreach ($texts as [, $x, $y, $shift, $path]) {
        [$cos, $sin] = [cos(deg2rad($angle)), sin(deg2rad($angle))];
        [$along, $across] = [$x * $cos - $y * $sin + (float)$shift, $x * $sin + $y * $cos];
        preg_match_all('/(-?[\d.]+) (-?[\d.]+)/', $path, $points);
        $boxes[] = [$along + min($points[1]), $across + min($points[2]), $along + max($points[1]), $across + max($points[2])];
    }
    if (count($boxes) < 5) return 1000;
    $touching = 0;
    foreach ($boxes as $i => $a) {
        foreach (array_slice($boxes, $i + 1) as $b) {
            $touching += min($a[2], $b[2]) - max($a[0], $b[0]) > 1 && min($a[3], $b[3]) - max($a[1], $b[1]) > 1;
        }
    }
    return $touching;
}
/** Lines of text cut at the left or the bottom, or on another: two slanted ones, or one on a level one. */
function wrong(Chart $chart, int $angle, int $h = H): int {
    $wrong = touchingTilted($chart, $angle);
    $svg = $chart->renderSvg();
    $points = function (string $path) {
        preg_match_all('/(-?[\d.]+) (-?[\d.]+)/', $path, $m, PREG_SET_ORDER);
        return $m;
    };
    preg_match_all('/<g transform="translate\((\S+) (\S+)\)" [^>]*><\w+ d="([^"]+)"/', $svg, $level, PREG_SET_ORDER);
    $boxes = array_map(function ($text) use ($points) {
        $p = $points($text[3]);
        return [$text[1] + min(array_column($p, 1)), $text[2] + min(array_column($p, 2)),
            $text[1] + max(array_column($p, 1)), $text[2] + max(array_column($p, 2))];
    }, $level);
    preg_match_all('/<g transform="translate\((\S+) (\S+)\) rotate\(-' . $angle . '\)(?: translate\((\S+) 0\))?" [^>]*><\w+ d="([^"]+)"/', $svg, $slanted, PREG_SET_ORDER);
    [$cos, $sin] = [cos(deg2rad($angle)), sin(deg2rad($angle))];
    foreach ($slanted as [, $x, $y, $shift, $path]) {
        $cut = $on = false;
        foreach ($points($path) as [, $px, $py]) {
            $px += (float)$shift;
            [$qx, $qy] = [$x + $px * $cos + $py * $sin, $y - $px * $sin + $py * $cos];
            $cut = $cut || $qx < 0 || $qy > $h;
            foreach ($boxes as $b) $on = $on || ($qx > $b[0] + 1 && $qx < $b[2] - 1 && $qy > $b[1] + 1 && $qy < $b[3] - 1);
        }
        $wrong += $cut + $on;
    }
    return $wrong;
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
        echo "$name with six lines at $angle: ", clipped($charts[$name]()->setXAxisLabelFormat($format)->setXAxisLabelAngle($angle), 6), "\n";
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
    'task names' => fn(string $b, int $h) => (new GanttChart(W, $h))->setTasks(array_map(fn($i) => ['name' => "a\n$i", 'start' => 0, 'end' => 9e5], range(1, 8)))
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
echo 'a very long name at 45: ', $left([$long, 'a', 'b']) <= W * 2 / 5 ? 'plot kept' : 'plot lost', ', ',
    $left(['a', 'b', $long]) < $left([$long, 'a', 'b']) ? 'less for the last one' : 'as much for the last one', "\n";

/* Multi-line Y labels need their room too. This chart had 5 overlapping pairs of lines, and none on master. */
$units = fn(string $first, int $h = 230) => (new LineChart(W, $h))->setSeries([['data' => [10, 20, 15]]])
    ->setCategoryLabels([$first, 'Feb', 'Mar'])->setXAxisTitle('Month')->setYAxisLabelFormat("%.0f\nkg");
echo '480x230 with multi-line Y labels: ', touching($units("Jan\n2026")), " touching\n";
$worse = 0;
for ($h = 90; $h <= 400; $h += 5) $worse += touching($units("Jan\n2026", $h)) > 0 && touching($units('Jan', $h)) === 0;
echo "at other heights: $worse worse\n";

echo "-- rotated labels with little room between them\n";
$long = [["North\nQ1\nkg", "gypsy\njpg", "Aa\nBb\nquay"], ['a', "Units sold\nkg", "x\ny\nz"]];
foreach ([45, 90] as $angle) {
    $cases = [
        'numbers' => fn(int $w) => (new ScatterChart($w, H))->setPoints([[0, 1], [9, 5]])->setXAxisLabelFormat("%.0f\nkg\nquay"),
        'dates' => fn(int $w) => (new StockChart($w, H))->setOhlcv([[0, 10, 14, 8, 11], [864000, 10, 14, 8, 11]])->setXAxisLabelFormat("%.0f\nsec"),
        'names' => fn(int $w) => (new LineChart($w, H))->setSeries([['data' => range(1, 6)]])->setCategoryLabels([...$long[0], ...$long[1]]),
        'names in bars' => fn(int $w) => (new BarChart($w, H))->setSeries([['data' => range(1, 6)]])->setCategoryLabels([...$long[1], ...$long[0]]),
    ];
    foreach ($cases as $name => $make) {
        $touch = $cut = 0;
        /* At 90 degrees, three lines need 9 labels of about 40 pixels. */
        for ($w = $angle === 45 ? 330 : 560; $w <= 900; $w += 40) {
            $chart = $make($w)->setFontSize(9)->setXAxisLabelAngle($angle);
            $touch += touchingTilted($chart, $angle);
            $cut += min(array_column(ink($chart), 0)) < 0 || max(array_column(ink($chart), 3)) > H;
        }
        echo "$name at $angle: $touch touching, $cut cut\n";
    }
}
/* Lines keep their usual distance where that fits, get closer, then share one line. */
$texts = function (int $w, int $angle, float $usual) {
    $svg = (new ScatterChart($w, H))->setPoints([[0, 1], [9, 5]])->setFontSize(9)->setXAxisLabelFormat("%.0f\nkg")
        ->setXAxisLabelAngle($angle)->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
    if (preg_match('/<text [^>]*>4 kg</', $svg)) return 'one line';
    preg_match_all('/<text x="(\S+)"[^>]*>4</', $svg, $a);
    preg_match_all('/<text x="(\S+)"[^>]*>kg</', $svg, $b);
    $apart = min(array_filter(array_map(fn($x) => $x - end($a[1]), $b[1]), fn($d) => $d > 0));
    if ($usual === 0.0) return (string)$apart;
    return $apart < $usual - 0.5 ? 'closer' : 'usual';
};
foreach ([45, 90] as $angle) {
    $seen = [];
    $usual = (float)$texts(3000, $angle, 0);
    for ($w = 200; $w <= 1200; $w += 20) {
        $state = $texts($w, $angle, $usual);
        if (end($seen) !== $state) $seen[] = $state;
    }
    /* At 90 degrees the narrowest ones are on one line in some fonts. */
    echo "$angle, from narrow to wide: ", implode(', ', $angle === 90 ? array_slice($seen, -2) : $seen), "\n";
}
/* Room that is left goes between the lines too. */
$svg = (new ScatterChart(260, H))->setPoints([[0, 1], [9, 5]])->setFontSize(9)->setXAxisLabelFormat("%.0f\ngH\ngH")
    ->setXAxisLabelAngle(90)->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
preg_match_all('/<text x="(\S+)"[^>]*rotate[^>]*>(\d|gH)</', $svg, $m);
sort($m[1]);
$apart = array_map(fn($a, $b) => $b - $a, array_slice($m[1], 3, 6), array_slice($m[1], 4, 6));
echo 'lines and labels at 90: ', max($apart) - min($apart) < 6 ? 'evenly apart' : 'uneven: ' . implode(' ', $apart), "\n";
/* Long lines, and high or narrow charts: names and numbers stay between the plot and the edges. */
$words = "%.0f\nper year\nand head";
foreach ([
    'numbers' => fn(int $w) => (new ScatterChart($w, H))->setPoints([[0, 1], [9, 5]])->setXAxisLabelFormat($words),
    'many lines' => fn(int $w) => (new ScatterChart($w, H))->setPoints([[0, 1], [9, 5]])->setXAxisLabelFormat("%.0f\nper\nyear\nand\nhead"),
    'short numbers' => fn(int $w) => (new ScatterChart($w, H))->setPoints([[0, 1], [9, 5]])->setXAxisLabelFormat("per year and\n%.0f"),
    'names' => fn(int $w) => (new LineChart($w, H))->setSeries([['data' => range(1, 8)]])->setCategoryLabels(array_fill(0, 8, "Units sold\nper year")),
    'one long name' => fn(int $w) => (new LineChart($w, H))->setSeries([['data' => range(1, 8)]])->setCategoryLabels(["Units sold\nper year\nand head", ...array_fill(0, 7, 'a')]),
    'a long name' => fn(int $w) => (new LineChart($w, H))->setSeries([['data' => range(1, 8)]])->setCategoryLabels(["Units\nsold\nper\nyear", ...array_fill(0, 7, 'a')]),
    'dates' => fn(int $w) => (new StockChart($w, H))->setOhlcv([[0, 10, 14, 8, 11], [86400, 10, 14, 8, 11], [864000, 10, 14, 8, 11], [1000000, 10, 14, 8, 11]])->setXAxisLabelFormat("%.0f\nsec"),
] as $name => $make) {
    $cut = $above = $touch = 0;
    /* A name on one line is cut on canvases under 420, as one without line breaks is. */
    for ($w = $name === 'one long name' ? 420 : 320; $w <= 900; $w += 20) {
        $chart = $make($w)->setFontSize(9)->setXAxisLabelAngle(45);
        [, $top, , $height] = plot($chart);
        $touch += touchingTilted($chart, 45);
        foreach (ink($chart) as [$x0, $y0, $x1, $y1]) {
            $cut += $x0 < 0 || $y1 > H;
            $above += $y1 > $top + $height + 12 && $y0 < $top + $height;
        }
    }
    echo "$name: $cut cut, $above on the plot, $touch touching\n";
}
/* They don't get more room than that. */
$free = function (Chart $chart) {
    $chart->setFontSize(9)->setXAxisLabelAngle(45);
    return [min(array_column(ink($chart), 0)), H - max(array_column(ink($chart), 3))];
};
$numbers = $free((new ScatterChart(460, H))->setPoints([[0, 1], [9, 5]])->setXAxisLabelFormat($words));
$names = $free((new LineChart(400, H))->setSeries([['data' => range(1, 8)]])->setCategoryLabels(array_fill(0, 8, "Units sold\nper year\nand head")));
echo 'room left at the edges: ', max([...$numbers, ...$names]) < 34 ? 'little' : implode(' ', [...$numbers, ...$names]), "\n";
/* A right-hand title without labels next to it only needs its own room. */
$edge = fn(int $mode) => array_sum(array_slice(plot(right("Aa\nBb")->setTickMode($mode)), 0, 3, true)) - plot(right("Aa\nBb")->setTickMode($mode))[1];
echo 'right title without labels: ', $edge(Chart::TICK_NONE) > $edge(Chart::TICK_BOTH) ? 'wider plot' : 'same plot', "\n";
/* The first name only starts lower where it has to, and where it isn't cut then. */
$start = function (array $names, int $h) {
    $svg = (new LineChart(900, $h))->setSeries([['data' => range(1, count($names))]])->setFontSize(9)->setXAxisLabelAngle(90)
        ->setCategoryLabels($names)->setYAxisLabelFormat("%.0f\nkg")->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
    preg_match_all('/<text x="\S+" y="(\S+)"[^>]*rotate[^>]*>x</', $svg, $m);
    return $m[1][0] <=> $m[1][1];
};
echo 'first name lower: ', $start(["a\nx", "a\nx"], H), ' ', $start(["a\na\na\nx", ...array_fill(0, 40, "a\nx")], H), "\n";
$cut = 0;
for ($h = 100; $h <= 300; $h += 10) {
    foreach (["Units sold per year\nQ1", "a\nUnits sold per year\nQ1"] as $first) {
        $make = fn($names) => max(array_column(ink((new LineChart(W, $h))->setSeries([['data' => range(1, 30)]])->setFontSize(9)->setXAxisLabelAngle(90)
            ->setCategoryLabels($names)->setYAxisLabelFormat("%.0f\nkg\nquay")), 3)) > $h;
        $cut += $make([$first, ...array_fill(0, 29, 'a')]) && !$make([...array_fill(0, 29, 'a'), $first]);
    }
}
echo "first name cut by that: $cut\n";
/* The earlier lines of the first name aren't on the lowest Y label. */
$touch = 0;
foreach (["%.0f", "%.0f\nkg\nquay"] as $format) {
    foreach (["jpg\ngypsy\nUSD", "Units sold\nQ1"] as $first) {
        for ($n = 4; $n < 11; $n++) {
            $touch += touching((new LineChart(W, 480))->setSeries([['data' => array_fill(0, $n, 1) + [$n => 11]]])->setFontSize(8)->setXAxisLabelAngle(90)
                ->setCategoryLabels([$first, ...array_fill(0, $n, 'a')])->setYAxisLabelFormat($format));
        }
    }
}
echo "first name at 90: $touch touching\n";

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
echo 'arc, many lines: ', $node($high)[1] <= H - 12 ? 'arcs kept' : 'arcs lost', ', ', min(array_column(ink($first("Natural gas\nimports", 14)), 1)) >= 0 ? 'inside' : 'clipped', " at the top\n";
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
mt_srand(5);
$touch = 0;
for ($i = 0; $i < 60; $i++) {
    $words = [['text' => "gypsy\nquay", 'weight' => mt_rand(1, 9)]];
    for ($n = mt_rand(3, 9); $n > 0; $n--) {
        $words[] = ['text' => ["jpg", "Aa\nBb", 'Quantity', "Q1\nkg", 'I', "per year\nx"][mt_rand(0, 5)], 'weight' => mt_rand(1, 9)];
    }
    $chart = (new WordCloud(W, H))->setOrientation(mt_rand(0, 1) ? WordCloud::ORIENT_MIXED : WordCloud::ORIENT_HORIZONTAL)->setWords($words);
    $touch += touching($chart);
}
echo "60 more clouds: $touch\n";
/* Node labels with little room between the nodes. */
foreach (['up' => ArcDiagram::ORIENT_UP, 'down' => ArcDiagram::ORIENT_DOWN, 'split' => ArcDiagram::ORIENT_SPLIT] as $name => $side) {
    $touch = 0;
    for ($w = 300; $w <= 900; $w += 60) {
        $touch += touchingTilted((new ArcDiagram($w, H))->setFontSize(8)->setOrientation($side)
            ->setNodes(array_map(fn($label) => ['label' => $label], ["Aa\nx\nm", "gypsy\njpg", "the old town\nI", 'per year', "Revenue\nm\nm", "Q1\nkg"]))
            ->setLinks([['from' => 0, 'to' => 1, 'value' => 1], ['from' => 0, 'to' => 5, 'value' => 1]]), 45);
    }
    echo "arc labels, $name: $touch touching\n";
}
foreach (['up' => ArcDiagram::ORIENT_UP, 'down' => ArcDiagram::ORIENT_DOWN] as $name => $side) {
    foreach ([6, 9] as $count) {
        $touch = 0;
        for ($w = $count * 60; $w <= 900; $w += 60) {
            $nodes = [];
            for ($i = 0; $i < $count; $i++) $nodes[] = ['label' => ["gypsy\njpg\nquay", "Units sold\nQ1", 'per year', "Aa\nBb\nCc"][$i % 4]];
            $touch += touchingTilted((new ArcDiagram($w, H))->setFontSize(10)->setOrientation($side)->setNodes($nodes)
                ->setLinks([['from' => 0, 'to' => 1, 'value' => 1], ['from' => 0, 'to' => 5, 'value' => 1]]), 45);
        }
        echo "arc with $count labels, $name: $touch touching\n";
    }
}
/* Two names in turn, whose letters differ in height. */
$turn = fn(int $n) => array_map(fn($i) => $i % 2 ? "Feb\nnet" : "Jan\nkg", range(0, $n - 1));
$named = [
    'line' => fn($n) => (new LineChart(336, 320))->setSeries([['data' => range(1, $n)]])->setCategoryLabels($turn($n)),
    'pareto' => fn($n) => (new ParetoChart(420, 320))->setBars(array_map(fn($label) => ['label' => $label, 'value' => 5], $turn($n))),
    'violin' => fn($n) => (new ViolinPlot(336, 320))->setGroups(array_map(fn($label) => ['label' => $label, 'values' => [1, 2, 4, 5]], $turn($n))),
    'marimekko' => fn($n) => (new MarimekkoChart(336, 320))->setColumns(array_map(fn($label) => ['label' => $label, 'segments' => [['label' => '', 'value' => 5]]], $turn($n))),
];
foreach ($named as $name => $make) {
    foreach ([45, 90] as $angle) {
        $touch = $cut = 0;
        foreach ([[6, 10], [6, 12], [8, 12], [10, 10]] as [$n, $size]) {
            $chart = $make($n)->setFontSize($size)->setXAxisLabelAngle($angle);
            $touch += touchingTilted($chart, $angle);
            $cut += min(array_column(ink($chart), 0)) < 0;
        }
        echo "names in turn at $angle, $name: $touch touching, $cut cut\n";
    }
}
/* A long number at the first tick of a time axis. */
$days = array_map(fn($i) => [1700000000 + $i * 86400, 10, 14, 8, 11], range(0, 7));
foreach (["%.0f\nitems\nsold", "%.0f\nnet"] as $format) {
    $touch = $cut = 0;
    foreach ([8, 9, 10] as $size) {
        $chart = (new StockChart(480, H))->setOhlcv($days)->setFontSize($size)->setXAxisLabelAngle(45)->setXAxisLabelFormat($format);
        $touch += touchingTilted($chart, 45);
        $cut += min(array_column(ink($chart), 0)) < 0;
    }
    echo substr_count($format, "\n") + 1, " lines on a time axis: $touch touching, $cut cut\n";
}
$wrong = function (string $name, array $angles, array $widths, array $with, callable $make): void {
    foreach ($angles as $angle) {
        $wrong = 0;
        foreach ($widths as $w) foreach ($with as $x) $wrong += wrong($make($w, $x)->setXAxisLabelAngle($angle), $angle, 400);
        echo "$name at $angle: $wrong wrong\n";
    }
};
$wrong('times with a long first line', [45], range(450, 540, 30), ["%.1f\nnet", "%.1f\nkg\nnet"], fn($w, $format) =>
    (new StockChart($w, 400))->setOhlcv(array_slice($days, 0, 5))->setFontSize(14)->setXAxisLabelFormat($format));
$wrong('numbers with a long first line', [45], range(420, 540, 30), ["%.3f\nnet", "%.3f\nkg\nnet"], fn($w, $format) =>
    (new ScatterChart($w, 400))->setPoints([[100000, 1], [100400, 5]])->setFontSize(14)->setXAxisLabelFormat($format));
$wrong('names with a long first line', [45], range(330, 480, 30), ["Natural gas\nnet", "Natural gas\nkg\nnet"], fn($w, $name) =>
    (new LineChart($w, 400))->setSeries([['data' => range(1, 5)]])->setFontSize(14)->setCategoryLabels([$name, 'b', 'c', 'd', 'e']));
$cut = [0, 0];
foreach ([14, 16] as $size) {
    for ($w = 420; $w <= 560; $w += 20) {
        foreach ([
            (new StockChart($w, 400))->setOhlcv([[1700000000, 10, 14, 8, 11], [1700000001, 10, 14, 8, 11]])->setXAxisLabelFormat("%.1f\nnet"),
            (new LineChart($w, 400))->setSeries([['data' => [1, 2, 3]]])->setCategoryLabels(["Natural gas imports\nnet", 'b', 'c']),
        ] as $i => $chart) {
            $cut[$i] += min(array_column(ink($chart->setFontSize($size)->setXAxisLabelAngle(45)), 0)) < 0;
        }
    }
}
echo 'long first lines cut: ', implode(', ', $cut), "\n";
$wrong('uneven ticks', [45, 90], range(300, 700, 40), [8, 11, 14, 17], fn($w, $n) => (new StockChart($w, 400))
    ->setOhlcv(array_map(fn($i) => [1700000000 + $i, 10, 14, 8, 11], range(0, $n - 1)))->setFontSize(10)->setXAxisLabelFormat("%.0f\nnet"));
$wrong('values and names', [45, 90], range(350, 600, 50), [5, 8], fn($w, $n) => (new LineChart($w, 400))
    ->setSeries([['data' => range(1, $n)]])->setFontSize(10)->setYAxisLabelFormat("%.0f\nkg")->setCategoryLabels($turn($n)));
$wrong('values and bar names', [45, 90], range(390, 600, 30), [4, 6, 8], fn($w, $n) => (new ParetoChart($w, 400))
    ->setBars(array_map(fn($name) => ['label' => $name, 'value' => 5], $turn($n)))->setFontSize(10)->setValueFormat("%.0f\nkg"));
$mixed = fn(int $n) => array_map(fn($i) => ["gypsy\njpg\nquay", "Ab", "Feb\nnet\nkg", "Ill\n\nx"][$i % 4], range(0, $n - 1));
$wrong('mixed names', [45, 90], range(300, 640, 40), [5, 8, 11], fn($w, $n) => (new LineChart($w, 400))
    ->setSeries([['data' => range(1, $n)]])->setFontSize(10)->setCategoryLabels($mixed($n)));
$wrong('mixed columns', [45, 90], range(420, 640, 40), [5, 8], fn($w, $n) => (new MarimekkoChart($w, 400))->setFontSize(10)
    ->setColumns(array_map(fn($name, $i) => ['label' => $name, 'segments' => [['label' => '', 'value' => 5 + $i % 3]]], $mixed($n), range(0, $n - 1))));
foreach (['up' => ArcDiagram::ORIENT_UP, 'down' => ArcDiagram::ORIENT_DOWN, 'split' => ArcDiagram::ORIENT_SPLIT] as $name => $side) {
    $count = 0;
    foreach ([6, 9, 12] as $n) {
        for ($w = $n * 40; $w <= 700; $w += 40) {
            $count += wrong((new ArcDiagram($w, 500))->setFontSize(10)->setOrientation($side)->setNodes(array_map(fn($label) => ['label' => $label], $turn($n)))
                ->setLinks(array_map(fn($i) => ['from' => 0, 'to' => $i, 'value' => 1 + $i % 3], range(1, $n - 1))), 45, 500);
        }
    }
    echo "arcs with names in turn, $name: $count wrong\n";
}
$day = (new StockChart(W, H))->setOhlcv([$days[0]])->setXAxisLabelFormat("%.0f\nnet");
echo 'one day: ', second($day->setXAxisLabelAngle(45), '1700000000', 'net'), ', ', second($day->setXAxisLabelAngle(90), '1700000000', 'net'), "\n";
/* Labels above the baseline stay inside the canvas. */
foreach (['short' => ["Aa\nx", "gypsy\njpg", 'a', "Q1\nkg"], 'long' => ["Aa\nper year", "the old town\nI", 'per year', "Revenue\nand costs"]] as $name => $labels) {
    foreach (['wide' => 900, 'narrow' => 260] as $is => $w) {
        $cut = 0;
        for ($h = 160; $h <= 400; $h += 20) {
            $chart = (new ArcDiagram($w, $h))->setFontSize(12)->setTitle('Arcs')->setOrientation(ArcDiagram::ORIENT_DOWN)
                ->setNodes(array_map(fn($label) => ['label' => $label], $labels))
                ->setLinks([['from' => 0, 'to' => 1, 'value' => 1], ['from' => 0, 'to' => 3, 'value' => 1]]);
            $boxes = ink($chart);
            $cut += min(array_column($boxes, 0)) < 0 || min(array_column($boxes, 1)) < 0;
        }
        echo "arc labels, $name, $is: $cut cut\n";
    }
}
$low = fn(string $label, int $h) => $node((new ArcDiagram(500, $h))->setFontSize(12)->setOrientation(ArcDiagram::ORIENT_DOWN)
    ->setNodes([['label' => 'a'], ['label' => $label]])->setLinks([['from' => 0, 'to' => 1, 'value' => 1]]))[1] / $h;
echo 'arc, long labels: ', $low('Units sold per year', 160) < 0.6 ? 'one line as before' : 'one line lower', ', ',
    $low("Units sold per year\nkg", 160) > 0.6 ? 'two lines lower' : 'two lines cut', "\n";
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
480x230 with multi-line Y labels: 0 touching
at other heights: 0 worse
-- rotated labels with little room between them
numbers at 45: 0 touching, 0 cut
dates at 45: 0 touching, 0 cut
names at 45: 0 touching, 0 cut
names in bars at 45: 0 touching, 0 cut
numbers at 90: 0 touching, 0 cut
dates at 90: 0 touching, 0 cut
names at 90: 0 touching, 0 cut
names in bars at 90: 0 touching, 0 cut
45, from narrow to wide: one line, closer, usual
90, from narrow to wide: closer, usual
lines and labels at 90: evenly apart
numbers: 0 cut, 0 on the plot, 0 touching
many lines: 0 cut, 0 on the plot, 0 touching
short numbers: 0 cut, 0 on the plot, 0 touching
names: 0 cut, 0 on the plot, 0 touching
one long name: 0 cut, 0 on the plot, 0 touching
a long name: 0 cut, 0 on the plot, 0 touching
dates: 0 cut, 0 on the plot, 0 touching
room left at the edges: little
right title without labels: wider plot
first name lower: 0 1
first name cut by that: 0
first name at 90: 0 touching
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
60 more clouds: 0
arc labels, up: 0 touching
arc labels, down: 0 touching
arc labels, split: 0 touching
arc with 6 labels, up: 0 touching
arc with 9 labels, up: 0 touching
arc with 6 labels, down: 0 touching
arc with 9 labels, down: 0 touching
names in turn at 45, line: 0 touching, 0 cut
names in turn at 90, line: 0 touching, 0 cut
names in turn at 45, pareto: 0 touching, 0 cut
names in turn at 90, pareto: 0 touching, 0 cut
names in turn at 45, violin: 0 touching, 0 cut
names in turn at 90, violin: 0 touching, 0 cut
names in turn at 45, marimekko: 0 touching, 0 cut
names in turn at 90, marimekko: 0 touching, 0 cut
3 lines on a time axis: 0 touching, 0 cut
2 lines on a time axis: 0 touching, 0 cut
times with a long first line at 45: 0 wrong
numbers with a long first line at 45: 0 wrong
names with a long first line at 45: 0 wrong
long first lines cut: 0, 0
uneven ticks at 45: 0 wrong
uneven ticks at 90: 0 wrong
values and names at 45: 0 wrong
values and names at 90: 0 wrong
values and bar names at 45: 0 wrong
values and bar names at 90: 0 wrong
mixed names at 45: 0 wrong
mixed names at 90: 0 wrong
mixed columns at 45: 0 wrong
mixed columns at 90: 0 wrong
arcs with names in turn, up: 0 wrong
arcs with names in turn, down: 0 wrong
arcs with names in turn, split: 0 wrong
one day: right below, right
arc labels, short, wide: 0 cut
arc labels, short, narrow: 0 cut
arc labels, long, wide: 0 cut
arc labels, long, narrow: 0 cut
arc, long labels: one line as before, two lines lower
