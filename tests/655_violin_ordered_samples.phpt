--TEST--
ViolinPlot keeps ordered and shuffled samples, filtering and clone/reset independent
--EXTENSIONS--
fastchart
--FILE--
<?php
function violin(array $values): FastChart\ViolinPlot {
    return (new FastChart\ViolinPlot(480, 320))->setGroups([
        ['values' => $values, 'color' => 0x123456],
    ]);
}

foreach ([1, 7, 1024, 1025, 2049] as $n) {
    $ordered = array_map(static fn($i) => intdiv(3 * $i, $n) * 20, range(0, $n - 1));
    $raw = array_reverse($ordered);
    $raw[0] += 1; // Use a different distribution to reset the clone.
    $filtered = $ordered;
    array_splice($filtered, intdiv($n, 2), 0, [NAN, INF, -INF, 1.1e15, 'not a number']);
    $a = violin($ordered);
    $b = violin($filtered);
    $b->setGroups([
        ['values' => [NAN, INF]],
        ['values' => $filtered, 'color' => 0x123456],
    ]);
    $svg = $a->renderSvg();
    $copy = clone $b;
    if ($svg !== $b->renderSvg() || $svg !== $copy->renderSvg()
        || $svg !== violin(array_reverse($ordered))->renderSvg()) {
        throw new RuntimeException("Sample order/filter parity failed at $n");
    }
    $copy->setGroups([['values' => $raw, 'color' => 0x123456]]);
    if ($svg !== $b->renderSvg() || violin($raw)->renderSvg() !== $copy->renderSvg()) {
        throw new RuntimeException("Clone/reset parity failed at $n");
    }
    echo "$n OK\n";
}
?>
--EXPECT--
1 OK
7 OK
1024 OK
1025 OK
2049 OK
