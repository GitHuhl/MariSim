# Harbours

A harbour is a GeoJSON file (WGS84 longitude/latitude, `FeatureCollection`), so a real port can
come straight from an OpenStreetMap export (e.g. overpass-turbo → Export → GeoJSON) with a few
MariSim properties added. `HarbourData.load_file()` (`assets/harbour/harbour_data.gd`) reads it
into a `WakeObstacles` field (ship waves, wave particles, contact physics) plus the berths,
bollards and routes the harbour work needs. The built-in example is
`harbours/demo/harbour.geojson` — a **fictional** port (placed in the open South Atlantic so it
can't be mistaken for a real one).

Data from OpenStreetMap is © OpenStreetMap contributors, ODbL: keep the `attribution` property
and credit it wherever the harbour is distributed.

## Features

The kind comes from `marisim:kind` or, failing that, from the usual OSM tags:

| Kind | Geometry | OSM tags | Effect |
| --- | --- | --- | --- |
| `land` | Polygon | `natural=coastline` (closed), `place=island`/`islet`, `landuse=*` | solid (rock) |
| `quay` | Polygon, or LineString buffered by `width` (m, default 8) | `man_made=quay`, `pier` | solid; reflects waves; ships lie on rubber fenders |
| `breakwater` | Polygon or LineString (`width`, default 12) | `man_made=breakwater`, `groyne` | rubble: absorbs most wave energy |
| `beach` | Polygon | `natural=beach` | sand: absorbs waves, surf; the seabed shoals over `slope_run` m to `slope_depth` m |
| `rock` | Polygon | `natural=bare_rock`, `reef` | solid; partly reflects |
| `basin` | Polygon | — | dredged water: `depth` (m) |
| `bollard` | Point | — | mooring point (`name`, `height` above water) |
| `berth` | LineString, 2 points along the quay face | — | `name`, `side` = `port`/`starboard` alongside |
| `route` | LineString | — | `name`: pilot waypoints out and back to a berth |

Solids take `height` (m above the water). Collection `properties`: `name`, `attribution`,
`marisim:depth` (open-water depth, m), `marisim:cell` (raster size, m; 1–2 m suits harbours),
`marisim:origin` (`[lon, lat]` projection reference).

Coastlines: OSM's `natural=coastline` ways are open lines (land on the left); use closed rings or
land polygons (e.g. the OSM land polygons dataset, clipped to the area). Bathymetry beyond basins
and beaches is the open depth; GEBCO grids are too coarse (~450 m) for harbours, so depths come
from charts (`seamark:depth` or dredged basin depths) for now.
