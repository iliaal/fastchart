--TEST--
Treemap and Funnel preserve their previous data on deferred allocation failures
--EXTENSIONS--
fastchart
--FILE--
<?php
// Exercise successful replacement, filtering, empty reset and strict rollback
// even on engines without the tracked allocator used by the precise OOM probes.
function snapshot($chart): array {
    try { return ['svg', $chart->renderSvg()]; }
    catch (Throwable $e) { return [get_class($e), $e->getMessage()]; }
}
foreach ([FastChart\Treemap::class => 'setItems', FastChart\Funnel::class => 'setStages'] as $class => $method) {
    $chart = new $class(320, 240);
    $chart->$method([['label' => 'old', 'value' => 1], ['value' => 2]]);
    $old = $chart->renderSvg();
    $chart->$method([['label' => 'new', 'value' => 3], ['value' => -1], null]);
    $new = $chart->renderSvg();
    if ($new === $old) throw new RuntimeException('replacement did not commit');
    $chart->$method([['value' => -1]]);
    $empty = snapshot(new $class(320, 240));
    if (snapshot($chart) !== $empty) throw new RuntimeException('all-invalid reset did not clear');
    $chart->$method([['label' => 'new', 'value' => 3]]);
    $chart->$method([]);
    if (snapshot($chart) !== $empty) throw new RuntimeException('empty reset did not clear');
}
$funnel = (new FastChart\Funnel(320, 240))->setStages([['label' => 'old', 'value' => 1]]);
$funnel->setStrict(true);
$old = $funnel->renderSvg();
try {
    $funnel->setStages([['label' => 'new', 'value' => 2], null]);
    throw new RuntimeException('strict invalid stage accepted');
} catch (TypeError $e) {
    if ($funnel->renderSvg() !== $old) throw new RuntimeException('strict rollback changed data');
}
echo "ordinary setters: ok\n";

if (PHP_OS_FAMILY !== 'Linux' || PHP_INT_SIZE !== 8 || !is_readable('/proc/self/maps')
        || getenv('USE_ZEND_ALLOC') === '0' || !function_exists('proc_open')) {
    echo "tracked probe unavailable\n";
    exit;
}
$module = null;
foreach (file('/proc/self/maps') as $mapping) {
    if (preg_match('~\s(/[^\n]*?/fastchart\.so)\s*$~', $mapping, $m)) {
        $module = $m[1];
        break;
    }
}
if ($module === null) throw new RuntimeException('cannot locate fastchart module');

function child(string $module, string $code, array $args = []): array {
    $env = getenv();
    $env['USE_ZEND_ALLOC'] = '0';
    $env['USE_TRACKED_ALLOC'] = '1';
    $process = proc_open(array_merge([PHP_BINARY, '-n', '-d', 'extension=' . $module,
        '-d', 'display_errors=1', '-d', 'log_errors=0', '-d', 'memory_hard_limit_percent=150',
        '-r', $code, '--'], $args),
        [0 => ['pipe', 'r'], 1 => ['pipe', 'w'], 2 => ['redirect', 1]], $pipes, null, $env);
    if (!is_resource($process)) throw new RuntimeException('cannot start probe');
    fclose($pipes[0]);
    $output = stream_get_contents($pipes[1]);
    fclose($pipes[1]);
    return [proc_close($process), $output];
}
[$status, $capability] = child($module,
    'echo ini_get("memory_hard_limit_percent") !== false && memory_get_usage(true) > 0 ? "yes" : "no";');
if ($status !== 0 || !in_array($capability, ['yes', 'no'], true)) {
    throw new RuntimeException("broken capability probe: $status $capability");
}
if ($capability === 'no') {
    echo "tracked probe unavailable\n";
    exit;
}

$code = <<<'PHP'
[$script,$type,$mode,$margin,$control] = $argv;
$class = $type === "tree" ? FastChart\Treemap::class : FastChart\Funnel::class;
$method = $type === "tree" ? 'setItems' : 'setStages';
$chart = new $class(320,240);
if ($type === "strict") $chart->setStrict(true);
$chart->$method([['label'=>'OLD','value'=>1],['label'=>'saved','value'=>2]]);
$old = $chart->renderSvg();
$n = $type === 'tree' ? 256 : 32;
$new = $mode === 'array' ? array_fill(0,$n,['value'=>3])
    : array_fill(0,8,['value'=>3,'label'=>str_repeat('w',8192)]);
if ($type === 'strict') $new[] = null; // A later strict rejection must not mask OOM.
$before = 0;
register_shutdown_function(static function() use($chart,$old,&$before):void {
    ini_set('memory_limit','64M');
    $retained = memory_get_usage(true) - $before;
    echo "shutdown ", $chart->renderSvg() === $old ? "old" : "changed", " retained ", $retained, "\n";
});
$before = memory_get_usage(true);
if (ini_set('memory_limit',(string)($before+(int)$margin)) === false) {
    throw new RuntimeException('cannot set probe limit');
}
if ($control) {
    // The same deferred fatal via a core allocation, with no setter-owned
    // buffer. Compare shutdown accounting to detect missed frees.
    $dummy = str_repeat('x', (int)$margin+8192);
} else {
    $chart->$method($new);
}
echo "returned\n";
PHP;
foreach (['tree', 'funnel', 'strict'] as $type) {
    foreach (['array', 'label'] as $mode) {
        if ($type === 'strict' && $mode === 'array') continue;
        // The label margin permits earlier copies, reaching a later copy
        // without the array allocation guard masking the label guard.
        $margin = $mode === 'array' ? '1000' : '20000';
        $allocation = $mode === 'label' ? 8193 : ($type === 'tree' ? 6144 : 768);
        [$status, $output] = child($module, $code, [$type,$mode,$margin,'0']);
        [$controlStatus,$controlOutput] = child($module, $code, [$type,$mode,$margin,'1']);
        if ($status === 0 || $controlStatus === 0
                || !str_contains($output, "tried to allocate $allocation bytes")
                || !str_contains($controlOutput, 'Allowed memory size of')
                || str_contains($output, "returned\n") || str_contains($controlOutput, "returned\n")
                || !preg_match('/shutdown old retained (-?\d+)/', $output, $actual)
                || !preg_match('/shutdown old retained (-?\d+)/', $controlOutput, $expected)
                || abs((int)$actual[1] - (int)$expected[1]) >= 256) {
            throw new RuntimeException("$type $mode: $status $output / $controlStatus $controlOutput");
        }
        echo "$type $mode: old data and accounting intact\n";
    }
}
?>
--EXPECTREGEX--
ordinary setters: ok\n(?:tracked probe unavailable|tree array: old data and accounting intact\ntree label: old data and accounting intact\nfunnel array: old data and accounting intact\nfunnel label: old data and accounting intact\nstrict label: old data and accounting intact)
