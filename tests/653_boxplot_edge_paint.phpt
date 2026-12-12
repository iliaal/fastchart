--TEST--
BoxPlot edge strokes stay inside dense and single-column PNG panels
--EXTENSIONS--
fastchart
gd
--SKIPIF--
<?php
require_once __DIR__ . '/_codecs.inc';
fc_require_codecs('Png');
if (!(imagetypes() & IMG_PNG)) {
    die('skip GD has no PNG decoder');
}
?>
--FILE--
<?php
$dense = (new FastChart\BoxPlot(120, 120))
    ->setPlotRect(32, 20, 38, 95)
    ->setBoxes(array_fill(0, 6, [10, 25, 35, 45, 60]))
    ->setEdgeColor(0x123456)
    ->setAxisColor(0x234567)
    ->setXAxisVisible(false)
    ->setYAxisVisible(false)
    ->setBorderSides(FastChart\Chart::BORDER_NONE);

// Geometry alone misses the antialiased half of a stroke on the boundary.
function edgeColorDiff(FastChart\BoxPlot $plot, int $left, int $right): array
{
    $a = imagecreatefromstring($plot->setEdgeColor(0x123456)->renderPng());
    $b = imagecreatefromstring($plot->setEdgeColor(0xf10089)->renderPng());
    if (!$a || !$b || imagesx($a) !== 120 || imagesy($a) !== 120
        || imagesx($b) !== 120 || imagesy($b) !== 120) {
        throw new RuntimeException('Expected two 120 × 120 PNGs');
    }
    $inside = $outside = 0;
    for ($y = 0; $y < 120; $y++) {
        for ($x = 0; $x < 120; $x++) {
            if (imagecolorat($a, $x, $y) === imagecolorat($b, $x, $y)) {
                continue;
            }
            if ($x >= $left && $x <= $right && $y >= 20 && $y <= 95) {
                $inside++;
            } else {
                $outside++;
            }
        }
    }
    return [$inside, $outside];
}

foreach ([['dense', 38], ['single column', 32], ['normal', 105]] as [$name, $right]) {
    $dense->setPlotRect(32, 20, $right, 95);
    [$inside, $outside] = edgeColorDiff($dense, 32, $right);
    echo "$name edge paints inside: ", $inside > 0 ? 'yes' : 'no', "\n";
    echo "$name changed pixels outside: $outside\n";
}

?>
--EXPECT--
dense edge paints inside: yes
dense changed pixels outside: 0
single column edge paints inside: yes
single column changed pixels outside: 0
normal edge paints inside: yes
normal changed pixels outside: 0
