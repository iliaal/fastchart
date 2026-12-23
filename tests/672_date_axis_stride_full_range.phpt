--TEST--
setDateAxisStride(): labels reach the end of the axis when the stride needs many ticks
--EXTENSIONS--
fastchart
--FILE--
<?php

/* Tick output stopped after 64 ticks, so a daily stride over 200 days left
 * the last 136 days without a label. */

function labels(int $days, int $every): array
{
    $rows = [];
    for ($i = 0; $i < $days; $i++) {
        $rows[] = [1704067200 + $i * 86400, 10, 12, 9, 11, 100];
    }
    $svg = (new FastChart\StockChart(900, 300))->setOhlcv($rows)
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
        ->setDateAxisStride(FastChart\Chart::DATE_DAY, $every)
        ->renderSvg();
    preg_match_all('/>(\d{4}-\d\d-\d\d)</', $svg, $m);
    return $m[1];
}

foreach ([[10, 1], [64, 1], [65, 1], [200, 1], [200, 7]] as [$days, $every]) {
    $labels = labels($days, $every);
    printf("%d days, every %d: %d labels, %s to %s\n",
        $days, $every, count($labels), $labels[0], end($labels));
}

/* Months, quarters and years are counted on the calendar: 64 ticks that fit
 * keep the requested stride, and only a 65th one widens it. */
function calendar(int $unit, array $times): void
{
    $rows = [];
    foreach ($times as $t) {
        $rows[] = [$t, 10, 12, 9, 11, 100];
    }
    $svg = (new FastChart\StockChart(900, 300))->setOhlcv($rows)
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
        ->setDateAxisStride($unit, 1)
        ->renderSvg();
    preg_match_all('/>(\d{4}(?:-\d\d(?:-\d\d)?|-Q\d)?)</', $svg, $m);
    printf("%d labels, %s to %s\n", count($m[1]), $m[1][0], end($m[1]));
}

/* 1951 daily rows from 2019-05-01 are the first to reach a 65th month. */
foreach ([1947, 1948, 1949, 1950, 1951] as $n) {
    echo "$n days by month: ";
    calendar(FastChart\Chart::DATE_MONTH,
        range(1556668800, 1556668800 + ($n - 1) * 86400, 86400));
}

$start = gmmktime(0, 0, 0, 1, 1, 2000);
foreach ([
    'week' => [FastChart\Chart::DATE_WEEK, gmmktime(0, 0, 0, 1, 3, 2000),
        gmmktime(0, 0, 0, 1, 3 + 64 * 7, 2000)],
    'quarter' => [FastChart\Chart::DATE_QUARTER, $start,
        gmmktime(0, 0, 0, 1, 1, 2016)],
    'year' => [FastChart\Chart::DATE_YEAR, 0,
        gmmktime(0, 0, 0, 1, 1, 2034)],
] as $name => [$unit, $first, $next]) {
    /* Two rows: the chart pads each side by half their distance, so these
     * axes run from $first to just before $next, then to $next. */
    foreach ([64 => $next - 4, 65 => $next] as $ticks => $last) {
        $quarter = intdiv($last - $first, 4);
        echo "$ticks {$name}s: ";
        calendar($unit, [$first + $quarter, $last - $quarter]);
    }
}

?>
--EXPECT--
10 days, every 1: 10 labels, 2024-01-01 to 2024-01-10
64 days, every 1: 64 labels, 2024-01-01 to 2024-03-04
65 days, every 1: 33 labels, 2024-01-01 to 2024-03-05
200 days, every 1: 50 labels, 2024-01-01 to 2024-07-15
200 days, every 7: 29 labels, 2024-01-01 to 2024-07-15
1947 days by month: 64 labels, 2019-05 to 2024-08
1948 days by month: 64 labels, 2019-05 to 2024-08
1949 days by month: 64 labels, 2019-05 to 2024-08
1950 days by month: 64 labels, 2019-05 to 2024-08
1951 days by month: 33 labels, 2019-05 to 2024-09
64 weeks: 64 labels, 2000-01-03 to 2001-03-19
65 weeks: 33 labels, 2000-01-03 to 2001-03-26
64 quarters: 64 labels, 2000-Q1 to 2015-Q4
65 quarters: 33 labels, 2000-Q1 to 2016-Q1
64 years: 64 labels, 1970 to 2033
65 years: 33 labels, 1970 to 2034
