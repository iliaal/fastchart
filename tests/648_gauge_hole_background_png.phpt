--TEST--
GaugeChart PNG hole preserves transparency and background-image pixels in every style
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
use FastChart\GaugeChart;

$asset = imagecreatetruecolor(4, 4);
imagefill($asset, 0, 0, 0xE91793);
$path = tempnam(sys_get_temp_dir(), 'fc-gauge-');
$zones = [
    ['from' => 0, 'to' => 50, 'color' => 0x2ECC71],
    ['from' => 50, 'to' => 100, 'color' => 0xE74C3C],
];
try {
    imagepng($asset, $path);
    $base = (new GaugeChart(400, 300))->setRange(0, 100)->setValue(90)
        ->setBackgroundColor(0x123456);
    foreach ([
        'needle' => $base,
        'zones' => (clone $base)->setZones($zones),
        'solid' => (clone $base)->setZones($zones)
            ->setStyle(GaugeChart::STYLE_SOLID),
    ] as $style => $gauge) {
        echo $style, "\n";
        foreach ([
            $gauge,
            (clone $gauge)->setTransparentBackground(true),
            (clone $gauge)->setBackgroundImage($path),
            (clone $gauge)->setPlotRect(20, 20, 380, 220),
        ] as $chart) {
            // The outer border arc is a stroked path from the left end
            // of the ring to the right end; the hole spans 55% of it.
            preg_match('/<path d="M([\d.]+),([\d.]+) A([\d.]+),[\d.]+ 0 0,1 ([\d.]+),[\d.]+" fill="none"/',
                $chart->renderSvg(), $m);
            $cx = ((float)$m[1] + (float)$m[4]) / 2;
            [$cy, $r] = [(float)$m[2], (float)$m[3]];
            $im = imagecreatefromstring($chart->renderPng());
            // Upper-left at 120 degrees, away from the needle at 90%.
            $dx = cos(deg2rad(120));
            $dy = -sin(deg2rad(120));
            $hole = imagecolorat($im, (int)($cx + $dx * $r * 0.3),
                (int)($cy + $dy * $r * 0.3));
            $ring = imagecolorat($im, (int)($cx + $dx * $r * 0.78),
                (int)($cy + $dy * $r * 0.78));
            printf("%08X %08X\n", $hole, $ring);
        }
    }
} finally {
    unlink($path);
}
?>
--EXPECT--
needle
00123456 001F77B4
7F000000 001F77B4
00E91793 001F77B4
7F000000 001F77B4
zones
00123456 002ECC71
7F000000 002ECC71
00E91793 002ECC71
7F000000 002ECC71
solid
00123456 00E74C3C
7F000000 00E74C3C
00E91793 00E74C3C
7F000000 00E74C3C
