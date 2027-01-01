--TEST--
setXAxisLabelAngle() rotates the category labels of ParetoChart, ViolinPlot and MarimekkoChart
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
$c = (new FastChart\LineChart(600, 400))->setSeries([1, 2])->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
if (!str_contains($c->renderSvg(), '<text ')) echo 'skip no usable default font';
?>
--FILE--
<?php
use FastChart\{Chart, MarimekkoChart, ParetoChart, ViolinPlot};

const W = 480;
const H = 360;

/** Canvas edges that text comes closer to than one pixel, and the plot if rotated text enters it. */
function clipped(Chart $chart): string {
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_PATHS)->renderSvg();
    preg_match_all('/<g transform="translate\((\S+) ([^ )]+)\)(?: rotate\((\S+)\) translate\((\S+) 0\))?" [^>]*><\w+ d="([^"]+)"/', $svg, $texts, PREG_SET_ORDER);
    if (count($texts) < 3) return 'labels missing';
    $plot = plot($chart);
    $edges = [];
    foreach ($texts as [, $x, $y, $angle, $shift, $path]) {
        $sin = sin(deg2rad((float)$angle));
        $cos = cos(deg2rad((float)$angle));
        preg_match_all('/(-?[\d.]+) (-?[\d.]+)/', $path, $points, PREG_SET_ORDER);
        foreach ($points as [, $px, $py]) {
            $px += (float)$shift;
            $cx = $x + $px * $cos - $py * $sin;
            $cy = $y + $px * $sin + $py * $cos;
            if (!($cx >= 1)) $edges['left'] = 'left';
            if (!($cx <= W - 1)) $edges['right'] = 'right';
            if (!($cy <= H - 1)) $edges['bottom'] = 'bottom';
            if ($angle && !($cy > $plot[3])) $edges['plot'] = 'plot';
        }
    }
    return $edges ? 'clipped ' . implode(' and ', $edges) : 'inside';
}
/** Category labels, which all start with "v": [text, angle]. */
function labels(Chart $chart): array {
    $svg = $chart->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg();
    preg_match_all('/<text x="\d+"[^>]*?(?:rotate\((\S+) [^>]*)?>(v[^<]*)</', $svg, $m, PREG_SET_ORDER);
    return array_map(fn($l) => $l[2] . ' ' . (int)$l[1], $m);
}
/** Left, top, right and bottom of what the plot holds. */
function plot(Chart $chart): array {
    $svg = $chart->renderSvg();
    preg_match_all('/<rect x="(\d+)" y="(\d+)" width="(\d+)" height="(\d+)"/', $svg, $m, PREG_SET_ORDER);
    $x = $y = [];
    foreach (array_slice($m, 1) as [, $rx, $ry, $w, $h]) {
        array_push($x, $rx, $rx + $w - 1);
        array_push($y, $ry, $ry + $h - 1);
    }
    preg_match_all('/<polygon points="([^"]+)"/', $svg, $m);
    foreach ($m[1] as $points) {
        preg_match_all('/([\d.]+)[, ]([\d.]+)/', $points, $p);
        array_push($x, ...$p[1]);
        array_push($y, ...$p[2]);
    }
    return array_map(intval(...), [min($x), min($y), max($x), max($y)]);
}

$charts = [
    'pareto' => fn(array $names, int $w = W, int $h = H) => (new ParetoChart($w, $h))->setBars(
        array_map(fn($n, $i) => ['label' => $n, 'value' => 200 - $i], $names, array_keys($names))),
    'violin' => fn(array $names, int $w = W, int $h = H) => (new ViolinPlot($w, $h))->setGroups(
        array_map(fn($n) => ['label' => $n, 'values' => [1, 2, 2, 3, 4]], $names)),
    'marimekko' => fn(array $names, int $w = W, int $h = H) => (new MarimekkoChart($w, $h))->setColumns(
        array_map(fn($n, $i) => ['label' => $n, 'segments' => [['value' => 3 + $i], ['value' => 2]]], $names, array_keys($names))),
];
$long = ['v late delivery', 'v wrong size', 'v damaged in transit', 'v other'];
$last = ['v', 'v', 'v', 'v damaged in transit'];
$huge = array_fill(0, 4, 'v' . str_repeat(' long', 60));

foreach ($charts as $name => $make) {
    preg_match('/<text x="\d+" y="(\d+)"[^>]*text-anchor="middle">v late/',
        $make($long)->setFontSize(10)->setSvgTextMode(Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
    echo "$name level: ", $m[1] - plot($make($long)->setFontSize(10))[3], " below the plot\n";
    foreach ([45, 90] as $angle) {
        $chart = fn(array $names, int ...$size) => $make($names, ...$size)->setXAxisLabelAngle($angle);
        echo "$name $angle: ", implode(', ', labels($chart($long))), "\n  ",
            clipped($chart($long)), ', ', clipped($chart($long)->setFontSize(14)), ', ',
            clipped($chart($last)->setFontSize(14)), "\n";

        $level = plot($make($long));
        /* Only drawn labels take room. */
        echo '  stride: ', plot($chart(['v', $huge[0], 'v', $huge[0]])->setXLabelStride(2)) === plot($chart(['v', 'v', 'v', 'v'])) ? 'same' : 'FAIL', "\n";
        echo '  hidden: ', plot($chart($long)->setXAxisVisible(false)) === $level ? 'same' : 'FAIL', "\n";
        echo '  no names: ', plot($chart([null, null, null, null])) === $level ? 'same' : 'FAIL', "\n";
        echo '  plot rect: ', plot($chart($long)->setPlotRect(50, 40, 300, 200)) === plot($make($long)->setPlotRect(50, 40, 300, 200)) ? 'same' : 'FAIL', "\n";

        /* A long label on the right has room to its left already. */
        echo '  long at the right: ', plot($chart($last))[0] === $level[0] ? 'same left edge' : 'FAIL', "\n";
        /* Labels that don't fit leave the plot a quarter of its size. */
        $small = plot($chart($huge));
        $quarter = fn(int $from) => abs(($small[$from + 2] - $small[$from]) / ($level[$from + 2] - $level[$from]) - 0.25) < 0.04;
        echo '  too long: ', $quarter(1) && ($angle === 90 || $quarter(0)) ? 'quarter' : 'FAIL', "\n";
    }
    /* A canvas that is just large enough for level labels still is. */
    $fits = 0;
    foreach (range(60, 170, 5) as $size) {
        foreach ([[$size, H], [W, $size]] as $canvas) {
            $results = [];
            foreach ([0, 45, 90] as $angle) {
                try {
                    $svg = $make($huge, ...$canvas)->setXAxisLabelAngle($angle)->renderSvg();
                    $results[] = preg_match('/<rect .*<rect |<polygon/s', $svg);
                } catch (ValueError $e) {
                    $results[] = $e->getMessage();
                }
            }
            if (count(array_unique($results)) !== 1) echo "  FAIL ", implode('x', $canvas), ' ', json_encode($results), "\n";
            $fits += $results[0] === 1;
        }
    }
    echo '  small canvases: ', $fits > 5 && $fits < 46 ? 'same as level' : "FAIL $fits", "\n";
}

/* Many bars need one pixel each. */
$bars = array_fill(0, 128, 'v long name');
echo 'pareto 128 bars: ', count(labels($charts['pareto']($bars, 260)->setXAxisLabelAngle(45))), "\n";

/* A last column too narrow to move its label by moving the plot. */
$sliver = (new MarimekkoChart(W, H))->setColumns([
    ['label' => 'v', 'segments' => [['value' => 1e300]]],
    ['label' => $huge[0], 'segments' => [['value' => 1e-300]]],
])->setXAxisLabelAngle(45);
echo 'marimekko sliver: ', count(labels($sliver)), "\n";
?>
--EXPECT--
pareto level: 14 below the plot
pareto 45: v late delivery -45, v wrong size -45, v damaged in transit -45, v other -45
  inside, inside, inside
  stride: same
  hidden: same
  no names: same
  plot rect: same
  long at the right: same left edge
  too long: quarter
pareto 90: v late delivery -90, v wrong size -90, v damaged in transit -90, v other -90
  inside, inside, inside
  stride: same
  hidden: same
  no names: same
  plot rect: same
  long at the right: same left edge
  too long: quarter
  small canvases: same as level
violin level: 11 below the plot
violin 45: v late delivery -45, v wrong size -45, v damaged in transit -45, v other -45
  inside, inside, inside
  stride: same
  hidden: same
  no names: same
  plot rect: same
  long at the right: same left edge
  too long: quarter
violin 90: v late delivery -90, v wrong size -90, v damaged in transit -90, v other -90
  inside, inside, inside
  stride: same
  hidden: same
  no names: same
  plot rect: same
  long at the right: same left edge
  too long: quarter
  small canvases: same as level
marimekko level: 15 below the plot
marimekko 45: v late delivery -45, v wrong size -45, v damaged in transit -45, v other -45
  inside, inside, inside
  stride: same
  hidden: same
  no names: same
  plot rect: same
  long at the right: same left edge
  too long: quarter
marimekko 90: v late delivery -90, v wrong size -90, v damaged in transit -90, v other -90
  inside, inside, inside
  stride: same
  hidden: same
  no names: same
  plot rect: same
  long at the right: same left edge
  too long: quarter
  small canvases: same as level
pareto 128 bars: 128
marimekko sliver: 2
