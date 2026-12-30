/**
 * JavaScript facade for the direct notshapely C++/WASM bindings.
 *
 * The facade keeps each geometry in an Embind object.  Constructors and
 * operations cross into WASM once, while child geometries are C++ path views
 * and therefore keep sharing the original Feature/collection tree.
 */
import createNotshapely from "./notshapely.mjs";
import { bindings } from "./bindings.mjs";

// Named imports belong to the first successfully initialized instance.
const namedRuntime = {};
const named = bindings(namedRuntime);
export const {
  Geometry, Point, MultiPoint, LineString, LinearRing, MultiLineString,
  Polygon, MultiPolygon, GeometryCollection, Feature, FeatureCollection,
  Flatbush, STRtree, RBush,
} = named;

export async function create(options = {}) {
  const module = await createNotshapely(options);
  const first = !namedRuntime.Geometry;
  if (first) {
    for (const key of ["Geometry", "Flatbush", "STRtree", "RBush"])
      namedRuntime[key] = module[key];
  }
  const { unbox, ...classes } = first ? named : bindings(module);
  const { Geometry, Flatbush, RBush } = classes;
  const api = {
    module,
    RawGeometry: module.Geometry,
    ...classes,
    box: (xmin, ymin, xmax, ymax, ccw = true) => Geometry._wrap(module.box(xmin, ymin, xmax, ymax, ccw)),
    fromJSON: Geometry.fromJSON,
    fromWKT: Geometry.fromWKT,
    fromWKB: Geometry.fromWKB,
    fromPolyline: Geometry.fromPolyline,
    area: g => g.area,
    length: g => g.length,
    bounds: g => g.bounds,
    centroid: g => g.centroid,
    convexHull: g => g.convex_hull,
    envelope: g => g.envelope,
    distance: (a, b) => a.distance(b),
    intersects: (a, b) => a.intersects(b),
    contains: (a, b) => a.contains(b),
    within: (a, b) => a.within(b),
    union: (a, b) => a.union(b),
    intersection: (a, b) => a.intersection(b),
    difference: (a, b) => a.difference(b),
    symmetricDifference: (a, b) => a.symmetricDifference(b),
    buffer: (g, d, options) => g.buffer(d, options),
    simplify: (g, t, preserve = true) => g.simplify(t, preserve),
    segmentize: (g, d) => g.segmentize(d),
    lineInterpolatePoint: (g, d, normalized = false) => g.lineInterpolatePoint(d, normalized),
    lineLocatePoint: (g, p, normalized = false) => g.lineLocatePoint(p, normalized),
    offsetCurve: (g, d, quadSegs = 8, joinStyle = "round", mitreLimit = 5) =>
      g.offsetCurve(d, quadSegs, joinStyle, mitreLimit),
    polygonize: values => Geometry._wrap(module.polygonize(values.map(unbox))),
    extras: {
      Flatbush,
      RBush,
      lla2ecef: (lon, lat, alt) => Array.from(module.lla2ecef(lon, lat, alt)),
      ecef2lla: (x, y, z) => Array.from(module.ecef2lla(x, y, z)),
      lla2ecefRows: rows => module.lla2ecefRows(rows),
      ecef2llaRows: rows => module.ecef2llaRows(rows),
      wgs84ToGcj02: rows => module.wgs84ToGcj02Rows(rows),
      gcj02ToWgs84: rows => module.gcj02ToWgs84Rows(rows),
      lla2enuCheap: (rows, anchor = null) => module.lla2enuCheapRows(rows, anchor),
      enu2llaCheap: (rows, anchor) => module.enu2llaCheapRows(rows, anchor),
      convexHullIndexes: (points, options = {}) => Array.from(module.convexHullIndexes(points, options.includeColinear ?? false, options.orderOnly ?? false)),
      concaveHullIndexes: (points, options = {}) => Array.from(module.concaveHullIndexes(points, options.concavity ?? 2, options.lengthThreshold ?? 0, options.isWGS84 ?? false)),
      densifyPolyline: (points, maxGap) => module.densifyPolyline(points, maxGap),
    },
  };
  return Object.freeze(api);
}

export default create;
