--TEST--
SunburstChart PNG center hole preserves transparency and background-image pixels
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
use FastChart\SunburstChart;

$asset = imagecreatetruecolor(4, 4);
imagefill($asset, 0, 0, 0xE91793);
$path = tempnam(sys_get_temp_dir(), 'fc-sunburst-');
try {
    imagepng($asset, $path);
    $sun = (new SunburstChart(400, 400))->setHierarchy([
        'label' => 'root',
        'children' => [
            ['label' => 'A', 'value' => 30, 'color' => 0x2E5CB8],
            ['label' => 'B', 'value' => 30, 'color' => 0x2E5CB8],
        ],
    ])->setBackgroundColor(0x123456);
    foreach ([
        $sun,
        (clone $sun)->setTransparentBackground(true),
        (clone $sun)->setBackgroundImage($path),
        (clone $sun)->setPlotRect(20, 20, 380, 380),
    ] as $chart) {
        // The hole keeps its border stroke; read its geometry from that.
        preg_match('/<circle cx="([\d.]+)" cy="([\d.]+)" r="([\d.]+)" fill="none"/',
            $chart->renderSvg(), $m);
        [$cx, $cy, $r] = [(float)$m[1], (float)$m[2], (float)$m[3]];
        $im = imagecreatefromstring($chart->renderPng());
        // Probe above-left of the root label, then inside the inner ring.
        $hole = imagecolorat($im, (int)($cx - $r * 0.4), (int)($cy - $r * 0.5));
        $ring = imagecolorat($im, (int)($cx + $r * 1.6), (int)$cy);
        printf("%08X %08X\n", $hole, $ring);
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
