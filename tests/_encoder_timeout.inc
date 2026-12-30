<?php
function fastchartTimeoutUsesWallClock(): bool
{
    static $wall = null;
    if ($wall === null) {
        ob_start();
        phpinfo(INFO_GENERAL);
        $info = ob_get_clean();
        /* Apple Silicon's CPU accounting is unsuitable for PHP's timer;
         * Zend's per-thread timers also measure elapsed time. */
        $wall = PHP_OS_FAMILY === 'Windows'
            || (PHP_OS_FAMILY === 'Darwin'
                && in_array(php_uname('m'), ['arm64', 'aarch64'], true))
            || str_contains($info, 'Zend Max Execution Timers => enabled');
    }
    return $wall;
}

function fastchartTimeoutClock(): float
{
    if (fastchartTimeoutUsesWallClock()) return hrtime(true) / 1e9;
    $r = getrusage();
    return $r['ru_utime.tv_sec'] + $r['ru_utime.tv_usec'] / 1e6
        + $r['ru_stime.tv_sec'] + $r['ru_stime.tv_usec'] / 1e6;
}

/* Freeze the child while its temporary output exists, let its deadline expire,
 * then continue it. A busy machine cannot move the deadline out of the encode. */
function fastchartFrozenEncode(string $command, string $path): ?array
{
    $bsd = PHP_OS_FAMILY !== 'Linux';
    [$stop, $continue] = $bsd ? [17, 19] : [19, 18];
    $pipes = [];
    $process = proc_open($command, [['file', '/dev/null', 'r'],
        ['pipe', 'w'], ['redirect', 1]], $pipes);
    $temp = null;
    while (proc_get_status($process)['running']) {
        clearstatcache();
        $temp = glob($path . '.fctmp-*')[0] ?? null;
        /* The file exists before the rasterizer runs. PNG streams its output,
         * so bytes prove that encoding began; WebP writes only at the end. */
        if ($temp !== null && (!str_ends_with($path, '.png') || @filesize($temp) > 0)) break;
        usleep(100);
    }
    if (str_ends_with($path, '.webp')) usleep(500000);
    proc_terminate($process, $stop);
    do {
        $state = proc_get_status($process);
    } while ($state['running'] && !$state['stopped'] && usleep(100) === null);
    clearstatcache();
    $frozen = $state['stopped'] && $temp !== null && file_exists($temp);
    if ($frozen) {
        if (fastchartTimeoutUsesWallClock()) {
            usleep(FASTCHART_CHILD_LIMIT * 1000000 + 200000);
        } else {
            proc_terminate($process, 27 /* SIGPROF, PHP's CPU-time deadline */);
        }
    }
    proc_terminate($process, $continue);
    $text = stream_get_contents($pipes[1]);
    fclose($pipes[1]);
    while (($state = proc_get_status($process))['running']) usleep(1000);
    proc_close($process);
    return $frozen ? [$text, $state['exitcode']] : null;
}

const FASTCHART_CHILD_LIMIT = 5;

function fastchartEncoderTimeout(string $format, bool $replace = false): void
{
    $dir = sys_get_temp_dir() . '/fastchart-encoder-' . $format . '-' . getmypid();
    mkdir($dir);
    $path = $dir . '/output.' . $format;
    $command = escapeshellarg(PHP_BINARY) . ' ' . getenv('TEST_PHP_ARGS')
        . ' -d memory_limit=512M -d hard_timeout=0 ' . escapeshellarg(__FILE__);
    if (PHP_OS_FAMILY === 'Windows') {
        /* No signals: place the deadline inside a measured encode. */
        $output = [];
        exec($command . ' --child ' . escapeshellarg($path)
            . ($replace ? ' replace' : '') . ' 2>&1', $output, $status);
        $text = implode("\n", $output);
    } else {
        $limit = fastchartTimeoutUsesWallClock() ? FASTCHART_CHILD_LIMIT : 600;
        $command = 'exec ' . $command . ' --frozen ' . escapeshellarg($path) . ' ' . $limit;
        /* An encode that finished before it could be frozen shows nothing: repeat it. */
        for ($i = 0; $i < 20; $i++) {
            if ($replace) file_put_contents($path, 'prior destination');
            $result = fastchartFrozenEncode($command, $path);
            if ($result !== null) break;
            @unlink($path);
        }
        [$text, $status] = $result ?? ['the encoder was never caught at work', -1];
    }
    $files = array_values(array_diff(scandir($dir), ['.', '..']));
    $expected = $replace ? ['output.' . $format] : [];
    $preserved = !$replace || (is_file($path)
        && file_get_contents($path) === 'prior destination');
    $ok = str_contains($text, 'Maximum execution time')
        && !str_contains($text, 'returned')
        && $status === 255 && $files === $expected && $preserved;
    if ($ok) {
        echo $replace ? "timeout preserves prior file\n" : "timeout before file commit\n";
    } else {
        printf("status=%d files=%s preserved=%s\n%s\n", $status,
            json_encode($files), $preserved ? 'yes' : 'no', $text);
    }
    foreach ($files as $file) unlink($dir . '/' . $file);
    rmdir($dir);
}

if (($argv[1] ?? '') === '--frozen') {
    $path = $argv[2];
    $points = [];
    for ($i = 0; $i < 40; $i++) $points[] = (($i * 7919) % 1000) / 1000;
    if (pathinfo($path, PATHINFO_EXTENSION) === 'webp') {
        /* Photographic pixels keep the lossless encoder busy. */
        $chart = (new FastChart\LineChart(2048, 2048))
            ->setSeries($points)
            ->setWebpMode(FastChart\Chart::WEBP_LOSSLESS)
            ->setLegendPosition(FastChart\Chart::LEGEND_NONE)
            ->setPlotRect(0, 0, 2047, 2047)
            ->addIconAt(20, 0.5, dirname(__DIR__) . '/images/fastchart-hero.jpg', 512, 512);
    } else {
        $chart = (new FastChart\LineChart(4096, 4096))
            ->setSeries([['name' => 's', 'data' => $points]])
            ->setPngCompressionLevel(9);
    }
    register_shutdown_function(static function (): void {});
    ini_set('max_execution_time', $argv[3]);
    $chart->renderToFile($path);
    echo "returned\n";
    return;
}

if (($argv[1] ?? '') !== '--child') return;

$path = $argv[2];
$format = pathinfo($path, PATHINFO_EXTENSION);
$points = [];
for ($i = 0; $i < 40; $i++) $points[] = (($i * 7919) % 1000) / 1000;
$measurements = [];
$sizes = $format === 'webp' ? [2048, 3072, 4096] : [4096, 6144, 8000];
foreach ($sizes as $size) {
    $chart = (new FastChart\LineChart($size, $size))
        ->setSeries([['name' => 's', 'data' => $points]])
        ->setWebpMode(FastChart\Chart::WEBP_LOSSLESS);
    if ($format === 'webp') {
        /* Photographic pixels keep lossless encoding above timer delivery slack. */
        $chart->setSeries($points)
            ->setLegendPosition(FastChart\Chart::LEGEND_NONE)
            ->setPlotRect(0, 0, $size - 1, $size - 1)
            ->addIconAt(20, 0.5, dirname(__DIR__) . '/images/fastchart-hero.jpg', 512, 512);
    }
    /* Cold render and codec setup must not be compared with a warm encode. */
    $chart->setPngCompressionLevel(1)->renderToFile($path . '.png');
    unlink($path . '.png');
    $chart->setPngCompressionLevel(9)->renderToFile($path);
    unlink($path);
    $cheap = [];
    $full = [];
    for ($i = 0; $i < 2; $i++) {
        $chart->setPngCompressionLevel(1);
        $start = fastchartTimeoutClock();
        $chart->renderToFile($path . '.png');
        $cheap[] = fastchartTimeoutClock() - $start;
        unlink($path . '.png');
        $chart->setPngCompressionLevel(9);
        $start = fastchartTimeoutClock();
        $chart->renderToFile($path);
        $full[] = fastchartTimeoutClock() - $start;
        unlink($path);
    }
    $base = max($cheap);
    $total = min($full);
    $measurements[$size] = ['cheap' => $cheap, 'full' => $full];
    /* Leave a useful cancellation window beyond platform timer coalescing. */
    if ($total >= $base * 1.3 + 0.08 && $total - $base >= 0.5) break;
}

/* File sinks avoid tracked-allocator smart_str growth. Compressing the
 * cheap pass also avoids charging a large raw file write to its Windows
 * wall-clock measurement. Both passes use PHP's deadline clock. */
if ($total < $base * 1.3 + 0.08 || $total - $base < 0.5) {
    printf("insufficient encoder separation: %s\n", json_encode($measurements));
    exit(1);
}
$budget = $base + ($total - $base) * 0.4;
$limit = (int) ceil($budget) + 1;
if (($argv[3] ?? '') === 'replace') file_put_contents($path, 'prior destination');
printf("armed %s size=%d cheap=%s full=%s budget=%.4f limit=%d\n",
    $format, $size, json_encode($cheap), json_encode($full), $budget, $limit);
register_shutdown_function(static function (): void {});
ini_set('max_execution_time', (string) $limit);
$stop = fastchartTimeoutClock() + $limit - $budget;
while (fastchartTimeoutClock() < $stop) {}
$chart->renderToFile($path);
echo "returned\n";