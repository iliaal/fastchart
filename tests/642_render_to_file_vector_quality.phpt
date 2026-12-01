--TEST--
renderToFile() applies the 0 / 1..100 quality contract to .svg and .pdf paths
--EXTENSIONS--
fastchart
--FILE--
<?php
$dir = sys_get_temp_dir() . '/fc642_' . getmypid();
@mkdir($dir);

$chart = (new FastChart\LineChart(200, 100))
    ->setSeries([['data' => [1, 2, 3]]]);
$code = (new FastChart\Code128())->setData('ABC123');
$qr = (new FastChart\QrCode())->setData('hello');

$cases = [
    ['chart', $chart, 'svg'],
    ['chart', $chart, 'pdf'],
    ['code128', $code, 'svg'],
    ['qrcode', $qr, 'svg'],
];

foreach ($cases as [$name, $obj, $ext]) {
    foreach ([-1, 101, 1000] as $q) {
        $path = "$dir/$name-$q.$ext";
        try {
            $obj->renderToFile($path, $q);
            echo "$name .$ext q=$q: accepted\n";
        } catch (ValueError $e) {
            echo "$name .$ext q=$q: ", $e->getMessage(),
                file_exists($path) ? " (file written)" : "", "\n";
        }
    }
}

// In-range values still reach the SVG writer.
foreach ([['chart', $chart], ['code128', $code], ['qrcode', $qr]] as [$name, $obj]) {
    foreach ([0, 1, 100] as $q) {
        $path = "$dir/$name-$q.svg";
        $n = $obj->renderToFile($path, $q);
        echo "$name .svg q=$q: ", ($n > 0 && $n === filesize($path)) ? 'ok' : 'fail', "\n";
        unlink($path);
    }
}
@rmdir($dir);
?>
--EXPECT--
chart .svg q=-1: FastChart\Chart::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
chart .svg q=101: FastChart\Chart::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
chart .svg q=1000: FastChart\Chart::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
chart .pdf q=-1: FastChart\Chart::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
chart .pdf q=101: FastChart\Chart::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
chart .pdf q=1000: FastChart\Chart::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
code128 .svg q=-1: FastChart\Symbol::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
code128 .svg q=101: FastChart\Symbol::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
code128 .svg q=1000: FastChart\Symbol::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
qrcode .svg q=-1: FastChart\Symbol::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
qrcode .svg q=101: FastChart\Symbol::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
qrcode .svg q=1000: FastChart\Symbol::renderToFile() quality must be 0 (use per-format default) or in [1, 100]
chart .svg q=0: ok
chart .svg q=1: ok
chart .svg q=100: ok
code128 .svg q=0: ok
code128 .svg q=1: ok
code128 .svg q=100: ok
qrcode .svg q=0: ok
qrcode .svg q=1: ok
qrcode .svg q=100: ok
