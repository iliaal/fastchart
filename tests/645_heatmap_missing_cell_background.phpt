--TEST--
Heatmap missing cells reveal the canvas when compositing, without dropping borders
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\Heatmap;

$fill = '<rect x="62" y="12" width="50" height="50" fill="#123456"/>';
$border = '<rect x="62" y="12" width="50" height="50" fill="none" stroke="#666666"/>';
$numeric = '<rect x="12" y="12" width="50" height="50" fill="#2E5CB8"/>';
$path = tempnam(sys_get_temp_dir(), 'fc-heatmap-');
try {
    // A 4x4 solid pink PNG; embedding does not require an output codec.
    file_put_contents($path, base64_decode(
        'iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAIAAAAmkwkpAAAAFElEQVR4nGN8KT6ZAQaYGJAAbg4AUBABmyOhjqEAAAAASUVORK5CYII='
    ));

    // Explicit non-finite values and a ragged row both create missing cells.
    foreach ([[[1, NAN], [2, 3]], [[1, INF], [2, 3]], [[1], [2, 3]]] as $grid) {
        $map = (new Heatmap(124, 124))->setGrid($grid)->setBackgroundColor(0x123456);
        $plain = $map->renderSvg();
        $transparent = (clone $map)->setTransparentBackground(true)->renderSvg();
        $image = (clone $map)->setBackgroundImage($path)->renderSvg();
        $plot = (clone $map)->setPlotRect(12, 12, 111, 111)->renderSvg();

        var_dump(str_contains($plain, $fill));
        var_dump(!str_contains($transparent, $fill));
        var_dump(str_contains($image, '<image ') && !str_contains($image, $fill));
        var_dump(!str_contains($plot, $fill));
        foreach ([$plain, $transparent, $image, $plot] as $svg) {
            if (!str_contains($svg, $border) || !str_contains($svg, $numeric)) {
                echo "lost the border or numeric fill\n";
            }
        }
    }
} finally {
    unlink($path);
}
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
