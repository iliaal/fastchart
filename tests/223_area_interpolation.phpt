--TEST--
AreaChart: smooth and stepped fills follow setLineInterpolation
--EXTENSIONS--
fastchart
simplexml
--FILE--
<?php

/* setLineInterpolation() reshapes the area's top boundary the same way
 * it reshapes a line: SMOOTH densifies it into a Catmull-Rom curve,
 * the STEP_* modes turn it into a staircase. Each mode produces valid
 * SVG with finite coordinates, and the smooth/step silhouettes differ
 * from the linear baseline. Stacked smooth fills keep one polygon per
 * series and tile (each layer's curved top is the next layer's bottom,
 * so the densified output stays valid). */

function valid(string $svg): bool {
    return strlen($svg) > 100 &&
        simplexml_load_string($svg, null, LIBXML_NOERROR | LIBXML_NOWARNING) !== false;
}

function coord_tokens(string $svg): int {
    return substr_count($svg, ',');
}

$data = [['data' => [3, 7, 4, 8, 5, 9, 6]]];

$lin    = (new FastChart\AreaChart(400, 260))->setSeries($data)
              ->setLineInterpolation(FastChart\Chart::INTERP_LINEAR)->renderSvg();
$smooth = (new FastChart\AreaChart(400, 260))->setSeries($data)
              ->setLineInterpolation(FastChart\Chart::INTERP_SMOOTH)->renderSvg();
$stepA  = (new FastChart\AreaChart(400, 260))->setSeries($data)
              ->setLineInterpolation(FastChart\Chart::INTERP_STEP_AFTER)->renderSvg();
$stepB  = (new FastChart\AreaChart(400, 260))->setSeries($data)
              ->setLineInterpolation(FastChart\Chart::INTERP_STEP_BEFORE)->renderSvg();

echo "all_valid: ", (valid($lin) && valid($smooth) && valid($stepA) && valid($stepB)) ? "yes" : "no", "\n";
echo "all_finite: ", (strpos($smooth, '-2147483648') === false && strpos($stepA, '-2147483648') === false) ? "yes" : "no", "\n";

/* SMOOTH densifies the boundary into many sub-segments, so it carries
 * far more coordinate tokens than the straight-segment linear fill. */
echo "smooth_denser_than_linear: ", (coord_tokens($smooth) > coord_tokens($lin)) ? "yes" : "no", "\n";

/* Each step mode differs from linear and from the other step mode. */
echo "stepA_differs: ", ($stepA !== $lin) ? "yes" : "no", "\n";
echo "stepB_differs: ", ($stepB !== $lin) ? "yes" : "no", "\n";
echo "stepA_ne_stepB: ", ($stepA !== $stepB) ? "yes" : "no", "\n";

/* Stacked smooth: one filled polygon per series, valid, and distinct
 * from the linear stack. */
$stk = [
    ['data' => [3, 5, 2, 6, 4, 7, 3]],
    ['data' => [2, 3, 4, 2, 5, 3, 4]],
];
$stkLin = (new FastChart\AreaChart(400, 260))->setSeries($stk)->setStacked(true)
              ->setLineInterpolation(FastChart\Chart::INTERP_LINEAR)->renderSvg();
$stkSm  = (new FastChart\AreaChart(400, 260))->setSeries($stk)->setStacked(true)
              ->setLineInterpolation(FastChart\Chart::INTERP_SMOOTH)->renderSvg();
echo "stacked_smooth_valid: ", valid($stkSm) ? "yes" : "no", "\n";
echo "stacked_smooth_polys_2: ", (substr_count($stkSm, '<polygon') === 2 ? "yes" : "no"), "\n";
echo "stacked_smooth_differs: ", ($stkSm !== $stkLin) ? "yes" : "no", "\n";

/* Degenerate single-category data: the densified curve needs >=2 points
 * to fill, so a 1-point SMOOTH/STEP area has no band to draw. It must
 * still render valid SVG without throwing (matching the linear path),
 * not crash on the empty densify. */
$one_ok = true;
foreach ([FastChart\Chart::INTERP_SMOOTH, FastChart\Chart::INTERP_STEP_AFTER,
          FastChart\Chart::INTERP_STEP_BEFORE] as $mode) {
    try {
        $svg = (new FastChart\AreaChart(300, 200))
            ->setSeries([['data' => [5]]])
            ->setLineInterpolation($mode)->renderSvg();
        if (!valid($svg)) $one_ok = false;
    } catch (\Throwable $e) {
        $one_ok = false;
    }
}
echo "single_category_no_throw: ", $one_ok ? "yes" : "no", "\n";

/* Gaps split a curved non-stacked area like a straight one: the fill and
 * the 2px stroke never drop to the baseline, neither at a null nor past the
 * end of a shorter series. */
$gaps = [['data' => [3, 3, null, 3, 3]], ['data' => [3, 3]]];
foreach (['SMOOTH', 'STEP_AFTER', 'STEP_BEFORE'] as $mode) {
    $svg = (new FastChart\AreaChart(400, 260))->setSeries($gaps)->setStacked(false)
        ->setLineInterpolation(constant("FastChart\\Chart::INTERP_$mode"))
        ->renderSvg();
    preg_match_all('/<line x1="[-0-9.]+" y1="([-0-9.]+)" x2="[-0-9.]+" y2="([-0-9.]+)"[^>]*stroke-width="2"/', $svg, $m);
    echo "gaps_$mode: polygons=", substr_count($svg, '<polygon'),
        " stroke_rows=", count(array_unique(array_merge($m[1], $m[2]))), "\n";
}

echo "ok\n";
?>
--EXPECT--
all_valid: yes
all_finite: yes
smooth_denser_than_linear: yes
stepA_differs: yes
stepB_differs: yes
stepA_ne_stepB: yes
stacked_smooth_valid: yes
stacked_smooth_polys_2: yes
stacked_smooth_differs: yes
single_category_no_throw: yes
gaps_SMOOTH: polygons=3 stroke_rows=1
gaps_STEP_AFTER: polygons=3 stroke_rows=1
gaps_STEP_BEFORE: polygons=3 stroke_rows=1
ok
