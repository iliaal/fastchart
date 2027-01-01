--TEST--
A font family that is not a CSS identifier is quoted in SVG text
--EXTENSIONS--
fastchart
--SKIPIF--
<?php
require __DIR__ . '/_font_candidates.inc';
if (fc_pick_font() === '' && !is_readable(getenv('WINDIR') . '\\Fonts\\arial.ttf')) die('skip no system font');
?>
--FILE--
<?php

require __DIR__ . '/_font_candidates.inc';
$source = fc_pick_font() ?: getenv('WINDIR') . '\\Fonts\\arial.ttf';

function family(string $font): string {
    $svg = (new FastChart\LineChart(300, 200))
        ->setFontPath($font)
        ->setTitle('T')
        ->setSeries([1, 2])
        ->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)
        ->renderSvg();
    preg_match('~font-family="([^"]*)"~', $svg, $m);
    return $m[1];
}

/* Rename a copy of a system font so that its last word starts with a digit. */
$name = substr(family($source), 0, -strlen(', sans-serif'));
$space = strrpos($name, ' ');
$renamed = substr_replace($name, '3', $space === false ? 0 : $space + 1, 1);
$utf16 = fn($s) => implode('', array_map(fn($ch) => "\0$ch", str_split($s)));
$copy = tempnam(sys_get_temp_dir(), 'fcfont');
file_put_contents($copy,
    str_replace([$name, $utf16($name)], [$renamed, $utf16($renamed)], file_get_contents($source)));
echo family($copy) === "'$renamed', sans-serif" ? "quoted" : family($copy), "\n";
echo str_contains(family($source), "'") ? "plain name quoted" : "plain name as before", "\n";
unlink($copy);

?>
--EXPECT--
quoted
plain name as before
