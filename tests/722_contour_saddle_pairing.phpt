--TEST--
ContourChart: isolines keep a diagonal ridge in one piece, as they do a valley
--EXTENSIONS--
fastchart
--FILE--
<?php
function lines(array $grid, array $levels, bool $filled = true): array {
    $svg = (new FastChart\ContourChart(200, 200))
        ->setGrid($grid)->setLevels($levels)->setFilled($filled)
        ->setBorderSides(0)->renderSvg();
    preg_match_all('/<line x1="(\d+)" y1="(\d+)" x2="(\d+)" y2="(\d+)"/', $svg, $m, PREG_SET_ORDER);
    return array_map(fn($l) => array_map('intval', array_slice($l, 1)), $m);
}

/* One saddle cell: which corners are its two lines drawn around? The plot
 * is x 30 to 170, y 12 to 170. */
function around(array $grid, float $level, bool $filled = true): string {
    $out = [];
    foreach (lines($grid, [$level], $filled) as [$ax, $ay, $bx, $by]) {
        $y = in_array(12, [$ay, $by], true) ? 'top' : (in_array(170, [$ay, $by], true) ? 'bottom' : '?');
        $x = in_array(30, [$ax, $bx], true) ? 'left' : (in_array(170, [$ax, $bx], true) ? 'right' : '?');
        $out[] = "$y $x";
    }
    sort($out);
    return implode(', ', $out);
}

$down = [[1.0, 0.0], [0.0, 1.0]];
$up = [[0.0, 1.0], [1.0, 0.0]];
foreach (['down' => $down, 'up' => $up] as $name => $grid) {
    echo "high corners $name to the right\n";
    foreach (['below' => 0.5 - 1e-9, 'at' => 0.5, 'above' => 0.5 + 1e-9] as $where => $level) {
        echo "  level $where the average: ", around($grid, $level),
            around($grid, $level, false) === around($grid, $level) ? "\n" : " (differs unfilled)\n";
    }
}

/* Each corner counts: without the 3, or without the -2, the average would
 * be on the other side of the level. */
foreach ([[[3, 0], [0, 1]], [[1, 0], [0, 3]], [[2, -2], [0, 2]], [[2, 0], [-2, 2]]] as $grid) {
    echo around($grid, 0.6), "\n";
}

/* A sum of these corners overflows, their average does not. */
echo around([[1.7e308, 1e308], [1e308, 1.7e308]], 1.5e308), "\n";

/* A missing corner still draws nothing. */
echo count(lines([[1.0, NAN], [0.0, 1.0]], [0.4])), "\n";

/* A valley is the ridge upside down, so its lines are in the same place. */
$ridge = $valley = [];
for ($i = 0; $i < 9; $i++) {
    for ($j = 0; $j < 9; $j++) {
        $ridge[$i][$j] = 10 * exp(-(($i - $j) ** 2));
        $valley[$i][$j] = -$ridge[$i][$j];
    }
}
var_dump(lines($ridge, [2.5, 4.0]) === lines($valley, [-2.5, -4.0]));

/* The ridge runs from corner to corner and no line crosses it. */
$crossing = 0;
foreach (lines($ridge, [2.5, 4.0]) as [$ax, $ay, $bx, $by]) {
    $side = fn($x, $y) => ($x - 30) * 158 <=> ($y - 12) * 140;
    $crossing += $side($ax, $ay) !== $side($bx, $by);
}
echo $crossing, "\n";
--EXPECT--
high corners down to the right
  level below the average: bottom left, top right
  level at the average: bottom left, top right
  level above the average: bottom right, top left
high corners up to the right
  level below the average: bottom right, top left
  level at the average: bottom right, top left
  level above the average: bottom left, top right
bottom left, top right
bottom left, top right
bottom right, top left
bottom right, top left
bottom right, top left
0
bool(true)
0
