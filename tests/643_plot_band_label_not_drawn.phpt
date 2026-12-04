--TEST--
addHorizontalBand()/addVerticalBand(): $label is validated but not drawn
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require __DIR__ . '/_font_candidates.inc';
if (fc_pick_font() === '') echo "skip: no system font present\n";
?>
--FILE--
<?php
require __DIR__ . '/_font_candidates.inc';
$font = fc_pick_font();

/* Every chart type that renders plot bands. The docblock says no
 * chart type draws the label, so a labeled band must produce the
 * same SVG as an unlabeled one. */
$ohlcv = [];
for ($i = 0; $i < 8; $i++) {
    $ohlcv[] = [1700000000 + $i * 86400, 100 + $i, 102 + $i, 99 + $i, 101 + $i, 1000];
}
$build = [
    'LineChart'    => fn($c) => $c->setSeries([['data' => [1, 3, 2, 4]]]),
    'AreaChart'    => fn($c) => $c->setSeries([['data' => [1, 3, 2, 4]]]),
    'BarChart'     => fn($c) => $c->setSeries([['data' => [1, 3, 2, 4]]]),
    'BarChart horizontal' => fn($c) => $c->setOrientation(FastChart\BarChart::BAR_HORIZONTAL)
                                         ->setSeries([['data' => [1, 3, 2, 4]]]),
    'ScatterChart' => fn($c) => $c->setPoints([[1, 2], [2, 3], [3, 5]]),
    'BubbleChart'  => fn($c) => $c->setPoints([[1, 2, 10], [2, 3, 15], [3, 5, 8]]),
    'BoxPlot'      => fn($c) => $c->setBoxes([[1, 2, 3, 4, 5], [2, 3, 4, 5, 6]]),
    'StockChart'   => fn($c) => $c->setOhlcv($ohlcv),
    'Waterfall'    => fn($c) => $c->setBars([['label' => 'a', 'value' => 3], ['label' => 'b', 'value' => 1]]),
    'ParetoChart'  => fn($c) => $c->setBars([['label' => 'a', 'value' => 3], ['label' => 'b', 'value' => 1]]),
];
$render = function (string $cls, ?string $label) use ($build, $font): string {
    $c = new ('FastChart\\' . strtok($cls, ' '))(400, 300);
    $c->setFontPath($font);
    $build[$cls]($c);
    // Both bands sit inside each chart's visible range, so both draw.
    [$ylo, $yhi, $xlo, $xhi] = $cls === 'StockChart'
        ? [101.0, 103.0, 1700086400.0, 1700259200.0]
        : [1.5, 2.5, 0.5, 1.5];
    return $c->addHorizontalBand($ylo, $yhi, 0x4FB286, 64, $label)
             ->addVerticalBand($xlo, $xhi, 0xE34A6F, 64, $label)
             ->renderSvg();
};
foreach (array_keys($build) as $cls) {
    $plain = $render($cls, null);
    $labeled = $render($cls, 'Band label text');
    echo $cls, ': ', $plain === $labeled ? 'same' : 'DIFFERENT', "\n";
}

foreach (['addHorizontalBand', 'addVerticalBand'] as $m) {
    foreach (['max' => str_repeat('x', 8192), 'max+1' => str_repeat('x', 8193), 'nul' => "a\0b"] as $case => $label) {
        try {
            (new FastChart\LineChart(200, 100))->$m(0.0, 1.0, 0x000000, 64, $label);
            echo "$m $case: ok\n";
        } catch (ValueError $e) {
            echo "$m $case: ", $e->getMessage(), "\n";
        }
    }
}
?>
--EXPECT--
LineChart: same
AreaChart: same
BarChart: same
BarChart horizontal: same
ScatterChart: same
BubbleChart: same
BoxPlot: same
StockChart: same
Waterfall: same
ParetoChart: same
addHorizontalBand max: ok
addHorizontalBand max+1: FastChart\Chart::addHorizontalBand() label exceeds the 8192-byte limit
addHorizontalBand nul: FastChart\Chart::addHorizontalBand() label contains an embedded NUL
addVerticalBand max: ok
addVerticalBand max+1: FastChart\Chart::addVerticalBand() label exceeds the 8192-byte limit
addVerticalBand nul: FastChart\Chart::addVerticalBand() label contains an embedded NUL
