--TEST--
Bullet, LinearMeter, Chord and Sankey labels stay inside the canvas where the plot can make room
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
    'sankey left' => sankey(700, LONG, 'Gas'),
    'sankey right' => sankey(700, 'Gas', LONG),
    'sankey both' => sankey(700, LONG, LONG),
    'sankey middle column' => sankey(600, 'Gas', 'Electricity generation and transmission losses', 'Oil'),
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
    ] as $name => $make) {
        $usual = shapes($make($label)) === shapes($make('n'));
        $seen[$name][($usual ? 'usual' : 'moved') . ', ' . (cut($make($label)) === 'inside' ? 'inside' : 'cut')] = 1;
    }
}
foreach ($seen as $name => $states) echo str_pad($name, 28), implode('; ', array_keys($states)), "\n";

echo "-- a chord circle keeps a radius of 20\n";
$radii = [];
for ($i = 1; $i <= 40; $i++) {
    preg_match('/ A(\d+)/', implode(shapes(chord(200, str_repeat('i', $i), 'i'))), $m);
    $radii[] = (int)$m[1];
}
var_dump(min($radii) >= 20 && max($radii) === $radii[0] && min($radii) < $radii[0]);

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
sankey left                 inside
sankey right                inside
sankey both                 inside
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
-- a chord circle keeps a radius of 20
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
