--TEST--
WebP encoding cancels before committing a file when its deadline expires
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require_once __DIR__ . '/_codecs.inc';
fc_require_codecs('Png', 'Webp');
if (!function_exists('proc_open') || getenv('TEST_PHP_ARGS') === false) {
    echo 'skip needs proc_open() and run-tests TEST_PHP_ARGS';
}
?>
--FILE--
<?php
require __DIR__ . '/_encoder_timeout.inc';
fastchartEncoderTimeout('webp');
?>
--EXPECT--
timeout before file commit
