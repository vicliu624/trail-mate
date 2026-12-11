# TMAP raster storage integration

Each map contains either raw native pixels or independent lossless LZ4 raster
blocks. Multiple maps on a card may use different modes. The shared source
returns decoded RGB565/RGBA pixels, so rendering and decoded tile caching are
independent of storage mode. Raw is the default producer mode and consumer
preference. `TmapMapTileSource(storage, preferred)` can prefer LZ4 instead.

Linux packaged-map rendering preserves a selected Terrain layer while using an
installed OSM level when Terrain does not contain the current zoom. Zooming back
into Terrain coverage restores Terrain automatically. This chooses an available
level at the same display zoom; missing or corrupt tiles inside a supported
Terrain zoom remain coverage/read errors instead of being hidden by a fallback.

The producer plan and Make TMAP layer page expose the file-wide mode. Native
pixel length is still the lookup/output capacity, never the encoded input size.
Compressed input uses one worker-owned PSRAM-capable allocation, created only
when required and released on reset. Its maximum is 263188 bytes; pixel output
is separately bounded to 262144 bytes. There is no large task-stack buffer.

The catalog preserves existing specificity/revision priority. Only packages with
the same logical ID, series, revision, content-generation ID, coverage, layer
masks and capabilities are equivalent variants. Among those variants it retains
the requested storage mode, independently of enumeration/path order. A different
revision or content generation never wins just because of storage preference.
One retained variant serves pixels and annotations. Search deduplicates retained
results by stable POI ID as before.

An unsupported codec/feature is skipped while scanning a card and reported in
the package log; invalid/corrupt supported files remain errors. Existing firmware
predates this skip behavior. Do not promise that an old binary can use a mixed
card: update to the new consumer first, even for a raw-only decoder build.

## Reproducible dependency ownership

CMake and both PlatformIO manifests consume the published TMAP 0.3.0 release
at commit `967a3feb91f19563d35f24251eb9862c6dde779f`. CMake authenticates the
release source archive using SHA-256. No local SDK patch or sibling checkout is
required. Development tests may explicitly use CMake's FetchContent source
override. SDK source changes belong in the independent tmap repository.

SDK tests and cross-language fixtures cover pixel parity; consumer tests cover
same-card mode preference, version priority, Busy and allocation failure. A
decoder-disabled build verifies raw-only operation beside compressed maps.
These checks do not establish a particular device's latency or compression ratio.
