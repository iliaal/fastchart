--TEST--
renderToFile works without /proc when open_basedir is unset
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
if (PHP_OS_FAMILY !== 'Linux') die('skip Linux strace fault injection');
if (!function_exists('proc_open')) die('skip proc_open unavailable');
if (!is_readable('/proc/self/maps')) die('skip loaded module path unavailable');
$probe = proc_open([
	'strace', '-qq', '-P', '/proc/self/fd/63', '-e', 'trace=readlink',
	'-e', 'inject=readlink:error=ENOENT', '--', 'true',
], [['pipe', 'r'], ['pipe', 'w'], ['pipe', 'w']], $pipes);
if (!is_resource($probe)) die('skip strace unavailable');
foreach ($pipes as $pipe) fclose($pipe);
if (proc_close($probe) !== 0) die('skip strace injection unavailable');
?>
--INI--
asan.detect_leaks=0
--FILE--
<?php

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
foreach (['new', 'replace'] as $case) {
	try {
		$chart->renderToFile($argv[1]);
		echo "$case: ", str_contains(file_get_contents($argv[1]), '<svg')
			? "written" : "BAD", "\n";
	} catch (Error $e) {
		echo "$case: ", $e->getMessage(), "\n";
	}
}
PHP;

/* -P limits each fault to calls that name a /proc/self/fd entry. The second
 * run also fails the descriptor links, as on a kernel that refuses
 * AT_EMPTY_PATH without /proc. */
$paths = [];
for ($fd = 3; $fd < 64; $fd++) {
	array_push($paths, '-P', "/proc/self/fd/$fd");
}
$runs = [
	'no readlink' => array_merge($paths, ['-e', 'trace=readlink',
		'-e', 'inject=readlink:error=ENOENT']),
	'no link' => ['-e', 'trace=linkat',
		'-e', 'inject=linkat:error=ENOENT:when=1..2'],
];
foreach ($runs as $name => $inject) {
	$dir = sys_get_temp_dir() . '/fastchart-noproc-' . bin2hex(random_bytes(6));
	mkdir($dir, 0700);
	$target = $dir . '/out.svg';
	$process = proc_open(array_merge(['strace', '-qq', '-o', '/dev/null'], $inject, [
		'--', 'env', 'ASAN_OPTIONS=detect_leaks=0',
		PHP_BINARY, '-n', '-d', 'extension=' . $module,
		'-r', $childCode, $target,
	]), [['pipe', 'r'], ['pipe', 'w'], ['pipe', 'w']], $pipes);
	fclose($pipes[0]);
	echo "$name\n", stream_get_contents($pipes[1]);
	fclose($pipes[1]);
	fclose($pipes[2]);
	proc_close($process);
	echo 'no leftovers: ', scandir($dir) === ['.', '..', 'out.svg'] ? "yes\n" : "NO\n";
	@unlink($target);
	rmdir($dir);
}
?>
--EXPECT--
no readlink
new: written
replace: written
no leftovers: yes
no link
new: written
replace: written
no leftovers: yes
