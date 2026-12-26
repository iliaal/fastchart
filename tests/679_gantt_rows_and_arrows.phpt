--TEST--
GanttChart: rows fill the plot, dependency arrows end at the mark they point to
--EXTENSIONS--
fastchart
--FILE--
<?php

/* The plot is 500 pixels wide for a 500-second range, so a task's times are
 * its pixel offsets from x = 50. */
function gantt(array $tasks, int $w = 600, int $h = 240, array $plot = [50, 20, 550, 220]): string
{
    return (new FastChart\GanttChart($w, $h))
        ->setPlotRect(...$plot)
        ->setTimeRange(0, 500)
        ->setShowTaskLabels(false)
        ->setTasks($tasks)
        ->renderSvg();
}

/* Row centre of each bar. */
function centres(int $n, int $h): array
{
    $tasks = [];
    for ($i = 0; $i < $n; $i++) {
        $tasks[] = ['start' => 5 * $i, 'end' => 5 * $i + 9, 'color' => 0xAA0001];
    }
    preg_match_all('/<rect x="\d+" y="(\d+)" width="\d+" height="(\d+)" fill="#AA0001"/',
        gantt($tasks, 600, $h + 40, [50, 20, 550, 20 + $h]), $m);
    return array_map(fn($y, $bar) => $y + intdiv($bar, 2) - 20, $m[1], $m[2]);
}

foreach ([[2, 200], [45, 200], [50, 200], [51, 200], [64, 200], [64, 100]] as [$n, $h]) {
    $c = centres($n, $h);
    printf("%d tasks on %d px: %d bars, first at %d, last at %d\n",
        $n, $h, count($c), $c[0], end($c));
}

function lines(string $svg): array
{
    preg_match_all('/<line x1="(-?\d+)" y1="(-?\d+)" x2="(-?\d+)" y2="(-?\d+)"/', $svg, $m, PREG_SET_ORDER);
    return array_map(fn($l) => array_map('intval', array_slice($l, 1)), $m);
}

/* The points of the arrow from one task to the other, tip last. */
function arrow(string $label, array $from, array $to, bool $up = false, array $canvas = []): void
{
    $tasks = $up ? [$to, $from] : [$from, $to];
    $without = count(lines(gantt($tasks, ...$canvas)));
    $tasks[$up ? 0 : 1]['depends'] = [$up ? 1 : 0];
    $path = array_slice(lines(gantt($tasks, ...$canvas)), $without);
    [$upper, $lower] = array_splice($path, -2);
    [$x, $y] = $path[0];
    echo "$label: $x,$y";
    foreach ($path as [$x0, $y0, $x1, $y1]) {
        echo $x0 === $x && $y0 === $y ? '' : ' gap', " $x1,$y1";
        [$x, $y] = [$x1, $y1];
    }
    echo $upper === [$x, $y, $x - 4, $y - 3] && $lower === [$x, $y, $x - 4, $y + 3]
        ? "\n" : " without its head\n";
}

/* Rows are 100 pixels high, with centres at y = 70 and y = 170. */
arrow('room to turn', ['start' => 0, 'end' => 100], ['start' => 150, 'end' => 200]);
arrow('11 px apart', ['start' => 0, 'end' => 100], ['start' => 111, 'end' => 200]);
arrow('10 px apart', ['start' => 0, 'end' => 100], ['start' => 110, 'end' => 200]);
arrow('back to back', ['start' => 0, 'end' => 100], ['start' => 100, 'end' => 200]);
arrow('overlapping', ['start' => 0, 'end' => 100], ['start' => 40, 'end' => 200]);
arrow('upwards', ['start' => 0, 'end' => 100], ['start' => 40, 'end' => 200], true);

/* A milestone is a diamond at its end, 30 pixels to each side here. */
arrow('to milestone', ['start' => 0, 'end' => 100], ['start' => 150, 'end' => 300, 'milestone' => true]);
arrow('from milestone', ['start' => 20, 'end' => 100, 'milestone' => true], ['start' => 200, 'end' => 300]);

/* The diamonds reach past the canvas; the arrow stays on it. */
arrow('canvas edges', ['start' => 500, 'end' => 500, 'milestone' => true],
    ['start' => 0, 'end' => 0, 'milestone' => true], false, [520, 240, [10, 20, 510, 220]]);

?>
--EXPECT--
2 tasks on 200 px: 2 bars, first at 50, last at 150
45 tasks on 200 px: 45 bars, first at 2, last at 197
50 tasks on 200 px: 50 bars, first at 2, last at 198
51 tasks on 200 px: 51 bars, first at 1, last at 198
64 tasks on 200 px: 64 bars, first at 1, last at 198
64 tasks on 100 px: 64 bars, first at 0, last at 99
room to turn: 150,70 156,70 156,170 200,170
11 px apart: 150,70 156,70 156,170 161,170
10 px apart: 150,70 156,70 156,120 155,120 155,170 160,170
back to back: 150,70 156,70 156,120 145,120 145,170 150,170
overlapping: 150,70 156,70 156,120 85,120 85,170 90,170
upwards: 150,170 156,170 156,120 85,120 85,70 90,70
to milestone: 150,70 156,70 156,170 320,170
from milestone: 180,70 186,70 186,170 250,170
canvas edges: 513,70 519,70 519,120 0,120 0,170 5,170
