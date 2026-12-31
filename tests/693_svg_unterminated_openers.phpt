--TEST--
svgToPng scans unterminated comment, CDATA and PI openers in linear time
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require_once __DIR__ . '/_codecs.inc';
fc_require_codecs('Png');
?>
--FILE--
<?php

/* A rescan from every opener is quadratic: many seconds at this size. */
foreach (['<?', '<!--', '<![CDATA['] as $open) {
	$svg = str_repeat($open, intdiv(131072, strlen($open)));
	$start = hrtime(true);
	try {
		FastChart\Chart::svgToPng($svg);
		echo "$open: accepted\n";
	} catch (ValueError $e) {
		$fast = hrtime(true) - $start < 5e9;
		echo "$open: rejected ", ($fast ? "quickly" : "SLOWLY"), "\n";
	}
}

/* One missing terminator does not stop the other kinds being skipped. */
$head = '<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10">';
try {
	FastChart\Chart::svgToPng($head
		. '<rect data-a="<?"/><!-- <use/> --><!-- <use/> --></svg>');
	echo "commented use: skipped\n";
} catch (ValueError $e) {
	echo "commented use: ",
		(str_contains($e->getMessage(), '<use>') ? "BLOCKED" : "skipped"), "\n";
}
?>
--EXPECT--
<?: rejected quickly
<!--: rejected quickly
<![CDATA[: rejected quickly
commented use: skipped
