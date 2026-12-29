--TEST--
Cloning a chart when memory_limit fires does not free source buffers twice
--DESCRIPTION--
If clone_object aliases the source chart's pointers onto a newly registered
object before deep-copying them, an out-of-memory bailout mid-clone leaves
both objects owning the same buffers so shutdown frees them twice.
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
if (getenv('USE_ZEND_ALLOC') === '0' && getenv('USE_TRACKED_ALLOC') !== '1') {
    die("skip memory_limit is not enforced without ZendMM or tracked allocation\n");
}
$probe = "register_shutdown_function(function () { echo 'shutdown ran'; }); ini_set('memory_limit', '8M'); str_repeat('x', 1 << 26);";
if (!str_contains((string)shell_exec(escapeshellarg(PHP_BINARY) . ' -n -r ' . escapeshellarg($probe)), 'shutdown ran')) {
    die("skip this PHP exits on a memory error without running shutdown functions\n");
}
?>
--FILE--
<?php
$chart = new FastChart\SankeyChart(400, 300);
$chart->setTitle('Clone ' . str_repeat('T', 64));
$nodes = array_fill(0, 256, ['label' => str_repeat('A', 250)]);
$links = [];
for ($i = 0; $i < 1024; $i++) {
    $links[] = ['from' => $i % 255, 'to' => ($i % 255) + 1, 'value' => 1.0];
}
$chart->setNodes($nodes)->setLinks($links);

register_shutdown_function(static function () use (&$chart, &$clones): void {
    $clones = null;
    $chart = null;
    $reuse = [];
    for ($i = 0; $i < 8; $i++) {
        $reuse[] = str_repeat('B', 4000);
    }
    echo "shutdown ok\n";
});

ini_set('memory_limit', (string)(memory_get_usage(true) + 128 * 1024));
$clones = [];
for ($k = 0; $k < 1000; $k++) {
    $clones[] = clone $chart;
}
?>
--EXPECTF--
Fatal error: Allowed memory size of %d bytes exhausted%s(tried to allocate %d bytes) in %s on line %d%Ashutdown ok
