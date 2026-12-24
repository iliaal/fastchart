--TEST--
Image loading: a fatal error inside a userland stream wrapper is reported
--EXTENSIONS--
fastchart
--INI--
max_execution_time=1
display_errors=1
--FILE--
<?php

/* The loader silences wrapper warnings. It used to set error_reporting to 0,
 * which hid fatal errors as well: the request died without any message. */

class SlowWrapper
{
    public $context;

    public function stream_open($path, $mode, $options, &$opened): bool
    {
        while (true);
    }
}

stream_wrapper_register('slowimg', SlowWrapper::class);
(new FastChart\LineChart(200, 100))
    ->setSeries([1, 2, 3])
    ->setBackgroundImage('slowimg://bg.png')
    ->renderSvg();
echo "not reached\n";

?>
--EXPECTF--
Fatal error: Maximum execution time of 1 second exceeded in %s on line %d
