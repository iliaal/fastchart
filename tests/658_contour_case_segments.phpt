--TEST--
ContourChart: each marching-squares case draws its isoline segments
--EXTENSIONS--
fastchart
--FILE--
<?php
/* One 2x2 cell per case. Corner bits: 1 = top-left, 2 = top-right,
 * 4 = bottom-right, 8 = bottom-left; a set bit puts that corner at or
 * above the level. Cases 0 and 15 have no crossing, saddles 5 and 10
 * draw two segments and every other case draws one. */
function segments(array $grid, array $levels): int {
    $c = (new FastChart\ContourChart(200, 200))
        ->setGrid($grid)->setLevels($levels);
    return substr_count($c->renderSvg(), '<line');
}
function grid_for(int $idx, float $lo, float $hi): array {
    return [
        [($idx & 1) ? $hi : $lo, ($idx & 2) ? $hi : $lo],
        [($idx & 8) ? $hi : $lo, ($idx & 4) ? $hi : $lo],
    ];
}
/* Lines drawn without any isoline: frame and axes, if any. */
$frame = segments([[0.0, 0.0], [1.0, 1.0]], [5.0]);

$counts = [];
for ($idx = 0; $idx < 16; $idx++) {
    $counts[] = segments(grid_for($idx, 0.0, 1.0), [0.5]) - $frame;
}
echo implode(' ', $counts), "\n";

/* A corner exactly at the level counts as above it (>=). */
$eq = [];
foreach ([0.5 - 1e-9, 0.5, 0.5 + 1e-9] as $v) {
    $eq[] = segments([[$v, 0.0], [0.0, 0.0]], [0.5]) - $frame;
}
echo implode(' ', $eq), "\n";

/* Two levels in one cell: each crossed level adds its own segment, a
 * level below or above every corner adds none. */
echo segments([[0.0, 1.0], [0.0, 1.0]], [-1.0, 0.25, 0.75, 2.0]) - $frame, "\n";

/* A missing corner skips the cell for every level. */
echo segments([[NAN, 1.0], [0.0, 1.0]], [0.5]) - $frame, "\n";
--EXPECT--
0 1 1 1 1 2 1 1 1 1 2 1 1 1 1 0
0 1 1
2
0
