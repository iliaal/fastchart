--TEST--
Code128 picks the shortest encoding when control characters follow digits or text
--EXTENSIONS--
fastchart
--FILE--
<?php
// Width of the bar pattern in modules: 11 per code (start, data, SHIFT,
// subset switches, checksum) plus 13 for the stop pattern.
function modules(string $data): int {
    $svg = (new FastChart\Code128())->setData($data)->setSize(3000, 80)->renderSvg();
    preg_match_all('/<rect x="(\d+)" y="2" width="(\d+)"/', $svg, $m, PREG_SET_ORDER);
    $edges = [];
    foreach ($m as [, $x, $w]) {
        $edges[] = (int)$x;
        $edges[] = (int)$x + (int)$w;
    }
    $unit = 0;
    for ($i = 1; $i < count($edges); $i++) {
        for ($a = $unit, $b = $edges[$i] - $edges[$i - 1]; $b; [$a, $b] = [$b, $a % $b]);
        $unit = $a;
    }
    return intdiv(end($edges) - $edges[0], $unit);
}

$cases = [
    'digit then controls' => "1\t\t",
    'odd digit run then controls' => "12345\t\t",
    'digit run between text and controls' => "AE9888\x02\x01\x01\x01",
    'mixed controls and lowercase' => "6\x01\x01\t\r\t\rf28abfhb\t\r\x01\r\r",
    'printable' => 'ABC-12345',
    'numeric' => '0123456789',
];
foreach ($cases as $name => $data) {
    $n = modules($data);
    echo "$name: $n modules, ", ($n - 13) / 11, " codes\n";
}

// The shortest-path pass finds another 5-code encoding of "0\x01a" (start
// in A, end with SHIFT). Only a shorter encoding replaces the old bars.
echo 'equal length: ', hash('sha256', (new FastChart\Code128())
    ->setData("0\x01a")->setSize(1200, 80)->renderSvg()), "\n";

// Two codes fewer (26 to 24) let the payload fit the default 300 px canvas.
$svg = (new FastChart\Code128())
    ->setData("6\x01\x01\t\r\t\rf28abfhb\t\r\x01\r\r")
    ->renderSvg();
echo 'default canvas: ', str_contains($svg, '<rect x=') ? 'rendered' : 'no bars', "\n";
?>
--EXPECT--
digit then controls: 68 modules, 5 codes
odd digit run then controls: 101 modules, 8 codes
digit run between text and controls: 145 modules, 12 codes
mixed controls and lowercase: 277 modules, 24 codes
printable: 123 modules, 10 codes
numeric: 90 modules, 7 codes
equal length: cb91ee8f8327a6f0bab00c46910c894e8780644070313ba051ad1b0d5fdcd244
default canvas: rendered
