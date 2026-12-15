--TEST--
WordCloud still tries a word that is narrower or shorter than one that failed
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require __DIR__ . '/_font_candidates.inc';
if (fc_pick_font() === '') die('skip no system font is available');
?>
--FILE--
<?php
require __DIR__ . '/_font_candidates.inc';
require __DIR__ . '/_wordcloud_measure.inc';
$font = fc_pick_font();

/* "WWW" is drawn at the plot centre and its copy fails everywhere: the plot
 * is narrower than two copies and shorter than two rows. A failed box only
 * rules out later boxes at least as wide and as tall, so "W" (same height,
 * narrower) still fits on one side, and a long run of "i" at the lowest
 * weight (wider, much shorter) still fits in the strip above or below.
 * "pad" keeps the lowest weight at 1 in both clouds, so every word gets the
 * font size it was measured at. */
$big = ['text' => 'WWW', 'weight' => 10];
$narrow = ['text' => 'W', 'weight' => 10];
[$bw, $bh] = wc_box($font, 400, 300, $big, 1, 10);
[$nw, $nh] = wc_box($font, 400, 300, $narrow, 1, 10);
$thin = null;
for ($k = 1; $k < 200; $k++) {
    $cand = ['text' => str_repeat('i', $k), 'weight' => 1];
    $box = wc_box($font, 400, 300, $cand, 1, 10);
    if ($box !== null && $box[0] > $bw + 4) { $thin = $cand; [$tw, $th] = $box; break; }
}
$pw = max($bw + 2 * $nw + 12, $tw + 6);
$ph = $bh + 2 * $th + 12;
echo 'shape: ', ($nh === $bh && $nw < $bw && $tw > $bw && $th < $bh
    && 2 * $bw > $pw && 2 * $bh > $ph && $pw < 400 && $ph < 300) ? "ok\n" : "bad\n";
$x0 = intdiv(400 - $pw, 2);
$y0 = intdiv(300 - $ph, 2);

foreach (['narrower' => $narrow, 'shorter' => $thin] as $name => $last) {
    $svg = (new FastChart\WordCloud(400, 300))
        ->setFontPath($font)
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
        ->setWords([$big, $big, $last, ['text' => 'pad', 'weight' => 1]])
        ->setPlotRect($x0, $y0, $x0 + $pw, $y0 + $ph)
        ->renderSvg();
    preg_match_all('/<text\b[^>]*>([^<]*)<\/text>/', $svg, $m);
    echo "$name: ", in_array($last['text'], $m[1], true) ? 'drawn' : 'missing',
        ', WWW drawn ', count(array_keys($m[1], 'WWW', true)), "\n";
}
?>
--EXPECT--
shape: ok
narrower: drawn, WWW drawn 1
shorter: drawn, WWW drawn 1
