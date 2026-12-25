--TEST--
Indexes into chart data count the entries a setter skips
--EXTENSIONS--
fastchart
--FILE--
<?php

/* Each case renders data with skipped entries next to the same data without
 * them, with the indexes renumbered by hand. The two charts must match.
 * "used" says whether the index changed the chart. */

use FastChart\{BoxPlot, Chart, GanttChart, PieChart, ScatterChart, VennDiagram};

function check(string $name, Chart $skipping, Chart $clean, Chart $bare): void
{
    $svg = $skipping->renderSvg();
    printf("%-34s same=%s used=%s\n", $name,
        $svg === $clean->renderSvg() ? 'yes' : 'no',
        $svg === $bare->renderSvg() ? 'no' : 'yes');
}

function areas(Chart $chart): string
{
    $chart->renderSvg();
    return implode(' ', array_map(
        fn($a) => $a['index'] . '=' . $a['href'], $chart->getImageMapAreas()));
}

/* PieChart: setImageMap() and setExplode(). */
$links = [];
foreach (range(0, 6) as $i) $links[] = ['href' => "/$i"];
$map = ['a' => 0, 'b' => 10, 'c' => -1, 'd' => 'x', 'e' => 5, 'f' => 20, 'g' => 0];
$list = [];
foreach ($map as $label => $value) $list[] = ['label' => $label, 'value' => $value];
$list[3] = 'not a slice';
$pie = fn(array $slices) => (new PieChart(300, 300))->setSlices($slices);
$kept = ['b' => 10, 'e' => 5, 'f' => 20];
foreach (['map' => $map, 'list' => $list] as $shape => $slices) {
    echo "pie $shape links: ", areas($pie($slices)->setImageMap($links)), "\n";
    check("pie $shape explode", $pie($slices)->setExplode([4 => 20]),
        $pie($kept)->setExplode([1 => 20]), $pie($kept));
    check("pie $shape explode skipped", $pie($slices)->setExplode([0 => 20, 3 => 20]),
        $pie($kept), $pie($kept));
}
echo "pie links with Other: ",
    areas($pie($map)->setOtherThreshold(20)->setImageMap($links)), "\n";

/* ScatterChart: setErrorBars() and the area index. The large bar also moves
 * the Y range. */
$points = [[0, null], [1, 5, 'href' => '/b'], 'x', [2, 6], [3], [4, 7, 'href' => '/f']];
$scatter = fn(array $points, array $errors) =>
    (new ScatterChart(300, 300))->setPoints($points)->setErrorBars($errors);
$kept = [[1, 5], [2, 6], [4, 7]];
check('scatter error bars', $scatter($points, [90, 1, 91, [2, 3], 92, 50]),
    $scatter($kept, [1, [2, 3], 50]), $scatter($kept, []));
check('scatter bars end at last point', $scatter($points, [90, 1, 91, 2, 92]),
    $scatter($kept, [1, 2]), $scatter($kept, []));
check('scatter two series',
    $scatter([['data' => $points], 'x', ['data' => [[5, null], [6, 8]]]],
        [90, 1, 91, 2, 92, 3, 93, 40]),
    $scatter([['data' => $kept], ['data' => [[6, 8]]]], [1, 2, 3, 40]),
    $scatter([['data' => $kept], ['data' => [[6, 8]]]], []));
echo "scatter areas: ", areas($scatter($points, [])), "\n";

/* BoxPlot: setCategoryLabels(). A short list falls back to the box's label. */
$box = fn(array $boxes, array $labels) =>
    (new BoxPlot(400, 300))->setBoxes($boxes)->setCategoryLabels($labels);
$mon = [1, 2, 3, 4, 5];
$wed = ['min' => 2, 'q1' => 3, 'median' => 4, 'q3' => 5, 'max' => 6, 'label' => 'own'];
$boxes = [$mon, [1, null, 3, 4, 5], $wed, 'x', $mon];
check('boxplot labels', $box($boxes, ['Mon', 'Tue', 'Wed', 'Thu', 'Fri']),
    $box([$mon, $wed, $mon], ['Mon', 'Wed', 'Fri']), $box([$mon, $wed, $mon], []));
check('boxplot short label list', $box($boxes, ['Mon', 'Tue']),
    $box([$mon, $wed, $mon], ['Mon']), $box([$mon, $wed, $mon], []));

/* GanttChart: 'depends', on an earlier, a later and a skipped task. */
$day = 86400;
$task = fn(int $from, int $to, ?array $depends = null) =>
    ['start' => $from * $day, 'end' => $to * $day] + ($depends === null ? [] : ['depends' => $depends]);
$gantt = fn(array $tasks) => (new GanttChart(500, 300))->setTasks($tasks);
$bare = $gantt([$task(1, 3), $task(5, 8), $task(10, 12)]);
check('gantt earlier task', $gantt(['x', $task(1, 3), ['start' => 0], $task(5, 8), $task(10, 12, [3])]),
    $gantt([$task(1, 3), $task(5, 8), $task(10, 12, [1])]), $bare);
check('gantt later task', $gantt([$task(1, 3, [4]), 'x', ['start' => 0], $task(5, 8), $task(10, 12)]),
    $gantt([$task(1, 3, [2]), $task(5, 8), $task(10, 12)]), $bare);
check('gantt skipped or absent task',
    $gantt([$task(1, 3), 'x', $task(5, 8), $task(10, 12, [1, 4, 5, -1, PHP_INT_MAX])]), $bare, $bare);

/* VennDiagram: setIntersections(). */
$venn = fn(array $sets, array $pair) => (new VennDiagram(300, 300))->setSets($sets)
    ->setIntersections($pair ? [['sets' => $pair, 'size' => 2]] : []);
$bare = $venn([['size' => 4], ['size' => 9]], []);
check('venn sets', $venn([['size' => 4], 'x', ['size' => 9]], [2, 0]),
    $venn([['size' => 4], ['size' => 9]], [0, 1]), $bare);
check('venn skipped or absent set', $venn([['size' => 4], 'x', ['size' => 9]], [0, 1]),
    $venn([['size' => 4], ['size' => 9]], [0, 2]), $bare);
check('venn skipped set and last set', $venn([['size' => 4], 'x', ['size' => 9]], [1, 2]),
    $bare, $bare);

?>
--EXPECT--
pie map links: 1=/1 4=/4 5=/5
pie map explode                    same=yes used=yes
pie map explode skipped            same=yes used=no
pie list links: 1=/1 4=/4 5=/5
pie list explode                   same=yes used=yes
pie list explode skipped           same=yes used=no
pie links with Other: 1=/1 5=/5
scatter error bars                 same=yes used=yes
scatter bars end at last point     same=yes used=yes
scatter two series                 same=yes used=yes
scatter areas: 1=/b 5=/f
boxplot labels                     same=yes used=yes
boxplot short label list           same=yes used=yes
gantt earlier task                 same=yes used=yes
gantt later task                   same=yes used=yes
gantt skipped or absent task       same=yes used=no
venn sets                          same=yes used=yes
venn skipped or absent set         same=yes used=no
venn skipped set and last set      same=yes used=no
