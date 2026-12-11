--TEST--
SankeyChart preserves longest-path layers, parallel links and cycle rejection
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\SankeyChart;

function checkGraph(int $count, array $edges): void {
    $layers = array_fill(0, $count, 0);
    /* Independent fixed-point oracle, including disconnected components. */
    for ($pass = 0; $pass < $count; $pass++) {
        $changed = false;
        foreach ($edges as [$from, $to]) {
            if ($layers[$from] + 1 > $layers[$to]) {
                $layers[$to] = $layers[$from] + 1;
                $changed = true;
            }
        }
        if (!$changed) break;
    }
    $cyclic = $changed;
    $nodes = [];
    for ($i = 0; $i < $count; $i++) $nodes[] = ['color' => 0x100000 + $i];
    $links = [];
    foreach ($edges as [$from, $to]) {
        $links[] = ['from' => $from, 'to' => $to, 'value' => 1];
    }
    $chart = (new SankeyChart(1200, 1200))->setNodes($nodes)->setLinks($links);
    try {
        $svg = $chart->renderSvg();
    } catch (Error $e) {
        if (!$cyclic || $e->getMessage() !== 'FastChart\\SankeyChart::draw() requires an acyclic flow graph') {
            throw $e;
        }
        return;
    }
    if ($cyclic) throw new RuntimeException('cycle rendered');
    $step = (1200 - 280 - 14) / max(1, max($layers));
    preg_match_all('/<rect x="(\d+)" y="\d+" width="14" height="\d+" fill="#([0-9A-F]{6})"\/>/', $svg, $rects, PREG_SET_ORDER);
    if (count($rects) !== $count) throw new RuntimeException('missing nodes');
    foreach ($rects as $i => $rect) {
        if (hexdec($rect[2]) !== 0x100000 + $i || (int)$rect[1] !== (int)(140 + $step * $layers[$i])) {
            throw new RuntimeException('wrong node order or layer');
        }
    }
    preg_match_all('/<polygon [^>]+ fill="#([0-9A-F]{6})"\/>/', $svg, $ribbons);
    if (count($ribbons[1]) !== count($edges)) {
        throw new RuntimeException('parallel links lost');
    }
    foreach ($edges as $i => [$from, $to]) {
        if (hexdec($ribbons[1][$i]) !== 0x100000 + $from) {
            throw new RuntimeException('ribbon order changed');
        }
    }
    if ($svg !== $chart->renderSvg() || $svg !== (clone $chart)->renderSvg()) {
        throw new RuntimeException('render mutated graph');
    }
}

$possible = [[0, 1], [0, 2], [1, 0], [1, 2], [2, 0], [2, 1]];
for ($mask = 1; $mask < 64; $mask++) {
    $edges = [];
    foreach ($possible as $bit => $edge) {
        if ($mask & (1 << $bit)) $edges[] = $edge;
    }
    checkGraph(3, $edges);
}
echo "all 63 nonempty three-node graphs: ok\n";

/* A short direct path must not hide a longer path to the same sink. */
$edges = [[0, 4], [3, 4], [2, 3], [1, 2], [0, 1], [5, 3], [5, 3]];
checkGraph(8, $edges);
checkGraph(8, array_reverse($edges));
echo "unequal paths, parallel edges and isolated nodes: ok\n";

checkGraph(7, [[0, 1], [1, 2], [3, 4], [4, 3], [4, 5]]);
checkGraph(5, [[0, 1], [1, 2], [2, 3], [3, 2], [3, 4]]);
echo "disconnected and reachable cycles: ok\n";

$edges = [];
for ($i = 254; $i >= 0; $i--) $edges[] = [$i, $i + 1];
checkGraph(256, $edges);
checkGraph(256, array_reverse($edges));
echo "maximum-length chain in both link orders: ok\n";

checkGraph(2, array_fill(0, 1024, [0, 1]));
checkGraph(256, [[254, 255]]);
echo "maximum parallel links and source queue: ok\n";

$nodes = array_fill(0, 6, ['color' => 0x123456]);
$links = [];
foreach ([[1, 0, 3], [3, 4, 7], [0, 2, 3], [4, 5, 7], [1, 4, 2]] as [$from, $to, $value]) {
    $links[] = ['from' => $from, 'to' => $to, 'value' => $value];
}
$svg = (new SankeyChart(1200, 1240))->setNodes($nodes)->setLinks($links)->renderSvg();
preg_match_all('/<rect x="(\d+)" y="(\d+)" width="14" height="(\d+)" fill="#123456"\/>/', $svg, $rects);
$expected = [[593, 140, 1046, 140, 593, 1046], [28, 28, 28, 531, 333, 333], [297, 495, 297, 693, 891, 693]];
foreach ($expected as $i => $coords) {
    if (array_map('intval', $rects[$i + 1]) !== $coords) {
        throw new RuntimeException('wrong position or height for interleaved columns');
    }
}
preg_match_all('/<polygon points="([^"]+)"/', $svg, $ribbons);
$pts = explode(' ', $ribbons[1][4]);
if (count($pts) !== 50 || [$pts[0], $pts[24], $pts[25], $pts[49]] !==
    ['154,325', '593,1026', '593,1224', '154,523']) {
    throw new RuntimeException('wrong crossing ribbon endpoints or winding');
}
for ($i = 0; $i < 25; $i++) {
    if (explode(',', $pts[$i])[0] !== explode(',', $pts[49 - $i])[0]) {
        throw new RuntimeException('ribbon edges diverge horizontally');
    }
}
echo "interleaved columns and crossing ribbon: ok\n";
?>
--EXPECT--
all 63 nonempty three-node graphs: ok
unequal paths, parallel edges and isolated nodes: ok
disconnected and reachable cycles: ok
maximum-length chain in both link orders: ok
maximum parallel links and source queue: ok
interleaved columns and crossing ribbon: ok
