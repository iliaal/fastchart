--TEST--
addHorizontalLine(): a value outside the axis range is not drawn at the plot edge
--EXTENSIONS--
fastchart
--FILE--
<?php

/* The value mapper clamps to the plot edge, so a goal of 100 on a 0..10 axis
 * was drawn, with its label, on the line that reads 10. */

use FastChart\{BarChart, Chart, LineChart, StockChart};

function lines(Chart $chart): int
{
    return substr_count($chart->renderSvg(), 'stroke-dasharray');
}

foreach ([-100.0, 0.0, 4.5, 10.0, 100.0] as $value) {
    $line = (new LineChart(400, 300))->setSeries([1, 5, 9])
        ->setYAxisRange(0, 10)->addHorizontalLine($value);
    $bar = (new BarChart(400, 300))->setOrientation(BarChart::BAR_HORIZONTAL)
        ->setSeries([1, 5, 9])->setYAxisRange(0, 10)->addHorizontalLine($value);
    printf("%6.1f line=%d bar=%d\n", $value, lines($line), lines($bar));
}

foreach ([0.5, 10.0, 5000.0] as $value) {
    $log = (new LineChart(400, 300))->setSeries([2, 50, 900])
        ->setYAxisScale(Chart::SCALE_LOG)->addHorizontalLine($value);
    printf("%6.1f log=%d\n", $value, lines($log));
}

/* Far from zero or over many decades, "outside" is still outside. */
foreach ([1e12 - 500, 1e12 + 5, 1e12 + 100] as $value) {
    $far = (new LineChart(400, 300))->setSeries([1e12 + 1, 1e12 + 9])
        ->setYAxisRange(1e12, 1e12 + 10)->addHorizontalLine($value);
    printf("%+5.0f far=%d\n", $value - 1e12, lines($far));
}
$wide = (new LineChart(400, 300))->setSeries([1, 1e12])
    ->setYAxisScale(Chart::SCALE_LOG)->addHorizontalLine(0.5);
printf("   0.5 wide=%d\n", lines($wide));

/* A wide axis draws both ends and nothing a hundred past them. */
foreach (['linear' => [Chart::SCALE_LINEAR, 0], 'log' => [Chart::SCALE_LOG, 1]]
        as $name => [$scale, $low]) {
    foreach ([-100.0, $low, 1e12, 1e12 + 100] as $value) {
        $wide = (new LineChart(400, 300))->setSeries([1, 1e12])
            ->setYAxisScale($scale)->addHorizontalLine($value);
        printf("%s %.0f wide=%d\n", $name, $value, lines($wide));
    }
}

/* 0.1 * 7 is one rounding step above 0.7. */
$rounded = (new LineChart(400, 300))->setSeries([0.1, 0.5])
    ->setYAxisRange(0, 0.7)->addHorizontalLine(0.1 * 7);
printf("rounded end=%d\n", lines($rounded));

$rows = [];
for ($i = 0; $i < 10; $i++) {
    $rows[] = [1700000000 + $i * 86400, 10, 12, 9, 11, 100];
}
foreach ([50, 500] as $reference) {
    $stock = (new StockChart(400, 300))->setOhlcv($rows)->addIndicatorPane(
        'osc', range(10, 100, 10), ['min' => 0, 'max' => 100, 'reference' => $reference]);
    printf("%6.1f pane=%d\n", $reference, lines($stock));
}

?>
--EXPECT--
-100.0 line=0 bar=0
   0.0 line=1 bar=1
   4.5 line=1 bar=1
  10.0 line=1 bar=1
 100.0 line=0 bar=0
   0.5 log=0
  10.0 log=1
5000.0 log=0
 -500 far=0
   +5 far=1
 +100 far=0
   0.5 wide=0
linear -100 wide=0
linear 0 wide=1
linear 1000000000000 wide=1
linear 1000000000100 wide=0
log -100 wide=0
log 1 wide=1
log 1000000000000 wide=1
log 1000000000100 wide=0
rounded end=1
  50.0 pane=1
 500.0 pane=0
