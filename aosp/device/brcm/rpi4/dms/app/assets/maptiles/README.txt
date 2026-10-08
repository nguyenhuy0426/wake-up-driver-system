Offline map package
===================

The current image uses the network tile source only. It deliberately does not
fall back to this directory yet because no raster dataset is bundled. Put
raster tiles here as:

  maptiles/{z}/{x}/{y}.png

After a real regional dataset is packaged, set OFFLINE_TILES_AVAILABLE=true in
assets/map.html to enable automatic fallback after repeated network tile errors.

For a car head unit, the preferred production options are:

1. Ship a bounded regional raster package generated from OpenStreetMap data.
   It works without a route, DNS, SIM, or Wi-Fi. Keep attribution and obey the
   tile/data licence; do not bulk-download the public OSM tile server.
2. Run a local tile server on the Raspberry Pi and point the WebView to
   http://127.0.0.1:PORT/{z}/{x}/{y}.png. This keeps the APK small and allows
   replacing regional data without rebuilding Android, but needs a service and
   storage on the vehicle.
3. Keep the current HTTPS OSM tiles for prototypes and diagnostics only. It
   is the smallest image but cannot be treated as an offline navigation system.

Vector maps (MapLibre/Mapsforge) are a later option when route search, labels,
and map updates justify their larger native dependency. Google Maps requires
its own licensed SDK/API key and is not a drop-in AOSP offline solution.
