--TEST--
Bullet, LinearMeter, Chord and Sankey labels stay inside the canvas where the plot can make room, without new overlaps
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
use FastChart\{BulletChart, Chart, ChordDiagram, LinearMeter, SankeyChart};

const LONG = 'Electricity generation losses';

/** Canvas edges with ink within one pixel of them. */
function cut(Chart $chart): string {
    $image = imagecreatefromstring($chart->setBackgroundColor(0xFFFFFF)->renderPng());
    [$w, $h] = [imagesx($image), imagesy($image)];
    $edges = [];
    for ($x = 0; $x < $w; $x++) {
        if (imagecolorat($image, $x, 0) & 0xFFFFFF ^ 0xFFFFFF) $edges['top'] = 1;
        if (imagecolorat($image, $x, $h - 1) & 0xFFFFFF ^ 0xFFFFFF) $edges['bottom'] = 1;
    }
    for ($y = 0; $y < $h; $y++) {
        if (imagecolorat($image, 0, $y) & 0xFFFFFF ^ 0xFFFFFF) $edges['left'] = 1;
        if (imagecolorat($image, $w - 1, $y) & 0xFFFFFF ^ 0xFFFFFF) $edges['right'] = 1;
    }
    return $edges ? 'cut at ' . implode(', ', array_keys($edges)) : 'inside';
}
/** Everything drawn except the text and the background. */
function shapes(Chart $chart): array {
    preg_match_all('/<(?:rect|path|polygon|line|circle) [^>]*>/',
        $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
    return array_slice($m[0], 1);
}
/** Ink of each line of text: left, top, right, bottom. */
function ink(Chart $chart): array {
    preg_match_all('~<g transform="translate\((\S+) (\S+)\)" fill="[^"]*"><path d="([^"]*)"~',
        $chart->setSvgTextMode(Chart::SVG_TEXT_PATHS)->renderSvg(), $m, PREG_SET_ORDER);
    return array_map(function ($line) {
        preg_match_all('/(-?[\d.]+)[ ,](-?[\d.]+)/', $line[3], $points);
        return [$line[1] + min($points[1]), $line[2] + min($points[2]),
            $line[1] + max($points[1]), $line[2] + max($points[2])];
    }, $m);
}
/** The node rectangles of a Sankey chart. */
function nodes(Chart $chart): array {
    preg_match_all('/<rect x="(\S+)" y="(\S+)" width="14" height="(\S+)" fill="none"/', implode(shapes($chart)), $m, PREG_SET_ORDER);
    return array_map(fn($n) => [$n[1], $n[2], $n[1] + 14, $n[2] + $n[3]], $m);
}
/** Whether two texts, or a text and one of the boxes, overlap. */
function overlap(Chart $chart, array $boxes = []): bool {
    $ink = ink($chart);
    foreach ($ink as $i => $a) {
        foreach ([...array_slice($ink, $i + 1), ...$boxes] as $b) {
            if (min($a[2], $b[2]) - max($a[0], $b[0]) > 0.5 && min($a[3], $b[3]) - max($a[1], $b[1]) > 0.5) return true;
        }
    }
    return false;
}
function bullet(int $w, int $h, float $value = 275, ?float $target = 250, string $format = '%.0f'): BulletChart {
    $chart = (new BulletChart($w, $h))->setRange(0, 300)->setValue($value)->setValueFormat($format);
    return $target === null ? $chart : $chart->setTarget($target);
}
function meter(int $orientation, int $w, int $h, float $value = 75, string $format = '%.0f'): LinearMeter {
    return (new LinearMeter($w, $h))->setOrientation($orientation)
        ->setRange(0, 100)->setValue($value)->setValueFormat($format);
}
/** Two nodes at three and nine o'clock. */
function chord(int $size, string $right, string $left): ChordDiagram {
    return (new ChordDiagram($size, $size))->setNodes([['label' => $right], ['label' => $left]])
        ->setLinks([['from' => 0, 'to' => 1, 'value' => 1]]);
}
/** One node in each column. */
function sankey(int $w, string ...$labels): SankeyChart {
    $links = [];
    for ($i = 1; $i < count($labels); $i++) {
        $links[] = ['from' => $i - 1, 'to' => $i, 'value' => 1];
    }
    return (new SankeyChart($w, 200))
        ->setNodes(array_map(fn($label) => ['label' => $label], $labels))->setLinks($links);
}
/** A label in the middle column, below everything in the last one. */
function branch(int $w, string $label): SankeyChart {
    return sankey($w, 'Gas', 'Oil', $label, 'Coal')->setLinks([['from' => 0, 'to' => 1, 'value' => 1],
        ['from' => 0, 'to' => 2, 'value' => 1], ['from' => 1, 'to' => 3, 'value' => 1]]);
}
[$h, $v] = [LinearMeter::METER_HORIZONTAL, LinearMeter::METER_VERTICAL];

echo "-- labels that get room\n";
$charts = [
    'bullet target' => bullet(560, 120)->setTitle('Revenue'),
    'bullet font 14' => bullet(400, 110)->setFontSize(14),
    'bullet font 24, no target' => bullet(600, 114, 275, null)->setFontSize(24),
    'bullet font 20, thinner bar' => bullet(600, 130)->setFontSize(20),
    'bullet wide value' => bullet(560, 200, 300, null, 'about %.0f units sold'),
    'bullet wide target' => bullet(560, 200, 150, 0, 'about %.0f units sold today'),
    'meter value' => meter($h, 400, 74),
    'meter wide value' => meter($h, 560, 200, 100, 'about %.0f units sold'),
    'meter wide value, left' => meter($h, 560, 200, 0, 'about %.0f units sold'),
    'vertical meter minimum' => meter($v, 260, 200)->setRange(-1e12, 5),
    'vertical meter maximum' => meter($v, 260, 200)->setRange(0, 1e13),
    'chord right' => chord(560, 'Customer acquisition', 'Gas'),
    'chord left' => chord(560, 'Gas', 'Customer acquisition'),
    'chord with an unused node' => chord(560, 'Customer acquisition', 'Gas')
        ->setNodes([['label' => 'Customer acquisition'], ['label' => 'Gas'], ['label' => 'Oil'], ['label' => 'Coal']])
        ->setLinks([['from' => 0, 'to' => 1, 'value' => 1]]),
    'sankey left' => sankey(700, LONG, 'Gas'),
    'sankey right' => sankey(700, 'Gas', LONG),
    'sankey both' => sankey(700, LONG, LONG),
    'sankey nodes in reverse' => sankey(700, 'Gas', LONG)->setNodes([['label' => LONG], ['label' => 'Gas']])
        ->setLinks([['from' => 1, 'to' => 0, 'value' => 1]]),
    'sankey middle column' => branch(600, 'Electricity generation and transmission losses'),
];
foreach ($charts as $name => $chart) {
    echo str_pad($name, 28), cut($chart), "\n";
}

echo "-- the value stays below the title\n";
foreach ([
    [10, meter($h, 400, 120)],
    [10, bullet(400, 100, 75, null)],
    [14, bullet(400, 130, 75, 50)->setFontSize(14)],
] as [$size, $chart]) {
    preg_match_all('/<text x="\S+" y="(\d+)[^>]*>(75|Load)</', $chart->setTitle('Load')
        ->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
    $y = array_combine($m[2], $m[1]);
    var_dump($y['75'] - $y['Load'] >= 1.4 * $size);
}

echo "-- a label too long to fit changes nothing\n";
$label = str_repeat('m', 200);
var_dump(shapes(sankey(700, $label, 'Gas')) === shapes(sankey(700, 'Gas', 'Gas')));
var_dump(shapes(sankey(700, 'Gas', $label)) === shapes(sankey(700, 'Gas', 'Gas')));
var_dump(shapes(chord(560, $label, 'Gas')) === shapes(chord(560, 'Gas', 'Gas')));
var_dump(shapes(meter($v, 300, 200, 50, "$label%.0f")) === shapes(meter($v, 300, 200, 50)));

$wide = meter($v, 260, 200)->setRange(-1e16, 5);
var_dump(shapes($wide->setValue(-1e16)) === shapes(meter($v, 260, 200, 0)));
// Neither does the label of a node with no flow, which isn't drawn.
$nodes = [['label' => 'Gas'], ['label' => 'Oil'], ['label' => 'Customer acquisition']];
var_dump(shapes(chord(560, 'Gas', 'Oil')->setNodes($nodes)
    ->setLinks([['from' => 0, 'to' => 1, 'value' => 1]])) === shapes(chord(560, 'Gas', 'Oil')));

echo "-- every size either has its labels inside or keeps the usual layout\n";
$seen = [];
for ($i = 1; $i <= 90; $i++) {
    $label = str_repeat('n', $i);
    foreach ([
        'sankey left' => fn($s) => sankey(600, $s, 'Gas'),
        'sankey right' => fn($s) => sankey(600, 'Gas', $s),
        'chord' => fn($s) => chord(600, $s, 'Gas'),
        'vertical meter' => fn($s) => meter($v, 600, 100)->setRange(-10 ** strlen($s), 5),
        // 8 pt is 10.67 px, drawn as 11.
        'vertical meter, 8 pt' => fn($s) => meter($v, 300, 100, 5, '%.0f ' . strtr($s, 'n', 'i'))->setFontSize(8),
    ] as $name => $make) {
        $usual = shapes($make($label)) === shapes($make('n'));
        $seen[$name][($usual ? 'usual' : 'moved') . ', ' . (cut($make($label)) === 'inside' ? 'inside' : 'cut')] = 1;
    }
}
foreach ($seen as $name => $states) echo str_pad($name, 28), implode('; ', array_keys($states)), "\n";

echo "-- only the label left of a chord circle ends there\n";
preg_match_all('/text-anchor="(\w+)"/', chord(560, 'Gas', 'Oil')->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
echo implode(' ', $m[1]), "\n";

echo "-- a chord circle keeps a radius of 20\n";
$radii = [];
for ($i = 1; $i <= 40; $i++) {
    preg_match('/ A(\d+)/', implode(shapes(chord(200, str_repeat('i', $i), 'i'))), $m);
    $radii[] = (int)$m[1];
}
var_dump(min($radii) >= 20 && max($radii) === $radii[0] && min($radii) < $radii[0]);

echo "-- no label runs into another label, a node or the title\n";
mt_srand(690);
$names = ['Gas', 'Imported gas supply', 'Gas network', 'Industrial customers', 'Oil', 'Paid search',
    'Residential heating', "Wind\nand solar power", 'Electricity generation'];
$titles = ['', 'Load', "Energy flows\nin the first quarter of the year", "By source\nand use\nlast year and this year so far"];
$moved = $overlaps = ['sankey' => 0, 'chord' => 0, 'vertical meter' => 0];
for ($i = 0; $i < 600; $i++) {
    $pick = fn() => $names[mt_rand(0, 8)];
    $title = $titles[mt_rand(0, 3)];
    $font = [8, 10, 12, 16][mt_rand(0, 3)];
    $count = mt_rand(3, 9);
    $flows = [];
    for ($node = 1; $node < $count; $node++) {
        $flows[] = ['from' => mt_rand(max(0, $node - 3), $node - 1), 'to' => $node, 'value' => mt_rand(1, 20) ** 2];
    }
    // Later nodes in earlier columns.
    if ($i % 2) $flows = array_map(fn($f) => ['from' => $count - 1 - $f['from'], 'to' => $count - 1 - $f['to']] + $f, $flows);
    $nodes = $short = [];
    for ($node = 0; $node < $count; $node++) {
        $nodes[] = ['label' => $pick()];
        $short[] = ['label' => 'i'];
    }
    [$width, $height] = [mt_rand(400, 900), mt_rand(240, 500)];
    $format = '%.0f ' . $pick();
    foreach ([
        'sankey' => fn($nodes) => (new SankeyChart($width, $height))->setNodes($nodes)->setLinks($flows),
        'chord' => fn($nodes) => (new ChordDiagram($width, $width))->setNodes($nodes)->setLinks($flows),
        'vertical meter' => fn($nodes) => meter($v, $width - 200, $height, $height % 101, $nodes === $short ? '' : $format),
    ] as $name => $make) {
        $chart = $make($nodes)->setTitle($title)->setFontSize($font);
        if (shapes($chart) === shapes($make($short)->setTitle($title)->setFontSize($font))) continue;
        $moved[$name]++;
        $overlaps[$name] += (int)overlap($chart, nodes($chart));
    }
}
foreach ($moved as $name => $n) echo str_pad($name, 28), $n ? 'moved' : 'never moved', ", $overlaps[$name] overlaps\n";

echo "-- charts that stay as they are, since their labels would overlap\n";
$same = fn(Chart $a, Chart $b) => var_dump(shapes($a) === shapes($b));
$title = "The same title on each line\nThe same title on each line\nThe same title on each line\nThe same title on each line";
$long = 'Electricity generation and transmission losses';
$same(sankey(640, $long, 'Gas')->setTitle($title), sankey(640, 'i', 'Gas')->setTitle($title));
$same(sankey(700, 'Gas', 'Gas network', $long)->setTitle("Oil\nOil\nOil\nOil"), sankey(700, 'i', 'i', 'i')->setTitle("Oil\nOil\nOil\nOil"));
// The second label of the middle column passes below the thin node of the last one, but not below its label.
$thin = fn(string $second, string $last) => (new SankeyChart(800, 200))
    ->setNodes(array_map(fn($label) => ['label' => $label], ['Gas', 'Oil', $second, 'Coal', $last]))
    ->setLinks([['from' => 0, 'to' => 1, 'value' => 1], ['from' => 0, 'to' => 2, 'value' => 1],
        ['from' => 0, 'to' => 3, 'value' => 1000], ['from' => 1, 'to' => 4, 'value' => 1]]);
$same($thin($long, LONG), $thin('i', 'i'));
$same(sankey(500, 'Imported gas supply', 'Gas network', 'Industrial customers'), sankey(500, 'i', 'i', 'i'));

echo "-- a title between the columns doesn't keep them from moving\n";
$columns = fn(Chart $chart) => array_column(nodes($chart), 0);
var_dump($columns(sankey(630, LONG, LONG)->setTitle("Energy by quarter\nEnergy by quarter\nEnergy by quarter")) === $columns(sankey(630, LONG, LONG)));

echo "-- the value and a title of two lines\n";
$two = "Revenue this year\nQuarter to date";
$overlaps = 0;
for ($i = 165; $i <= 220; $i++) {
    $overlaps += overlap(bullet(300, $i, 150, 140)->setTitle($two)) + overlap(meter($h, 300, $i, 50)->setTitle($two));
}
echo "$overlaps overlaps\n";
/* A wide value stays centered on the bar's end beside the title, and where the canvas is too narrow for it. */
$x = fn(Chart $chart) => preg_match('/<text x="(\d+)"[^>]*middle/', $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m) ? (int)$m[1] : 0;
$wide = 'about %.0f units sold';
var_dump($x(bullet(560, 110, 300, null, $wide)) < 500);
echo $x(bullet(560, 110, 300, null, $wide)->setTitle($two)), "\n";
echo $x(bullet(300, 200, 300, null, "$wide in all stores since the start of the year")), "\n";

echo "-- sankey columns keep a quarter of the canvas\n";
$widths = [];
for ($i = 1; $i <= 90; $i++) {
    $columns = array_column(nodes(sankey(600, 'i', str_repeat('i', $i * 2))), 0);
    $widths[] = max($columns) + 14 - min($columns);
}
var_dump(min($widths) >= 150 && min($widths) < 170 && max($widths) > 300);

echo "-- short canvases with a title\n";
$heights = ['bullet' => [], 'meter' => []];
for ($i = 74; $i <= 140; $i++) {
    if ($i >= 114) $heights['bullet'][] = cut(bullet(400, $i)->setTitle('Revenue'));
    $heights['meter'][] = cut(meter($h, 400, $i)->setTitle('Load'));
}
foreach ($heights as $name => $states) echo str_pad($name, 28), implode('; ', array_unique($states)), "\n";

echo "-- the usual layouts\n";
$first = fn(Chart $chart) => preg_match('/<rect x="(\d+)" y="(\d+)" width="(\d+)" height="(\d+)"/', shapes($chart)[0], $m)
    ? implode(' ', array_slice($m, 1)) : '?';
echo $first(bullet(560, 200)), "\n", $first(meter($h, 400, 200)), "\n", $first(meter($v, 400, 200)), "\n";
preg_match_all('/<rect x="(\d+)"/', implode(shapes(sankey(700, 'Gas', 'Oil', 'Coal'))), $m);
echo implode(' ', array_unique($m[1])), "\n";

echo "-- setPlotRect() is followed as given\n";
echo $first(bullet(560, 100)->setPlotRect(10, 40, 550, 90)), "\n";
echo $first(meter($h, 400, 100)->setFontSize(20)->setPlotRect(10, 40, 390, 90)), "\n";
echo $first(meter($v, 400, 100, 5, 'n%.0f' . LONG)->setPlotRect(10, 10, 30, 90)), "\n";
preg_match_all('/<rect x="(\d+)"/', implode(shapes(sankey(700, LONG, LONG)->setPlotRect(10, 10, 690, 190))), $m);
echo implode(' ', array_unique($m[1])), "\n";
var_dump(shapes(chord(560, LONG, LONG)->setPlotRect(10, 10, 550, 550))
    === shapes(chord(560, 'Gas', 'Gas')->setPlotRect(10, 10, 550, 550)));
foreach ([bullet(560, 200, 300, 300, 'about %.0f units sold'), meter($h, 560, 200, 100, 'about %.0f units sold')] as $chart) {
    preg_match_all('/<text x="(\d+)"[^>]*middle/', $chart->setPlotRect(10, 60, 550, 90)
        ->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
    echo implode(' ', $m[1]), "\n";
}
?>
--EXPECT--
-- labels that get room
bullet target               inside
bullet font 14              inside
bullet font 24, no target   inside
bullet font 20, thinner bar inside
bullet wide value           inside
bullet wide target          inside
meter value                 inside
meter wide value            inside
meter wide value, left      inside
vertical meter minimum      inside
vertical meter maximum      inside
chord right                 inside
chord left                  inside
chord with an unused node   inside
sankey left                 inside
sankey right                inside
sankey both                 inside
sankey nodes in reverse     inside
sankey middle column        inside
-- the value stays below the title
bool(true)
bool(true)
bool(true)
-- a label too long to fit changes nothing
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
-- every size either has its labels inside or keeps the usual layout
sankey left                 usual, inside; moved, inside; usual, cut
sankey right                usual, inside; moved, inside; usual, cut
chord                       usual, inside; moved, inside; usual, cut
vertical meter              usual, inside; moved, inside; usual, cut
vertical meter, 8 pt        usual, inside; moved, inside; usual, cut
-- only the label left of a chord circle ends there
end
-- a chord circle keeps a radius of 20
bool(true)
-- no label runs into another label, a node or the title
sankey                      moved, 0 overlaps
chord                       moved, 0 overlaps
vertical meter              moved, 0 overlaps
-- charts that stay as they are, since their labels would overlap
bool(true)
bool(true)
bool(true)
bool(true)
-- a title between the columns doesn't keep them from moving
bool(true)
-- the value and a title of two lines
0 overlaps
bool(true)
500
240
-- sankey columns keep a quarter of the canvas
bool(true)
-- short canvases with a title
bullet                      inside
meter                       inside
-- the usual layouts
60 88 441 37
60 58 281 47
164 42 25 129
140 343 546
-- setPlotRect() is followed as given
10 40 541 51
10 40 381 51
10 10 21 81
10 676
bool(true)
550 550
550
