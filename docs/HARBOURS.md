# Harbours

A harbour is one GeoJSON file: a map with longitude and latitude. It can be drawn by hand or
exported from OpenStreetMap (for example overpass-turbo, *Export > GeoJSON*), with a few MariSim
properties added.

The built-in one, [`harbours/demo/harbour.geojson`](../harbours/demo/harbour.geojson), is
**fictional** and placed in the open South Atlantic so that nobody takes it for a real port.

**Using your own:** the game can't choose a harbour yet. The harbour scene always loads the demo
file, set by `HARBOUR` at the top of `scenes/harbour_slice.gd`. The autopilot there expects a berth
named `berth 1`, a route named `sea trial`, and bollards near the berth.

## Features on the map

MariSim reads the kind from the `marisim:kind` property or, without one, from the usual
OpenStreetMap tags. Features of any other kind are ignored.

| Kind | Geometry | OpenStreetMap tags | Effect |
| --- | --- | --- | --- |
| `land` | Polygon | `natural=coastline` (closed), `place=island` or `islet`, any `landuse` | Solid |
| `quay` | Polygon or line | `man_made=quay`, `pier` | Solid, reflects waves. Ships lie on rubber fenders. |
| `breakwater` | Polygon or line | `man_made=breakwater`, `groyne` | Rubble: absorbs most wave energy |
| `beach` | Polygon | `natural=beach` | Sand: absorbs waves, with surf. The seabed slopes down from it. |
| `rock` | Polygon | `natural=bare_rock`, `reef` | Solid, partly reflects |
| `basin` | Polygon | | Dredged water |
| `bollard` | Point | | Mooring point |
| `berth` | Line along the quay face | | Where a ship lies |
| `route` | Line | | Waypoints for the autopilot, out and back to a berth |

"Absorbs" and "reflects" apply to waves made by ships. Wind waves only
[flatten in shallow water](trackers/known-problems.md#ship-and-water-disagree-in-shallow-water).

## Properties of a feature

| Property | On | Meaning | Default |
| --- | --- | --- | --- |
| `name` | bollard, berth, route | Its name | Numbered |
| `height` | solids, bollard | Metres above the water | 2.5 (beach 1.0) |
| `width` | quay or breakwater drawn as a line | Metres | 8 (breakwater 12) |
| `depth` | basin | Metres | The open-water depth |
| `slope_run`, `slope_depth` | beach | The seabed reaches this depth after this run, m. The first beach's values apply to all. | 40, 5 |
| `side` | berth | Which side lies alongside: `port` or `starboard` | `port` |

## Properties of the whole file

| Property | Meaning | Default |
| --- | --- | --- |
| `name`, `attribution` | Name, and credit for the map data | |
| `marisim:depth` | Depth outside basins and beaches, m | 15 |
| `marisim:cell` | Size of a map cell, m. 1 to 2 suits a harbour. | 1 |
| `marisim:origin` | `[longitude, latitude]` used as the centre of the projection | First coordinate |

## Using real map data

- OpenStreetMap data is © OpenStreetMap contributors, under the ODbL. Fill in `attribution` and
  credit them wherever the harbour is shared.
- OpenStreetMap coastlines are open lines with land on the left. MariSim needs closed shapes, so use
  the OSM land polygons dataset clipped to your area, or close them by hand.
- Depths have to be entered from charts, as basins. The free worldwide GEBCO grid is too coarse for a
  harbour, at about 450 m.
- No real port has been tried yet.
