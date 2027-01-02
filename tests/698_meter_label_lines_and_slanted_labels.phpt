--TEST--
Two-line values of BulletChart and LinearMeter get room, and slanted Sankey labels stay off the next node
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{BulletChart, Chart, LinearMeter, SankeyChart};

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
/** The outlined rectangles: the bar of a meter, the nodes of a Sankey chart. */
function boxes(Chart $chart): array {
    preg_match_all('/<rect x="(\S+)" y="(\S+)" width="(\S+)" height="(\S+)" fill="none"/', $chart->renderSvg(), $m, PREG_SET_ORDER);
    return array_map(fn($b) => [$b[1], $b[2], $b[1] + $b[3], $b[2] + $b[4]], $m);
}
/** What is wrong with the text: cut at an edge, on other text, or on a box. */
function wrong(Chart $chart, float $by = 0.5): string {
    preg_match('/width="(\d+)" height="(\d+)"/', $chart->renderSvg(), $size);
    [$ink, $wrong] = [ink($chart), []];
    if (count($ink) < 2) return 'text missing';
    $overlap = fn($a, $b) => min($a[2], $b[2]) - max($a[0], $b[0]) > $by && min($a[3], $b[3]) - max($a[1], $b[1]) > $by;
    foreach ($ink as $i => $a) {
        if ($a[0] < 0 || $a[1] < 0 || $a[2] > $size[1] || $a[3] > $size[2]) $wrong['cut'] = 1;
        foreach (array_slice($ink, $i + 1) as $b) if ($overlap($a, $b)) $wrong['on text'] = 1;
        foreach (boxes($chart) as $b) if ($overlap($a, $b)) $wrong['on a box'] = 1;
    }
    return $wrong ? implode(', ', array_keys($wrong)) : 'fine';
}
/** The states in order, each once. */
function states(callable $make, iterable $sizes): string {
    $seen = [];
    foreach ($sizes as $size) {
        $state = wrong($make($size));
        if (end($seen) !== $state) $seen[] = $state;
    }
    return implode('; ', $seen);
}
function bullet(int $h, string $format = "%.0f\nkg", ?float $target = null, string $title = ''): BulletChart {
    $chart = (new BulletChart(400, $h))->setRange(0, 100)->setValue(75)->setValueFormat($format)->setTitle($title);
    return $target === null ? $chart : $chart->setTarget($target);
}
function meter(int $h, string $format = "%.0f\nkg", string $title = ''): LinearMeter {
    return (new LinearMeter(400, $h))->setRange(0, 100)->setValue(75)->setValueFormat($format)->setTitle($title);
}

echo "-- from short canvases to high ones\n";
foreach (['two lines' => "%.0f\nkg", 'three lines' => "%.1f\nmillion\ntons", 'an empty line' => "%.0f\n\nkg"] as $name => $format) {
    foreach (['', 'Load', "Load\nthis year"] as $title) {
        $lines = substr_count($title, "\n") + (int)($title !== '');
        echo "$name, title of $lines\n";
        echo '  meter: ', states(fn($h) => meter($h, $format, $title), range(180 + 30 * $lines, 300)), "\n";
        echo '  bullet: ', states(fn($h) => bullet($h, $format, null, $title), range(180 + 30 * $lines, 300)), "\n";
        echo '  bullet with a target: ', states(fn($h) => bullet($h, $format, 2, $title), range(240 + 30 * $lines, 330)), "\n";
    }
}

echo "-- as soon as the bar and one value line fit, no line is cut\n";
$bar = fn(Chart $chart) => array_slice(boxes($chart)[0], 1, 3);
$rows = function (Chart $chart, string $text): array {
    preg_match_all('/<text x="\S+" y="([\d.]+)"[^>]*>' . $text . '</', $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
    return array_map('floatval', $m[1]);
};
/* The space that a second line takes, and where a one-line title ends. */
$line = $rows(bullet(300), 'kg')[0] - $rows(bullet(300), '0')[0];
$end = $rows(meter(300, title: 'Load'), 'Load')[0];
$end += ($end - 12) / 4;
foreach (['' => 2, 'Load' => $end] as $title => $top) {
    foreach (['meter' => [16, 15, meter(...)], 'bullet' => [6, 15, fn($h, $f, $t) => bullet($h, $f, null, $t)],
        'bullet with a target' => [6, 30, fn($h, $f, $t) => bullet($h, $f, 50, $t)]] as $name => [$above, $below, $make]) {
        $least = (int)ceil($top + $above + 14 + 12 + $below + $line + 3 + 2) + 1;
        $cut = 0;
        for ($h = $least; $h < $least + 80; $h++) $cut += str_contains(wrong($make($h, "%.0f\nkg", $title)), 'cut');
        echo $name, $title ? ' with a title' : '', ": $cut cut\n";
    }
}

echo "-- under a high title: a value on the title with room left below, a bar moved up, and one line as before\n";
$title = "A title that is as wide\nas most of the bar below it\nand takes most of the canvas";
$seen = $room = $up = $before = 0;
for ($h = 80; $h <= 200; $h++) {
    [$two, $one] = array_map(fn($format) => meter($h, $format, $title)->setValue(50), ["%.0f\nkg", '%.0f']);
    $below = fn($chart) => $h - max(array_column(ink($chart), 3));
    if (str_contains(wrong($two), 'on text')) $room += $below($two) > 8;
    if (!str_contains(wrong($one), 'on text')) continue;
    $seen++;
    $up += $bar($two)[0] < $bar($one)[0];
    $before += $below($one) > 8;
}
echo $seen > 9 ? 'meter' : 'not seen', ": $room, $up, ", $before > 3 ? 'yes' : 'no', "\n";

echo "-- one line stays where it was\n";
$value = fn(Chart $chart) => preg_match('/y="(\d+)"[^>]*text-anchor="middle"[^>]*>75</', $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m) ? (int)$m[1] : 0;
echo $bar(meter(200, '%.0f'))[0] - $value(meter(200, '%.0f')), ' ', $bar(bullet(200, '%.0f'))[0] - $value(bullet(200, '%.0f')), "\n";

echo "-- blank lines at the end of a format take no room\n";
foreach (["%.0f\n" => '%.0f', "%.0f\n \n" => '%.0f', "%.0f\nkg\n" => "%.0f\nkg"] as $blank => $format) {
    $moved = 0;
    for ($h = 62; $h <= 200; $h += 2) {
        foreach (['', 'Load'] as $title) {
            foreach ([fn($f) => meter($h, $f, $title), fn($f) => bullet($h, $f, null, $title), fn($f) => bullet($h, $f, 50, $title)] as $make) {
                $moved += $bar($make($blank)) !== $bar($make($format));
            }
        }
    }
    echo "$moved moved\n";
}

echo "-- setPlotRect() is followed as given\n";
echo implode(' ', $bar(meter(200)->setPlotRect(10, 60, 390, 90))), "\n", implode(' ', $bar(bullet(200, "%.0f\nkg", 50)->setPlotRect(10, 60, 390, 90))), "\n";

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
/** A row of nodes with a flow from each to the next. */
function sankey(int $width, string $font, float $size, array $labels): SankeyChart {
    $links = [];
    for ($i = 1; $i < count($labels); $i++) $links[] = ['from' => $i - 1, 'to' => $i, 'value' => 1];
    return (new SankeyChart($width, 200))->setNodes(array_map(fn($label) => ['label' => $label], $labels))
        ->setLinks($links)->setLabelFont($font, $size);
}

echo "-- slanted labels: canvases where one is cut, or on a node, and an upright one is not\n";
$all = implode(range('A', 'z'));
$upright = font(__DIR__ . '/698_slanted_not.ttf', 0, 600, $all);
foreach ([
    'to the right' => [0, 800, $all, 'Gas network'],
    'to the left' => [-300, 600, $all, 'Gas network'],
    'last letter' => [0, 800, 'ks', 'Gas network'],
    'first line' => [0, 800, 'ks', "Gas network\nand storage"],
    'last line' => [0, 800, 'ks', "Gas storage\nand network"],
] as $name => [$from, $to, $leaning, $middle]) {
    $font = font(__DIR__ . '/698_slanted_' . strtr($name, ' ', '_') . '.ttf', $from, $to, $leaning);
    $cut = $moved = 0;
    foreach ([10, 14] as $size) {
        for ($w = 38 * $size; $w <= 900; $w += 2) {
            $both = fn($labels) => array_map(fn($f) => wrong(sankey($w, $f, $size, $labels), 1.5), [$upright, $font]);
            $cut += $both(['Natural gas imports', '', 'Residential customers']) === ['fine', 'cut'];
            [$old, $new] = $both(['Natural gas imports', $middle, 'Industry']);
            $moved += $new === 'on a box' && $old === 'fine';
        }
    }
    echo "$name: $cut, $moved\n";
}
/* On these canvases all labels fit, though only their slant is close to the next node. */
$font = font(__DIR__ . '/698_slanted_tight.ttf', 0, 800, $all);
foreach ([
    [530, 10, ['Natural gas imports', 'Gas network', 'Industry']],
    [532, 10, ['Natural gas imports', 'Gas network', 'Industry']],
    [600, 12, ['Natural gas imports', 'Gas network', 'Industry']],
    [546, 10, ['Gas', 'Gas network', 'Residential customers']],
    [548, 10, ['Gas', 'Gas network', 'Residential customers']],
] as [$width, $size, $labels]) {
    echo "$width wide: ", wrong(sankey($width, $font, $size, $labels), 1.5), "\n";
}
/* Without the slant, margins fit these labels. With it, the middle one would reach the last node. */
$serif = '/usr/share/fonts/truetype/dejavu/DejaVuSerif-Italic.ttf';
$labels = ['Source', 'Output', 'Customer tariff'];
echo '520 wide: ', is_file($serif) ? wrong(sankey(520, $serif, 16, $labels)) : 'fine', "\n";
$ks = font(__DIR__ . '/698_slanted_ks.ttf', 0, 800, 'ks');
echo '498 wide: ', wrong(sankey(498, $ks, 16, ['Output', 'Source', 'Gas network']), 1.5), "\n";
/* The slant is cut by less than a pixel with them. */
$ks = font(__DIR__ . '/698_slanted_ks.ttf', 0, 750, 'ks');
echo '1220 wide: ', wrong(sankey(1220, $ks, 14, ['Source', 'Gas', 'Residential customers']), 1.5), "\n";
$cut = $moved = 0;
foreach ([650, 700, 750, 800] as $lean) {
    $font = font(__DIR__ . "/698_slanted_$lean.ttf", 0, $lean, 'ft');
    foreach ([10, 13, 16] as $size) {
        for ($w = 24 * $size; $w <= 900; $w += 2) {
            if (wrong(sankey($w, $upright, $size, $labels), 1.5) !== 'fine') continue;
            $wrong = wrong(sankey($w, $font, $size, $labels), 1.5);
            $cut += $wrong === 'cut';
            $moved += $wrong === 'on a box';
        }
    }
}
echo "other widths: $cut, $moved\n";
/* A label whose first letter leans left stays off its own node too: in italics, and here. */
$serif22 = fn($labels) => is_file($serif) ? wrong(sankey(744, $serif, 22, $labels)) : 'fine';
echo 'italics: ', $serif22(['Source', 'journal off', 'Customer tariff']), ', ', $serif22(['Customer tariff', 'journal off', 'Source']), "\n";
$moved = 0;
foreach ([-250, -150, -100] as $lean) {
    $font = font(__DIR__ . "/698_slanted_both_$lean.ttf", $lean, 600 - $lean, 'jf');
    foreach ([10, 14, 18, 22, 26] as $size) {
        if ($size * -$lean / 750 > 5) continue; // on its node with the usual gap
        for ($w = 38 * $size; $w <= 900; $w += 3) {
            foreach ([['Source', 'journal off', 'Industry'], ['Customer tariff', 'journal off', 'Output']] as $labels) {
                $chart = sankey($w, $font, $size, $labels);
                $moved += ink($chart)[1][0] < boxes($chart)[1][2];
            }
        }
    }
}
echo "on its own node: $moved\n";
/* No label gets on a node to keep another inside, or for a slant that ends within a longer line. */
$nodes = fn(SankeyChart $chart) => str_contains(wrong($chart), 'on a box') ? 'on a node' : 'off the nodes';
echo 'italics: ', is_file($serif) ? $nodes(sankey(827, $serif, 23, ['Source', 'jet fuel tariff', "Industrial use\nPeak tariff"])) : 'off the nodes', ', ',
    is_file($serif) ? $nodes(sankey(688, $serif, 20, ['Source', 'journal off', 'Customer tariff'])) : 'off the nodes', "\n";
$moved = 0;
foreach ([700, 800, 900, 1000] as $lean) {
    $font = font(__DIR__ . "/698_slanted_short_$lean.ttf", 0, $lean, 'ft');
    foreach ([10, 14, 18, 22] as $size) {
        for ($w = 24 * $size; $w <= 900; $w += 2) {
            foreach ([['Source', 'jet fuel tariff', "Industrial use\nPeak tariff"], ['Source', 'sales off', 'Customer tariff']] as $labels) {
                if ($nodes(sankey($w, $upright, $size, $labels)) === 'on a node') continue;
                $moved += wrong(sankey($w, $font, $size, $labels), $size * ($lean - 600) / 750 + 0.5) === 'on a box';
            }
        }
    }
}
echo "more than its slant on a node: $moved\n";
/* Where the slant would put a label on the next node, another is cut as before. */
foreach ([
    [522, 10, 1100, ['Natural gas imports', 'Gas network', 'Industry']],
    [542, 10, 1100, ['Gas', 'Gas network', 'Residential customers']],
    [410, 10, 1300, ['Residential customers', 'Gas', 'Imports']],
    [616, 18, 1500, ['Gas', 'Gas network', 'Industry']],
] as [$width, $size, $lean, $labels]) {
    $font = font(__DIR__ . "/698_slanted_$lean.ttf", 0, $lean, $all);
    echo "$width wide: ", str_contains(wrong(sankey($width, $font, $size, $labels), 1.5), 'cut') ? 'cut' : 'not cut', "\n";
}
?>
--CLEAN--
<?php
foreach (glob(__DIR__ . '/698_slanted_*.ttf') as $file) @unlink($file);
?>
--EXPECT--
-- from short canvases to high ones
two lines, title of 0
  meter: fine
  bullet: fine
  bullet with a target: fine
two lines, title of 1
  meter: fine
  bullet: fine
  bullet with a target: fine
two lines, title of 2
  meter: fine
  bullet: fine
  bullet with a target: fine
three lines, title of 0
  meter: fine
  bullet: fine
  bullet with a target: fine
three lines, title of 1
  meter: fine
  bullet: fine
  bullet with a target: fine
three lines, title of 2
  meter: fine
  bullet: fine
  bullet with a target: fine
an empty line, title of 0
  meter: fine
  bullet: fine
  bullet with a target: fine
an empty line, title of 1
  meter: fine
  bullet: fine
  bullet with a target: fine
an empty line, title of 2
  meter: fine
  bullet: fine
  bullet with a target: fine
-- as soon as the bar and one value line fit, no line is cut
meter: 0 cut
bullet: 0 cut
bullet with a target: 0 cut
meter with a title: 0 cut
bullet with a title: 0 cut
bullet with a target with a title: 0 cut
-- under a high title: a value on the title with room left below, a bar moved up, and one line as before
meter: 0, 0, yes
-- one line stays where it was
16 6
-- blank lines at the end of a format take no room
0 moved
0 moved
0 moved
-- setPlotRect() is followed as given
60 391 91
60 391 91
-- slanted labels: canvases where one is cut, or on a node, and an upright one is not
to the right: 0, 0
to the left: 0, 0
last letter: 0, 0
first line: 0, 0
last line: 0, 0
530 wide: fine
532 wide: fine
600 wide: fine
546 wide: fine
548 wide: fine
520 wide: fine
498 wide: fine
1220 wide: fine
other widths: 0, 5
italics: fine, fine
on its own node: 0
italics: off the nodes, off the nodes
more than its slant on a node: 0
522 wide: cut
542 wide: cut
410 wide: cut
616 wide: cut
