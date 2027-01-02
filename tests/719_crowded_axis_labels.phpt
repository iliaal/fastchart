--TEST--
Axis labels with line breaks that are close together take a layout where none touch
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{ArcDiagram, BarChart, BoxPlot, Chart, LineChart, MarimekkoChart, ParetoChart, ScatterChart, StockChart, VectorChart, ViolinPlot, Waterfall};

/** Every line of text: a box for each part of its letters, [left, top, right, bottom] along the line, and its angle. */
function lines(Chart $chart): array {
    preg_match_all('/<g transform="translate\((\S+) ([^ )]+)\)(?: rotate\((\S+?)\)(?: translate\((\S+) 0\))?)?" [^>]*><\w+ d="([^"]+)"/',
        $chart->setSvgTextMode(Chart::SVG_TEXT_PATHS)->renderSvg(), $texts, PREG_SET_ORDER);
    $lines = [];
    foreach ($texts as [, $x, $y, $angle, $shift, $path]) {
        $parts = [];
        foreach (array_slice(explode('M', $path), 1) as $part) {
            preg_match_all('/(-?[\d.]+) (-?[\d.]+)/', $part, $m);
            $parts[] = [(float)$shift + min($m[1]), min($m[2]), (float)$shift + max($m[1]), max($m[2])];
        }
        $lines[] = [(float)$x, (float)$y, deg2rad((float)$angle), $parts];
    }
    return $lines;
}
function corners(array $line, array $box): array {
    [$x, $y, $angle] = $line;
    return array_map(fn($p) => [$x + $p[0] * cos($angle) - $p[1] * sin($angle), $y + $p[0] * sin($angle) + $p[1] * cos($angle)],
        [[$box[0], $box[1]], [$box[2], $box[1]], [$box[2], $box[3]], [$box[0], $box[3]]]);
}
/** How far two boxes overlap: the least of it along their sides. */
function overlap(array $a, float $angleA, array $b, float $angleB): float {
    $least = INF;
    foreach ([$angleA, $angleA + M_PI_2, $angleB, $angleB + M_PI_2] as $way) {
        $along = fn($p) => $p[0] * cos($way) + $p[1] * sin($way);
        [$p, $q] = [array_map($along, $a), array_map($along, $b)];
        $least = min($least, min(max($p), max($q)) - max(min($p), min($q)));
        if ($least <= 0) return 0;
    }
    return $least;
}
/** Lines of text that are cut, or whose letters touch those of another, or only whose boxes do. */
function wrong(Chart $chart, int $w, int $h, bool $boxes_only = false): int {
    $wrong = 0;
    $lines = lines($chart);
    $boxes = [];
    foreach ($lines as $line) {
        $whole = [min(array_column($line[3], 0)), min(array_column($line[3], 1)), max(array_column($line[3], 2)), max(array_column($line[3], 3))];
        $boxes[] = $box = corners($line, $whole);
        $wrong += min(array_column($box, 0)) < -0.3 || max(array_column($box, 0)) > $w + 0.3
            || $line[2] && min(array_column($box, 1)) < -0.3 || max(array_column($box, 1)) > $h + 0.3;
    }
    foreach ($lines as $i => $a) {
        for ($j = $i + 1; $j < count($lines); $j++) {
            $b = $lines[$j];
            if (overlap($boxes[$i], $a[2], $boxes[$j], $b[2]) <= 0.7) continue;
            $most = 0;
            foreach ($a[3] as $p) foreach ($b[3] as $q) {
                $most = max($most, overlap(corners($a, $p), $a[2], corners($b, $q), $b[2]));
            }
            $wrong += $boxes_only || $most > 0.75;
        }
    }
    return $wrong;
}
$repeat = fn(array $names, int $n) => array_map(fn($i) => $names[$i % count($names)], range(0, $n - 1));
$values = fn(int $n) => array_map(fn($i) => 100 + $i * 37 % 900, range(1, $n));
$pairs = ["Jan\nkg", "Feb\nnet", "off\njpg"];
$rows = fn(array $names, string $key) => array_map(fn($name, $v) => ['label' => $name, $key => $v], $names, $values(count($names)));
$box = fn(string $name) => ['min' => 1, 'q1' => 2, 'median' => 3, 'q3' => 4, 'max' => 5, 'label' => $name];
$charts = [
    'LineChart' => fn($w, $h) => (new LineChart($w, $h))->setSeries([['data' => $values(16)]])->setCategoryLabels($repeat($pairs, 16)),
    'BarChart, Y labels with lines' => fn($w, $h) => (new BarChart($w, $h))->setSeries([['data' => $values(7)]])->setCategoryLabels($repeat(["Units sold\nkg\nx", 'a'], 7))->setYAxisLabelFormat("%.0f\nkg"),
    'BoxPlot' => fn($w, $h) => (new BoxPlot($w, $h))->setBoxes(array_fill(0, 12, [1, 2, 3, 4, 5]))->setCategoryLabels($repeat($pairs, 12)),
    'BoxPlot, names of the boxes' => fn($w, $h) => (new BoxPlot($w, $h))->setBoxes(array_map($box, $repeat($pairs, 12))),
    'Waterfall' => fn($w, $h) => (new Waterfall($w, $h))->setBars($rows($repeat($pairs, 14), 'value')),
    'ParetoChart' => fn($w, $h) => (new ParetoChart($w, $h))->setBars($rows($repeat(["jpg\nnet", "off\nm²"], 14), 'value')),
    'ViolinPlot' => fn($w, $h) => (new ViolinPlot($w, $h))->setGroups(array_map(fn($n) => ['label' => $n, 'values' => [1, 2, 3, 4, 9]], $repeat($pairs, 12))),
    'MarimekkoChart' => fn($w, $h) => (new MarimekkoChart($w, $h))->setColumns(array_map(fn($n, $v) => ['label' => $n, 'segments' => [['value' => $v]]], $repeat($pairs, 10), $values(10))),
    'ScatterChart' => fn($w, $h) => (new ScatterChart($w, $h))->setPoints([[0, 1], [1000, 5]])->setXAxisLabelFormat("%.0f\nitems\nsold"),
    'StockChart' => fn($w, $h) => (new StockChart($w, $h))->setOhlcv([[0, 10, 14, 8, 11], [864000, 10, 14, 8, 11]])->setXAxisLabelFormat("%.0f\nsec"),
    'VectorChart' => fn($w, $h) => (new VectorChart($w, $h))->setVectors([['x' => 0, 'y' => 0, 'dx' => 1, 'dy' => 1], ['x' => 900, 'y' => 900, 'dx' => 1, 'dy' => 1]])->setXAxisLabelFormat("%.0f\nkg"),
];
$arc = fn($w, $h, $way) => (new ArcDiagram($w, $h))->setNodes(array_map(fn($n) => ['label' => $n], $repeat($pairs, 14)))
    ->setLinks(array_map(fn($i) => ['from' => 0, 'to' => $i, 'value' => $i], range(1, 13)))->setOrientation($way);
/** Widths at which something is wrong, out of all. */
function count_wrong(callable $make, int $from): string {
    $wrong = [];
    for ($w = $from; $w <= 600; $w += 20) {
        foreach ([10, 12] as $size) if (wrong($make($w)->setFontSize($size), $w, 320)) $wrong[] = "$w/$size";
    }
    return $wrong ? implode(' ', $wrong) : 'none';
}
foreach ($charts as $name => $make) {
    foreach ([45, 90] as $angle) {
        echo "$name at $angle: ", count_wrong(fn($w) => $make($w, 320)->setXAxisLabelAngle($angle), 360), "\n";
    }
}
foreach ([ArcDiagram::ORIENT_UP, ArcDiagram::ORIENT_DOWN, ArcDiagram::ORIENT_SPLIT] as $i => $way) {
    echo 'ArcDiagram ', ['up', 'down', 'split'][$i], ': ', count_wrong(fn($w) => $arc($w, 320, $way), 360), "\n";
}
/* Smaller charts, which need other layouts than the ones above. */
$pareto = fn($w, $h) => (new ParetoChart($w, $h))->setBars($rows($repeat($pairs, 7), 'value'))->setYAxisLabelFormat("%.0f\nkg\nx");
foreach ([
    ['three-line Y labels', $pareto, 45, 12, [[320, 320], [360, 320], [400, 320]]],
    ['names of two lengths', $charts['BarChart, Y labels with lines'], 45, 9, [[200, 220], [280, 220], [360, 220]]],
    ['narrow violins', $charts['ViolinPlot'], 45, 9, [[200, 160], [240, 220], [240, 320]]],
    ['wide columns', $charts['MarimekkoChart'], 90, 15, [[320, 160], [320, 220], [320, 320]]],
] as [$name, $make, $angle, $size, $canvases]) {
    echo "$name: ", array_sum(array_map(fn($c) => wrong($make(...$c)->setXAxisLabelAngle($angle)->setFontSize($size), ...$c), $canvases)), " wrong\n";
}
/* Where there is a layout for it, the boxes around whole lines don't touch either. */
$n = 0;
foreach ([['LineChart', 90, 280], ['Waterfall', 90, 320], ['ParetoChart', 90, 300], ['MarimekkoChart', 90, 280]] as [$name, $angle, $w]) {
    $n += wrong($charts[$name]($w, 320)->setXAxisLabelAngle($angle)->setFontSize(12), $w, 320, true);
}
echo "boxes around lines: $n wrong\n";
/* Box names come from either setter. */
$names = ["Jan\nkg", "off\nnet"];
$wrong = $differ = 0;
foreach ([180, 240, 300, 400] as $w) foreach ([160, 240] as $h) foreach ([45, 90] as $angle) foreach ([8, 9, 10, 12] as $size) {
    [$own, $set] = array_map(fn($chart) => $chart->setXAxisLabelAngle($angle)->setFontSize($size), [
        (new BoxPlot($w, $h))->setBoxes(array_map($box, $repeat($names, 10))),
        (new BoxPlot($w, $h))->setBoxes(array_map($box, $repeat(['x'], 10)))->setCategoryLabels($repeat($names, 10)),
    ]);
    $differ += $own->renderSvg() !== $set->renderSvg();
    if ($w === 240 && $h === 240) $wrong += wrong($own, $w, $h);
}
echo "box names: $differ differ, $wrong wrong\n";
/* A title or number format with a line break is enough, without one in the labels. */
$plain = fn($w, $h) => (new BoxPlot($w, $h))->setBoxes(array_map($box, $repeat(['Jan', 'net sales', 'per year', '2026'], 10)));
$stock = fn($w, $h) => (new StockChart($w, $h))->setOhlcv([[0, 10, 14, 8, 11], [864000, 10, 14, 8, 11]]);
foreach ([
    'setYAxisTitle' => [$plain, 45, 12, 160, 340],
    'setSecondaryYAxisTitle' => [$plain, 45, 12, 160, 300],
    'setYAxisLabelFormat' => [$plain, 45, 10, 240, 260],
    'setXAxisLabelFormat' => [$stock, 90, 14, 240, 200],
] as $setter => [$make, $angle, $size, $h, $from]) {
    $wrong = 0;
    for ($w = $from; $w <= 400; $w += 20) {
        $chart = $make($w, $h)->setSecondaryYAxis($setter === 'setSecondaryYAxisTitle')->setXAxisLabelAngle($angle)->setFontSize($size);
        $wrong += wrong($chart->$setter(str_ends_with($setter, 'Format') ? "%.0f\nkg" : "Jan\nkg"), $w, $h);
    }
    echo "$setter: $wrong wrong\n";
}
/* A text that the chart doesn't draw changes nothing. */
$one = $repeat(['Units sold', 'per year', 'net'], 14);
$same = [];
foreach ([
    'ParetoChart' => [fn($w) => (new ParetoChart($w, 240))->setBars($rows($one, 'value')), ['setCategoryLabels' => $pairs, 'setXAxisTitle' => "a\nb"]],
    'ViolinPlot' => [fn($w) => (new ViolinPlot($w, 240))->setGroups(array_map(fn($n) => ['label' => $n, 'values' => [1, 2, 3]], $one)), ['setCategoryLabels' => $pairs, 'setYAxisTitle' => "a\nb"]],
    'MarimekkoChart' => [fn($w) => (new MarimekkoChart($w, 240))->setColumns(array_map(fn($n) => ['label' => $n, 'segments' => [['value' => 1]]], $one)), ['setXAxisLabelFormat' => "%.0f\nkg"]],
    'ScatterChart' => [fn($w) => (new ScatterChart($w, 240))->setPoints([[1e6, 1], [9e6, 5]]), ['setCategoryLabels' => $pairs]],
    'ArcDiagram' => [fn($w) => (new ArcDiagram($w, 240))->setNodes(array_map(fn($n) => ['label' => $n], $one))->setLinks([['from' => 0, 'to' => 9, 'value' => 1]]), ['setXAxisTitle' => "a\nb"]],
] as $name => [$make, $setters]) foreach ($setters as $setter => $value) foreach ([200, 300, 400] as $w) {
    $chart = fn() => $make($w)->setXAxisLabelAngle(45);
    if ($chart()->$setter($value)->renderSvg() !== $chart()->renderSvg()) $same["$name $setter"] = 1;
}
echo 'changed by a text that is not drawn: ', implode(', ', array_keys($same)) ?: 'none', "\n";
/* The labels are also clear of the nodes, which are larger the more links they have. */
function on_nodes(Chart $chart): int {
    preg_match_all('~<(?:circle|ellipse) cx="(\S+)" cy="(\S+)" rx?="(\S+)"~', $chart->setSvgTextMode(Chart::SVG_TEXT_PATHS)->renderSvg(), $nodes, PREG_SET_ORDER);
    $n = 0;
    foreach (lines($chart) as $line) {
        $box = corners($line, [min(array_column($line[3], 0)), min(array_column($line[3], 1)), max(array_column($line[3], 2)), max(array_column($line[3], 3))]);
        foreach ($nodes as [, $x, $y, $r]) {
            $r *= 0.7;
            $n += overlap($box, $line[2], [[$x - $r, $y - $r], [$x + $r, $y - $r], [$x + $r, $y + $r], [$x - $r, $y + $r]], 0) > 0.7;
        }
    }
    return $n;
}
/* One link: two large nodes next to small ones. */
$on = $wrong = 0;
foreach (["Jan\nkg", "\u{c5}\u{c4}\nx"] as $name) {
    foreach ([ArcDiagram::ORIENT_UP, ArcDiagram::ORIENT_SPLIT] as $way) {
        for ($w = 280; $w <= 460; $w += 20) {
            foreach ([9, 12] as $size) {
                $chart = (new ArcDiagram($w, 200))->setNodes(array_fill(0, 14, ['label' => $name]))
                    ->setLinks([['from' => 0, 'to' => 1, 'value' => 1]])->setOrientation($way)->setFontSize($size);
                $on += on_nodes($chart);
                $wrong += wrong($chart, $w, 200);
            }
        }
    }
}
echo "arcs with two large nodes: $wrong wrong, $on on a node\n";
?>
--EXPECT--
LineChart at 45: none
LineChart at 90: none
BarChart, Y labels with lines at 45: none
BarChart, Y labels with lines at 90: none
BoxPlot at 45: none
BoxPlot at 90: none
BoxPlot, names of the boxes at 45: none
BoxPlot, names of the boxes at 90: none
Waterfall at 45: none
Waterfall at 90: none
ParetoChart at 45: none
ParetoChart at 90: none
ViolinPlot at 45: none
ViolinPlot at 90: none
MarimekkoChart at 45: none
MarimekkoChart at 90: none
ScatterChart at 45: none
ScatterChart at 90: none
StockChart at 45: none
StockChart at 90: none
VectorChart at 45: none
VectorChart at 90: none
ArcDiagram up: none
ArcDiagram down: none
ArcDiagram split: none
three-line Y labels: 0 wrong
names of two lengths: 0 wrong
narrow violins: 0 wrong
wide columns: 0 wrong
boxes around lines: 0 wrong
box names: 0 differ, 0 wrong
setYAxisTitle: 0 wrong
setSecondaryYAxisTitle: 0 wrong
setYAxisLabelFormat: 0 wrong
setXAxisLabelFormat: 0 wrong
changed by a text that is not drawn: none
arcs with two large nodes: 0 wrong, 0 on a node
