--TEST--
A stroke whose buffer growth fails releases each buffer once
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
if (PHP_OS_FAMILY === 'Windows') die('skip needs a POSIX C compiler');
if (!function_exists('shell_exec') || shell_exec('command -v cc') === null) die('skip cc unavailable');
?>
--FILE--
<?php
$source = dirname(__DIR__) . '/vendor/plutovg/source';
$binary = tempnam(sys_get_temp_dir(), 'fastchart-stroker-');
$files = [__DIR__ . '/_plutovg_stroker_alloc_failure.c'];
foreach (['ft-math', 'ft-raster', 'matrix', 'path', 'rasterize'] as $name) {
    $files[] = "$source/plutovg-$name.c";
}
echo shell_exec('env -u LD_PRELOAD cc -DPLUTOVG_BUILD_STATIC -DNDEBUG -I' . escapeshellarg($source)
    . ' -I' . escapeshellarg(dirname($source) . '/include')
    . ' -o ' . escapeshellarg($binary) . ' ' . implode(' ', array_map('escapeshellarg', $files))
    . ' -lm 2>&1 && env -u LD_PRELOAD ' . escapeshellarg($binary));
unlink($binary);
?>
--EXPECT--
drawn without a failure: yes
buffers released twice: 0
strokes drawn after a failure: 0
