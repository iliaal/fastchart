--TEST--
renderToFile releases the staging name when finalization cannot be linked
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
if (PHP_OS_FAMILY !== 'Linux') die('skip Linux strace fault injection');
if (!function_exists('proc_open')) die('skip proc_open unavailable');
if (!is_readable('/proc/self/maps')) die('skip loaded module path unavailable');
$probe = proc_open([
	'strace', '-qq', '-e', 'trace=linkat', '-e', 'inject=linkat:error=EPERM',
	'--', 'true',
], [['pipe', 'r'], ['pipe', 'w'], ['pipe', 'w']], $pipes);
if (!is_resource($probe)) die('skip strace unavailable');
foreach ($pipes as $pipe) fclose($pipe);
if (proc_close($probe) !== 0) die('skip strace injection unavailable');
?>
--INI--
asan.detect_leaks=0
--FILE--
<?php

$dir = sys_get_temp_dir() . '/fastchart-commit-leak-' . bin2hex(random_bytes(6));
mkdir($dir, 0700);
$target = $dir . '/out.svg';
file_put_contents($target, 'old');

$module = null;
foreach (file('/proc/self/maps') as $mapping) {
	if (preg_match('~(/[^ ]*/fastchart\.so)(?:\s|$)~', $mapping, $match)) {
		$module = $match[1];
		break;
	}
}
if ($module === null) die("loaded module path not found\n");
$childCode = <<<'PHP'
$chart = (new FastChart\LineChart(200, 100))->setSeries([1, 2, 3]);
$fail = function (int $times) use ($chart, $argv): int {
	$failed = 0;
	for ($i = 0; $i < $times; $i++) {
		try {
			$chart->renderToFile($argv[1]);
		} catch (Error $e) {
			$failed += str_contains($e->getMessage(), 'secure finalization');
		}
		unset($e);
	}
	return $failed;
};
$fail(20);
$before = memory_get_usage();
$failed = $fail(500);
$grown = memory_get_usage() - $before;
echo $failed, " ", $grown < 8192 ? "flat" : "grew $grown", "\n";
PHP;
$process = proc_open([
	'strace', '-qq', '-o', '/dev/null', '-e', 'trace=linkat',
	'-e', 'inject=linkat:error=EPERM',
	'--', 'env', 'ASAN_OPTIONS=detect_leaks=0',
	PHP_BINARY, '-n', '-d', 'extension=' . $module,
	'-r', $childCode, $target,
], [['pipe', 'r'], ['pipe', 'w'], ['pipe', 'w']], $pipes);
fclose($pipes[0]);
echo stream_get_contents($pipes[1]);
fclose($pipes[1]);
fclose($pipes[2]);
proc_close($process);

echo 'destination kept: ', file_get_contents($target) === 'old' ? "yes\n" : "NO\n";
echo 'no leftovers: ', scandir($dir) === ['.', '..', 'out.svg'] ? "yes\n" : "NO\n";
unlink($target);
rmdir($dir);
?>
--EXPECT--
500 flat
destination kept: yes
no leftovers: yes
