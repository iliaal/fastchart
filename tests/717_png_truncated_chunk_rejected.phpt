--TEST--
A PNG cut off inside a chunk is not embedded
--EXTENSIONS--
fastchart
--FILE--
<?php

$ihdr = pack("NNCCCCC", 1, 1, 8, 0, 0, 0, 0);
$head = "\x89PNG\r\n\x1a\n" . pack("N", 13) . "IHDR" . $ihdr . pack("N", crc32("IHDR" . $ihdr));
$path = tempnam(sys_get_temp_dir(), 'fcpng');
/* The file ends right after the IDAT header, which declares 1 GB. */
file_put_contents($path, $head . pack("N", 0x3FFFFFFF) . "IDAT");
$svg = (new FastChart\LineChart(200, 100))
    ->setSeries([1, 2, 3])
    ->setBackgroundImage($path)
    ->renderSvg();
echo str_contains($svg, '<image') ? "embedded" : "rejected", "\n";
unlink($path);

?>
--EXPECT--
rejected
