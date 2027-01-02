--TEST--
StockChart ATR reuses true-range storage and retains Wilder smoothing and pane ownership
--EXTENSIONS--
fastchart
--FILE--
<?php
function sampleRows(int $n, string $shape): array {
    $rows = [];
    for ($i = 0; $i < $n; $i++) {
        $v = match ($shape) {
            'flat' => 100.0,
            'gaps' => 100 + (($i * 11) % 17) * 1.5,
            'negative' => -100 + (($i * 13) % 19) / 8,
            default => 100 + sin($i / 7) * 4 + ($i % 43) * 0.1,
        };
        $h = $shape === 'flat' ? $v : $v + 0.7;
        $l = $shape === 'flat' ? $v : $v - 0.8;
        $rows[] = [1700000000 + 3600 * $i, $v, $h, $l, $v, 100 + $i % 19];
    }
    return $rows;
}
function referenceAtr(array $rows, int $p): array {
    $tr = [];
    foreach ($rows as $i => $r) {
        $tr[] = $i === 0 ? $r[2] - $r[3]
            : max($r[2] - $r[3], abs($r[2] - $rows[$i-1][4]), abs($r[3] - $rows[$i-1][4]));
    }
    $out = array_fill(0, count($rows), NAN);
    $sum = 0.0;
    for ($i = 0; $i < $p; $i++) $sum += $tr[$i];
    $a = $sum / $p;
    $out[$p-1] = $a;
    for ($i = $p; $i < count($rows); $i++) {
        $a = ($a * ($p-1) + $tr[$i]) / $p;
        $out[$i] = $a;
    }
    return $out;
}
function stock(array $rows): FastChart\StockChart {
    return (new FastChart\StockChart(600, 400))->setOhlcv($rows);
}
foreach (['flat', 'gaps', 'negative', 'mixed'] as $shape) {
    $rows = sampleRows(32, $shape);
    foreach ([2, 5, 14, 31] as $p) {
        $actual = stock($rows)->addATR($p);
        $expected = stock($rows)->addIndicatorPane("ATR($p)", referenceAtr($rows, $p), ['min' => 0]);
        if ($actual->renderSvg() !== $expected->renderSvg()
            || (clone $actual)->renderSvg() !== $expected->renderSvg()) {
            exit("FAIL: $shape/$p\n");
        }
        // Replacing candles removes derived panes; the old buffer must not
        // survive into later renders.
        $next = sampleRows(20, 'gaps');
        $actual->setOhlcv($next);
        if ($actual->renderSvg() !== stock($next)->renderSvg()) exit("FAIL: replacement\n");
    }
}
$chart = stock(sampleRows(64, 'gaps'));
for ($i = 0; $i < 6; $i++) $chart->addATR(14);
$before = $chart->renderSvg();
try {
    $chart->addATR(14);
    exit("FAIL: pane cap accepted\n");
} catch (ValueError $e) {
    if ($chart->renderSvg() !== $before) exit("FAIL: rejected pane changed chart\n");
}

unset($before, $chart, $actual, $expected, $next, $rows);

// Measure only the indicator call, after the input and candle storage exist.
if (function_exists('memory_reset_peak_usage') && getenv('USE_ZEND_ALLOC') !== '0' && !PHP_DEBUG) {
    $n = 4096;
    $rows = sampleRows($n, 'mixed');
    $chart = stock($rows);
    gc_collect_cycles();
    gc_mem_caches();
    memory_reset_peak_usage();
    $before = memory_get_usage();
    $chart->addATR(14);
    $increment = memory_get_peak_usage() - $before;
    if ($increment > $n * 8 + 4096) exit("FAIL: second ATR-sized buffer ($increment bytes)\n");
}
echo "done\n";
?>
--EXPECT--
done
