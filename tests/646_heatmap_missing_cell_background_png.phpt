--TEST--
Heatmap PNG missing cells preserve transparency and background-image pixels
--EXTENSIONS--
fastchart
gd
--SKIPIF--
<?php
require_once __DIR__ . '/_codecs.inc';
fc_require_codecs('Png');
?>
--FILE--
<?php
use FastChart\Heatmap;

$asset = imagecreatetruecolor(4, 4);
imagefill($asset, 0, 0, 0xE91793);
$path = tempnam(sys_get_temp_dir(), 'fc-heatmap-');
try {
    imagepng($asset, $path);
    $map = (new Heatmap(124, 124))->setGrid([[1, NAN], [2, 3]])
        ->setBackgroundColor(0x123456);
    foreach ([
        $map,
        (clone $map)->setTransparentBackground(true),
        (clone $map)->setBackgroundImage($path),
        (clone $map)->setPlotRect(12, 12, 111, 111),
    ] as $chart) {
        $im = imagecreatefromstring($chart->renderPng());
        // Cell interior avoids the stroke. Its numeric neighbour stays opaque.
        printf("%08X %08X\n", imagecolorat($im, 87, 37), imagecolorat($im, 37, 37));
    }
} finally {
    unlink($path);
}
?>
--EXPECT--
00123456 002E5CB8
7F000000 002E5CB8
00E91793 002E5CB8
7F000000 002E5CB8
