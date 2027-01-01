--TEST--
SunburstChart preserves its hierarchy when growing nodes or copying labels hits memory_limit
--EXTENSIONS--
fastchart
--FILE--
<?php
// Always exercise normal replacement and rollback, including platforms
// without a Linux Zend allocator or an observable shutdown after OOM.
$chart = (new FastChart\SunburstChart(300, 300))->setHierarchy([
    'label' => 'old', 'children' => [['value' => 1]],
]);
$old = $chart->renderSvg();
$chart->setHierarchy(['label' => 'new', 'children' => [['value' => 1], ['value' => 3]]]);
$committed = $chart->renderSvg();
if ($committed === $old) throw new RuntimeException('replacement did not commit');
try {
    $chart->setHierarchy(['label' => 'rejected', 'children' => [
        ['value' => PHP_FLOAT_MAX], ['value' => PHP_FLOAT_MAX],
    ]]);
    throw new RuntimeException('overflow was accepted');
} catch (ValueError $e) {
    if ($chart->renderSvg() !== $committed) throw new RuntimeException('rejected replacement changed chart');
}
echo "ordinary replacement and rollback: ok\n";

require __DIR__ . '/_bailout_shutdown.inc';
if (PHP_OS_FAMILY !== 'Linux' || !is_readable('/proc/self/maps')
        || getenv('USE_ZEND_ALLOC') === '0' || !function_exists('proc_open')
        || !fc_oom_runs_shutdown()) {
    echo "deferred OOM probe unavailable on this platform\n";
    exit;
}
$module = null;
foreach (file('/proc/self/maps') as $mapping) {
    if (preg_match('~\s(/[^\n]*?/fastchart\.so)\s*$~', $mapping, $m)) {
        $module = $m[1];
        break;
    }
}
if ($module === null) {
    throw new RuntimeException('cannot locate loaded fastchart module');
}

function probe(string $module, bool $labels, int $padding): string {
    $code = <<<'PHP'
$chart = (new FastChart\SunburstChart(300, 300))->setHierarchy([
    'label' => 'old', 'children' => [['value' => 1]],
]);
$old = $chart->renderSvg();
// Grow the node array past its last resize before copying expensive
// labels, so the allocation guard for the node array cannot mask a
// missing label guard.
$new = ['children' => $labels ? array_merge(
    array_fill(0, 1100, ['value' => 2]),
    array_fill(0, 900, ['label' => str_repeat('x', 8192), 'value' => 2])
) : array_fill(0, 2000, ['value' => 2])];
$pad = [];
for ($i = 0; $i < $padding; $i++) $pad[] = str_repeat('x', 16000);
register_shutdown_function(static function () use ($chart, $old): void {
    ini_set('memory_limit', '64M');
    echo $chart->renderSvg() === $old ? "shutdown old intact\n" : "shutdown changed\n";
});
ini_set('memory_limit', (string) memory_get_usage(true));
$chart->setHierarchy($new);
echo "setter returned\n";
PHP;
    $process = proc_open([PHP_BINARY, '-n', '-d', 'extension=' . $module,
        '-d', 'display_errors=1', '-d', 'log_errors=0', '-r',
        '$labels = ' . ($labels ? 'true' : 'false') . '; $padding = ' . $padding . ';' . $code],
        [0 => ['pipe', 'r'], 1 => ['pipe', 'w'], 2 => ['redirect', 1]], $pipes);
    fclose($pipes[0]);
    $output = stream_get_contents($pipes[1]);
    fclose($pipes[1]);
    $status = proc_close($process);
    if ($status === 0 && str_contains($output, "setter returned\n")
            && str_contains($output, "shutdown changed\n")) {
        return 'no OOM';
    }
    if ($status !== 0 && str_contains($output, 'Allowed memory size of')
            && str_contains($output, "shutdown old intact\n")
            && !str_contains($output, 'setter returned')) {
        return 'OOM preserved old tree';
    }
    throw new RuntimeException("unexpected child result ($status): $output");
}

echo 'labels: ', probe($module, true, 0), "\n";
// Locate a chunk boundary rather than relying on a fixed allocator offset.
// No labels in this case: only the node-array reserve can hit the limit.
$reached = false;
for ($padding = 0; $padding <= 128; $padding++) {
    if (probe($module, false, $padding) === 'OOM preserved old tree') {
        $reached = true;
        break;
    }
}
echo 'node reserve: ', $reached ? 'OOM preserved old tree' : 'OOM never reached', "\n";
?>
--EXPECTREGEX--
ordinary replacement and rollback: ok\n(?:labels: OOM preserved old tree\nnode reserve: OOM preserved old tree|deferred OOM probe unavailable on this platform)
