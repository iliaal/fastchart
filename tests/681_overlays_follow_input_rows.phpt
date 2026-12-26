--TEST--
StockChart and BoxPlot per-entry arrays follow the array the setter got
--EXTENSIONS--
fastchart
--FILE--
<?php

/* setOhlcv() sorts rows by time and skips malformed ones; setBoxes() skips
 * malformed boxes. Each case renders such data next to the same data sorted
 * and cleaned by hand. The two charts must match. "used" says whether the
 * arrays changed the chart. */

use FastChart\{BoxPlot, Chart, StockChart};

function check(string $name, Chart $given, Chart $clean, Chart $bare): void
{
    $svg = $given->renderSvg();
    printf("%-32s same=%s used=%s\n", $name,
        $svg === $clean->renderSvg() ? 'yes' : 'no',
        $svg === $bare->renderSvg() ? 'no' : 'yes');
}

function row(int $day, float $close, ?float $open = 10.0): array
{
    return [1700000000 + $day * 86400, $open, 20.0, 5.0, $close, 1000 + $day];
}

$stock = fn(array $rows) => (new StockChart(500, 400))->setOhlcv($rows)->setVolumePane(true);

$sets = [
    'volume colors' => [
        fn(StockChart $c, array $v) => $c->setVolumeColors($v),
        [0x110000, 0x002200, 0x000033, 0x444400, 0x005555], -1],
    'indicator pane' => [
        fn(StockChart $c, array $v) => $c->addIndicatorPane('P', $v),
        [1, 8, 3, 9, 2], null],
    'overlay line' => [
        fn(StockChart $c, array $v) => $c->addOverlaySeries('line', $v),
        [6, 18, 40, 7, 15], null],
    'overlay area' => [
        fn(StockChart $c, array $v) => $c->addOverlaySeries('area', $v),
        [6, 18, 40, 7, 15], null],
];

$days = [row(0, 11), row(1, 12), row(2, 9), row(3, 14), row(4, 8)];
$bad = row(1, 12, null);
foreach ($sets as $name => [$apply, $v, $none]) {
    [$a, $b, $c, $d, $e] = $v;

    check("$name, newest first", $apply($stock(array_reverse($days)), [$e, $d, $c, $b, $a]),
        $apply($stock($days), $v), $stock($days));

    $kept = [$days[0], $days[2], $days[3], $days[4]];
    check("$name, skipped row", $apply($stock([$days[0], $bad, $days[2], 'x', $days[3], $days[4]]),
        [$a, $b, $c, $b, $d, $e]), $apply($stock($kept), [$a, $c, $d, $e]), $stock($kept));

    /* Rows with one timestamp keep their order. The last two
     * have no value. */
    $rows = [$days[4], 'x', $days[3], row(2, 13), $days[2], $days[0]];
    $clean = [$days[0], row(2, 13), $days[2], $days[3], $days[4]];
    check("$name, too short", $apply($stock($rows), [$a, $b, $c, $d]),
        $apply($stock($clean), [$none, $d, $none, $c, $a]), $stock($clean));
}

/* An overlay value whose row is skipped doesn't stretch the price axis. */
check('last row skipped', $stock([$days[0], $days[1], $bad])->addOverlaySeries('line', [6, 18, 90]),
    $stock([$days[0], $days[1]])->addOverlaySeries('line', [6, 18]), $stock([$days[0], $days[1]]));

/* The setters work in either order, twice, and after new rows. */
$fill = function (StockChart $c, bool $reverse = false) use ($sets) {
    foreach ($sets as [$apply, $v]) $apply($c, $reverse ? array_reverse($v) : $v);
    return $c;
};
$clean = $fill($stock($days));
$early = $fill(new StockChart(500, 400), true)->setVolumePane(true)->setOhlcv(array_reverse($days));
$late = $fill($stock(array_reverse($days)), true);
check('setters before setOhlcv()', $early, $clean, $stock($days));
check('first render', $late, $clean, $stock($days));
check('second render', $late, $clean, $stock($days));
check('clone', clone $late, $clean, $stock($days));
check('new rows in order', $late->setOhlcv($days), $fill($stock($days), true), $clean);

/* Native indicators are computed on the sorted rows and stay there. */
$native = fn(array $rows, array $v) => $stock($rows)->addIndicatorPane('P', $v)
    ->addRSI(2)->addIndicatorPane('Q', array_reverse($v));
check('native pane between two', $native(array_reverse($days), [2, 9, 3, 8, 1]),
    $native($days, [1, 8, 3, 9, 2]), $stock($days)->addRSI(2));

$box = fn(array $boxes, array $overlay) => (new BoxPlot(400, 300))->setBoxes($boxes)
    ->addOverlaySeries('line', $overlay)->addOverlaySeries('area', array_slice($overlay, 0, 3));
$p = [1, 2, 3, 4, 5];
$q = [2, 4, 5, 6, 9];
$r = [3, 5, 6, 8, 9];
$bare = (new BoxPlot(400, 300))->setBoxes([$p, $q, $r]);
check('box overlay, first skipped', $box(['x', $p, $q, $r], [30, 2, 8, 4]),
    (new BoxPlot(400, 300))->setBoxes([$p, $q, $r])->addOverlaySeries('line', [2, 8, 4])
        ->addOverlaySeries('area', [2, 8]), $bare);
check('box overlay, middle skipped', $box([$p, [1, 2], $q, $r], [2, 30, 8, 4]),
    (new BoxPlot(400, 300))->setBoxes([$p, $q, $r])->addOverlaySeries('line', [2, 8, 4])
        ->addOverlaySeries('area', [2, 8]), $bare);
check('box overlay, last skipped', $box([$p, $q, $r, null], [2, 8, 4, 30]),
    $box([$p, $q, $r], [2, 8, 4]), $bare);

/* Overlays on a chart with no data still report the missing data. */
foreach ([new StockChart(400, 300), new BoxPlot(400, 300)] as $empty) {
    try {
        $empty->addOverlaySeries('line', [1, 2])->renderSvg();
        echo "rendered\n";
    } catch (Error $e) {
        echo $e->getMessage(), "\n";
    }
}
?>
--EXPECT--
volume colors, newest first      same=yes used=yes
volume colors, skipped row       same=yes used=yes
volume colors, too short         same=yes used=yes
indicator pane, newest first     same=yes used=yes
indicator pane, skipped row      same=yes used=yes
indicator pane, too short        same=yes used=yes
overlay line, newest first       same=yes used=yes
overlay line, skipped row        same=yes used=yes
overlay line, too short          same=yes used=yes
overlay area, newest first       same=yes used=yes
overlay area, skipped row        same=yes used=yes
overlay area, too short          same=yes used=yes
last row skipped                 same=yes used=yes
setters before setOhlcv()        same=yes used=yes
first render                     same=yes used=yes
second render                    same=yes used=yes
clone                            same=yes used=yes
new rows in order                same=yes used=yes
native pane between two          same=yes used=yes
box overlay, first skipped       same=yes used=yes
box overlay, middle skipped      same=yes used=yes
box overlay, last skipped        same=yes used=yes
FastChart\StockChart::draw() requires setOhlcv() with one or more rows
FastChart\BoxPlot::draw() requires setBoxes() with non-empty data
