--TEST--
Dense StockChart rasterization bypasses untrusted-SVG element/attribute caps while Chart::svgTo*() keeps them
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require_once __DIR__ . '/_codecs.inc';
fc_require_codecs('Png', 'Jpeg', 'Webp');
?>
--FILE--
<?php

function make_candles(int $n): array {
    $rows = [];
    $price = 100.0;
    for ($i = 0; $i < $n; $i++) {
        $open = $price;
        $delta = (($i % 7) - 3) * 0.5;
        $close = max(10.0, $open + $delta);
        $high = max($open, $close) + 1.0;
        $low = min($open, $close) - 1.0;
        $vol = 1000 + ($i % 50) * 100;
        $rows[] = [1700000000 + $i * 86400, $open, $high, $low, $close, $vol];
        $price = $close;
    }
    return $rows;
}

$candles = make_candles(4096);

// 1. Legal StockChart exceeding MAX_DOCUMENT_ATTRIBUTES (262,144) with <= 65,536 elements.
$attrChart = new FastChart\StockChart(1200, 600);
$attrChart->setOhlcv($candles);
$attrChart->addMovingAverage(20);
$attrChart->addBollingerBands(20);
$attrChart->addRSI(14);
$attrChart->addMACD();
$attrChart->addStochastic(14);
$attrChart->addATR(14);
$attrChart->addCCI(20);

$attrSvg = $attrChart->renderSvg();
echo 'attr_svg: ', (str_contains($attrSvg, '<svg') ? 'ok' : 'bad'), "\n";
echo 'attr_png: ', (str_starts_with($attrChart->renderPng(), "\x89PNG\r\n\x1a\n") ? 'ok' : 'bad'), "\n";
echo 'attr_jpg: ', (str_starts_with($attrChart->renderJpeg(), "\xff\xd8\xff") ? 'ok' : 'bad'), "\n";
echo 'attr_webp: ', (str_starts_with($attrChart->renderWebp(), 'RIFF') ? 'ok' : 'bad'), "\n";

$base = sys_get_temp_dir() . '/fc_660_' . getmypid();
$files = [
    'png'  => [$base . '.png', "\x89PNG\r\n\x1a\n"],
    'jpg'  => [$base . '.jpg', "\xff\xd8\xff"],
    'webp' => [$base . '.webp', 'RIFF'],
];
try {
    foreach ($files as $ext => [$path, $magic]) {
        @unlink($path);
        $attrChart->renderToFile($path);
        $bytes = @file_get_contents($path);
        echo "attr_file_$ext: ", (is_string($bytes) && str_starts_with($bytes, $magic) ? 'ok' : 'bad'), "\n";
    }
} finally {
    foreach ($files as [$path, $_]) {
        @unlink($path);
    }
}

// 2. Legal StockChart exceeding BOTH MAX_DOCUMENT_ELEMENTS (65,536) and MAX_DOCUMENT_ATTRIBUTES (262,144).
$elemChart = new FastChart\StockChart(1200, 600);
$elemChart->setOhlcv($candles);
for ($p = 5; $p <= 40; $p += 5) {
    $elemChart->addMovingAverage($p);
}
$elemChart->addBollingerBands(20);
$elemChart->addParabolicSAR();
$elemChart->setVolumePane(true);
$elemChart->addRSI(14);
$elemChart->addMACD();
$elemChart->addStochastic(14);
$elemChart->addATR(14);
$elemChart->addCCI(20);
$elemChart->addAroon(14);
echo 'elem_png: ', (str_starts_with($elemChart->renderPng(), "\x89PNG\r\n\x1a\n") ? 'ok' : 'bad'), "\n";

// 3. Untrusted external SVG via Chart::svgTo*() must still enforce both caps.
$rootSvg = '<svg width="10" height="10">';
$capRect = '<rect x="0" y="0" width="1" height="1" fill="#000"/>';
// Exact cap boundaries on the untrusted path: cap accepted, cap + 1 rejected.
// Elements count the root <svg>; depth counts the root <svg> as level 1.
$boundarySvgs = [
    'elem_cap' => $rootSvg . str_repeat('<g/>', 65535) . '</svg>',
    'elem_cap_plus_1' => $rootSvg . str_repeat('<g/>', 65536) . '</svg>',
    'attr_cap' => $rootSvg . str_repeat($capRect, 52428) . '<rect x="0" y="0"/></svg>',
    'attr_cap_plus_1' => $rootSvg . str_repeat($capRect, 52428) . '<rect x="0" y="0"/><g id="over"/></svg>',
    'depth_cap' => $rootSvg . str_repeat('<g>', 255) . str_repeat('</g>', 255) . '</svg>',
    'depth_cap_plus_1' => $rootSvg . str_repeat('<g>', 256) . str_repeat('</g>', 256) . '</svg>',
];
$overIdAttrSvg = '<svg width="10" height="10">'
    . str_repeat('<rect x="0" y="0" width="1" height="1" fill="#000"/>', 52428)
    . '<rect x="0" y="0"/>'
    . '<g id="over"/>'
    . '</svg>';

foreach (['svgToPng', 'svgToJpeg', 'svgToWebp'] as $method) {
    foreach ([
        'attr' => $attrSvg,
        'id_attr' => $overIdAttrSvg,
    ] + $boundarySvgs as $label => $svg) {
        try {
            FastChart\Chart::$method($svg);
            echo "$method $label: ACCEPTED\n";
        } catch (ValueError $e) {
            echo "$method $label: ", (str_contains($e->getMessage(), 'exceeds parser complexity limits') ? 'rejected' : $e->getMessage()), "\n";
        }
    }
}
?>
--EXPECT--
attr_svg: ok
attr_png: ok
attr_jpg: ok
attr_webp: ok
attr_file_png: ok
attr_file_jpg: ok
attr_file_webp: ok
elem_png: ok
svgToPng attr: rejected
svgToPng id_attr: rejected
svgToPng elem_cap: ACCEPTED
svgToPng elem_cap_plus_1: rejected
svgToPng attr_cap: ACCEPTED
svgToPng attr_cap_plus_1: rejected
svgToPng depth_cap: ACCEPTED
svgToPng depth_cap_plus_1: rejected
svgToJpeg attr: rejected
svgToJpeg id_attr: rejected
svgToJpeg elem_cap: ACCEPTED
svgToJpeg elem_cap_plus_1: rejected
svgToJpeg attr_cap: ACCEPTED
svgToJpeg attr_cap_plus_1: rejected
svgToJpeg depth_cap: ACCEPTED
svgToJpeg depth_cap_plus_1: rejected
svgToWebp attr: rejected
svgToWebp id_attr: rejected
svgToWebp elem_cap: ACCEPTED
svgToWebp elem_cap_plus_1: rejected
svgToWebp attr_cap: ACCEPTED
svgToWebp attr_cap_plus_1: rejected
svgToWebp depth_cap: ACCEPTED
svgToWebp depth_cap_plus_1: rejected
