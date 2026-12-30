--TEST--
JPEG rendering stops before committing a file when its deadline expires
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require_once __DIR__ . '/_codecs.inc';
fc_require_codecs('Jpeg');
if (PHP_OS_FAMILY === 'Windows') die('skip needs POSIX signals; 475 covers Windows');
if (!function_exists('proc_open') || getenv('TEST_PHP_ARGS') === false) {
    echo 'skip needs proc_open() and run-tests TEST_PHP_ARGS';
}
?>
--FILE--
<?php
require __DIR__ . '/_encoder_timeout.inc';
fastchartEncoderTimeout('jpeg');
?>
--EXPECT--
timeout before file commit
