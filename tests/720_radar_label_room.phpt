--TEST--
RadarChart makes room for axis labels that the edge of the canvas would cut
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{Chart, RadarChart};

const REVIEW = ['Communication', 'Technical skills', 'Leadership', 'Teamwork', 'Problem solving', 'Time management'];

function radar(int $w, int $h, array $labels, ?int $axes = null): RadarChart {
    return (new RadarChart($w, $h))->setCategoryLabels($labels)
        ->setSeries(array_fill(0, $axes ?? count($labels), 1));
}
/** Length of the first spoke, which points up. */
function radius(RadarChart $chart): int {
    preg_match('/<line x1="\S+" y1="(\d+)" x2="\S+" y2="(-?\d+)"/', $chart->renderSvg(), $m);
    return $m[1] - $m[2];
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
/** Free pixels at the left, right and bottom edge. */
function room(RadarChart $chart, int $w, int $h): array {
    $ink = ink($chart);
    return [min(array_column($ink, 0)), $w - max(array_column($ink, 2)), $h - max(array_column($ink, 3))];
}
function touching(RadarChart $chart): bool {
    $ink = ink($chart);
    foreach ($ink as $i => $a) {
        foreach (array_slice($ink, $i + 1) as $b) {
            if (min($a[2], $b[2]) > max($a[0], $b[0]) && min($a[3], $b[3]) > max($a[1], $b[1])) return true;
        }
    }
    return false;
}
/** A glyph: a bar with its foot at $from and its head at $to. */
function bar(int $from, int $to): string {
    $glyph = pack('n5', 1, $from & 0xFFFF, 0, $to, 700) . pack('n2', 3, 0) . str_repeat("\1", 4);
    foreach ([[$from, $from + 300, $to, $to - 300], [0, 0, 700, 700]] as $values) {
        foreach ($values as $i => $value) $glyph .= pack('n', ($value - ($values[$i - 1] ?? 0)) & 0xFFFF);
    }
    return $glyph . str_repeat("\0", -strlen($glyph) & 3);
}
/** A TrueType font 600 wide: the given letters are a bar from $from to $to, the others fill their width. */
function font(string $file, int $from, int $to, string $letters): string {
    $glyphs = [bar($from, $to), bar(0, 600)];
    $ids = '';
    for ($c = 32; $c < 127; $c++) $ids .= pack('n', str_contains($letters, chr($c)) ? 1 : 2);
    $tables = [
        'cmap' => pack('n4N', 0, 1, 3, 1, 12) . pack('n5', 6, 10 + 2 * 95, 0, 32, 95) . $ids,
        'glyf' => implode($glyphs),
        'head' => pack('n2N3n2', 1, 0, 0, 0, 0x5F0F3CF5, 0, 1000) . str_repeat("\0", 16)
            . pack('n4', $from & 0xFFFF, 0, $to, 700) . pack('n5', 0, 8, 2, 1, 0),
        'hhea' => pack('n5', 1, 0, 800, -200 & 0xFFFF, 0) . pack('n4', 600, 0, 0, $to)
            . pack('n3', 1, 0, 0) . str_repeat("\0", 10) . pack('n', 3),
        'hmtx' => pack('n6', 600, 0, 600, $from & 0xFFFF, 600, 0),
        'loca' => pack('N4', 0, 0, strlen($glyphs[0]), strlen(implode($glyphs))),
        'maxp' => pack('n3', 1, 0, 3) . pack('n13', 4, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0),
    ];
    $directory = pack('n6', 1, 0, count($tables), 64, 2, 48);
    $offset = 12 + 16 * count($tables);
    $data = '';
    foreach ($tables as $tag => $table) {
        $directory .= $tag . pack('N3', 0, $offset + strlen($data), strlen($table));
        $data .= $table . str_repeat("\0", -strlen($table) & 3);
    }
    file_put_contents($file, $directory . $data);
    return $file;
}
function check(string $name, bool $ok): void {
    echo $name, ': ', $ok ? 'ok' : 'FAIL', "\n";
}

// The widest canvas, 4 px apart, on which the whole circle cuts one of these; 600x400 needs no less.
for ($w = 480; radius($chart = radar($w, 480, REVIEW)) === intdiv($w, 2) - 60 && $w > 200;) $w -= 4;
check('labels fit', min(room($chart, $w, 480)) >= 1 && radius($chart) >= $w / 4 - 30);
check('enough room', radius(radar(600, 400, REVIEW)) === 140);
$svg = radar(600, 400, REVIEW)->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
check('gap kept', str_contains($svg, '<text x="435" y="129" '));
check('no labels', radius(radar(400, 400, [], 6)) === 140);

// One long label on either side is enough, and the circle shrinks no further
// than that label needs.
foreach (['left' => ['N', 'E', 'S', 'Documentation'], 'right' => ['N', 'Documentation', 'S', 'W']] as $side => $labels) {
    $chart = radar(400, 400, $labels);
    $room = room($chart, 400, 400)[$side === 'left' ? 0 : 1];
    check("$side only", $room >= 1 && $room < 9 && radius($chart) < 140 && radius($chart) > 70);
}

// Later lines of the label at the bottom.
$chart = radar(600, 400, ['N', 'E', "One\ntwo\nthree\nfour", 'W']);
$room = room($chart, 600, 400)[2];
check('bottom lines', $room >= 1 && $room < 9 && radius($chart) < 140);

// Labels that can't fit leave half the radius, and at least 40 pixels.
$long = str_repeat('Long name ', 10);
check('half', radius(radar(400, 400, ['N', $long, 'S', 'W'])) === 70);
check('at least 40', radius(radar(260, 260, ['N', $long, 'S', 'W'])) === 40);
check('small already', radius(radar(180, 180, ['N', $long, 'S', 'W'])) === 40);
check('centered label too wide', radius(radar(400, 400, [$long, 'E', 'S', 'W'])) === 140);

// A centered label beside the bottom counts from its middle, and empty labels
// take no room.
$labels = array_fill(0, 11, '');
for ($labels[5] = 'i'; ($ink = ink(radar(900, 400, $labels)))[0][2] - $ink[0][0] < 325;) $labels[5] .= 'i';
$chart = radar(400, 400, $labels);
check('centered label', room($chart, 400, 400)[1] >= 1 && radius($chart) < 140 && radius($chart) > 70);

// Where all labels fit only on a circle on which they touch, it stops before
// that, and labels that touch already keep the circle as it was.
$chart = radar(400, 400, array_fill(0, 12, 'Photographers'));
check('labels apart', !touching($chart) && radius($chart) < 140);
check('dense labels stay', radius(radar(300, 300, array_fill(0, 30, 'Photography'))) === 90);
$cases = [["Ärger\njung", 9, 290, 14], ['Ägypten', 20, 270, 8]];
foreach (['Photographers', 'Customer satisfaction'] as $text) {
    for ($axes = 7; $axes < 15; $axes++) {
        for ($size = 300; $size < 500; $size += 10) $cases[] = [$text, $axes, $size, 10];
    }
}
$touching = [];
foreach ($cases as [$text, $axes, $size, $font]) {
    $at = fn($w) => touching(radar($w, $size, array_fill(0, $axes, $text))->setFontSize($font));
    // 1200 px are wide enough for the whole circle.
    if ($at($size) && !$at(1200)) $touching[] = "$text $axes $size";
}
check('never pushed together', $touching === []);

// The label that needs the most room decides, at the top edge too.
$room = room(radar(400, 400, ['N', 'Documentation', 'S', 'Documents']), 400, 400);
check('both sides', $room[1] >= 1 && $room[1] < 9 && $room[0] > $room[1]);
$large = fn(array $labels, int $size) => radar(300, 300, $labels)->setFontSize($size);
check('top', ink($large(['N', '', '', ''], 110))[0][1] >= 1 && radius($large(['N', '', '', ''], 110)) < 90 && radius($large(['N', '', '', ''], 50)) === 90);
// Spaces are no letters. A label wider than the canvas isn't moved off its other side.
check('spaces', radius(radar(400, 400, ['N', ...array_fill(0, 8, ' '), 'Documentation'])) === radius(radar(400, 400, ['N', ...array_fill(0, 8, ''), 'Documentation'])));
$labels = array_fill(0, 24, '');
$labels[18] = 'Documentation';
for ($labels[1] = 'i'; ($ink = ink(radar(900, 400, $labels)))[0][2] - $ink[0][0] < 460;) $labels[1] .= 'i';
check('wider than the canvas', ink(radar(400, 400, $labels))[0][0] >= 0 && radius(radar(400, 400, $labels)) < 140);

// Letters of a slanted font reach past their width.
$tariff = ['A', 'B', 'C', 'Costs', 'D', 'jet', 'tariff', 'G', 'H', 'I', 'K'];
$italic = '/usr/share/fonts/truetype/dejavu/DejaVuSerif-Italic.ttf';
check('italics', !is_file($italic) || array_filter([[394, 324, 22], [368, 310, 20], [400, 400, 24]],
    fn($c) => touching(radar($c[0], $c[1], $tariff)->setFontPath($italic)->setFontSize($c[2]))) === []);

// The circle only gets smaller for a label that is cut. Then no text is near
// another or the legend, and no label is cut more than before. A label that
// fits on the smallest circle isn't cut where nothing is in the way.
$slanted = font(__DIR__ . '/720_slanted.ttf', 0, 900, 'fjt');
$sets = [$tariff, array_fill(0, 9, 'jet off'), ['', '', '', 'Photographers of', 'jet', 'f', 'Photographers of'],
    ["Three\nlines\nof it", 'tariff', "jet\noff", "One\ntwo\nthree\nfour", 'Wide fjord'], ['N', 'E', "Under\nit", 'W'], ['N', 'jet tariff', 'S', 'W']];
$legend = fn($chart, $labels) => $chart->setSeries([['label' => 'Series', 'data' => array_fill(0, count($labels), 1)]]);
$extras = [
    'labels only' => fn($chart) => $chart,
    'title' => fn($chart) => $chart->setTitle("Title of it\nand more"),
    'annotations' => fn($chart, $labels, $w) => $chart->addTextAnnotation('jet note', $w - 60, 150)->addTextAnnotation("f\nlong note", $w - 200, 280),
    'legend' => $legend,
    'legend below' => fn($chart, $labels) => $legend($chart, $labels)->setLegendPosition(Chart::LEGEND_BOTTOM_RIGHT),
];
foreach ($extras as $name => $add) {
    $wrong = $seen = [];
    foreach ($sets as $set => $labels) foreach ([null, $slanted] as $font) for ($w = 190; $w < 440; $w += 13) foreach ([250, 400] as $h) {
        $make = function () use ($labels, $font, $w, $h, $add) {
            $chart = $add(radar($w, $h, $labels)->setFontSize($w % 2 ? 11 : 16), $labels, $w);
            return $font ? $chart->setFontPath($font) : $chart;
        };
        // The same chart with a circle of $r pixels, and how far each line of its labels is past each edge.
        $with = fn($r) => $make()->setPlotRect(intdiv($w, 2) - $r, intdiv($h + ($name === 'title' ? 32 : 8), 2) - $r,
            intdiv($w, 2) + $r, intdiv($h + ($name === 'title' ? 32 : 8), 2) + $r);
        $lines = count(array_filter(explode("\n", implode("\n", $labels)), 'trim'));
        $past = fn($chart) => array_map(fn($i) => max(0, -$i[0], -$i[1], $i[2] - $w, $i[3] - $h), array_slice(ink($chart), 0, $lines));
        $full = max(40, intdiv(min($w, $h), 2) - 60);
        $half = max(40, intdiv($full, 2));
        $radius = radius($make());
        [$before, $after] = [$past($with($full)), $past($make())];
        foreach ($after as $i => $by) if ($by > $before[$i] + 0.01) $wrong[] = "$set $w $h more cut";
        if (max($before) == 0 && $radius !== $full) $wrong[] = "$set $w $h smaller";
        if ($radius < $half) $wrong[] = "$set $w $h too small";
        if ($radius < $full) {
            $seen['smaller'] = 1;
            $rects = preg_match('/<rect x="(\S+)" y="(\S+)" width="(\S+)" height="(\S+)" fill="none"/', $make()->renderSvg(), $m)
                ? [[$m[1], $m[2], $m[1] + $m[3], $m[2] + $m[4]]] : [];
            $ink = ink($make());
            foreach (array_slice($ink, 0, $lines) as $i => $a) foreach ([...array_slice($ink, $i + 1), ...$rects] as $b) {
                if (min($a[2], $b[2]) > max($a[0], $b[0]) && min($a[3], $b[3]) > max($a[1], $b[1])) $wrong[] = "$set $w $h near";
            }
        } elseif (max($before) > 0) {
            $seen['in the way'] = 1;
        }
        if ($name === 'labels only' && in_array($set, [2, 4, 5]) && max($after) > 0 && max($past($with($half))) == 0) $wrong[] = "$set $w $h cut";
    }
    check("$name, " . implode(', ', array_keys($seen)), $wrong === []);
    if ($wrong) echo implode('; ', array_slice($wrong, 0, 9)), "\n";
}

// A plot rectangle that was set keeps its size.
check('setPlotRect', radius(radar(400, 400, REVIEW)->setPlotRect(60, 60, 340, 340)) === 140);
?>
--CLEAN--
<?php
@unlink(__DIR__ . '/720_slanted.ttf');
?>
--EXPECT--
labels fit: ok
enough room: ok
gap kept: ok
no labels: ok
left only: ok
right only: ok
bottom lines: ok
half: ok
at least 40: ok
small already: ok
centered label too wide: ok
centered label: ok
labels apart: ok
dense labels stay: ok
never pushed together: ok
both sides: ok
top: ok
spaces: ok
wider than the canvas: ok
italics: ok
labels only, in the way, smaller: ok
title, in the way, smaller: ok
annotations, in the way, smaller: ok
legend, in the way, smaller: ok
legend below, in the way, smaller: ok
setPlotRect: ok
