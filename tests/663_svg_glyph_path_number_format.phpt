--TEST--
SVG_TEXT_PATHS glyph coordinates round to two decimals, ties to even
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require __DIR__ . '/_font_candidates.inc';
if (fc_pick_font() === '') echo "skip no system font found\n";
?>
--FILE--
<?php
require __DIR__ . '/_font_candidates.inc';
$font = fc_pick_font();

/* Glyph outlines load at pixel size in 26.6 units, and the pen advance
 * is 26.6 too, so every glyph coordinate is an exact multiple of 1/64.
 * A two-decimal string lies within 0.005 of exactly one such multiple,
 * so the test can recover n and rebuild the expected %.2f string
 * (trailing zeros trimmed) with integer math: |n| / 64 * 100 is
 * 25|n| / 16, a tie when 25|n| % 16 == 8. */
function expected(int $n): string {
    $a = abs($n);
    $q = intdiv(25 * $a, 16);
    $rem = (25 * $a) % 16;
    if ($rem > 8 || ($rem === 8 && ($q & 1))) $q++;
    if ($q === 0) return '0';
    $s = ($n < 0 ? '-' : '') . intdiv($q, 100);
    $d = $q % 100;
    if ($d) $s .= '.' . intdiv($d, 10) . ($d % 10 ? $d % 10 : '');
    return $s;
}

$checked = 0; $bad = 0; $ties_up = 0; $ties_down = 0;
foreach ([9, 13, 17, 23, 31] as $size) {
    $svg = (new FastChart\LineChart(900, 300))
        ->setFontPath($font)
        ->setFontSize($size)
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_PATHS)
        ->setTitle(str_repeat('Hamburgefonstiv 0123456789 ', 3))
        ->setSeries([['data' => [1, 2, 3, 4]]])
        ->renderSvg();
    preg_match_all('/<g transform="translate\([^"]*\)[^"]*" fill="[^"]*"><path d="([^"]*)"/', $svg, $m);
    foreach ($m[1] as $d) {
        preg_match_all('/-?[0-9]+(?:\.[0-9]+)?/', $d, $nums);
        foreach ($nums[0] as $w) {
            $n = (int)round((float)$w * 64);
            $want = expected($n);
            $checked++;
            if (abs((float)$w - $n / 64) > 0.0050001 || $w !== $want) {
                if ($bad++ < 5) echo "mismatch: got $w, want $want (n=$n)\n";
            }
            if ((25 * abs($n)) % 16 === 8) {
                $q = intdiv(25 * abs($n), 16);
                ($q & 1) ? $ties_up++ : $ties_down++;
            }
        }
    }
}
echo "checked: ", $checked > 1000 ? "yes" : "no ($checked)", "\n";
echo "ties rounded up: ", $ties_up > 0 ? "yes" : "no", "\n";
echo "ties rounded down: ", $ties_down > 0 ? "yes" : "no", "\n";
echo "mismatches: $bad\n";
?>
--EXPECT--
checked: yes
ties rounded up: yes
ties rounded down: yes
mismatches: 0
