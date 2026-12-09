--TEST--
Per-type setter errors name the PHP class and method that threw
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\BulletChart;
use FastChart\CalendarHeatmap;
use FastChart\ContourChart;
use FastChart\GaugeChart;
use FastChart\Heatmap;
use FastChart\LinearMeter;
use FastChart\ParetoChart;
use FastChart\PieChart;
use FastChart\SurfaceChart;
use FastChart\VectorChart;

$big = array_fill(0, 101, array_fill(0, 100, 1.0));  // 10,100 cells, one row over the cap
$cases = [
    [fn() => (new GaugeChart())->setRange(5, 1), 'FastChart\GaugeChart::setRange()'],
    [fn() => (new LinearMeter())->setRange(5, 1), 'FastChart\LinearMeter::setRange()'],
    [fn() => (new BulletChart())->setRange(5, 1), 'FastChart\BulletChart::setRange()'],
    [fn() => (new GaugeChart())->setValueFormat('%s'), 'FastChart\GaugeChart::setValueFormat()'],
    [fn() => (new LinearMeter())->setValueFormat('%s'), 'FastChart\LinearMeter::setValueFormat()'],
    [fn() => (new BulletChart())->setValueFormat('%s'), 'FastChart\BulletChart::setValueFormat()'],
    [fn() => (new ParetoChart())->setValueFormat('%s'), 'FastChart\ParetoChart::setValueFormat()'],
    [fn() => (new PieChart())->setSliceLabelFormat('%s'), 'FastChart\PieChart::setSliceLabelFormat()'],
    [fn() => (new SurfaceChart())->setShowCellValues(true, '%s'), 'FastChart\SurfaceChart::setShowCellValues()'],
    [fn() => (new PieChart())->setShowValues(true, '%s'), 'FastChart\Chart::setShowValues()'],
    [fn() => (new PieChart())->setYAxisLabelFormat('%s'), 'FastChart\Chart::setYAxisLabelFormat()'],
    [fn() => (new Heatmap())->setColorRamp(-1, 0), 'FastChart\Heatmap::setColorRamp()'],
    [fn() => (new CalendarHeatmap())->setColorRamp(0, 0x1000000), 'FastChart\CalendarHeatmap::setColorRamp()'],
    [fn() => (new VectorChart())->setColorRamp(-1, 0), 'FastChart\VectorChart::setColorRamp()'],
    [fn() => (new Heatmap())->setGrid($big), 'FastChart\Heatmap::setGrid()'],
    [fn() => (new ContourChart())->setGrid($big), 'FastChart\ContourChart::setGrid()'],
];
// Every other rejection in the shared format validator, through one setter.
foreach (['%' . str_repeat('x', 8192), "%.2f\0", '%1234f', '%.1234f', '%lf', '%', '%f%f', 'plain'] as $bad) {
    $cases[] = [fn() => (new GaugeChart())->setValueFormat($bad), 'FastChart\GaugeChart::setValueFormat()'];
}
foreach ($cases as [$call, $prefix]) {
    try {
        $call();
        echo "$prefix: no error\n";
    } catch (ValueError $e) {
        $msg = $e->getMessage();
        echo str_starts_with($msg, $prefix . ' ') ? "ok   " : "BAD  ", $msg, "\n";
    }
}
?>
--EXPECT--
ok   FastChart\GaugeChart::setRange() requires finite min < max
ok   FastChart\LinearMeter::setRange() requires finite min < max
ok   FastChart\BulletChart::setRange() requires finite min < max
ok   FastChart\GaugeChart::setValueFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\LinearMeter::setValueFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\BulletChart::setValueFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\ParetoChart::setValueFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\PieChart::setSliceLabelFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\SurfaceChart::setShowCellValues() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\Chart::setShowValues() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\Chart::setYAxisLabelFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%s'
ok   FastChart\Heatmap::setColorRamp() expects a 24-bit RGB int (0..0xFFFFFF)
ok   FastChart\CalendarHeatmap::setColorRamp() expects a 24-bit RGB int (0..0xFFFFFF)
ok   FastChart\VectorChart::setColorRamp() expects a 24-bit RGB int (0..0xFFFFFF)
ok   FastChart\Heatmap::setGrid() grid exceeds 10000 cells (got rows=101 cols=100)
ok   FastChart\ContourChart::setGrid() grid exceeds 10000 cells (got rows=101 cols=100)
ok   FastChart\GaugeChart::setValueFormat() format exceeds the 8192-byte limit
ok   FastChart\GaugeChart::setValueFormat() format contains an embedded NUL
ok   FastChart\GaugeChart::setValueFormat() format width is capped at three digits
ok   FastChart\GaugeChart::setValueFormat() format precision is capped at three digits
ok   FastChart\GaugeChart::setValueFormat() length modifiers are not allowed in format strings
ok   FastChart\GaugeChart::setValueFormat() format ends with an incomplete conversion
ok   FastChart\GaugeChart::setValueFormat() format must contain exactly one numeric conversion
ok   FastChart\GaugeChart::setValueFormat() format must contain exactly one numeric conversion
