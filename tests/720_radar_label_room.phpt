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
function check(string $name, bool $ok): void {
    echo $name, ': ', $ok ? 'ok' : 'FAIL', "\n";
}

// 400x400 has a radius of 140 and needs less for these; 600x400 doesn't.
$chart = radar(400, 400, REVIEW);
check('labels fit', min(room($chart, 400, 400)) >= 1 && radius($chart) < 140 && radius($chart) >= 70);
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

// A plot rectangle that was set keeps its size.
check('setPlotRect', radius(radar(400, 400, REVIEW)->setPlotRect(60, 60, 340, 340)) === 140);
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
setPlotRect: ok
