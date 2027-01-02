# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Performance

- `renderSvg()` writes coordinate and glyph-path numbers and translucent color
  channels two digits at a time. A 1,000-point area chart took 0.114 ms, not
  0.146 ms (median of five runs), on Linux x86-64; same SVG.

### Fixed

- `SunburstChart::setHierarchy()` stops copying nodes after a deferred PHP
  memory-limit error and preserves the previously committed hierarchy.
- `Treemap::setItems()` and `Funnel::setStages()` stop after a deferred PHP
  memory-limit error and preserve the previously committed data.
- Rendering a stroke to PNG, JPEG or WebP no longer releases a buffer twice
  when the system runs out of memory while the stroke's outline grows.
- `Chart::svgToPng()`, `svgToJpeg()` and `svgToWebp()` no longer take quadratic
  time on input with many unterminated comment, CDATA or processing instruction
  openers.
- A `null` first entry no longer changes how data is read:
  `PieChart::setSlices()` and `setRings()` keep the later slices, and
  `setSeries()` or `setPoints()` on series, scatter, radar and polar charts keep
  the later series.
- `setXAxisLabelAngle()` rotates the category labels of `ParetoChart`,
  `ViolinPlot` and `MarimekkoChart`, which ignored it. The plot makes room for
  them but keeps a quarter of its width and height, so very long ones are cut.
- `StockChart::addCCI()` draws 0 for a flat window whose price has no exact
  binary form, such as 0.1, instead of about -66.7.
- `StockChart::addStdDev()` and `addBollingerBands()` no longer report 0 or a
  wrong deviation for windows that follow a very large close which has left the
  window.
- `BulletChart` and horizontal `LinearMeter` make room for a value format with
  line breaks. 1.9.4 cut such labels, and the value's later lines were drawn on
  the bar. A canvas too short for all rows can still overlap or cut them.
- `SankeyChart` counts the slant of an italic label font, so 1.9.4's column move
  no longer leaves a label on the next node, or cut at an edge, where there is
  room for both.
- `renderToFile()` no longer leaks the staging file name when the final link
  over an existing destination fails.
- On Linux without `/proc`, as in some chroots, `renderToFile()` no longer
  fails with "parent directory is outside open_basedir" when `open_basedir` is
  not set.
- A non-stacked `AreaChart` with smooth or step interpolation leaves gaps at
  missing values, as linear interpolation does.
- Rotated text with line breaks reads in order. The second line of a Y-axis
  title was drawn off the canvas, that of X labels at 90 degrees left of the
  first, and at 45 degrees on top of it. `ArcDiagram` and `WordCloud` too.
- Later lines of X and Y labels and axis titles get room, so they no longer run
  off the canvas or over other labels. Rotated X labels that are too close for
  that go on one line, or get up to 40% smaller where no other layout is clear.
- `WordCloud` centers a word with line breaks in its space. Its later lines ran
  over other words or off the canvas.
- `ArcDiagram` with `ORIENT_DOWN` draws node labels away from the baseline and
  makes room for them above it and on the right.
- A `setYAxisRange()` minimum off the interval grid, such as 0.5 with an
  interval of 1, prints labels 0.5, 1.5, 2.5 instead of 0, 2, 2.
- A secondary Y-axis title no longer overlaps wide right-axis tick labels.
- `BubbleChart` keeps its data range when the range is too wide for a double,
  instead of labelling the axis 0 to 1, and places vertical lines on such an
  axis.
- Horizontal `BarChart` value labels sit beyond the bar tip instead of across
  it, and move inside the bar where there is no room.
- `PieChart` slice labels follow exploded and variable-radius slices.
- `PieChart` slice labels and `StockChart` indicator pane names use the
  `setLabelFont()` size.
- A `StockChart` with one candle draws it in the middle of the plot under one
  date label, not across the Y axis.
- `StockChart` histogram panes, as from `addMACD()`, include zero, so bars that
  are all positive or all negative keep their height.
- `Treemap` lays each row along the shorter side. Layouts change: cells are
  closer to square, and small items are no longer squeezed into thin strips.
- `CirclePacking` draws fractional values at different sizes instead of giving
  every value up to 1 the same circle.
- `NetworkChart` no longer mirrors its layout or places nodes outside a plot
  under 48 px.
- `LinearMeter` prints the real value when it is outside the range, not the
  nearest bound.
- `PolarChart` draws a series of a single point and its legend entry.
- With `SVG_TEXT_NATIVE`, a font family such as "Source Sans 3" is quoted, so
  renderers no longer ignore it.
- A PNG cut off inside a chunk is rejected instead of making the decoder
  allocate the chunk's declared size.
- On 32-bit builds, a float timestamp outside the integer range is rejected
  instead of converted to a garbage value.

## [1.9.4] - 2026-12-30

### Fixed

- `SankeyChart` moves its columns inward for node labels that were cut at the
  left or right edge, unless a label would then run into another column or the
  title. The plot keeps at least a quarter of the canvas width.
- `ChordDiagram` draws a smaller circle, down to half its size, for node labels
  that were cut at the left or right edge, unless labels would then overlap.
- `BulletChart` with a title at 560 x 120 no longer cuts the target value at the
  bottom edge. Wide values near the end of the bar stay inside the canvas where
  the title leaves room.
- `LinearMeter` no longer cuts wide or high labels where the bar can move to
  make room. At 400 x 120 with a title, the value no longer overlaps the title.
- The encoder timeout tests no longer fail at random on busy build machines
  (#172).

## [1.9.3] - 2026-12-29

### Fixed

- `clone` on a chart no longer corrupts memory when `memory_limit` stops the
  request halfway through the copy. The request ends with PHP's own error.
- `BubbleChart` draws the numbers, tick marks and gridlines of its X axis. It
  drew only the axis line and ignored `setXAxisLabelFormat()`.
- `BubbleChart` with `setZeroShelf(true)` marks x = 0 as well as y = 0.
- `setXAxisLabelAngle()` rotates the numeric X labels of `ScatterChart`,
  `BubbleChart`, `VectorChart` and horizontal `BarChart`. They stayed level,
  above a strip left empty for them.
- Horizontal `BarChart` with `setXAxisLabelAngle()` no longer shortens the plot
  to fit the category names, which are on its Y axis.
- `VectorChart` hides its tick labels with `setTickMode()` `TICK_NONE` or
  `TICK_POINTS`.
- `VectorChart` X tick labels keep a gap of at least half a text height. Where
  they don't all fit, every second or third tick is labeled, or fewer.
- The `setYAxisRange()` docs say when a forced maximum is labeled. `ParetoChart`
  has followed the same rule since 1.9.2: `setYAxisRange(null, 45)` reads 0 to
  40 by 10, where it read 0, 9, 18, 27, 36, 45 before.
- `StockChart` and `GanttChart` no longer cut the last date label at the right
  edge. Labels wider than a third of the canvas can still run off it.
- `StockChart` and `GanttChart` date labels rotated by 45 or 90 degrees no
  longer lose the start of the year at the bottom edge. The plot gets shorter
  to fit labels up to half as long as the canvas is high.
- `ParetoChart` percent labels no longer run off the right edge in large fonts.

## [1.9.2] - 2026-12-28

### Fixed

- Automatic linear axes preserve distinct finite ranges with spans below
  `1e-12`, including subnormal spans, instead of collapsing them to a 0 to 1
  axis, and pad equal nonzero values below `1e-12` around their value. A span
  that is also below `1e-12` of the values themselves, such as rounding noise
  in `[0.1 + 0.2, 0.3]`, is still drawn flat.
- Automatic linear axis tick generation stops when floating-point addition
  stalls at a large offset or across a power-of-two boundary, or overflows
  near `PHP_FLOAT_MAX`, falling back to distinct endpoint ticks instead of
  repeating ticks, truncating the upper axis, or emitting `INF`.
- `PieChart` image-map links stay with their slices when `setSlices()` skips
  an entry, such as a zero. With values 10, 0 and 5, the third slice got the
  second link, and `getImageMapAreas()` gave it index 1.
- `PieChart::setExplode()` moves the slice its key names when an earlier
  entry is skipped, not the slice after it.
- `ScatterChart::setErrorBars()` entries stay with their points when
  `setPoints()` skips one, such as a null Y.
- `ScatterChart` areas from `getImageMapAreas()` give the point's position in
  `setPoints()` when an earlier point is skipped.
- `BoxPlot` category labels stay with their boxes when `setBoxes()` skips one.
- `StockChart::setVolumeColors()`, `addIndicatorPane()` and
  `addOverlaySeries()` values stay with their `setOhlcv()` rows when rows are
  not in time order or one is skipped. They followed the sorted candles.
- `StockChart::addOverlaySeries()` values with no candle no longer stretch the
  price axis.
- `BoxPlot::addOverlaySeries()` values stay with their boxes when `setBoxes()`
  skips one.
- `GanttChart` dependency arrows start at the task that `depends` names when
  `setTasks()` skips one. An arrow could start at the task itself.
- `VennDiagram::setIntersections()` finds its sets when `setSets()` skips an
  entry. The overlap was ignored or drawn between other sets.
- Explicit `setYAxisRange()` intervals on shared numeric axes no longer
  draw a tick beyond the resolved maximum at the clamped plot edge. A
  rounding-sized overshoot snaps to the exact bound, and a step too small
  to advance from the current value uses the existing endpoint fallback
  rather than repeating the same tick.
- `setYAxisRange()` no longer drops the maximum's tick on narrow ranges
  far from zero, such as 65000 to 65000.06, with or without an explicit
  interval. A range of exactly 15 intervals no longer doubles the step
  because of rounding.
- `ParetoChart` labels its left axis with the values that the gridlines mark.
  An axis up to 4 read 0, 1, 2, 2, 3, 4. `setYAxisRange()` intervals and
  `setYAxisLabelFormat()` now apply to it too.
- `VectorChart` gridlines and tick labels line up with the arrows. On a
  560x520 chart with a 0 to 10 grid, the arrow at (0, 0) was drawn closer to
  the 2 labels than to the 0 labels.
- `VectorChart` tick labels keep their digits (1000001, not 1.0e+6) and follow
  `setXAxisLabelFormat()` and `setYAxisLabelFormat()`.
- Numeric axes label zero as `0.0` instead of `-0.0` on ranges such as
  -0.6 to 0.6.
- `GanttChart` keeps every row inside the plot. With 64 tasks on a 480x200
  chart, 25 bars ran past the bottom of the plot, 16 of them off the canvas.
- `GanttChart` rows fill the plot's height. 45 tasks on a 640x420 chart left
  the last 15 pixels empty.
- `GanttChart` dependency arrows go around a task that starts before or right
  after its dependency ends. They ran back across the task's bar.
- `GanttChart` dependency arrows end at a milestone's diamond, not at its
  `start`, and leave from the diamond's edge instead of its center.
- Wide Y tick labels, such as 500000000 or $250000.00, no longer lose their
  first digits at the canvas edge. The plot gets narrower to fit them, up to
  a third of the canvas per axis. This includes the right axis.
- `ParetoChart` left-axis labels get the same room.
- The first and last X tick labels of `ScatterChart` and horizontal
  `BarChart` get room for the half that extends past the plot.

## [1.9.1] - 2026-12-23

### Fixed

- Rasterizing internally generated charts and symbols via `renderPng()`,
  `renderJpeg()`, `renderWebp()`, and raster `renderToFile()` no longer
  fails with `FastChart: plutovg rasterization failed` when a legal chart
  (such as a dense `StockChart` with 4,096 candles and multiple indicator
  panes) exceeds plutosvg's untrusted-SVG element (65,536) or attribute
  (262,144) count caps. External SVG passed to `Chart::svgToPng()`,
  `Chart::svgToJpeg()`, and `Chart::svgToWebp()` keeps all parser
  complexity caps unchanged.
- Code128 picks the shortest encoding. Some payloads with control characters
  used extra codes, which narrowed the bars or made the payload too wide for
  its canvas. Payloads already at their shortest keep the same bars.
- Heatmap cells with missing values no longer cover transparent or image
  backgrounds, or fill a caller-owned plot rectangle. Cell borders and
  colors for numeric values are unchanged.
- Waterfall connectors no longer cross bar edges when adjacent bars leave no
  horizontal gap. Connectors across real gaps keep their cumulative height.
- Keep BoxPlot boxes, their painted outlines, median lines and whisker caps
  within the horizontal plot bounds when a box reaches an edge. Outliers and
  overlays are unchanged.
- The SunburstChart center and the GaugeChart hole no longer cover
  transparent or image backgrounds, or fill a caller-owned plot rectangle.
  Output on a solid background is unchanged.
- MarimekkoChart keeps the one-pixel minimum for positive columns and
  segments inside the plot when a column or segment rounds to its far edge.
- `renderToFile()` on Chart and Symbol rejects a quality outside 0..100 for
  `.svg` and `.pdf` paths with the same `ValueError` the raster formats throw,
  instead of silently writing the file.
- `ValueError` messages from LineChart and ScatterChart `setMarkerStyle()` and
  `setMarkerSize()` name the class, and PopulationPyramid `setLeftSeries()` and
  `setRightSeries()` name themselves instead of `setSeries()`.
- `ValueError` messages from per-type `setRange()`, `setValueFormat()`,
  `setColorRamp()`, `setGrid()`, `setSliceLabelFormat()` and `setShowCellValues()`
  name the real class, such as `FastChart\GaugeChart`, not `FastChart_GaugeChart`.
- Sankey diagrams keep minimum-height node bars inside the plot when
  their two-pixel minimum would otherwise push a column past its bottom.
  Affected diagrams scale every ribbon proportionally.
- `PolarChart::STYLE_ROSE` wedges follow fractional bearings instead of whole
  degrees, and sub-degree wedges are no longer lost. `BAR_RADIAL` tracks and
  other arcs just short of a full turn no longer vanish at small radii.
- Data values above 1e12 are no longer dropped, or rejected with
  `ValueError`, so market caps and national budgets render; the limit is now
  1e15.
- A reference line outside the axis (`addHorizontalLine()`, or an indicator
  pane's `reference`) is no longer drawn at the plot edge with its label.
- `GanttChart::setTimeRange()` no longer draws tasks, milestones or
  dependency arrows outside the range at its edge.
- `setDateAxisStride()` widens a stride that needs more than 64 ticks instead
  of leaving the rest of the axis without labels.
- A fatal error inside a userland stream wrapper during an image load is
  reported instead of ending the request with no message.
- Label formats with the `'` flag now throw `ValueError`; they were accepted
  and then printed as the label text.
- The documentation of gradient fill, drop shadow, bar width, line
  interpolation, log-axis ranges, bubble size and text annotation coordinates
  now matches what is drawn.
- PieChart slices, nested rings, shadows and image-map hot-spots follow their
  exact angles instead of whole degrees, so edges are no longer up to a degree
  off, and the next slice no longer paints over one inside a single degree.

### Performance

- Violin plots evaluate the Gaussian kernel once per run of adjacent equal
  values in the samples used for density, retaining each contribution.
  An eight-group SVG of rounded observations (2,400 per group) went from
  2.121 ms to 0.958 ms per render on AMD EPYC 9V74 Linux x86-64 (PHP
  8.4.28), with identical SVG.
- Format numeric labels of up to 31 bytes once instead of twice when
  rendering. On Linux x86-64, a 616-label heatmap SVG went from 0.477 ms
  to 0.420 ms per render with identical output.
- Color lookup during rendering stays fast when many colors share one
  channel, such as scatter plots colored by separate red and green scales.
- Violin plots reuse an already-ordered group for median and kernel sampling
  instead of copying and sorting it. Rendering an SVG with five groups of
  8,000 ordered response times took 1.380 ms instead of 1.991 ms on AMD EPYC
  9V74 Linux x86-64 (PHP 8.4.28), with identical SVG.
- Sankey rendering positions nodes in one pass and shares horizontal samples
  between both edges of each ribbon. A 256-stage flow rendered to SVG in
  0.253 ms instead of 0.296 ms on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28),
  with identical SVG output.
- `CalendarHeatmap::setData()` skips sorting when retained dates are already
  chronological. Loading 1,766 daily observations and rendering SVG took
  184.97 → 144.62 µs on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28), with
  identical SVG. Unordered input is still sorted.
- Treemap finds stable descending insertion positions by binary search when
  a cell cannot append to the sorted prefix. Loading 256 ascending inventory
  weights with ties and rendering SVG took 44.29 instead of 58.45 µs on AMD
  EPYC 9V74 Linux x86-64 (PHP 8.4.28). SVG is unchanged.
- ContourChart interpolates isoline crossings only in cells a level crosses.
  A 100x100 grid with the 5 default levels rendered to SVG in 0.750 ms, not
  1.514 ms (median of 1,000), on Intel Xeon @ 2.10GHz x86-64; same SVG.
- WordCloud skips the placement search for a word at least as wide and as
  tall as one that already failed. `renderSvg()` of 64 tags at 800x600 took
  8.4 ms, not 13.0 ms (median of 200), Intel Xeon @ 2.10GHz x86-64; same SVG.
- `renderSvg()` formats glyph outline numbers in the default `SVG_TEXT_PATHS`
  mode with fewer calls per number. A 100-bar ParetoChart took 0.624 ms, not
  0.759 ms (median of 300), on Intel Xeon @ 2.30GHz x86-64; same SVG.
- `NetworkChart` packed repulsion (GCC/Clang x86-64 and AArch64, MSVC x64,
  and MSVC x86 with SSE2, when `FASTCHART_NETWORK_SCALAR` is unset, empty,
  or starts with `0`, and row pair count `m = n - i - 1 > 0`) processes
  pairs two at a time in registers instead of staging six `n`-element scratch
  arrays, keeping a two-array rollback snapshot of `dx[i+1..n)` and
  `dy[i+1..n)` for `d < 0.01` retries. On Intel Xeon Linux x86-64 (PHP
  8.4.27, GCC 14.2.0 `-g -O2`), `bench/review_perf.php --scenario=network_cold`
  (512-node, 300-iteration first render) went from 141.311 ms to 93.773 ms
  (-33.6% time; median of 10 interleaved ABBA runs per side) with identical
  SVG output; cached `network_hot` stayed flat (0.100 ms to 0.099 ms).

### CI

- The build without libpng, libjpeg-turbo, and libwebp now runs the full
  phpt suite; tests that need one of those encoders skip there instead of
  failing.

## [1.9.0] - 2026-11-20

### Added

- PHP 8.6 prebuilt binaries: Linux glibc (x86_64, arm64) and macOS arm64
  builds compiled against 8.6.0, and Windows DLLs (NTS + TS, x64 + x86).

### Fixed

- On PHP builds that defer memory-limit errors (`ZEND_HAS_OOM`, present in 8.4.27, 8.5.12, and 8.6.0, for example), a render that runs past `memory_limit` now stops with the usual "Allowed memory size exhausted" fatal error instead of terminating the PHP process. Before, an SVG build or the PNG/JPEG/WebP encoder kept appending output past the limit, and a raster frame larger than twice `memory_limit` (an 8192x8192 `renderPng()` at the default 128M, for example) was allocated in one step, so each of them could reach the engine's hard memory limit, where PHP exits with status 137 and no shutdown. Under FrankenPHP or another threaded SAPI, that ended every request the process was serving. A raster `renderToFile()` that hit the limit also left its temporary file behind.
- A ZTS process no longer crashes at module shutdown when worker threads exit without calling `ts_free_thread()`, as embed-SAPI hosts can. PHP then runs fastchart's globals destructor for each of those threads from the main thread, and the destructor released the calling thread's FreeType state and caches instead of the ones it was handed.
- Vendored plutovg and qrcodegen code is built with `-DNDEBUG`, matching their release builds, so a failed internal `assert()` no longer calls `abort()`. Under a threaded SAPI, one such abort ended every request the process was serving.
- NetworkChart reads `FASTCHART_NETWORK_SCALAR` under PHP's environment lock, so a concurrent `putenv()` in another ZTS thread can no longer race the lookup.
- ParetoChart, MarimekkoChart, and ViolinPlot honor X-axis visibility for category labels; ParetoChart also honors Y-axis visibility for both scales and their grid lines, without hiding data labels or changing plot geometry.
- ViolinPlot honors `setTitleColor()`, including black and the `-1` text-color/theme fallback, without recoloring group labels or median lines.
- ViolinPlot honors `setAxisFont()`, `setAxisLabelColor()`, and `setXLabelStride()` for group labels. Group labels no longer use `setLabelFont()`; chart-wide font and text-color fallbacks are unchanged.
- ParetoChart and MarimekkoChart honor `setXLabelStride()` for category labels without changing bar values, segment labels, or chart geometry.

- ParetoChart honors `setAxisLabelColor()` for its value, percent, and category tick labels, and MarimekkoChart for its column labels, including the `-1` text-color/theme fallback.
- ParetoChart honors `setAxisFont()` for both Y axes and category labels, and MarimekkoChart for column labels. Bar values and segment text continue to use `setLabelFont()`; chart-wide font defaults are unchanged.
- VectorChart honors `setAxisLabelColor()` for both X and Y tick labels, including the `-1` text-color/theme fallback.
- WordCloud honors background images and omits the canvas fill when a custom plot rectangle is used for compositing.
- Heatmap honors `setTitleColor()`, including black and the `-1` text-color/theme fallback, without changing automatic cell-label contrast.
- Preserve ViolinPlot bandwidth for small spreads around large finite offsets.
- Preserve proportional PolarChart geometry for large finite radii, including rose wedges and vector endpoints.
- Honor `setTitleColor()` in ArcDiagram, BulletChart, CalendarHeatmap, ChordDiagram,
  CirclePacking, Dendrogram, Funnel, LinearMeter, MarimekkoChart, NetworkChart,
  ParetoChart, Partition, Pictogram, PopulationPyramid, SankeyChart, SerpentineTimeline,
  SunburstChart, Treemap, VectorChart, VennDiagram, and WordCloud, including black and
  the `-1` text-color/theme fallback.

### Performance

- WordCloud SVG renders of 60-256 words take 36-90% less time (Linux
  x86-64; GCC 12.2/14.2, Clang 18.1) by skipping spiral steps a placed word or
  the plot edge already rules out. Output is unchanged, budget cut-off included.

- CirclePacking computes each spiral slot's direction once per sibling
  group and resumes each slot's overlap scan at the lowest sibling that
  overlapped that slot for an earlier sibling, instead of rescanning from
  the largest sibling at every step. Siblings are sorted by descending
  radius, so a lower sibling that did not overlap a slot cannot overlap it
  for a later one. Output is byte-identical, including groups past the 8M
  collision-work budget, which still counts every test the full scan would
  make. SVG renders of 50 to 2,000 leaves take 50-89% less time; 800x800
  PNG renders take about 3% less. Each group of two or more siblings
  allocates 20 bytes per spiral step reached, in blocks of 256 steps
  doubled as needed (at most 5.2 MB at the 200,000-step cap), freed before
  the next group.

- The rasterizer's cell lookup starts at one of the row's last two found
  or inserted cells instead of the row head when the outline has at least
  64 points and the band has at most twice the pool's band-size rows (every
  `svgTo*()` band; charts taller than about 6,800 px can have one taller
  band). Output is byte-identical. Dense 1200x600 line charts take 10-27%
  less time, a dense area chart 8% less; sparse line, scatter and small
  charts and documents change by -5% to +3%. The `svgTo*()` render-work
  budget still charges each step of the lookup walk, at most 32 per lookup,
  now counted from where the walk starts: documents whose rows many edges
  cross can cost less, and some that exceeded the 2.2G-unit cap now render
  (left-to-right one-pixel stripes, dense zigzags, large random polygons).
  Refusing a document that still exceeds it can take up to 17% more time.
  Outlines of more than 512 points allocate up to 17% more raster pool
  memory (at most 1.4 MB more), as do out-of-memory retries for any
  outline, including outlines of 512 points or fewer and outlines under 64
  points that never use hints; each raster call uses 5.4 KB more stack.

- NetworkChart's first layout of a 50- to 512-node network takes 10% to 28%
  less time on Linux x86-64 (GCC 11 to 14, Clang 18). Output is unchanged.

- SankeyChart retains link storage only for accepted entries after filtering.
  Parsing still initially allocates for all supplied entries; filtering and
  rendering are unchanged.

- ArcDiagram, ChordDiagram and NetworkChart retain link storage only for
  accepted entries after filtering, instead of retaining space for every
  supplied entry. Parsing still initially allocates for all supplied entries;
  filtering rules are unchanged.
- SankeyChart computes longest-path node layers with one topological
  traversal instead of repeatedly rescanning all links. Layer assignment,
  cycle rejection, and rendered node and ribbon order are unchanged.
- GaugeChart retains storage only for accepted zones rather than all 16
  possible zones. Empty or entirely filtered zone lists need no heap allocation.
- Code128 subset C encoding consumes each digit run without rescanning
  the remaining digits after every pair. Encoded bars are unchanged.
- CalendarHeatmap locates month labels with one date conversion per week
  instead of scanning each day. Label placement and rendered output are unchanged.
- QrCode scores each of its eight candidate masks in one pass instead of
  four module-by-module passes, and builds each mask once instead of
  applying and undoing it module by module. The chosen mask and rendered
  output are unchanged.

## [1.8.1] - 2026-10-26

### Changed

- Clarify the GaugeChart layout reservation and explicitly verify SVG
  DPI invariance alongside its current-value visibility regression.
- Correct the `StockChart::addZigZag()` documentation: pivots come from
  close prices, and an invalid threshold throws `ValueError` instead of
  being clamped.

### Fixed

- VennDiagram scales small positive set and intersection areas together,
  keeping tiny inputs visible and preserving their pairwise overlap geometry.
- VennDiagram no longer switches three-set inputs between the collinear
  layout and the symmetric fallback when every set and intersection area is
  multiplied by the same factor. Exactly tangent inputs (one set inside
  another with a third touching both, or a nested chain), near-tangent and
  nearly collinear inputs, and near-co-located pairs render the same layout
  at each of 19 swept factors from `1e9` down to `1e-13`. Overlaps that miss
  a consistent layout by less than one millionth of the centre-distance sum
  now render collinear instead of falling back; larger conflicts still use
  the fallback.
- Linux and macOS prebuilt binaries are compiled against the oldest patch
  release of each PHP minor (8.4.1 and 8.5.0) and must load and render on
  both the oldest and the newest patch before they upload. Compiled against
  current headers, they would fail on 8.4 releases before 8.4.27 and 8.5
  releases before 8.5.12 with `undefined symbol: smart_str_ferealloc`. The
  Linux binaries now build on Debian 12 and load with glibc 2.36; the 1.8.0
  Linux binaries required glibc 2.38. Source builds were unaffected.
- Building against newer C libraries, such as Ubuntu 26.04's, no longer
  emits a const-qualifier warning from the vendored SVG parser.
- GaugeChart keeps its current-value readout visible below the needle hub,
  reserving space for the configured label size instead of placing it
  outside ordinary canvases.

- RadarChart keeps large finite series proportional when the intermediate
  pixel-radius multiplication would overflow, rather than drawing vertices
  far outside the plot. Ordinary finite-input rounding is unchanged.
- ViolinPlot samples large groups by value rather than input position, preventing periodic input order from hiding distribution modes.

### Performance

- `SunburstChart::setHierarchy()` avoids repeatedly scanning descendants
  when summing direct children. Input order, aggregate validation and
  rendered geometry are unchanged.

## [1.8.0] - 2026-10-20

### Security

- Source-image and font loading reject blocking built-in wrappers, enforce
  `open_basedir` for custom wrappers, and bind descriptor ownership to
  bailout-safe cleanup.
- `svgToPng()`, `svgToJpeg()`, and `svgToWebp()` apply the `data:image/`
  and `<use>` rejection to the parsed SVG tree instead of a byte-level
  pre-scan. Comment, CDATA, or processing-instruction openers inside
  attribute values, a DOCTYPE, or the XML declaration no longer hide
  embedded images, which could decode about 2 GB outside `memory_limit`,
  or `<use>` graphs, which could crash the worker or burn CPU. Affects
  applications that pass untrusted SVG to these methods; error messages
  are unchanged.
- Source images passed to `setBackgroundImage()` and `addIconAt()` are
  capped on the dimensions the decoder uses. A PNG with a leading Apple
  `CgBI` chunk could report decoy dimensions to the size check and decode
  up to about 1 GiB of pixels outside `memory_limit`. PNGs whose first
  chunk is not `IHDR` are refused, and the bundled decoder refuses any
  image larger than 4096 px on a side. Affects applications that pass
  untrusted image files to these methods.
- `svgTo*()` budgets render work per document: dash expansion (262,144
  dash commands), stroke outline points (about 4.2 million), rasterizer
  fill coverage, and blended paint coverage, throwing `ValueError` beyond
  any of them. A small document of many dashed, stroked, tall-edged, or
  overlapping gradient-filled paths could otherwise spend tens of seconds
  to minutes of CPU or gigabytes of native memory outside `memory_limit`.
  Chart renders are not budgeted.
- Bundled plutosvg: `<use>` recursion counts toward the render depth cap,
  total `<use>` expansion is capped, and a `<use>` that references its own
  ancestor is refused. Before, a deep chain overflowed the stack, nested
  fan-out cost CPU exponential in depth, and an ancestor reference never
  terminated. Duplicate attributes collapse to one record per name, and
  gradient stops are linked at parse time, so padding an element with
  repeated attributes or a gradient with non-stop children no longer costs
  CPU quadratic in document size.
- Bundled plutovg: SVG geometry far outside the canvas (beyond about 2
  million px, or non-finite after transform) is clipped before
  fixed-point conversion, and stroke widths and miter limits are capped.
  This removes undefined behavior in the FreeType-derived stroker and
  rasterizer that cost seconds of CPU and gigabytes of native memory.
  Strokes wider than about 1,048,576 px draw at that width.
- Bundled plutovg: an arc whose sweep overflows to NaN draws a straight
  line instead of emitting curve segments until memory runs out on
  optimized builds. Path, array, and font-cache growth check for
  allocation failure and capacity overflow. Degenerate gradient geometry
  no longer converts NaN or out-of-range positions to `int`.
- Bundled plutovg: the rasterizer no longer re-walks every scanline of an
  edge for each raster band or scans a row's whole cell list for every
  coverage update, and it checks span-buffer growth and outline
  allocation. Output is unchanged; line-heavy raster charts render faster.

### Changed

- `SunburstChart` computes wedge layout in linear time, avoiding repeated
  whole-hierarchy scans while preserving sibling order and geometry.
- `svgTo*()` now throws `ValueError` for some heavy but legitimate SVG
  documents that it used to render slowly. Examples: eight stitched
  eight-series line charts scaled to 2560 px, which took about 22 seconds
  of CPU before, and 26 or more full-canvas radial-gradient layers at
  4096 px. If your application passes large or gradient-heavy SVG to
  these methods, catch `ValueError` or render the document at a smaller
  size. Chart renders such as `renderPng()` have no render-work budget
  and are unaffected.
- PNGs whose first chunk is not `IHDR` (including Apple `CgBI` PNGs) and
  JPEGs the bundled decoder cannot parse (lossless, arithmetic-coded, or
  non-8-bit) are dropped from SVG output too, matching raster output.
- Formatted value labels (`setShowValues()`, cell values, Pareto and Funnel
  values, pie percentages) and radial bar and radar category labels share
  a 65,536-byte budget per render. Axis tick labels built from
  `setXAxisLabelFormat()` / `setYAxisLabelFormat()` have their own
  65,536-byte budget per render. Labels past a budget are omitted, or the
  render throws `ValueError` in strict mode.
- `addHorizontalLine()` and `addVerticalLine()` accept at most 128 lines
  combined and 65,536 bytes of label text, throwing `ValueError` beyond
  either limit.
- `GanttChart`, `BoxPlot`, `Treemap`, `Funnel`, `Waterfall`,
  `ParetoChart`, `SankeyChart`, and `MarimekkoChart` label collections
  enforce the 65,536-byte aggregate label budget on retained entries,
  throwing `ValueError` and keeping their prior state.

### Fixed

- Log axes spanning more than 15 decades label every Nth decade through
  both end decades instead of stopping after 16 ticks.
- `ParetoChart` keeps complete left-axis and bar value labels for accepted
  `setValueFormat()` formats instead of truncating them to 31 bytes.
- `LinearMeter` throws `ValueError` when the default label margins collapse
  or reverse the meter axis (horizontal canvases narrower than 121px,
  vertical canvases shorter than 73px plus any title) instead of emitting
  negative-size or degenerate rectangles. Explicit `setPlotRect()` bounds,
  including one-pixel plots, still render.
- `PolarChart::STYLE_ROSE` closes the final wedge at the series' first
  bearing instead of assuming uniform spacing, so irregular bearings no
  longer leave a gap or overlap the first wedge. A wedge whose bearings
  repeat modulo 360 is skipped instead of painting a full disc over the
  other wedges.
- `Funnel::setStyle(STYLE_CONE)` renders short canvases whose proportional
  bands fall below 4px instead of throwing the flat funnel's stage-height
  `ValueError`.
- Shared numeric and time axes preserve complete custom tick labels.
- Default numeric tick labels use compact exponent form for ticks of 1e15
  or more and steps below 1e-6 instead of hundreds of digits or `0.000000`.
- Log-scale default tick labels show fractional decades such as `0.01`
  instead of `0`, switching to exponent form below `0.000001`.
- `ParetoChart` keeps left-axis labels finite for large finite automatic
  and forced axis ranges instead of displaying `INF`.
- `WordCloud` skips words too large for the plot before searching, preserving
  placement attempts for smaller words that can still fit.
- `BoxPlot` reserves room for rotated x-axis labels taken from per-box
  `label` fields, so long labels no longer clip at 45 or 90 degrees.
- `SurfaceChart` keeps complete cell labels for accepted
  `setShowCellValues()` formats instead of truncating them to 31 bytes.
- Collection text budgets count only retained groups and preserve prior chart
  state when a setter rejects oversized input.
- Preserve finite precision in moving averages, VWAP, scatter trends, and
  calendar heatmap scaling when values approach floating-point limits.
  Moving averages retain small values after large observations leave the
  window, and scatter trend moments preserve cancelling contributions.
- Render benchmarks average the middle two samples for even iteration counts
  instead of reporting the upper middle sample as the median / p50.
- `SunburstChart::setHierarchy()` now throws `ValueError` when a
  node's direct-child values have no finite aggregate, and preserves the
  previously committed hierarchy instead of replacing it.
- `renderToFile()` accepts a local path with a colon directory
  component; only a leading, registered wrapper scheme is refused.
- `GanttChart::setTimeRange()` keeps an explicit end that precedes every
  task instead of resetting it to the first task plus a day.
- `Heatmap` measures complete `setShowValues()` labels instead of 31-byte
  prefixes, drawing the full text only when it fits the cell width.
- PNG encoding polls `max_execution_time` between rows. WebP encoding
  cancels through libwebp's progress callbacks and releases codec
  resources before propagating the timeout.
- `Funnel` value labels keep the complete text of accepted
  `setShowValues()` formats instead of truncating output longer than 63
  bytes, such as high-precision or wide-field formats.
- `VectorChart` preserves relative arrow lengths and magnitude colors for
  tiny finite vector components whose squares lose precision or underflow.
- `ParetoChart` distributes bars across the full plot width when category
  widths are fractional, keeping labels and cumulative markers aligned.
  One- and two-pixel category slots keep their bars within their bounds.
- `LineChart`, `ScatterChart`, and vertical/horizontal `BarChart` keep
  complete shown value labels for accepted `setShowValues()` formats
  instead of truncating them to 31 bytes.
- Calling a setter on a chart while that chart renders, from a stream
  wrapper or error handler that runs during a lazy image or font load,
  throws `Error` instead of freeing data the renderer still uses.
  Rendering a chart from inside its own render also throws.
- A fatal error inside `Waterfall` or `BoxPlot` layout no longer leaves the
  chart holding a borrowed label array, which caused a double free or
  use-after-free at shutdown.
- `exit()` called from a stream wrapper or error handler during a
  render-time image or font load ends the script. Other exceptions raised
  there are still discarded and the resource treated as unavailable.
- Instantiating a userland subclass of `FastChart\Chart`, `Symbol`, or
  `Barcode` that declares properties throws the documented `Error`
  instead of corrupting the heap.
- The QR encoder's Reed-Solomon tables are constant data, removing an
  unsynchronized lazy initialization under ZTS. Output is unchanged.
- The FreeType face cache is keyed on the identity of the font file opened
  for the current render instead of the caller's path string, and the
  `open_basedir` check is bound to that descriptor on POSIX. A relative
  font path no longer reuses a face loaded under another working
  directory or `open_basedir`, and a replaced or deleted font is re-read
  instead of served from cache. Windows still checks the path and opens
  it in separate steps.

## [1.7.4] - 2026-09-17

### Fixed

- SVG conversion rejects namespace-prefixed `use` elements consistently
  with the existing rejection of unprefixed `use` elements.

- Windows builds exclude unused image writers, matching Unix builds.
- Documentation now describes raster memory accounting, SVG conversion
  exceptions, and symbol WebP defaults accurately.

## [1.7.3] - 2026-09-04

### Fixed

- Windows builds link again (`S_ISFIFO` has no MSVC spelling; Windows
  paths can never be FIFOs, so the check reports false there).
- PHP 8.1 builds again (the timeout poll reads `EG(timed_out)`
  directly where the 8.2 atomic API does not exist).
- macOS skip ceiling accounts for the new font-gated glyph replay
  test; no test changes.

## [1.7.2] - 2026-09-03
### Fixed

- Setter validation is now consistent: reversed gauge zones normalize,
  and out-of-range ZigZag thresholds, non-finite bullet targets,
  negative bubble sizes, and over-long Code128 payloads throw instead
  of being silently clamped or dropped.
- Missing font paths and out-of-`open_basedir` icon paths throw at
  setter time; render-time font loss (FIFO, evicted faces) still
  degrades gracefully.
- Area fills split at NaN gaps, waterfall connectors survive TOTAL
  bars, and fully-transparent gradients stay transparent on SVG, PDF,
  and raster output.
- JPEG alpha flattening rounds instead of truncating;
  `getImageMap()`/`getImageMapAreas()` agree on unknown shapes;
  `svgTo*()` scanners skip comments/CDATA and report raster-backend
  failure as `ValueError`.
- Encoder failures surface the codec message, PDF dispatch failure
  aborts instead of finalizing, `renderToFile()` rejects embedded-NUL
  paths, and long renders honor `max_execution_time`.
- Docs: fragment `$idPrefix` requirement, PDF raster-image omission,
  native-RSS sizing guidance, current support table; CI gains per-job
  timeouts and a wider PDF lane.


## [1.7.1] - 2026-08-30

### Security

- `svgTo*()` reject caller SVG whose element-count times output-pixels
  exceeds a render-work budget (CPU exhaustion past the complexity caps).
- Dashed strokes with non-finite or float32-frozen segment lengths no
  longer loop unbounded; a per-path budget caps the dashed clone.
- Curve flattening is bounded per-cubic and per-path, so many
  non-converging cubics can no longer drive billions of subdivisions.
- A single path `d` attribute is capped in element count; the partial
  prefix still renders (SVG path-data error handling).
- The scanline rasterizer no longer truncates the scanline index to 32
  bits (out-of-bounds access on path coordinates at multiples of 2^32).
- Decompression-bomb PNGs via `setBackgroundImage()` / `addIconAt()`
  decode into a fixed IHDR-sized buffer instead of inflating to ~2 GiB.
- Scan-less or truncated JPEGs no longer leak recycled worker heap
  bytes; decoder component planes are zero-initialized.

## [1.7.0] - 2026-07-26

### Changed

- `renderToFile()` now accepts only local filesystem paths; stream-wrapper
  destinations are rejected because they cannot provide atomic replacement.
- Pie totals, graph-label aggregates, error-bar arrays, Venn sets, category
  labels, and scatter image-map strings now enforce their documented resource
  and numeric limits before replacing valid chart state.
- Pictogram scalar setters and `StockChart::addVWAP()` now reject invalid enum,
  numeric, and RGB arguments instead of silently coercing them.
- Rendered-text setters now throw `ValueError` above 8192 bytes;
  over-cap array labels drop silently (glyph-path SVG amplifies ~200x).
- Added `fastchart.max_render_pixels` INI (PHP_INI_SYSTEM, default 64M);
  bounds `render*()` / `svgTo*()` raster buffers outside `memory_limit`.
- `QrCode::setQuietZone()` now rejects values above 256 modules at
  setter time; `Code128` keeps its 4096-pixel ceiling.
- Static pdfio / codec archives no longer re-export their symbols from
  `fastchart.so` (`--exclude-libs=ALL` whenever the linker supports it).
- Caller-supplied SVG is rejected above 65,536 elements, 262,144
  attributes, or 256 nesting levels, bounding parser memory and recursion.
- Graph and hierarchy labels have a 64 KiB aggregate text budget;
  charts accept at most 128 text annotations with 64 KiB total text.
- Repeated images emit one `<defs>` entry plus N `<use>` placements and
  identical gradients collapse; same pixels, different markup.
- Added `fastchart.max_image_cache_bytes` INI (PHP_INI_SYSTEM, default
  64M); bounds the decoded source images one render retains, per thread.

### Performance

- Raster file output streams encoder bytes directly into the atomic
  destination, and in-memory raster output no longer retains a second
  full-size pixel frame.
- Stock rolling indicators use linear-time extrema and statistics paths;
  overflow-prone windows use normalized sliding aggregates.
- Common finite axis normalization uses direct arithmetic, avoiding the
  overflow-safe fallback on ordinary dense plots.
- Word-cloud spiral points, graph layouts, gradient definitions, and repeated
  SVG images are reused within a render. A 64 MiB frequency-aware decoded-image
  cache bounds document memory without repeatedly decoding hot images.
- Stock series with a near-DBL_MAX outlier and a multi-thousand window
  cost ~4x the 1.6.0 setter time; ordinary series are 2-33% faster.

### Fixed

- Font faces are created from bytes opened through PHP streams, closing the
  check/open race between `open_basedir` validation and FreeType loading.
- Stream reads and atomic output writes clean up their handles and temporary
  files when the Zend engine bails out.
- Scatter/Radar/Polar series setters validate caps before dropping prior
  data; a caught over-cap `ValueError` no longer wipes a valid chart.
- Arc/Chord/Network `setNodes()` / `setLinks()` throw `ValueError` on
  over-cap input instead of silently truncating.
- First-party code now builds under the full warning set (`-Werror` in
  dev); vendor `-Wno-*` flags no longer blanket fastchart TUs.
- aarch64 developer builds compile again: the rasterizer's bailout-safe
  `zend_try` moved into its own function, out of `-Wclobbered`'s reach.
- Extreme finite ranges render without integer-cast undefined behavior in
  Scatter, Surface, Heatmap, Contour, Gantt, Sankey, and Venn charts.
- Line and Scatter auto-ranging includes error bars; negative Area stream
  data uses the same baseline in range calculation and rendering.
- All-gap Bar series no longer emit a phantom image-map hotspot.
- `setFontPath()` rejects FIFOs and other non-regular files without
  blocking, while preserving PHP stream and `open_basedir` handling.
- `renderToFile()` preserves an existing destination's mode and applies
  the process umask to new files before the atomic rename.
- `renderToFile()` pins its parent and temporary-file handles, revalidates
  `open_basedir`, staging identity, and destination metadata at commit, and
  withdraws installed output if the parent moves during installation.
- Detected concurrent destination or staging changes are rejected without
  deleting the replacement; the prior file remains under a recovery name
  when a post-install race prevents cleanup.
- The 24 specialized chart renderers now honor `setPlotRect()`.

### CI

- ASAN and isolated PDF pipelines preserve the PHP runner exit status across
  `tee`; Windows requires GD raster coverage and enforces a skip ceiling.
- macOS and release builds enable the developer warning gate, and Windows now
  uses the same `--with-pdfio` option as Unix and PIE metadata.
- The published benchmark covers all 38 concrete chart classes and rejects
  future class/benchmark inventory drift.
- Release binaries are built with read-only permissions, then load-tested,
  rendered, decoded, and packaged before a separate write-scoped upload job.
- Release dependency archives and PIE are version-and-checksum pinned;
  PIE smoke failures can no longer pass through a manual-build fallback.
- Test lanes probe gd capabilities and enforce per-lane skip ceilings;
  the PDF lane gates the module's dynamic-symbol surface.
- New stub-drift job regenerates `fastchart_arginfo.h` and fails on
  diff.
- Windows CI builds with `/WX`; a blocking lane builds and tests the
  pdfio PDF backend under MSVC (7/7 PDF tests).
- Windows test runs now load gd and a system font, so the raster
  round-trip and decode suites execute on every Windows lane.
- The PDF nan/inf test inflates FlateDecode streams before scanning; a
  new test decodes JPEG/WebP output for every chart family.
- New aarch64 gcc lane builds under the developer gate and runs the
  suite per push; the gcc matrix never compiled the NEON paths before.
- Workflows pin actions by SHA, drop credential persistence, and gain a
  zizmor Actions-security scan plus dependabot updates.

## [1.6.0] - 2026-07-09

### Changed

- Fixed-cap data setters now throw `ValueError` on oversized array
  input instead of silently truncating to the internal cap.
- `setFontPath()` now throws when `open_basedir` denies the path,
  instead of silently returning `$this`.
- `renderJpeg()` now takes `?int $quality = null` (was `int = 0`) so the
  reflected default no longer throws; null uses the setJpegQuality value.

### Fixed

- `config.w32`: the pdfio probe now searches `include\pdfio` and
  accepts `pdfio1.lib`, matching Windows source-build layout (#12).
- `addOverlaySeries()` now enforces count/value caps and expands
  Line/Area/Bar/BoxPlot ranges for finite overlay values.
- `setImageMap()` rejects over-cap input without discarding the prior
  valid map; donut/scatter hotspots now match the drawn geometry.
- `Waterfall` / `ParetoChart` now render vertical annotations and
  horizontal / vertical bands, matching the 1.5.0 API notes.
- `QrCode::setData()` rejects payloads above the QR version-40 text
  ceiling at setter time.
- Data setters now validate input caps before dropping prior data, so
  a caught over-cap `ValueError` no longer wipes a valid chart.
- `BarChart::getImageMap()` no longer returns stale hot-spots after a
  render aborts on a validation error (e.g. log scale, negative data).
- Plot bands and Area fills with libgd alpha 127 now render fully
  transparent instead of leaking a `rgba(...,0.004)` trace.
- Symbol JPEG output honours the configured background colour when the
  background is transparent, instead of flattening to white.

## [1.5.0] - 2026-07-07

### Added

- `Chart::setPngCompressionLevel()`: zlib level 0-9 for PNG output;
  the default stays at libpng's 6.
- `drawSvgFragment()` takes an optional `$idPrefix`, so fragments from
  several charts can be stitched without gradient/clip id collisions.
- `addHorizontalLine()` / `addVerticalLine()` and the band variants
  render on `Waterfall` and `ParetoChart`.
- `config.w32` gained an opt-in pdfio block, so Windows builds can
  enable the PDF backend.

### Changed

- Series arrays with holes (`array_filter()`, `unset()`) compact in
  key order instead of becoming NaN gaps with dropped tail values.
- `setSeries()` throws a `ValueError` past the 8-series cap instead of
  silently truncating; `setStrict(true)` throws on malformed entries.
- `getImageMapAreas()` reports each area's `index` as the position in
  the original input, even when earlier entries were skipped.
- SVG color handles resolve through a hash table: a 4096-point scatter
  with per-point colors renders ~6x faster.
- PNG rows use the fixed UP filter instead of adaptive filtering:
  ~40% faster `renderPng()` at effectively unchanged file size.
- `WordCloud` collision tests are pruned through a spatial bucket
  grid: ~30% faster at 200 words with byte-identical output.
- Solid and alpha SVG colors format through dedicated integer emitters
  instead of `snprintf()`: ~40% faster on dense documents.
- `setShowValues(?string $format = null)`: null/omitted keeps the
  current format, `''` resets; the advertised `%g` default never applied.
- Render-time "canvas too small" errors throw `ValueError` across
  chart families, matching the Symbol family.
- `renderToFile()` writes plain paths via a same-directory temp file
  plus rename; a failed write no longer truncates an existing file.
- A labeled empty series gets a legend entry on `LineChart` too,
  matching Area/Bar/Scatter.
- `addOverlaySeries()` values parse into typed arrays at setter time
  instead of being re-read from the PHP array on every render.
- Text runs decompose each glyph once per draw instead of twice, and
  layout measures only the category labels the axis will draw.

### Fixed

- An out-of-memory bailout inside a libpng / libjpeg / libwebp /
  plutovg / pdfio session no longer leaks the library's internal state.
- `setYAxisRange()` no longer draws tick labels outside the forced
  bounds, and a finer-than-ladder interval strides to span the range.
- Per-role font-size overrides are honored during layout measurement,
  so an oversized title no longer overlaps the plot area.
- PDF output keeps the 96-DPI layout baseline like SVG; `setDpi(200)`
  previously inflated the reserved margins 2x.
- `renderWebp()` rejects dimensions past WebP's 16383px limit before
  rasterizing, with a message naming the offending size.
- Invalid UTF-8 bytes measure as U+FFFD, matching how they render;
  text with malformed sequences no longer misaligns.
- Rotated axis labels (`setXAxisLabelAngle(45)` / `(90)`) anchor at
  their tick in paths mode and raster/PDF; wide labels drifted left.
- `BarChart::setFloating()` with `setStacked()` or `STACK_LAYER`
  renders side by side instead of emitting negative-width rects.
- `PieChart::setImageMap()` and `setExplode()` stay aligned to their
  `setSlices()` indices when `setOtherThreshold()` folds slices.
- `AreaChart` band mode ignores the secondary Y axis (matching stream
  mode); right-flagged boundaries no longer flat-line or throw.
- `addOverlaySeries('area')` fill polygons cover every data point; the
  old fixed 1024-point cap closed a self-crossing shape on longer series.
- JPEG encoding streams through a custom destination manager, closing
  a `jpeg_mem_dest` double-free after internal buffer growth.
- Closed the remaining UB float-cast paths on finite-but-extreme input
  in Calendar, Contour, Pareto, Polar, Sankey, and Stock charts.
- `Treemap::setItems()` caps values at `FASTCHART_MAX_DATA_MAG`, so two
  near-`DBL_MAX` values can't overflow the total to `+Inf` and blank the chart.
- `Funnel::setStyle(STYLE_CONE)` arcs round symmetrically (`lround`),
  fixing a 1px left/right asymmetry.
- Hardened latent overflow paths: `INT_MAX` guards in the SVG rasterizer,
  saturating clip/gradient ids, and a guarded `jpeg_destroy_compress`.
- `StockChart::setOhlcv()` clears native indicator panes computed from
  the replaced candles; caller-supplied `addIndicatorPane()` data is kept.
- `Funnel::setStages()` honors `setStrict(true)` (invalid stages throw
  `TypeError`); the flat style rejects a canvas too short for its stages.
- `AreaChart` stream mode (`setStreamMode(true)`) with only gap/NaN input
  raises the no-numeric-values error instead of rendering an empty chart.
- `addOverlaySeries('area')` fills break at gaps instead of painting
  across the missing category (categorical and horizontal-bar).
- `BarChart` radial orientation honors per-point `colors`, matching the
  vertical and horizontal paths.
- `BubbleChart` renders an all-zero size dimension as minimum-size markers
  instead of half-maximum bubbles that read as real magnitude.
- `PopulationPyramid` clamps the center gap to the plot width, so one very
  long category label degrades to overlap instead of blanking the chart.
- `ScatterChart` skips the linear trend line when every point shares one x
  (zero fit denominator) instead of drawing a spurious y=0 line.
- `LinearMeter` value labels format through a right-sized buffer, so a
  high-precision format (`%.999f`) is no longer silently truncated.
- Extended the UB float-cast hardening to `Heatmap` / `Surface`
  normalization, `Scatter` / `Vector` mapping, and the stock volume bar.
- The shared UTF-8 walker rejects overlong, surrogate, and out-of-range
  sequences, substituting one U+FFFD and advancing a single byte.
- `Treemap` skips degenerate cells (`x1 < x0`) that a plot rect smaller
  than the item count can produce, instead of emitting negative-size rects.
- `Waterfall` renders a negative TOTAL bar below the zero baseline
  instead of at its absolute height (a loss no longer looks like a gain).
- Axis tick labels keep their fractional part for 2.5x10^N and
  0.25-family steps (7.5 no longer labels as "8").
- `ScatterChart` delegates its x-axis to the shared drawer: SVG is
  DPI-invariant again and `setXAxisVisible(false)` is honored.
- 24 chart families ignored `setTransparentBackground()` and
  `setBackgroundImage()`, and wiped the host canvas when compositing.
- `BarChart` bars drifted from their category labels at high category
  counts (~99px at 100 categories), both orientations.
- `GaugeChart::setRange()` accepted finite bounds whose span overflows
  to `Inf`, reaching `(int)NaN` casts in the renderer.
- PDF: fully transparent colors painted opaque, band-gradient alpha was
  discarded, and thick polylines showed notches at vertices.
- `StockChart` STYLE_VECTOR marked the first bar as a volume climax,
  and ZigZag missed reversals on non-positive prices.
- `setVolumeColors()` misaligned sparse arrays.
- Valid PNGs with more than 1024 chunks were rejected as
  background/icon images.
- Overlay values kept a hidden reference to the user array, making
  chart-to-data reference cycles uncollectable.
- `PolarChart::addVectors()` color validation truncated to 32-bit
  before range-checking on LLP64/Windows.

## [1.4.0] - 2026-06-20

### Added

- `Dendrogram` and `Partition` chart classes (catalog 36 to 38): a
  node-link hierarchy tree and a rectangular hierarchy/icicle, both fed by
  `setHierarchy()`.
- `ChordDiagram::setStyle(STYLE_DIRECTED)`: ribbons with an arrowhead at
  each link's target.
- `AreaChart::setStreamMode()`: centered stacked silhouette (stream graph /
  ThemeRiver).
- `GaugeChart::setStyle(STYLE_SOLID)`: radial progress-fill arc instead of a
  needle.
- `PieChart::setStartAngle()` / `setEndAngle()` for semi-circle and partial
  pies, and `setRings()` for nested-donut bands.
- `BarChart::setBarStyle(BAR_STYLE_LOLLIPOP)` and `BAR_STYLE_DUMBBELL`, and
  `setOrientation(BAR_RADIAL)` for circular "race track" bars.
- `AreaChart` honors `setLineInterpolation()`: `INTERP_SMOOTH` draws a
  Catmull-Rom curved fill, `INTERP_STEP_*` a stepped fill.
- `PieChart` variable-radius (rose) pies: a slice `radius` key scales that
  slice's outer radius by a second metric while the angle tracks the value.
- Seven `StockChart` indicators: `addVWAP()` and `addZigZag()` overlays,
  `addATR()` / `addCCI()` / `addWilliamsR()` / `addAroon()` / `addStdDev()`
  panes; overlay and pane caps raised to 6.
- Ten chart classes (catalog 26 to 36): `ArcDiagram`, `ChordDiagram`,
  `NetworkChart`, `PopulationPyramid`, `ViolinPlot`, `CirclePacking`,
  `Pictogram`, `VennDiagram`, `WordCloud`, `SerpentineTimeline`.

### Changed

- `Chart` and `Symbol` objects (and subclasses) now forbid dynamic
  properties (`@strict-properties`) and serialization (`@not-serializable`);
  both previously failed silently.

### Fixed

- Array data setters now accept arrays carrying PHP references; a series,
  slice, or hierarchy walked with `foreach ($a as &$v)` previously dropped
  values or threw "found no numeric values".
- `Funnel::setStyle(STYLE_CONE)` no longer leaves white crescents between
  bands; arcs are depthed from each boundary's own half-width.
- `LineChart::setLineInterpolation(INTERP_STEP_BEFORE)` now draws a
  staircase instead of collapsing to a diagonal.
- Gallery generators no longer `require` the renamed
  `tests/_font_candidates.inc.php`.
- Hardened several `double`-to-`int` casts on extreme but finite input
  (NaN / Inf / overflow): `Funnel::setStages()` magnitude cap, log-axis
  subnormal minima, horizontal-bar category annotations, `BubbleChart` X
  mapping, and `LinearMeter` / `BulletChart::setRange()` non-finite spans now
  reject or clamp instead of risking undefined behavior.
- `GaugeChart` solid-style zones honor reversed `{from > to}` bounds, matching
  the needle renderer.
- `PieChart` exploded slices place their image-map hot-spot over the offset
  wedge instead of the un-exploded centre.
- `StockChart` keeps the price pane from collapsing to negative height when
  several indicator panes share a short canvas.
- `PolarChart` smooth (Catmull-Rom) series no longer silently truncate past
  ~128 segments.
- `PopulationPyramid` scales bars only over the drawn categories, so a stray
  trailing value past the category count no longer collapses the visible bars.
- `BarChart` `STACK_LAYER` scales by the per-series extent rather than the
  stacked sum (which halved layered heights); horizontal `BAR_STYLE_LOLLIPOP`
  and `BAR_STYLE_DUMBBELL` now render instead of falling back to plain bars.
- Multi-line text measurement propagates FreeType failures instead of
  returning understated bounds.
- `SurfaceChart` dense grids stay inside the plot rect; `CalendarHeatmap`
  fits wide date spans with smaller cells and rejects only spans too wide for
  one pixel per week; `ParetoChart` rejects a canvas too narrow for its bar
  count instead of stacking every bar at one x.
- `BoxPlot` honors `setYAxisScale(SCALE_LOG)`; `AreaChart` scales the
  secondary Y axis as log too (rejecting non-positive right-axis data) and no
  longer drops log-axis gaps to the baseline.
- `NetworkChart` renders node-only graphs (no links required); `SankeyChart`
  rejects cyclic flow graphs with a clear error; `VennDiagram` draws
  fully-overlapping sets as concentric circles instead of a separated triad.
- The shared color table grows on demand instead of aliasing every color past
  512 distinct entries to a single handle.
- PDF output composites translucent fills against the page background instead
  of rendering them opaque (requires `--with-pdfio`).
- SSSE3 capability detection is resolved at module start-up, closing a benign
  first-call data race under ZTS.
- `Waterfall` rotated x-axis labels (`setXAxisLabelAngle`) reserve bottom margin
  from the actual bar labels instead of overflowing the canvas.
- `Waterfall::setBars()` caps value magnitude so extreme inputs can't overflow
  the running cumulative into negative-height rectangles.
- `WordCloud` honors `setTransparentBackground(true)` instead of always painting
  an opaque canvas.

## [1.3.0] - 2026-06-16

### Added

- `Chart::renderPdf(): string` and `Chart::renderToFile('out.pdf')`: vector PDF output. Chart bodies emit PDF path operators through the same `fastchart_target_t` primitive layer as `renderSvg()`, so all 26 chart classes render with no rasterization; text flattens to glyph outlines via the shared glyph cache (TrueType quadratics degree-elevated to PDF cubics, arcs/ellipses approximated with cubic Béziers). Opt-in at build time: `./configure --with-pdfio` links a system [pdfio](https://www.msweet.org/pdfio) statically, so the runtime dependency set is unchanged. Without the flag both methods throw `"PDF support not compiled in"` and the PDF tests skip.

  v1 limitations: gradient fills fall back to solid, raster background images are omitted (the caller falls back to solid fill), and alpha is ignored, so fills render opaque.

## [1.2.0] - 2026-06-11

### Added

- `Chart::getImageMapAreas(): array`: structured hot-spot data (shape strings "rect"/"circle"/"poly", HTML <area>-style coords for rects, href/tooltip/index). Same filtering and lifetime rules as the HTML `getImageMap()`. Use it for custom overlays or link generation without parsing HTML.
- PHP 8.1 support (lowered the minimum from 8.3).

### Changed

- Clarified `setStrict(true)` coverage in stub, docs/README.md and tests: only Line/Area/Bar `setSeries` are strict; all other data-ingest setters remain best-effort (silent drop) even when the flag is on. New phpt 193/194 lock the contract.

### Fixed

- Use-after-free read in `getImageMap()` after re-calling
  `ScatterChart::setPoints()`; the area list borrowed freed point strings.
- `WEBP_LOSSLESS` output was lossy; RGBA was imported through libwebp's
  YUV420 path before VP8L encoding. Now imports straight ARGB and
  round-trips bit-exact.
- Stacked `AreaChart` now ranges over partial cumulative sums, so
  negative values render as a diverging stack instead of clamping to
  the baseline.
- Background/icon image loading stats the path before opening it; a
  writerless FIFO previously blocked the request in `open(2)` forever.
- SVG dimension guards now reject the `2^31` float boundary;
  `(float)INT_MAX` rounds up, so `>` admitted one value into a UB
  float-to-int cast.
- `GanttChart` clamps the task-label margin; a name wider than the
  plot inverted the time axis and collapsed every bar.
- `CalendarHeatmap::setData()` no longer drops pre-1970 dates; the
  parser's `-1` failure sentinel collided with the day index of
  `1969-12-31`.
- `AreaChart` log Y-axis threw "requires strictly-positive data" for
  every input because the range pass zero-clamped the minimum first.
  Overlay and band modes now render on log scale (fill anchors at the
  axis bottom); stacked rejects with an honest "anchor at 0" message.
- `GanttChart::setTimeRange()` honors the documented null-side
  auto-fit; a null bound was stored as 0, so start-only threw and
  end-only anchored the axis at 1970.
- All-negative `AreaChart` data now keeps 0 in the axis range; the
  fill previously anchored at the axis max (the inverse of
  fill-to-zero) because only positive data was zero-anchored.

## [1.1.6] - 2026-06-05

### Fixed

- SSSE3 detection now uses `__get_cpuid` instead of
  `__builtin_cpu_supports`; the builtin pulled in libgcc `__cpu_model`
  and broke `zig cc` and static-musl builds (#6).
- Vendored plutovg uses `<limits.h>` for `PATH_MAX` instead of
  `<linux/limits.h>`, fixing the build on musl/Alpine without
  `linux-headers`.

## [1.1.5] - 2026-06-04

### Changed

- **Renderer internals were cleaned up without public API changes.** Chart
  and Symbol render-to-file paths now share filename/format/write helpers,
  stale libgd-era renderer comments and `SECURITY.md` were updated to match
  the current SVG → plutovg → libpng/libjpeg/libwebp pipeline, and
  static-analyzer dead stores were removed from Code128, Funnel, Sunburst,
  and Vector renderers.

### Fixed

- **SVG geometry was corrupted under comma-decimal locales.** Every
  coordinate, dimension, and rgba alpha was formatted with
  `snprintf("%f", …)`, which honours `LC_NUMERIC`. Under a locale such
  as `de_DE`/`fr_FR` this emitted `width="307,0"`, `x="69,5"`, and a
  comma is SVG's own coordinate separator, so the output was silently
  mangled for every consumer (browser and the plutovg rasterizer), with
  no error. A single userland `setlocale(LC_NUMERIC, 'de_DE')` anywhere
  in the process was enough to trigger it. `fc_svg_fmt_num`,
  `fc_emit_num`, and `fc_svg_fmt_color` now normalise the decimal
  separator to `.` regardless of locale (`fastchart_svg.c`). Geometry is
  always machine-formatted; human-readable label text continues to honour
  the locale.

- **`AreaChart` / `BarChart` / `ScatterChart` / `BoxPlot` icon coordinate
  casts were unguarded**: the same UB fixed for `LineChart` in 1.1.1, not
  propagated to its siblings. `addIconAt` rejects only NaN/Inf, so a
  finite-but-large coordinate overflowed `frac * plot_width` past
  `INT_MAX` and the float-to-int cast was undefined (C11 §6.3.1.4p1).
  Every icon site (including `LineChart`) now routes through a shared
  `fastchart_frac_to_px()` helper that clamps to `[0, 1]` before the cast,
  so the guard can no longer drift between chart types.

- **`CalendarHeatmap` render cost was bounded by entry count, not date
  span.** `setData`'s 16384-entry cap did not constrain the rendered
  grid, whose size is keyed on `last − first` days. Two entries a few
  decades apart (2 entries, well under the cap) forced a multi-million
  `<rect>` render, a memory/CPU denial of service. The grid is now
  capped at `FASTCHART_MAX_CALENDAR_WEEKS` (2400, ≈46 years) with a
  clean `Error` for wider spans (`fastchart_calendar.c`).

- **`PolarChart::addVectors()` had no upper bound on vector count**: the
  one additive array setter missing the `FASTCHART_MAX_VECTORS` (4096)
  ceiling its siblings enforce. One large array, or repeated calls,
  grew the backing buffer without limit (memory-exhaustion DoS). The
  cumulative count is now capped like `VectorChart::setVectors`
  (`fastchart.c`).

- **Categorical plot bands and vertical-line annotations cast unbounded
  coordinates.** The continuation of the 1.1.1 icon-cast fix, for the
  categorical coordinate mappers it did not reach. Band edges
  (`addVerticalBand` / `addHorizontalBand` on a category axis) and
  vertical-line positions (`addVerticalLine`) are finite-checked at the
  setter but not range-checked, so a finite-but-large value such as
  `1e300` reached a float-to-int cast that is undefined (C11 §6.3.1.4p1).
  The categorical band drawers now route through `fastchart_frac_to_px()`,
  which clamps to `[0, 1]` before the cast, and `v_pos_categorical`
  range-guards the index before casting, matching the continuous and
  time-axis mappers (`fastchart_axis.c`).

- **`SunburstChart` produced NaN wedge angles on value overflow.** An
  interior node whose children summed past `DBL_MAX` aggregated to
  `+Inf`; the proportion `value / sum` then evaluated to `Inf / Inf =
  NaN`, which reached the wedge-angle float-to-int cast. The aggregation
  now skips a non-finite total the way it already skipped a non-positive
  one, leaving the affected wedges zero-width, in line with the
  `isfinite` guards `MarimekkoChart::setColumns` and
  `VectorChart::setVectors` already carry (`fastchart_sunburst.c`).

- **The calendar-aware time-axis stride read an indeterminate `struct
  tm` on out-of-range timestamps.** With `setDateAxisStride()` active,
  the stride path broke `t_min` down via `gmtime_r` before snapping to a
  unit boundary, but ignored the `NULL` `gmtime_r` returns when the year
  overflows `struct tm`'s `int tm_year`. Candle timestamps arrive
  unclamped from `setOhlcv()`, so a `PHP_INT_MAX` timestamp left the
  `struct tm` indeterminate and the following `timegm()` / `strftime()`
  read uninitialised members (undefined behaviour). The adjacent
  numeric/auto-density path already clamped; the calendar branch did not.
  `fc_gmtime` now reports break-down failure, the stride branch falls
  through to the numeric path on failure, and both label paths fall back
  to a raw-integer label rather than a garbage date (`fastchart_axis.c`).

- **Hardening.** The un-premultiply lookup table is now pre-warmed at
  `MINIT` rather than lazily on first rasterize, closing a ZTS data race
  on its unsynchronised ready flag (`fastchart_rasterize.c`).
  `fastchart_y_to_pixel` / `fastchart_x_to_pixel` self-guard against a
  non-finite argument (the frac clamps never caught NaN), so the
  coordinate chokepoint no longer depends on caller discipline
  (`fastchart_axis.c`). The hand-rolled SVG number formatter self-guards
  its integer cast against a non-finite or out-of-range value
  (`fastchart_svg.c`), the treemap strip-ratio divide guards against a
  zero remaining-area denominator (`fastchart_treemap.c`), and the stock
  moving-average legend arrays size to `FASTCHART_MAX_SMA` instead of a
  literal `8` so they track the cap (`fastchart_stock.c`).

- **In-tree builds used the wrong source directory.** `config.m4`
  referenced `abs_srcdir` when locating the vendored plutovg/plutosvg
  sources, which is unset for an in-tree (static-into-php-src) build and
  left the compiler unable to find the vendored headers. It now uses
  `$ext_srcdir`, matching the line above it, so building fastchart inside
  a php-src tree works the same as a standalone `phpize` build. Thanks to
  Marc (@pyc) for the fix.

### Performance

- **`renderSvg()` is ~5x faster on coordinate-heavy charts.** Every SVG
  coordinate was formatted with `snprintf("%f")` (a format-string parse
  plus a full double-to-decimal conversion per number); `fc_svg_fmt_num`
  and `fc_emit_num` now use an allocation-free integer/fraction emitter
  with an integer fast path. Output is byte-identical. Measured −80% to
  −83% on three `renderSvg` scenarios (scatter-with-trend, 1000-point
  log line, 8x500-point multi-series) against a release build; raster
  outputs are unaffected (encode dominates there). The pixel-mapping
  helpers also cache `log10(min)/log10(max)` once per render instead of
  recomputing them per data point on log axes.

- **Large StockChart and image-map cases avoid quadratic work.**
  `StockChart::setOhlcv()` now uses a stable merge sort with an
  already-sorted fast path instead of shifting rows through insertion
  sort on unsorted input. BarChart, PieChart, and ScatterChart image-map
  rendering now reserves/reuses hotspot capacity instead of growing the
  area list one slot at a time during render.

- **AArch64 builds now have NEON byte-pack fast paths.** The opaque-row
  un-premultiply path uses NEON interleaved loads/stores for BGRA → RGBA,
  and JPEG opaque rows use NEON for RGBA → RGB packing. x86 SSSE3
  dispatch is unchanged. On `gir` (AArch64, PHP 8.4 release build,
  80-iteration bench), raster p50 improved by 0.1–1.9% and JPEG p50
  improved by 9.0%, with output byte counts unchanged.

## [1.1.1] - 2026-05-21

### Fixed

- **`PolarChart::addVectors()` accepted NaN/Inf doubles**, which
  cascaded through to a render-time float-to-int cast that is
  undefined per C11 §6.3.1.4p1. Every other polar setter rejects
  non-finite doubles at the boundary; `addVectors` was the only one
  using `zval_get_double` and is now switched to
  `fastchart_zval_to_double` with a `TypeError` on failure.
  Atomic-commit semantics preserved.

- **`MarimekkoChart::setColumns()` overflow in running totals.** Each
  individual segment value is `isfinite`-guarded, but the per-column
  sum `col_total` and the cross-column `total_w` could overflow to
  `+Inf` (e.g. two segments at `1e308` each). The non-finite total
  reached the renderer where `col_frac = col->total / total_width =
  inf/inf = NaN` fed the int cast at `fastchart_marimekko.c`. Columns
  whose running sum is non-finite are now silently dropped, matching
  the existing `val <= 0` skip pattern and the sibling
  `VectorChart::setVectors` guard.

- **`LineChart` icon x-coordinate cast was unguarded.** `addIconAt`
  only rejects NaN/Inf, so a finite-but-large user x overflowed the
  multiplication past `INT_MAX` and the cast became UB; on x86-64 the
  pixel landed in `INT_MIN` territory. Now clamps the fractional
  coordinate to `[0, 1]` before the int cast, matching
  `fastchart_y_to_pixel`'s pattern.

- **`PieChart::setExplode()` accepted unbounded `zend_long` offsets.**
  A value near `PHP_INT_MAX` overflowed `(int)(off * cos(mid_rad))`
  in the renderer. Offset is now capped to the slice diameter; beyond
  that the slice center is off-canvas anyway.

- **`StockChart` STYLE_VECTOR climax-deque ring-buffer overflow.**
  After 11 successful pushes without tail-domination (a strictly
  decreasing `cv` sequence), `dq_tail` wrapped to `dq_head` and the
  deque was silently corrupted: every subsequent bar trivially
  satisfied `climax >= climax_max=0` and got misclassified as a
  climax. The stale-front drop now runs **before** the push, keeping
  the deque within its unambiguous capacity.

- **`fc_ft_measure()` dropped 4-byte UTF-8 sequences.** The UTF-8
  decoder only recognised 1-, 2-, and 3-byte leads, so non-BMP
  codepoints (emoji, CJK extensions, mathematical alphanumeric
  symbols) contributed 0 to the measured width and chart layout
  reservations came up systematically narrow on labels containing
  emoji. 4-byte branch added; `fc_ft_measure` refactored to take a
  byte length so callers no longer need NUL-terminated copies.

- **`fastchart_text_draw_rotated` did not split multi-line strings
  on `\n`.** It emitted a single `<text>` with the raw newline in the
  body. SVG `<text>` collapses newlines to whitespace, so the label
  rendered as one squashed line while the companion `_measure`
  function reported a multi-line height. Now mirrors the
  unrotated-draw line loop with per-line baseline offsets computed
  perpendicular to the rotation direction.

- **`fastchart_text_draw` / `_measure` byte-truncated lines at 1023
  bytes.** The fixed `char buf[1024]` silently capped any line at
  `sizeof(buf) - 1` bytes; the cap was in bytes (not codepoints) so
  it could split a multi-byte UTF-8 sequence and produce malformed
  XML, and long single-line annotations lost their tail without
  signal. The fixed buffer is gone; both functions now operate directly
  on the source pointer + byte length (`fc_svg_emit_text` already
  takes a length).

- **`Funnel::STYLE_CONE` divided by zero on a wide-and-short
  canvas.** `total_h = (y1 - y0) - cone_bottom_reserve` collapses to
  0 when `max_half * 0.22` consumes the entire plot height (e.g.
  1890×210). The first iteration then computed `0.0 / total_v * 0`
  feeding NaN into the int cast (UB per C11 §6.3.1.4p1). A clean
  `zend_throw_error` now fires before the divide, mirroring the
  canvas-too-narrow guard above it.

- **`shadow_alpha_to_255()` left a one-unit floor at full
  transparency.** Mapping libgd 0..127 (127 = fully transparent) to
  SVG 0..255 (0 = fully transparent) via the linear `255 - a * 2`
  produced output `1/255` at input 127, so a user requesting an
  invisible drop shadow still got a faint `rgba(0,0,0,0.004)` trace.
  Switched to proportional scaling `255 - (a * 255 + 63) / 127`
  which maps 127 → 0 cleanly while preserving the opaque endpoint
  at input 0.

- **JPEG encoder local pointers were not `volatile` across
  `setjmp()`.** Per C99 §7.13.2.1, automatic-storage locals modified
  after `setjmp` and read in the `longjmp` recovery branch have
  indeterminate values unless declared `volatile`. Without it, an
  optimizer could keep `jpeg_buf` / `rgb_row` in a register that
  libjpeg's `longjmp` clobbers, and the cleanup branch would leak
  the allocation or double-free. Both pointers now carry `volatile`;
  the libjpeg API cast strips the qualifier at the call site.

- **Time-axis arithmetic overflowed signed `zend_long` on extreme
  timestamps.** `setOhlcv` accepts the full `zend_long` range so
  callers can supply `LLONG_MIN .. LLONG_MAX` candle timestamps. Four
  call sites computed `t_max - t_min` (or `t_min + 86400` in the
  Gantt renderer) in signed arithmetic (UB per C), and the wrapped
  value defeated the subsequent `<= 0` early-return, collapsing all
  candles to `plot.x0`. Promoted to double arithmetic at
  `fastchart_x_time_to_pixel` and the time-axis fallback tick
  generator; out-of-range double-to-`zend_long` casts in
  `fastchart_draw_v_plot_bands_time` are clamped to the destination
  range; Gantt's `t_min + 86400` saturates near `ZEND_LONG_MAX`.

- **`(double)ZEND_LONG_MAX` round-up bit the time-axis clamps added
  above.** IEEE-754 binary64 can't represent `2^63 - 1`, so
  `(double)ZEND_LONG_MAX` rounds up to `2^63`; casting that back to
  `zend_long` is UB per Annex F.4 (CI ASAN caught it on test 178).
  Introduces `FASTCHART_LONG_MAX_AS_DOUBLE = 9223372036854774784.0`
  (the largest double ≤ `LONG_MAX`, exactly `2^63 - 1024`) and uses
  it for the upper-bound clamp at four call sites in
  `fastchart_axis.c`. Lower bound stays `(double)ZEND_LONG_MIN`
  because `-2^63` is exactly representable.

- **`StockChart` half-step time padding overflowed signed
  `zend_long`.** The `(t_max - t_min) / (n - 1) / 2` half-step pad
  was computed in `zend_long` and overflowed when timestamps
  straddled `LONG_MIN..LONG_MAX`. Step now runs in `double`; padding
  is skipped when `t_min` / `t_max` sit close enough to the
  `zend_long` extremes that the pad itself would overflow.

### Changed

- **Vendor refresh: plutosvg `0.0.7 → 0.0.8`, plutovg `1.3.2 →
  1.3.3`.** Most fastchart-local patches (UTF-8 BOM handling,
  closing-tag whitespace fix, `FT_FREETYPE_H` include,
  `sprintf → snprintf`, plutovg `INTERPOLATE_PIXEL_255` rename,
  bilinear tile sampling) are now upstream. Picks up a missing
  `size_t width / height` overflow fix in
  `plutovg_surface_create_uninitialized`. Preserved fastchart-only:
  `STBI_ONLY_PNG / STBI_ONLY_JPEG` cut (~70% off
  `plutovg-stb-image.h` compiled size) and the `palette[1024] = {0}`
  init that defangs the paletted-PNG out-of-range-index stack
  info-leak primitive.

## [1.1.0] - 2026-05-16

### Added

- `Funnel::setStyle(STYLE_CONE)`: pyramid layout with
  front-facing ellipse-arc edges at each band's top and bottom,
  suggesting a 3D cone seen from the side. Layout is identical to
  `STYLE_PYRAMID` (apex at top, base at bottom, band heights
  proportional to value); only the silhouette changes. See
  `docs/examples/52_funnel_cone.php`.

- `AreaChart::setBandMode(bool)`: with exactly two series the
  chart fills the envelope between them instead of filling each
  series down to the baseline. `series[0]` is the upper bound,
  `series[1]` is the lower. Useful for confidence intervals,
  forecast ranges, min/max envelopes. Silently falls back to the
  per-series fill when `n_series != 2` or `setStacked(true)` is
  also active. See `docs/examples/53_area_band.php`.

- `PolarChart::setInterpolation(int $mode)`: `INTERP_LINEAR`
  (default) connects points with straight segments; `INTERP_SMOOTH`
  runs Catmull-Rom subdivision through each segment for a curved
  fit. Markers anchor to the original data points. Ignored in
  `STYLE_ROSE`.

- `PolarChart::addVectors(array $vectors)`: overlay arrow
  vectors anchored in the same `(angle, radius)` data space as the
  series. Each entry is `['angle' => float, 'radius' => float,
  'angle_to' => float, 'radius_to' => float, 'color' => int?]`.
  Useful for wind / flow / phase plots. Atomic commit: a malformed
  entry mid-list aborts the entire call without partial state. See
  `docs/examples/54_polar_smooth_vectors.php`.

- `BubbleChart::setYAxisScale(SCALE_LOG)`: log-10 Y axis for
  exponential-shaped data. Matches the existing Line / Bar / Area /
  Scatter / Stock log-axis API. Y values must be strictly positive.
  See `docs/examples/55_bubble_log_axis.php`.

- `Chart::setImageMap(array $entries)` + `Chart::getImageMap(string
  $name = 'fastchart')`: per-data-point HTML image-map hot-spots
  on the Chart base class. Entries are index-aligned with
  `setSeries() / setSlices() / setPoints()`. The renderer captures
  hot-spot geometry during draw; `getImageMap()` emits the matching
  `<map>` markup. Currently wired up for **BarChart** (rect per
  category) and **PieChart** (poly per slice); ScatterChart's
  existing per-point `setPoints` `'href' / 'tooltip'` keys are
  preserved. AreaChart, BubbleChart, LineChart, and StockChart use
  the same infrastructure but their renderers don't push hot-spots
  yet (planned for v1.2). URL scheme is allowlisted (http / https /
  mailto / relative `/` or `#` only). Tooltip text is HTML-escaped.
  Embedded NUL bytes in href / tooltip are rejected. See
  `docs/examples/56_image_map_bar_pie.php`.

### Fixed

- **stb_image PNG palette OOB-read** that leaked uninitialized stack
  bytes into the rendered raster on paletted PNGs whose pixel data
  references indices `>= pal_len`. Vendored
  `vendor/plutovg/source/plutovg-stb-image.h` patched to zero-init
  the 1024-byte stack `palette[]` at function entry. Local patch
  marked with a `fastchart-local` comment so the next vendor refresh
  re-applies.

- **PNG IDAT chunk-length amplifier** that allowed a 30-byte malicious
  PNG to drive stb_image into a ~1 GB realloc before reading any
  payload, OOM-killing the worker. Added `fc_validate_png_chunks` in
  `fastchart_target.c` that walks the chunk list before handoff and
  rejects declared lengths that would overrun the buffer.

- **`Chart::setImageMap()` use-after-free** when the caller did
  `setImageMap → render → setImageMap → getImageMap` without an
  intervening render. The cached `image_map_areas` array held
  borrowed `href / tooltip` pointers into `image_map_entries[]`; the
  second `setImageMap` freed those entries while areas still
  pointed at them. setImageMap now resets areas before freeing
  entries.

- **`PolarChart::addVectors()` partial commit on mid-loop throw.**
  A malformed entry in the middle of the input array would advance
  `n_vectors` for the prefix that already wrote, leaving the object
  in a half-populated state that a retry would duplicate on top of.
  The setter now stages entries into a temporary buffer and only
  commits to `self->vectors` after every entry validates.

- **Userland-subclass instantiation no longer corrupts heap.** Both
  `FastChart\Chart` and `FastChart\Symbol` (and `FastChart\Barcode`)
  abstract bases now install a sentinel `create_object` handler.
  `class MyChart extends FastChart\Chart {}` (with or without a
  userland `__construct`) was previously triggering either a debug
  assertion or a Z_FASTCHART_OBJ_P heap scribble; it now throws a
  clean `Error` with a clear message at instantiation time.

### Changed

- **Vendored stb_image attack surface narrowed.** `STBI_ONLY_PNG` +
  `STBI_ONLY_JPEG` defined before `STB_IMAGE_IMPLEMENTATION` in
  `vendor/plutovg/source/plutovg-surface.c`, eliminating the BMP /
  GIF / PSD / TGA / HDR / PIC / PNM decoders from the linked
  binary. fastchart's MIME sniff already gated these formats at the
  caller; this closes the defense-in-depth gap.

- **`FASTCHART_IMAGE_MAP_MAX_COORDS`** raised from 16 to 32. PieChart
  poly hot-spots use 14 ints (center + 6 arc samples); the cap bump
  leaves headroom for denser sampling without bumping the per-area
  fixed-size coord buffer at the call sites.

- Test suite: 118 → 127 phpts. Six v1.1 feature tests
  (153 – 158), three review-fix regression tests (159 – 161).

## [1.0.2] - 2026-05-15

A build/packaging patch: the 1.0.1 Linux prebuilt binaries linked
against the build host's `libjpeg.so.8` (Ubuntu's libjpeg-turbo
soname) and failed to load on Debian-based PHP, including every
official `php:X.Y-cli` Docker image where Debian's libjpeg-turbo
ships as `libjpeg.so.62` instead. Debian provides no package that
satisfies `libjpeg.so.8`, so `pie install iliaal/fastchart` on a
Debian PHP fell back to source build.

### Fixed

- **Linux prebuilt binaries now portable across distros.** Each
  `.so` produced by `.github/workflows/release-linux.yml` statically
  links freetype + libpng + libjpeg-turbo + libwebp from
  `./configure`-time source builds (pinned versions in workflow
  env). `--with-fastchart-static-codecs=<prefix>` is the new
  `config.m4` flag that drives it: prepends the prefix to
  `PKG_CONFIG_PATH`, switches every pkg-config call to `--static`,
  and appends `-Wl,--exclude-libs=ALL` so the codec-archive symbols
  stay local in `fastchart.so`. Without `--exclude-libs`, loading
  `ext/gd` (dynamically linked against the system libjpeg) in the
  same process collides on `jpeg_CreateCompress` with two different
  `JPEG_LIB_VERSION` values and produces "encoder produced no
  output" on the first `renderJpeg()`.
- **`readelf -d fastchart.so` NEEDED entries** trimmed from
  `libjpeg.so.8`, `libfreetype.so.6`, `libpng16.so.16`,
  `libwebp.so.7`, `libz.so.1`, `libm`, `libc` → just `libz`, `libm`,
  `libc`, `ld-linux`. Works on Ubuntu, Debian, RHEL, anywhere glibc
  + zlib are present.
- **macOS prebuilts unaffected.** Mach-O resolves by install-name
  (absolute path baked at link time), not soname major, so the
  Ubuntu↔Debian issue doesn't manifest. The macOS path keeps
  dynamic linking against Homebrew kegs.

### Changed

- `release-linux.yml` gains a `workflow_dispatch` trigger so
  maintainers can validate the recipe end-to-end without cutting a
  release tag. The release-asset upload step is gated on
  `github.event_name == 'release'`; manual runs build + verify but
  do not upload.
- `release-linux.yml` adds a `Verify codec libs are static` step
  that fails the job if `libjpeg`, `libpng`, `libwebp`, or
  `libfreetype` appears in the produced `.so`'s NEEDED entries,
  catching link-flag regressions immediately.
- Static-built codec libs cached via `actions/cache@v4` keyed on
  the pinned lib versions (env: `FT_VERSION`, `PNG_VERSION`,
  `JPEG_VERSION`, `WEBP_VERSION`). First build ~4min; subsequent
  cache-hit builds skip the source build.

Trade-off: `.so` size grows from ~4MB → ~6.8MB on Linux. Acceptable
in exchange for cross-distro portability.

## [1.0.1] - 2026-05-15

This is the first release with prebuilt binaries on GitHub Releases.
No API changes; every change in this release is build / packaging /
ZTS-correctness.

### Added

- **Prebuilt binaries on GitHub Releases.** `composer.json` now declares
  `download-url-method: ["pre-packaged-binary", "composer-default"]`,
  so PIE prefers a prebuilt asset and falls back to source build when
  no asset matches the install target. Two new workflows attach
  binaries on release publish:
  - `.github/workflows/windows.yml`: Windows DLLs for PHP-8.3/8.4/8.5
    (NTS + TS, x64 + x86) via `php/php-windows-builder`. System
    deps (freetype, libpng, libjpeg-turbo, libwebp) come through the
    action's `libs:` input and resolve via the PHP-on-Windows SDK
    deps server.
  - `.github/workflows/release-linux.yml`: Linux x86_64
    (`ubuntu-24.04`), Linux arm64 (`ubuntu-24.04-arm`), and macOS arm64
    (`macos-14`) `.so` binaries for PHP-8.4 and 8.5 (NTS) via
    `php/pie-ext-binary-builder`. apt-get / brew install the four
    deps before the build.

  PHP-8.3 on Linux/macOS, macOS Intel, and Alpine musl users continue
  to source-build via PIE's composer-default fallback.
- `config.w32`: Windows build manifest mirroring `config.m4`.
  All 29 wrapper sources + 12 vendor sources (qrcodegen + plutovg +
  plutosvg), FreeType mandatory via `CHECK_LIB("freetype_a.lib;...")`
  + `CHECK_HEADER_ADD_INCLUDE("ft2build.h", ..., ..\deps\include\
  freetype2)`, libpng / libjpeg-turbo / libwebp optional with the
  same `HAVE_LIBxxx` defines the Unix side uses.

### Fixed

- **ZTS module globals not zero-initialised.** Under NTS the globals
  struct lives in BSS so the linker zero-fills it; under ZTS it is
  heap-allocated per thread by TSRM and the contents are whatever the
  heap had. On Linux ZTS that often happened to be zero (fresh page
  from anonymous mmap) and the bug stayed latent; on Windows x64 ZTS
  the random content looked like a live `FT_Library` handle, so
  `FT_Done_Face` / `FT_New_Face` dereferenced garbage and every
  `renderXxx()` call segfaulted at first use. Explicit
  `memset(fastchart_globals, 0, sizeof(*fastchart_globals))` in the
  new `PHP_GINIT_FUNCTION` closes both. Valgrind on Linux ZTS now
  reports zero errors from zero contexts (was 14 from 7).
- **TSRMLS cache uninitialised in dynamically-loaded ZTS modules.**
  Added `ZEND_TSRMLS_CACHE_DEFINE()` at the `COMPILE_DL_FASTCHART`
  level and `ZEND_TSRMLS_CACHE_UPDATE()` in `PHP_GINIT_FUNCTION`.
  Without these, every `FASTCHART_G(...)` dereference from a loaded
  DSO under ZTS reads an undefined `__declspec(thread)` slot:
  silent on Linux ZTS (GCC `__thread` has weaker linkage), segfault
  on Windows ZTS at first access. Mirrors what ext/intl, ext/mbstring,
  ext/curl have always done.
- **Default font path no longer a shared interned `zend_string`.**
  The interned-permanent shared string was a v1.0 round-2 fix for a
  refcount race under ZTS. After surfacing the deeper ZTS bug above
  it adds nothing, so it is gone. Each chart now `zend_string_init`s
  its own font_path from a `const char *` pointing into a static
  string-literal table. ~32 extra bytes per chart, no cross-thread
  refcount math.
- **Windows font candidates** for the default-font probe. The probe
  previously listed only `/usr/share`, `/Library`, and `/System/
  Library` paths; on Windows the probe returned NULL, every chart
  started with `font_path == NULL`, and every text-rendering call
  silently no-op'd. Added `C:\Windows\Fonts\arial.ttf` and
  `C:\Windows\Fonts\segoeui.ttf`.
- **MSVC C2057 in `fastchart_stock.c`.** `const int baseT = 10`
  followed by `int dq[baseT + 1]` is portable C99 (a VLA on GCC /
  Clang but with a compile-time-constant bound), but MSVC's C front-end
  rejects it as "expected constant expression". Converted `baseT` to
  a `#define` (scoped `#undef` at function end). All 17 other uses
  in arithmetic / bounds checks work unchanged with macro
  substitution.

### Changed

- `tests/089_font_cache_open_basedir.phpt`: moved the
  `/usr/share`-font probe into `--SKIPIF--`. The test was an early
  `echo "skip: ..."` + `exit;` inside `--FILE--`, which run-tests.php
  treated as a failed assertion (no `--SKIPIF--` block means "treat
  output literally"). Windows runners now skip cleanly instead of
  producing a confusing FAIL.
- **30 SVG-validating phpts declare `simplexml`** in `--EXTENSIONS--`.
  The tests parse SVG output with `simplexml_load_string()` to
  verify well-formedness and element counts. SimpleXML is normally
  compiled-in but on ZTS PHP builds where libxml2 / simplexml were
  dropped (custom `--disable-all` setups, ASAN-PHP builds) the tests
  fatal at the `simplexml_load_string` call. Adding it to
  `--EXTENSIONS--` makes run-tests.php skip with a clear "Required
  extension missing: simplexml" reason.

## [1.0.0] - 2026-05-15

This release rebuilds the rendering pipeline around an SVG-canonical
architecture. SVG is now the source of truth; every raster output
(PNG / JPG / WebP) is produced by flattening text to glyph paths,
rasterizing through plutovg, and encoding with libpng / libjpeg-turbo
/ libwebp. libgd is no longer required at runtime.

### Breaking

- **`draw(\GdImage $canvas)` removed** from every chart class. v1.0
  owns its pixel buffer end-to-end. Callers that previously composited
  multiple charts onto a shared canvas should now stitch via
  `drawSvgFragment()` into one SVG document, or call `renderPng()` and
  composite the decoded bytes in userland.
- **`renderGif()` and `renderAvif()` removed** from `Chart` and
  `Symbol`. Both raise `\Error` if called. Use `renderPng()`,
  `renderJpeg()`, `renderWebp()`, or `renderSvg()` instead. The
  `renderToFile('out.gif' | 'out.avif')` paths reject with the same
  error.
- **`ext/gd` is no longer a runtime requirement.** Loading fastchart
  no longer triggers `\GdImage` class lookup at MINIT. ext/gd can be
  absent and fastchart still functions, but if you still call
  `imagecreatefromstring()` to consume `renderPng()` output, you
  obviously still want it loaded.
- **Default JPEG quality is now 88** (was 90). Matches the
  evaluation-validated sweet spot for the new plutovg + libjpeg-turbo
  encoder. Tunable via `setJpegQuality()` or per-call `renderJpeg(int)`.
- **Pixel output is no longer byte-identical to 0.x.** plutovg's
  rasterizer produces smoother anti-aliasing than libgd; byte-compare
  baselines against 0.x output will fail. Visual quality is improved,
  especially on diagonal lines and glyph edges.

### Added

- **Seven new chart families** lifting the family count from 19 to 26:
  - `BulletChart`: Stephen Few bullet, performance bar against
    qualitative bands with a target tick.
  - `ParetoChart`: descending bars + cumulative-percentage line
    overlay (the 80/20 visualization).
  - `CalendarHeatmap`: GitHub-style day-grid keyed by `YYYY-MM-DD`
    with a low/high color ramp.
  - `SunburstChart`: radial hierarchical donut; recursive `children`
    arrays with optional `value` per node (interior nodes auto-sum).
  - `SankeyChart`: bipartite / multi-layer flow with bezier ribbons;
    `setNodes()` + `setLinks()` with `from` / `to` indices.
  - `MarimekkoChart`: variable-width stacked columns where column
    width is proportional to category total.
  - `VectorChart`: arrow-on-grid vector field with magnitude scaling
    and optional ramp coloring.
- **`Funnel::STYLE_PYRAMID`**: opt into a triangle-with-bands layout
  instead of the default descending-trapezoid look. Value still
  drives shape: band heights are value-proportional, widths follow
  the triangle's natural taper.
- **`Chart::svgToPng() / svgToJpeg() / svgToWebp()`**: three static
  methods that hand caller-supplied SVG bytes to the same plutovg +
  encoder pipeline used by `renderPng()` / `renderJpeg()` /
  `renderWebp()`. Lets callers stitch chart fragments (via
  `drawSvgFragment()`) into one SVG document and round-trip the
  whole thing back to raster without ImageMagick / `rsvg-convert` /
  pure-PHP rasterizers. `svgToJpeg($svg, int $q = 88, int $bgRgb =
  0xFFFFFF)` composites transparent regions under `$bgRgb` before
  JPEG encode (JPEG has no alpha); `svgToWebp($svg, int $q = 90,
  int $mode = WEBP_DRAWING)` honours the same mode as the instance-
  side encoder. Hard caps: 16 MB input cap; output dims capped at
  4096 px / 16 Mpx; embedded `data:image/` URIs and `<use>` elements
  rejected (plutosvg's data-URI loader bypasses the output-dim cap,
  and its `<use>` renderer's cycle detector doesn't count fan-out,
  so a nested `<g><use/>×10` tree can hit billion-laughs expansion).
  Text in caller-supplied SVG renders blank because plutovg has no text
  renderer; flatten `<text>` to `<path>` upstream.
- **`Chart::setWebpMode(int)`** with class constants `WEBP_DRAWING`
  (default; encoder preset tuned for vector-like content),
  `WEBP_PHOTO` (preset for photo input), `WEBP_LOSSLESS` (lossless
  encode), and `WEBP_FAST` (lower-effort encode for batch jobs).
  Same setter on `Symbol`. Default `WEBP_DRAWING` matches what chart
  content actually is and produces visibly tighter file sizes than
  the libwebp simple-API default this release also drops.
- **plutovg + plutosvg rasterizer**, vendored under `vendor/plutovg/`
  and `vendor/plutosvg/`. Builds with `PLUTOVG_BUILD_STATIC` +
  `PLUTOSVG_BUILD_STATIC` + `-fvisibility=hidden` so the library
  symbols stay internal to fastchart.so. The rasterizer has no text
  support of its own; fastchart flattens text at SVG-build time.
- **`Chart::setSvgTextMode(int)`** with class constants
  `SVG_TEXT_PATHS` (default; every `<text>` becomes a
  `<g><path d="…"/></g>` via FreeType outline decomposition, giving
  self-contained SVG that renders in any rasterizer) and `SVG_TEXT_NATIVE`
  (raw `<text>` elements, smaller files, requires consumer text
  support). Symbol gains the same setter.
- **`Chart::setJpegQuality(int)`** (1..100, default 88). Affects
  `renderJpeg()` and `renderToFile('*.jpg')`. Symbol mirrors.
- **Raster encoders** wired directly: PNG via libpng with pHYs DPI
  metadata; JPEG via libjpeg-turbo with `optimize_coding=TRUE`, 4:2:0
  subsampling, and density_unit metadata; WebP via libwebp's
  `WebPEncodeRGBA`. No libgd encoder path remains on the raster
  output path.
- **SVG output.** `Chart::renderSvg()` returns the full document;
  `Chart::drawSvgFragment()` returns a `<g class="fastchart">…</g>`
  group with no outer envelope for stitching multiple charts into one
  caller-managed SVG. `renderToFile()` routes `.svg` through the
  vector path. Same surface on Symbol.
- Internal render-target abstraction (`fastchart_target_t`) with two
  backends: GD-wrapping for the unchanged raster path and SVG-emitting
  via `smart_str`. The axis, text, and palette helpers operate on the
  abstraction; chart families thread the target down to the primitive
  layer. SVG primitives use native `<text>` (no path-embedded glyphs)
  with the font family resolved via FreeType. SVG output is DPI-
  invariant because vector strokes scale infinitely, so `setDpi()` no longer
  inflates the SVG viewport while the raster path retains DPI scaling.

### Fixed
- Layout reservation for 45° rotated X-axis labels accounted for only
  the right-end anchor's projection (`width * 0.707`), not the up-left
  extent of the rest of the rotated text. Long labels like "Jan 2025"
  ran off the bottom of the canvas in raster output too. Reservation
  now uses the full `width * 1.414` projection.
- Layout reservation for the rightmost X-axis tick label measured a
  fixed `"999999"` numeric probe, even when the caller set
  `setCategoryLabels()` with longer strings. The X-label measurement
  path now walks the supplied category labels and uses the widest,
  mirroring the existing Y-axis logic.
- Right margin without a secondary Y axis was bare `MARGIN_RIGHT_PAD`
  next to a full Y-axis label reservation on the left, which read as
  visibly off-center. Right margin now anchors at `left / 2` when both
  Y and X axes are present.
- `StockChart`: first and last candles straddled the Y-axis line and
  right edge because the time domain mapped `t_min` to exactly
  `plot.x0`. The time domain is now padded by half a bar-step on each
  end, matching the half-cell offset categorical X axes already use.
- `BubbleChart`: range computation didn't reserve headroom for the
  bubble radius, so the largest bubble could clip past `plot.y0` /
  `plot.x1` on data sets where the data extremum sat near a niced
  tick boundary. `xmin`/`xmax`/`ymin`/`ymax` now pad by 10% of the
  data span before nice-tick rounding.

### Changed

- **Build dependencies.** Drop `libgd-dev`. Add `libpng-dev`,
  `libjpeg-turbo-dev` (or `libjpeg-dev`), `libwebp-dev`, and
  `libfreetype-dev`. config.m4 probes all four via pkg-config.

### Followups landed (post-Phase 6)

- **libgd link removed.** Dead `gdImage*` branches stripped from
  every chart family body; `fastchart_text.c` swapped libgd's
  `gdImageStringFTEx(NULL, …)` measurement path for direct
  `FT_Set_Char_Size` + `FT_Load_Glyph` advance summation;
  `config.m4` drops the libgd probe entirely. `ldd modules/fastchart.so`
  shows only libfreetype, libpng, libjpeg, libwebp.
- **Effects on the SVG path.** `fastchart_effects.c`
  `gradient_filled_*` now emits `<linearGradient>` defs with stops
  at the chart's `gradient_from`/`_to`; `shadow_filled_*` emits an
  offset-duplicate shape with the shadow color before the main
  draw. (Hard-edged shadow rather than Gaussian-blurred, since plutosvg
  doesn't parse `<filter>`.) Wired into Bar and Pie families.
- **Background image / icon SVG emission.** `fastchart_target_image()`
  loads the source file, base64-encodes the bytes, and emits
  `<image href="data:image/png;base64,…" preserveAspectRatio="none">`.
  Source-image byte and dimension caps (8 MiB / 4096 px / 16 Mpx)
  enforced at render time; open_basedir re-checked. PNG and JPEG
  source files only; WebP/GIF/AVIF source files are silently
  skipped because plutosvg's data-URI loader handles only those two.
- **Pixel-tolerance test sweep.** 7 tests that scanned for exact
  RGB matches now use `fc_color_near()` which accepts any AA-blended
  version of the target color against white (alpha 0.3..1.0, ±4 RGB
  per channel). Plutovg's 1px stroke centerline lands at ~50%
  coverage; libgd produced exact-color centerlines.
- **Test EXTENSIONS.** 33 phpt files that round-trip raster output
  via `imagecreatefromstring()` + `imagecolorat()` for pixel
  inspection now declare `gd` in their `--EXTENSIONS--` block, so
  they SKIP cleanly when ext/gd isn't loaded rather than fatal.

### Followups landed (security, leak-clean, optional codecs)

- **Security: open_basedir TOCTOU eliminated in source-image loading.**
  `setBackgroundImage` / `addIconAt` previously sniffed dimensions via
  direct `fopen()`, then stat()-ed, then opened the path through the
  PHP stream layer with `STREAM_DISABLE_OPEN_BASEDIR`. A basedir-
  inside symlink whose target was swapped to outside basedir would
  resolve at the bypass-flagged final open. Collapsed to one
  `php_stream_open_wrapper` without `STREAM_DISABLE_OPEN_BASEDIR`; the
  stream wrapper enforces `open_basedir` natively, no separate check
  to race with. Single open also reads up to `FC_IMAGE_MAX_BYTES + 1`
  so a file at the cap passes while a file over the cap is rejected.
- **FT_Library is now process-shared.** Glyph-path emitter, font-
  family resolver, and text-bbox measurer share one lazily-initialized
  handle; `fastchart_ft_library_shutdown()` releases it at MSHUTDOWN.
  Drops a 2264-byte-per-render LSan-reported leak and removes the
  per-call `FT_Init_FreeType` / `FT_Done_FreeType` overhead on the
  raster path.
- **Optional codec libs.** `libpng` / `libjpeg-turbo` / `libwebp` are
  now probed independently by `config.m4`, and each missing lib turns
  the matching `renderXxx()` into a clear "format not compiled in"
  Error at call time. FreeType remains mandatory (text rendering
  depends on it). SVG output stays available regardless of which
  raster codecs are linked in.
- **phpinfo() lib version table.** Per-library version rows for
  FreeType, libpng, libjpeg-turbo, libwebp, plutovg, plutosvg.
  Missing optional libs show `(not compiled in)` so packagers can
  audit a build.
- **AreaChart honours `setGradientFill()`.** Both stacked and non-
  stacked fill paths now route through
  `fastchart_target_gradient_polygon` when a gradient is configured.
  Public docs previously claimed support but `AreaChart`'s polygon
  emit only ever used the solid series color.
- **SVG_TEXT_NATIVE sanitizes XML-invalid bytes.** `fc_svg_escape`
  was escaping only the five XML metacharacters; user-supplied
  titles or labels containing C0 control bytes survived into the
  `<text>` content and made `xmllint` / any conforming parser reject
  the document. Bytes outside TAB / LF / CR / 0x20+ now emit U+FFFD.
- **CI runs with explicit LSan leak detection.** `ASAN_OPTIONS`
  pins `detect_leaks=1`; `.github/lsan-suppressions.txt` covers
  ext/gd's MINIT-time persistent allocations (intentional, not bugs)
  and nothing else. A "Render-only leak smoke" CI step exercises
  fastchart without ext/gd loaded; any `LeakSanitizer` output is a
  fastchart regression and fails the job. The post-test grep also
  flags `Tests leaked: [1-9]` so a leak-only failure can't slip
  past via the existing `Tests failed: [1-9]` guard.
- **README perf section.** Re-flowed to a single 1920×1080 resolution
  with one column each for SVG / PNG / WebP / JPG. SVG sits in the
  single-digit-ms range across families; PNG and JPG land in 60–85
  ms; WebP is the slowest encoder at 90–125 ms. Bench script
  consolidated to one `FC_BENCH_ITERS` knob.
- **v1 gallery (`docs/v1-gallery.html`)**: 4-up SVG / PNG / JPG /
  WebP layout, responsive at 720 / 1400 px breakpoints.
- **Build / CI deps cleaned.** Drop `libgd-dev` from the linux + macOS
  CI jobs (fastchart no longer links it; the ASAN job keeps it for
  the ext/gd built into the sanitized PHP). `scripts/pie-smoke.sh`
  rewritten for v1.0: drops the removed `draw(\GdImage)` reference,
  asserts PNG / JPEG / WebP / SVG output via magic-byte checks.

### Removed (1.0.0 cleanup tail)

- Dead `renderGif()` / `renderAvif()` `ZEND_METHOD` bodies on `Chart`
  and `Symbol`. Never registered in the arginfo method tables, so
  PHP-land calls hit the engine's standard "undefined method" error
  anyway, so the bodies were unreachable.
- `fastchart_gd_image_ce` NULL global and its extern declaration in
  `php_fastchart.h`. No code referenced it after the libgd link was
  removed.
- Stale `composer.json` description claiming charts are "drawn onto
  ext/gd `\GdImage` canvases via libgd".
- Stale `draw(\GdImage)` / `renderAvif` references in
  `fastchart.stub.php` docblocks.
- `tests/028_show_values.php` orphan helper. `fc_color_near()` is
  defined inline in every consumer `.phpt` now.

### Result

101 / 101 phpt tests pass with ext/gd loaded. CI runs under ASan with
`detect_leaks=1` and zero fastchart-side leaks; the ext/gd MINIT
persistent allocations are filtered via a tight suppressions file.
Tests added in this followup wave: 132 (open_basedir TOCTOU), 133
(XML control-byte sanitizer), 134 (MINFO + optional-libs surface),
135 (AreaChart gradient).

### Followups landed (review-pass mediums + ZTS hardening)

- **UTF-8 sanitizer for SVG_TEXT_NATIVE.** The first sanitizer pass
  handled only single-byte C0 controls; bytes 0x80+ passed through
  verbatim. A lone continuation byte, a truncated 2/3/4-byte
  sequence, a UTF-8-encoded surrogate (`ED A0 80`), an overlong
  encoding (`C0 AF`), or any 5+-byte start (0xF8+) survived into
  `<text>` content and made xmllint reject the document. The
  hardened escaper decodes each multi-byte sequence and replaces
  ill-formed runs with U+FFFD; lone start bytes resync byte-by-byte
  rather than skipping the declared length of garbage. Valid
  multi-byte UTF-8 (2/3/4-byte, BMP + SMP) round-trips untouched.
- **FT_Face LRU cache.** FT_Library was already shared (round 2);
  FT_Face creation was still per-call. Each `FT_New_Face` parses
  the whole font file (tables, charmaps, glyph index) and
  dominated per-label cost on dense labels. New 4-slot LRU cache
  keyed by `font_path` skips `FT_New_Face` on a hit; `FT_Set_Char_-
  Size` still runs every call (cheap).
- **ZTS-safe FT state via TSRM module globals.** FT_Library + face
  cache are now per-thread under ZTS (`ZEND_DECLARE_MODULE_GLOBALS`,
  `PHP_GSHUTDOWN` for per-thread teardown). NTS unchanged. Closes
  the last cross-thread shared-state race surface.
- **Interned default_font_path.** `fastchart_default_font_path` was
  a refcounted persistent zend_string; per-chart `zend_string_copy`
  on it called the non-atomic `GC_ADDREF`. Under ZTS two threads
  constructing charts concurrently raced on the refcount. Now
  interned via `zend_string_init_interned(..., permanent=1)`, so
  copy returns the same pointer without touching the refcount.
- **AreaChart gradient honors `setFillOpacity()`.** The gradient
  emitter forced opaque stops; non-stacked overlay layers with
  gradient on lost the translucency that solid-fill overlays got
  from `setAreaAlpha`. Alpha now composes into the high byte of
  the gradient stops; legacy callers (Bar / Pie passing bare
  24-bit RGB) still get opaque stops via a default-to-0xFF
  fallback in `fc_svg_emit_gradient_def`.
- **Source-image S_ISREG defense-in-depth.** The single-open
  source-image loader added in the open_basedir fix relied on the
  MIME sniff to reject non-regular inodes. `php_stream_stat()` +
  `S_ISREG` after open now rejects directories, FIFOs, /proc
  entries up-front; stream wrappers without a real stat backend
  (http, php://memory) fall through to the MIME gate.
- **MINFO row labels.** `libjpeg-turbo => libjpeg-turbo 2.1.2`
  reduced to `libjpeg => 2.1.2 (turbo)`; the value carries just the
  version with a flavour suffix, matching ext/gd's "libJPEG
  Version" idiom.
- **PLUTOVG_VERSION_STRING / PLUTOSVG_VERSION_STRING.** Dropped
  local `FC_VER_STR2` / `FC_XSTR_VER` stringification macros that
  reinvented what the vendored headers already export.

Tests added: 136 (S_ISREG rejection of non-regular inputs), 137
(AreaChart gradient alpha). Test 133 extended with malformed-UTF-8
probes (lone continuation, truncated 2/3-byte, surrogate, overlong,
above-U+10FFFF, valid round-trip). 103 / 103 phpts pass.

### Followups landed (post-1.0 draft audit rounds)

After the first 1.0.0 draft of CHANGELOG was written, five audit
rounds against the new SVG and chart-family surface produced the
following fixes. None of these are user-visible API changes; they
harden behaviour the 1.0.0 surface already exposed.

- **WebP encoder ~2× faster on chart content.** Switched from
  libwebp's `WebPEncodeRGBA` simple API to the advanced API with
  `WebPConfigPreset(WEBP_PRESET_DRAWING)`, `method=2`, and
  `thread_level=1`. Default `setWebpMode()` is `WEBP_DRAWING`;
  callers who actually encode photographic content can opt into
  `WEBP_PHOTO`, lossless via `WEBP_LOSSLESS`, or low-effort
  batches via `WEBP_FAST`.
- **`renderToFile('*.jpg')` now honours `setJpegQuality()`.** The
  default `$quality` argument was 90 and the validation rejected 0,
  which made the "fall back to instance setting" path unreachable.
  Default is now 0 (sentinel for "use per-format default"); JPEG
  promotes 0 to `self->jpeg_quality`, WebP promotes 0 to 90.
  Explicit `[1, 100]` still validated, OOB still rejected. Same
  shape on `Symbol::renderToFile`.
- **`clone $chart` deep-copies `config`.** Previously the lifecycle
  clone `Z_TRY_ADDREF`'d the config zval, so both clones shared the
  same HashTable. Setters like `addTextAnnotation`,
  `addOverlaySeries`, `addHorizontalLine`, `addVerticalLine` then
  aborted the process (Zend hash assertion, exit=134) on the first
  clone-side mutation. Lifecycle clone now recursively deep-copies
  every nested array in `config`, so a clone-then-append on a chart
  that already had annotations/overlays works regardless of how
  deep the config tree goes.
- **`svgToPng/Jpeg/Webp()` rejects DoS-amplifying inputs.** SVGs
  carrying `data:image/...` data URIs bypass the output-dim cap
  (plutosvg's loader decodes the embedded raster inline before our
  cap check sees the rasterized dims). SVGs carrying `<use>`
  elements can hit billion-laughs-style fan-out because plutosvg's
  cycle detector checks ancestor pointers but not source-tag count.
  Both are rejected with `\ValueError` at the entry point.
- **Atomic mutation on setters that take collections.** Line / Area
  / Bar `setSeries`, Surface / Contour `setGrid`, and Sunburst
  `setHierarchy` now parse into a local temp first and swap into
  `self` only on success. Strict-mode failures and depth-cap
  rejections no longer leave the chart with a partial replacement
  and the original collection released.
- **`SunburstChart`**: depth capped at `FASTCHART_SUNBURST_MAX_DEPTH=32`.
  Unbounded recursion in `setHierarchy` was a stack-exhaustion
  vector with adversarial input.
- **`BoxPlot::setBoxes`** silently drops entries that violate
  `min ≤ q1 ≤ median ≤ q3 ≤ max`. Pre-fix, an unordered five-number
  summary produced negative-height SVG rects.
- **`SankeyChart`**: `setNodes` now clears the previously-parsed
  link table; stale `from`/`to` indices into a longer node array
  could index past the new node count.
- **`VectorChart`**: rejects vectors whose magnitude is non-finite
  (NaN / ±inf) before float-to-int cast UB.
- **PNG dimension field UB**. Background-image PNG dimensions
  parsed via signed shift, which is undefined for the high bit.
  Parsed via `uint32_t` now and rejected when above `INT_MAX`.
- **`GanttChart`**: dependency narrowing; `zend_long` bounded into
  `[0, INT_MAX]` before the `(int)` cast.
- **`CalendarHeatmap`**: per-month day validation with leap-year
  handling. Bad ISO dates (`2026-02-30`) are rejected at setter
  time instead of being parsed into garbage offsets.
- **README + spec polish.** PHP-side docblocks for the SVG-to-raster
  entry points spell out the input-size cap, output-dim cap, and
  rejected-construct list. `docs/specs/svg-to-raster.md` matches
  the implementation (parameter signatures, dimension caps,
  embedded-image and `<use>` rejection notes).

Tests added in this wave: 138 (Funnel pyramid), 139–145 (one per
new chart family), 146 (Sankey/Sunburst/Vector/Bullet fresh-eyes
fixes), 147 (PNG dim UB / Gantt narrowing / ISO date), 148 (WebP
modes), 149 (svgToPng/Jpeg/Webp round-trip), 150 (data:image URI
rejection, atomic setSeries, BoxPlot monotonicity), 151 (Sunburst
atomic, `<use>` rejection), 152 (clone deep-copy + renderToFile
JPEG quality). 118 / 118 phpts pass.

## [0.2.0] - 2026-05-09

### Added
- **Symbol family.** Two-class symbology hierarchy parallel to `Chart`:
  `FastChart\Code128` (1D barcode, ISO/IEC 15417) and
  `FastChart\QrCode` (2D matrix code, ISO/IEC 18004). Render-only API
  (`renderPng()`, `renderJpeg()`, `renderWebp()`, `renderGif()`,
  `renderAvif()`, `renderToFile()`); Symbol classes do not accept a
  caller-supplied `\GdImage`. `Code128` auto-switches between subsets
  A/B/C with an odd-tail-to-C optimisation; mod-103 checksum is
  appended automatically; `setShowText(true)` renders the human-
  readable payload below the bars. `QrCode` ships with all four ECC
  levels (`ECC_L`/`M`/`Q`/`H`) and versions 1..40 via the vendored
  nayuki QR encoder under `vendor/qrcodegen/`. Both classes honour
  `setSize()`, `setQuietZone()`, `setForeground()`, `setBackground()`,
  `setTransparentBackground()`, and `setDpi()` (with PNG/JPEG metadata
  written via `gdImageSetResolution`).

### Fixed
- `StockChart::setOhlcv()` now clears overlay (Bollinger / SAR) and
  indicator-pane buffers when the new candle count is shorter than
  the previous one. Previously the overlay's `n` field kept the old
  length and the renderer walked off the end of the new candle
  array, a use-after-realloc OOB read on the candle pointer.
- Setters that accept paths (`setFont`, `setBackgroundImage`,
  `addIconAt`) now throw an explicit `Error` before
  `RETURN_THROWS` when `php_check_open_basedir` blocks the path.
  `php_check_open_basedir` only emits `E_WARNING` and does not set
  `EG(exception)`, so `RETURN_THROWS` asserted under a debug PHP
  build.
- `QrCode::setQuietZone()` rejects quiet zones above 256 modules
  with a `ValueError` instead of silently clamping.

### Changed
- `composer.json` license expression is now
  `(BSD-3-Clause AND MIT)`. fastchart's own code is unchanged
  BSD-3-Clause; the composite expression declares the MIT-licensed
  nayuki QR encoder vendored under `vendor/qrcodegen/`.

## [0.1.1] - 2026-05-06

### Fixed
- Module load order: declare `ZEND_MOD_REQUIRED("gd")` on the module
  entry so the engine reorders MINIT regardless of `php.ini` / conf.d /
  `-d extension=` order. Previously, configurations that loaded
  `fastchart` before `gd` (notably `docker-php-ext-enable`'s
  alphabetical `conf.d/*.ini`) failed startup with "GdImage class not
  found." `PHP_ADD_EXTENSION_DEP` in `config.m4` is build-system-only
  and does not affect runtime ordering.

### Added
- `scripts/pie-smoke.sh`: PIE install + functional smoke test that
  runs against `php:8.x-cli` with `libgd-dev` and `ext/gd` provisioned
  in the container. Wired into `.release-config` as `smoke_test`.

## [0.1.0] - 2026-05-06

### Added
- Initial public release of fastchart.

[Unreleased]: https://github.com/iliaal/fastchart/compare/1.9.4...HEAD
[1.9.4]: https://github.com/iliaal/fastchart/releases/tag/1.9.4
[1.9.3]: https://github.com/iliaal/fastchart/releases/tag/1.9.3
[1.9.2]: https://github.com/iliaal/fastchart/releases/tag/1.9.2
[1.9.1]: https://github.com/iliaal/fastchart/releases/tag/1.9.1
[1.9.0]: https://github.com/iliaal/fastchart/releases/tag/1.9.0
[1.8.1]: https://github.com/iliaal/fastchart/releases/tag/1.8.1
[1.8.0]: https://github.com/iliaal/fastchart/releases/tag/1.8.0
[1.7.4]: https://github.com/iliaal/fastchart/releases/tag/1.7.4
[1.7.3]: https://github.com/iliaal/fastchart/releases/tag/1.7.3
[1.7.2]: https://github.com/iliaal/fastchart/releases/tag/1.7.2
[1.7.1]: https://github.com/iliaal/fastchart/releases/tag/1.7.1
[1.4.0]: https://github.com/iliaal/fastchart/releases/tag/1.4.0
[1.3.0]: https://github.com/iliaal/fastchart/releases/tag/1.3.0
[1.2.0]: https://github.com/iliaal/fastchart/releases/tag/1.2.0
[1.1.6]: https://github.com/iliaal/fastchart/releases/tag/1.1.6
[1.1.5]: https://github.com/iliaal/fastchart/releases/tag/1.1.5
[1.1.1]: https://github.com/iliaal/fastchart/releases/tag/1.1.1
[1.1.0]: https://github.com/iliaal/fastchart/releases/tag/1.1.0
[1.0.2]: https://github.com/iliaal/fastchart/releases/tag/1.0.2
[1.0.1]: https://github.com/iliaal/fastchart/releases/tag/1.0.1
[1.0.0]: https://github.com/iliaal/fastchart/releases/tag/1.0.0
[0.2.0]: https://github.com/iliaal/fastchart/releases/tag/0.2.0
[0.1.1]: https://github.com/iliaal/fastchart/releases/tag/0.1.1
[0.1.0]: https://github.com/iliaal/fastchart/releases/tag/0.1.0
