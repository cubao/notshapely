/**
 * JavaScript facade for the direct notshapely C++/WASM bindings.
 *
 * The facade keeps each geometry in an Embind object.  Constructors and
 * operations cross into WASM once, while child geometries are C++ path views
 * and therefore keep sharing the original Feature/collection tree.
 */
import createNotshapely from "./notshapely.mjs";

const json = value => JSON.stringify(value, (_key, item) => {
  if (item instanceof Geometry) return item.toGeoJSON();
  return item;
});
const unbox = value => value instanceof Geometry ? value._core : value;
const coordinateValue = value => value instanceof Geometry ? value.toGeoJSON() : value;
const deepCoordinates = value => ArrayBuffer.isView(value) ? Array.from(value, deepCoordinates)
  : Array.isArray(value) ? value.map(deepCoordinates)
    : value instanceof Geometry ? value.coordinates : value;
const closeRing = value => {
  const ring = deepCoordinates(value);
  if (!ring.length) return ring;
  const first = ring[0];
  const last = ring[ring.length - 1];
  if (Array.isArray(first) && Array.isArray(last)
      && (first.length !== last.length || first.some((x, i) => x !== last[i])))
    return [...ring, [...first]];
  return ring;
};

function geometryJSON(type, coordinates) {
  return json({ type, coordinates: coordinateValue(coordinates) });
}

export class Geometry {
  constructor(core) {
    if (core instanceof Geometry) { this._core = core._core.copy(); return; }
    if (typeof core === "string") { this._core = RawGeometry.fromJSON(core); return; }
    if (core && typeof core === "object" && !core.$$ && RawGeometry) { this._core = RawGeometry.fromJSON(json(core)); return; }
    if (!core) throw new TypeError("A WASM geometry handle is required");
    this._core = core;
  }
  static _wrap(core) { return core == null ? null : new Geometry(core); }
  static fromJSON(value) {
    return new Geometry(RawGeometry.fromJSON(typeof value === "string" ? value : json(value)));
  }
  static fromWKT(value) { return new Geometry(RawGeometry.fromWKT(value)); }
  static fromWKB(value) { return new Geometry(RawGeometry.fromWKB(value)); }
  static fromPolyline(value, precision = 5, thirdDimension = false) {
    return new Geometry(RawGeometry.fromPolyline(value, precision, thirdDimension ? precision : -1));
  }
  copy() { return Geometry._wrap(this._core.copy()); }
  get type() { return this._core.type(); }
  get geom_type() { return this._core.type(); }
  get is_empty() { return this._core.isEmpty(); }
  get isEmpty() { return this._core.isEmpty(); }
  get is_feature() { return this._core.isFeature(); }
  get isFeature() { return this._core.isFeature(); }
  get is_collection() { return this._core.isCollection(); }
  get isCollection() { return this._core.isCollection(); }
  get area() { return this._core.area(); }
  get length() { return this._core.length(); }
  get bounds() { return Array.from(this._core.bounds()); }
  get centroid() { return Geometry._wrap(this._core.centroid()); }
  get convex_hull() { return Geometry._wrap(this._core.convexHull()); }
  get convexHull() { return this.convex_hull; }
  get envelope() { return Geometry._wrap(this._core.envelope()); }
  get boundary() { return Geometry._wrap(this._core.boundary()); }
  get oriented_envelope() { return this.minimum_rotated_rectangle(); }
  get orientedEnvelope() { return this.oriented_envelope; }
  get x() { return this._core.x(); }
  get y() { return this._core.y(); }
  get z() { return this._core.z(); }
  get has_z() { return this._core.hasZ(); }
  get hasZ() { return this._core.hasZ(); }
  get coordinate_dimension() { return this._core.coordinateDimension(); }
  get coordinateDimension() { return this._core.coordinateDimension(); }
  get dimensions() { return this._core.dimensions(); }
  get type_id() { return this._core.typeId(); }
  get typeId() { return this._core.typeId(); }
  get num_coordinates() { return this._core.numCoordinates(); }
  get numCoordinates() { return this._core.numCoordinates(); }
  get num_geometries() { return this._core.numGeometries(); }
  get numGeometries() { return this._core.numGeometries(); }
  get num_points() { return this._core.numPoints(); }
  get numPoints() { return this._core.numPoints(); }
  get num_interior_rings() { return this._core.numInteriorRings(); }
  get numInteriorRings() { return this._core.numInteriorRings(); }
  get is_valid() { return this._core.isValid(); }
  get isValid() { return this._core.isValid(); }
  get is_simple() { return this._core.isSimple(); }
  get isSimple() { return this._core.isSimple(); }
  get is_closed() { return this._core.isClosed(); }
  get isClosed() { return this._core.isClosed(); }
  get is_ccw() { return this._core.isCCW(); }
  get isCCW() { return this._core.isCCW(); }
  get is_ring() { return this._core.isRing(); }
  get isRing() { return this._core.isRing(); }
  get coordinates() { return this._core.coordinates(); }
  get coords() { return this.coordinates; }
  get geoms() {
    const n = this._core.numGeometries();
    return Array.from({ length: n }, (_, i) => Geometry._wrap(this._core.child(i)));
  }
  get exterior() { return Geometry._wrap(this._core.exterior()); }
  get interiors() {
    const n = this._core.numInteriorRings();
    return Array.from({ length: n }, (_, i) => Geometry._wrap(this._core.interior(i)));
  }
  get geometry() { return Geometry._wrap(this._core.geometry()); }
  point_on_surface() { return Geometry._wrap(this._core.pointOnSurface()); }
  pointOnSurface() { return this.point_on_surface(); }
  representative_point() { return Geometry._wrap(this._core.representativePoint()); }
  representativePoint() { return this.representative_point(); }
  point(index) { return Geometry._wrap(this._core.point(index)); }
  extract_unique_points() { return Geometry._wrap(this._core.extractUniquePoints()); }
  extractUniquePoints() { return this.extract_unique_points(); }
  get properties() { return this._core.properties(); }
  get id() { return this._core.id(); }
  property(key) { return this._core.property(key); }
  setProperty(key, value) { this._core.setProperty(key, value); return this; }
  setProperties(value) { this._core.setProperties(value); return this; }
  setId(value) { this._core.setId(value); return this; }
  get custom_properties() { return this._core.customProperties(); }
  get customProperties() { return this._core.customProperties(); }
  setCustomProperty(key, value) { this._core.setCustomProperty(key, value); return this; }
  setCustomProperties(value) { this._core.setCustomProperties(value); return this; }
  setCoordinates(values, dimension = 0) { this._core.setCoordinates(values, dimension); return this; }
  set_coordinates(values, dimension = 0) { return this.setCoordinates(values, dimension); }
  affine(matrix) { this._core.affine(matrix); return this; }
  force_2d() { return Geometry._wrap(this._core.force2D()); }
  force2D() { return this.force_2d(); }
  force_3d(z = 0) { return Geometry._wrap(this._core.force3D(z)); }
  force3D(z = 0) { return this.force_3d(z); }
  reverse() { return Geometry._wrap(this._core.reverse()); }
  normalize() { return Geometry._wrap(this._core.normalize()); }
  set_precision(step, mode = "valid_output") { return Geometry._wrap(this._core.setPrecision(step, mode)); }
  setPrecision(step, mode = "valid_output") { return this.set_precision(step, mode); }
  orient_polygons(exteriorCW = false) { return Geometry._wrap(this._core.orientPolygons(exteriorCW)); }
  segmentize(maxSegmentLength) { return Geometry._wrap(this._core.segmentize(maxSegmentLength)); }
  simplify(tolerance, preserveTopology = true) { return Geometry._wrap(this._core.simplify(tolerance, preserveTopology)); }
  remove_repeated_points(tolerance = 0) { return Geometry._wrap(this._core.removeRepeatedPoints(tolerance)); }
  get_precision() { return this._core.precision(); }
  getPrecision() { return this.get_precision(); }
  buffer(distance, options = {}) {
    const o = typeof options === "number" ? { quadSegs: options } : options;
    return Geometry._wrap(this._core.buffer(distance, o.quadSegs ?? 16, o.capStyle ?? 1,
      o.joinStyle ?? 1, o.mitreLimit ?? 5, o.singleSided ?? false));
  }
  line_interpolate_point(distance, normalized = false) { return Geometry._wrap(this._core.lineInterpolatePoint(distance, normalized)); }
  lineInterpolatePoint(distance, normalized = false) { return this.line_interpolate_point(distance, normalized); }
  line_locate_point(other, normalized = false) { return this._core.lineLocatePoint(unbox(other), normalized); }
  lineLocatePoint(other, normalized = false) { return this.line_locate_point(other, normalized); }
  minimum_rotated_rectangle() { return Geometry._wrap(this._core.minimumRotatedRectangle()); }
  minimumRotatedRectangle() { return this.minimum_rotated_rectangle(); }
  minimum_width() { return Geometry._wrap(this._core.minimumWidth()); }
  minimumWidth() { return this.minimum_width(); }
  minimum_clearance_line() { return Geometry._wrap(this._core.minimumClearanceLine()); }
  minimumClearanceLine() { return this.minimum_clearance_line(); }
  get minimum_clearance() { return this._core.minimumClearance(); }
  get minimumClearance() { return this._core.minimumClearance(); }
  get minimum_bounding_radius() { return this._core.minimumBoundingRadius(); }
  get minimumBoundingRadius() { return this.minimum_bounding_radius; }
  minimum_bounding_circle() { return Geometry._wrap(this._core.minimumBoundingCircle()); }
  minimumBoundingCircle() { return this.minimum_bounding_circle(); }
  get is_valid_reason() { return this._core.isValidReason(); }
  get isValidReason() { return this.is_valid_reason; }
  get precision() { return this._core.precision(); }
  distance(other) { return this._core.distance(unbox(other)); }
  intersects(other) { return this._core.intersects(unbox(other)); }
  disjoint(other) { return this._core.disjoint(unbox(other)); }
  contains(other) { return this._core.contains(unbox(other)); }
  within(other) { return this._core.within(unbox(other)); }
  covers(other) { return this._core.covers(unbox(other)); }
  covered_by(other) { return this._core.coveredBy(unbox(other)); }
  coveredBy(other) { return this.covered_by(other); }
  equals(other) { return this._core.equals(unbox(other)); }
  equals_identical(other) { return this._core.equalsIdentical(unbox(other)); }
  equalsIdentical(other) { return this.equals_identical(other); }
  equals_exact(other, tolerance = 0, normalize = false) { return this._core.equalsExact(unbox(other), tolerance, normalize); }
  equalsExact(other, tolerance = 0, normalize = false) { return this.equals_exact(other, tolerance, normalize); }
  dwithin(other, distance) { return this._core.dwithin(unbox(other), distance); }
  touches(other) { return this._core.touches(unbox(other)); }
  crosses(other) { return this._core.crosses(unbox(other)); }
  overlaps(other) { return this._core.overlaps(unbox(other)); }
  contains_properly(other) { return this._core.containsProperly(unbox(other)); }
  containsProperly(other) { return this.contains_properly(other); }
  relate(other) { return this._core.relate(unbox(other)); }
  relate_pattern(other, mask) { return this._core.relatePattern(unbox(other), mask); }
  relatePattern(other, mask) { return this.relate_pattern(other, mask); }
  hausdorff_distance(other) { return this._core.hausdorffDistance(unbox(other)); }
  hausdorffDistance(other) { return this.hausdorff_distance(other); }
  frechet_distance(other) { return this._core.frechetDistance(unbox(other)); }
  frechetDistance(other) { return this.frechet_distance(other); }
  intersection(other) { return Geometry._wrap(this._core.intersection(unbox(other))); }
  union(other) { return Geometry._wrap(this._core.union(unbox(other))); }
  difference(other) { return Geometry._wrap(this._core.difference(unbox(other))); }
  symmetric_difference(other) { return Geometry._wrap(this._core.symmetricDifference(unbox(other))); }
  symmetricDifference(other) { return this.symmetric_difference(other); }
  shortest_line(other) { return Geometry._wrap(this._core.shortestLine(unbox(other))); }
  shortestLine(other) { return this.shortest_line(other); }
  line_merge(directed = false) { return Geometry._wrap(this._core.lineMerge(directed)); }
  lineMerge(directed = false) { return this.line_merge(directed); }
  offset_curve(distance, quadSegs = 16, joinStyle = "round", mitreLimit = 5) {
    return Geometry._wrap(this._core.offsetCurve(distance, quadSegs, joinStyle, mitreLimit));
  }
  offsetCurve(distance, quadSegs = 16, joinStyle = "round", mitreLimit = 5) {
    return this.offset_curve(distance, quadSegs, joinStyle, mitreLimit);
  }
  split(cutter) { return Geometry._wrap(this._core.split(unbox(cutter))); }
  shared_paths(other) { return Geometry._wrap(this._core.sharedPaths(unbox(other))); }
  sharedPaths(other) { return this.shared_paths(other); }
  snap(reference, tolerance) { return Geometry._wrap(this._core.snap(unbox(reference), tolerance)); }
  make_valid() { return Geometry._wrap(this._core.makeValid()); }
  makeValid() { return this.make_valid(); }
  build_area() { return Geometry._wrap(this._core.buildArea()); }
  buildArea() { return this.build_area(); }
  maximum_inscribed_circle(tolerance = undefined) { return Geometry._wrap(this._core.maximumInscribedCircle(tolerance ?? -1)); }
  maximumInscribedCircle(tolerance = undefined) { return this.maximum_inscribed_circle(tolerance); }
  delaunay_triangles(tolerance = 0, onlyEdges = false) { return Geometry._wrap(this._core.delaunayTriangles(tolerance, onlyEdges)); }
  delaunayTriangles(tolerance = 0, onlyEdges = false) { return this.delaunay_triangles(tolerance, onlyEdges); }
  constrained_delaunay_triangles() { return Geometry._wrap(this._core.constrainedDelaunayTriangles()); }
  constrainedDelaunayTriangles() { return this.constrained_delaunay_triangles(); }
  voronoi_polygons(tolerance = 0, options = {}) {
    const extent = options.extendTo ? unbox(options.extendTo) : undefined;
    return Geometry._wrap(extent ? this._core.voronoiPolygonsTo(extent, tolerance, options.onlyEdges ?? false, options.ordered ?? false)
      : this._core.voronoiPolygons(tolerance, options.onlyEdges ?? false, options.ordered ?? false));
  }
  toJSON() { return this._core.toJSON(); }
  toGeoJSON() { return this._core.toGeoJSON(); }
  toWKT(precision = 6, trim = true) { return this._core.toWKT(precision, trim); }
  toWKB(dimension = 3, byteOrder = -1, includeSRID = false) { return this._core.toWKB(dimension, byteOrder, includeSRID); }
  to_wkb(dimension = 3, byteOrder = -1, includeSRID = false) { return this.toWKB(dimension, byteOrder, includeSRID); }
  readWKB(data) { this._core.readWKB(data); return this; }
  toMsgpack() { return this._core.toMsgpackBytes(); }
  to_msgpack() { return this.toMsgpack(); }
  fromMsgpack(data) { this._core.fromMsgpack(data); return this; }
  toGeobuf(options = {}) { return this._core.toGeobuf(options.precision ?? 8, options.onlyXY ?? false, options.roundZ ?? -1); }
  to_geobuf(options = {}) { return this.toGeobuf(options); }
  fromGeobuf(data) { this._core.fromGeobuf(data); return this; }
  toPolyline(precision = 5, thirdDimension = false) { return this._core.toPolyline(precision, thirdDimension ? precision : -1); }
  to_polyline(precision = 5, thirdDimension = false) { return this.toPolyline(precision, thirdDimension); }
  asArray() { return Array.from(this._core.asArray()); }
  as_numpy() { return Float64Array.from(this._core.asArray()); }
  toString() { return this.toWKT(-1, true); }
}

export class Point extends Geometry {
  constructor(x = undefined, y = undefined, z = undefined) {
    if (x instanceof Geometry && y === undefined) { super(x._core.copy()); return; }
    if (x === undefined) { super(RawGeometry.fromJSON(geometryJSON("Point", []))); return; }
    if (Array.isArray(x) || ArrayBuffer.isView(x)) { super(RawGeometry.fromJSON(geometryJSON("Point", Array.from(x)))); return; }
    if (y === undefined) super(RawGeometry.fromJSON(geometryJSON("Point", [])));
    else super(RawGeometry.fromJSON(geometryJSON("Point", z === undefined ? [x, y] : [x, y, z])));
  }
}
export class MultiPoint extends Geometry { constructor(values = []) { super(RawGeometry.fromJSON(geometryJSON("MultiPoint", deepCoordinates(values)))); } }
export class LineString extends Geometry { constructor(values = []) { super(RawGeometry.fromJSON(geometryJSON("LineString", deepCoordinates(values)))); } }
export class LinearRing extends Geometry { constructor(values = []) { super(RawGeometry.fromJSON(geometryJSON("LinearRing", closeRing(values)))); } }
export class MultiLineString extends Geometry { constructor(values = []) { super(RawGeometry.fromJSON(geometryJSON("MultiLineString", deepCoordinates(values)))); } }
export class Polygon extends Geometry {
  constructor(shell = [], holes = []) {
    if (shell instanceof Geometry && holes.length === 0) { super(shell._core.copy()); return; }
    const rings = [];
    if (shell?.length) rings.push(closeRing(shell));
    for (const hole of holes ?? []) rings.push(closeRing(hole));
    super(RawGeometry.fromJSON(geometryJSON("Polygon", rings)));
  }
}
export class MultiPolygon extends Geometry { constructor(values = []) { super(RawGeometry.fromJSON(geometryJSON("MultiPolygon", deepCoordinates(values)))); } }
export class GeometryCollection extends Geometry {
  constructor(values = []) { super(RawGeometry.fromJSON(json({ type: "GeometryCollection", geometries: values.map(coordinateValue) }))); }
}
export class Feature extends Geometry {
  constructor(geometry = null, properties = null, id = undefined) {
    const body = { type: "Feature", geometry: geometry == null ? null : coordinateValue(geometry), properties };
    if (id !== undefined) body.id = id;
    super(RawGeometry.fromJSON(json(body)));
  }
}
export class FeatureCollection extends Geometry {
  constructor(features = []) { super(RawGeometry.fromJSON(json({ type: "FeatureCollection", features: features.map(coordinateValue) }))); }
}

let RawGeometry;

function wrapFactory(factory) {
  return (...args) => Geometry._wrap(factory(...args));
}
function makeFunction(name, arity = 1) {
  return (...args) => {
    const target = unbox(args[0]);
    if (arity === 1) return Geometry._wrap(target[name]());
    return target[name](...args.slice(1).map(unbox));
  };
}

export async function create(options = {}) {
  const module = await createNotshapely(options);
  RawGeometry = module.Geometry;
  class Flatbush {
    constructor(numItems, nodeSize = 16) { this._core = new module.Flatbush(numItems, nodeSize); }
    static load(boxes, nodeSize = 16) {
      const tree = new Flatbush(boxes.length, nodeSize);
      tree.addAll(boxes);
      tree.finish();
      return tree;
    }
    static fromBytes(data, byteOffset = 0) { const out = Object.create(Flatbush.prototype); out._core = module.Flatbush.fromBytes(data, byteOffset); return out; }
    get size() { return this._core.size(); } get numItems() { return this._core.numItems(); }
    get nodeSize() { return this._core.nodeSize(); } get finished() { return this._core.finished(); }
    get bounds() { return Array.from(this._core.bounds()); }
    add(bbox) { return this._core.add(bbox); } addXY(x, y, maxX, maxY) { return this._core.addXY(x, y, maxX ?? NaN, maxY ?? NaN); }
    addAll(boxes) { return Array.from(this._core.addAll(boxes)); } finish() { this._core.finish(); return this; } trim() { this._core.trim(); return this; }
    search(bbox) { return Array.from(this._core.search(bbox)); } collides(bbox) { return this._core.collides(bbox); }
    neighbors(x, y, maxResults = Number.MAX_SAFE_INTEGER, maxDistance = Infinity) { return Array.from(this._core.neighbors(x, y, maxResults, maxDistance)); }
    searchBatch(windows) { const x = this._core.searchBatch(windows); return { ids: Array.from(x.ids), offsets: Array.from(x.offsets) }; }
    get data() { return this._core.data(); }
    toBytes() { return this.data; }
  }
  class STRtree {
    constructor(values, nodeCapacity = 10) {
      this._core = new module.STRtree(values.map(unbox), nodeCapacity);
    }
    get size() { return this._core.size(); }
    get geometries() {
      const n = this._core.inputSize();
      return Array.from({ length: n }, (_, i) => Geometry._wrap(this._core.geometryAt(i)));
    }
    query(geometry, predicate = undefined, distance = undefined) {
      return Array.from(this._core.query(unbox(geometry), predicate ?? "", distance ?? 0));
    }
    nearest(geometry) {
      const value = this._core.nearest(unbox(geometry));
      return value == null ? null : Number(value);
    }
    queryNearest(geometry, options = {}) {
      const value = this._core.queryNearest(unbox(geometry), options.maxDistance ?? Infinity,
        options.returnDistance ?? false, options.exclusive ?? false, options.allMatches ?? true);
      if (!options.returnDistance) return Array.from(value, Number);
      return { ids: Array.from(value.ids, Number), distances: Array.from(value.distances) };
    }
  }
  class RBush {
    constructor(maxEntries = 9) { this._core = new module.RBush(maxEntries); }
    get size() { return this._core.size(); } get maxEntries() { return this._core.maxEntries(); }
    insert(bbox) { return Number(this._core.insert(bbox)); } load(boxes) { return Array.from(this._core.load(boxes), Number); }
    remove(id) { return this._core.remove(id); } clear() { this._core.clear(); } search(bbox) { return Array.from(this._core.search(bbox)); }
    collides(bbox) { return this._core.collides(bbox); } neighbors(x, y, maxResults = Number.MAX_SAFE_INTEGER, maxDistance = Infinity) { return Array.from(this._core.neighbors(x, y, maxResults, maxDistance)); }
  }
  const api = {
    module,
    RawGeometry,
    Geometry, Point, MultiPoint, LineString, LinearRing, MultiLineString,
    Polygon, MultiPolygon, GeometryCollection, Feature, FeatureCollection,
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
    Flatbush,
    STRtree,
    RBush,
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
