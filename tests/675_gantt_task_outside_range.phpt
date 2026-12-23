--TEST--
GanttChart::setTimeRange(): tasks outside the range are not drawn at the edge
--EXTENSIONS--
fastchart
--FILE--
<?php

/* A milestone on day 90 of a ten-day window was drawn on day 10. */

$t = 1700000000;
$day = 86400;
$svg = (new FastChart\GanttChart(600, 300))
    ->setTimeRange($t, $t + 10 * $day)
    ->setTasks([
        ['name' => 'inside', 'start' => $t + $day, 'end' => $t + 2 * $day, 'color' => 0xAA0001],
        ['name' => 'across', 'start' => $t - $day, 'end' => $t + 20 * $day, 'color' => 0xAA0002],
        ['name' => 'later', 'start' => $t + 50 * $day, 'end' => $t + 60 * $day, 'color' => 0xAA0003],
        ['name' => 'earlier', 'start' => $t - 9 * $day, 'end' => $t - 8 * $day, 'color' => 0xAA0004],
        ['name' => 'due', 'start' => $t + 10 * $day, 'end' => $t + 10 * $day, 'milestone' => true, 'color' => 0xAA0005],
        ['name' => 'launch', 'start' => $t + 90 * $day, 'end' => $t + 90 * $day, 'milestone' => true, 'color' => 0xAA0006],
    ])
    ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
    ->renderSvg();

foreach (['inside', 'across', 'later', 'earlier', 'due', 'launch'] as $i => $name) {
    printf("%-7s label=%d mark=%d\n", $name,
        substr_count($svg, ">$name<"), substr_count($svg, sprintf('#AA%04X', $i + 1)));
}

/* An arrow to or from a task with no mark would end at the edge too. */
function arrows(int $from_day, ?int $depends): string
{
    global $t, $day;
    $second = ['name' => 'b', 'start' => $t + $from_day * $day,
               'end' => $t + ($from_day + 1) * $day];
    if ($depends !== null) $second['depends'] = [$depends];
    return (new FastChart\GanttChart(600, 300))
        ->setTimeRange($t, $t + 10 * $day)
        ->setTasks([['name' => 'a', 'start' => $t + $day, 'end' => $t + 2 * $day], $second])
        ->renderSvg();
}
foreach ([5, 50] as $from_day) {
    echo "arrow to day $from_day: ",
        arrows($from_day, 0) === arrows($from_day, null) ? "none" : "drawn", "\n";
}

?>
--EXPECT--
inside  label=1 mark=1
across  label=1 mark=1
later   label=1 mark=0
earlier label=1 mark=0
due     label=1 mark=1
launch  label=1 mark=0
arrow to day 5: drawn
arrow to day 50: none
