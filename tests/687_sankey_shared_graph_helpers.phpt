--TEST--
Sankey and graph-family parsers preserve node slots, labels, limits and cloned state
--EXTENSIONS--
fastchart
--FILE--
<?php
function graph(string $class): FastChart\Chart {
    $chart = (new $class(800, 420))->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
    if ($chart instanceof FastChart\NetworkChart) $chart->setSeed(7)->setIterations(8);
    return $chart;
}
function rendered(FastChart\Chart $chart): string {
    try {
        return $chart->renderSvg();
    } catch (Throwable $e) {
        return get_class($e) . ': ' . $e->getMessage();
    }
}
function same($a, $b, string $message): void {
    if ($a !== $b) echo "BAD: $message\n";
}
foreach (['SankeyChart', 'ArcDiagram', 'ChordDiagram', 'NetworkChart'] as $name) {
    $class = 'FastChart\\' . $name;
    $sankey = $name === 'SankeyChart';
    $label = 'source label';
    $color = 0x123456;
    $node = ['label' => &$label, 'color' => &$color];
    $bad = ['label' => ['nested' => 'not text'], 'color' => ['nested' => 1]];
    $nodes = ['source' => &$node, 'placeholder' => null, 'bad' => &$bad,
        ['label' => "nul\0label", 'color' => 0x1000000],
        ['label' => str_repeat('x', 8193), 'color' => -1],
        ['label' => '', 'color' => 0], ['label' => 'sink label', 'color' => 0xffffff]];
    $canonical = [['label' => 'source label', 'color' => 0x123456], [], [], [], [],
        ['label' => '', 'color' => 0], ['label' => 'sink label', 'color' => 0xffffff]];
    $from = 0; $to = 1; $weight = 2.5;
    $edge = ['from' => &$from, 'to' => &$to, 'value' => &$weight];
    $accepted = [['from' => 0, 'to' => 1, 'value' => 2.5],
        ['from' => 1, 'to' => 2, 'value' => 2], ['from' => 2, 'to' => 3, 'value' => 2],
        ['from' => 3, 'to' => 4, 'value' => 2], ['from' => 4, 'to' => 5, 'value' => 2],
        ['from' => 5, 'to' => 6, 'value' => 2]];
    $mixed = [null, ['from' => ['nested' => 0], 'to' => 1, 'value' => 1],
        ['from' => '0', 'to' => 1, 'value' => 1], ['from' => 0, 'to' => null, 'value' => 1],
        ['from' => 0, 'to' => 1, 'value' => '2.5'],
        ['from' => 1, 'to' => 2, 'value' => ['nested' => 1]],
        ['from' => 0, 'to' => 7, 'value' => 1], ['from' => -1, 'to' => 0, 'value' => 1],
        ['from' => 0, 'to' => 0, 'value' => 1], ['from' => 0, 'to' => 1, 'value' => INF],
        ['from' => 0, 'to' => 1, 'value' => 1e16], ['from' => 0, 'to' => 1, 'value' => 0],
        'reference' => &$edge, ...array_slice($accepted, 1)];
    $chart = graph($class);
    same($chart->setNodes($nodes), $chart, "$name fluent nodes");
    same($chart->setLinks($mixed), $chart, "$name fluent links");
    $ref = rendered(graph($class)->setNodes($canonical)->setLinks($accepted));
    same(str_contains($ref, '<svg'), true, "$name reference renders");
    same(str_contains($ref, '#123456'), true, "$name explicit color");
    same(rendered($chart), $ref, "$name malformed slots and links");
    $label = 'mutated'; $color = 0xff00ff; $from = 6; $weight = 0;
    same(rendered($chart), $ref, "$name copies referenced fields");

    $clone = clone $chart;
    $nodeCap = $sankey ? 256 : 512;
    $linkCap = $sankey ? 1024 : 2048;
    $fullLabel = str_repeat('a', 8192);
    $caps = [
        [fn() => $chart->setNodes(array_fill(0, $nodeCap + 1, null)),
         "$class::setNodes() accepts at most $nodeCap nodes; got " . ($nodeCap + 1)],
        [fn() => $chart->setLinks(array_fill(0, $linkCap + 1, null)),
         "$class::setLinks() accepts at most $linkCap links; got " . ($linkCap + 1)],
        [fn() => $chart->setNodes(array_fill(0, 9, ['label' => $fullLabel])),
         "$class::setNodes() " . ($sankey ? 'aggregate text exceeds the 65536-byte limit'
                                       : 'labels exceed the 65536-byte aggregate limit')],
    ];
    foreach ($caps as [$call, $message]) {
        try {
            $call();
            echo "BAD: $name missing cap\n";
        } catch (ValueError $e) {
            same($e->getMessage(), $message, "$name cap error");
        }
        same(rendered($chart), $ref, "$name cap preserves both nodes and links");
    }
    // Exact aggregate boundary still accepts discarded invalid fields and slots.
    $boundary = graph($class);
    $boundary->setNodes([...array_fill(0, 8, ['label' => $fullLabel]),
        null, ['label' => str_repeat('b', 8193)], ['label' => "nul\0label"],
        ['label' => ['nested' => $fullLabel]]]);
    $boundary->setNodes(array_fill(0, $nodeCap, null))
        ->setLinks(array_fill(0, $linkCap, ['from' => 0, 'to' => 1, 'value' => 1]));
    // Replacing either array must not change a clone; replacing nodes clears links.
    $chart->setNodes([[], []]);
    same(rendered($chart), rendered(graph($class)->setNodes([[], []])), "$name reset links");
    $chart->setLinks([['from' => 0, 'to' => 1, 'value' => 7]]);
    same(rendered($clone), $ref, "$name clone after replacement");
    unset($chart);
    same(rendered($clone), $ref, "$name clone after destruction");
    $clone->setNodes([])->setLinks([]);
    same(rendered($clone), rendered(graph($class)), "$name empty reset");
    echo "$name checked\n";
}
// Check the last accepted Sankey node and every accepted parallel link, not
// just that the setter returned. The other chart family has larger limits.
$nodes = array_fill(0, 256, []);
$nodes[255] = ['color' => 0x123abc];
$links = array_fill(0, 1024, ['from' => 0, 'to' => 255, 'value' => 1]);
$svg = (new FastChart\SankeyChart(1200, 4096))->setNodes($nodes)->setLinks($links)->renderSvg();
same(str_contains($svg, '#123ABC'), true, 'last Sankey node retained');
same(substr_count($svg, '<polygon '), 1024, 'all Sankey links retained');
?>
--EXPECT--
SankeyChart checked
ArcDiagram checked
ChordDiagram checked
NetworkChart checked
