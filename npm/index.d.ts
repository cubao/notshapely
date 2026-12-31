export type Coordinate = number[] | Float32Array | Float64Array;
export type Bounds = [number, number, number, number] | Coordinate;
export type GeometryInput = Geometry | string | Record<string, unknown>;

export interface BufferOptions {
  quadSegs?: number;
  capStyle?: number;
  joinStyle?: number;
  mitreLimit?: number;
  singleSided?: boolean;
}
export interface VoronoiOptions { extendTo?: Geometry; onlyEdges?: boolean; ordered?: boolean; }
export interface HullOptions {
  includeColinear?: boolean; orderOnly?: boolean; concavity?: number;
  lengthThreshold?: number; isWGS84?: boolean;
}

export class Geometry {
  constructor(value: GeometryInput);
  delete(): void;
  protected _core: unknown;
  static fromJSON(value: string | object): Geometry;
  static fromWKT(value: string): Geometry;
  static fromWKB(value: Uint8Array): Geometry;
  static fromPolyline(value: string, precision?: number, thirdDimension?: boolean): Geometry;
  readonly type: string; readonly geom_type: string; readonly area: number; readonly length: number;
  readonly bounds: number[]; readonly centroid: Geometry; readonly convex_hull: Geometry;
  readonly convexHull: Geometry; readonly envelope: Geometry; readonly x: number; readonly y: number;
  readonly z: number; readonly has_z: boolean; readonly hasZ: boolean;
  readonly coordinate_dimension: number; readonly coordinateDimension: number; readonly dimensions: number;
  readonly type_id: number; readonly typeId: number; readonly num_coordinates: number;
  readonly numCoordinates: number; readonly num_geometries: number; readonly numGeometries: number;
  readonly num_points: number; readonly numPoints: number; readonly num_interior_rings: number;
  readonly numInteriorRings: number; readonly geoms: Geometry[]; readonly exterior: Geometry;
  readonly interiors: Geometry[]; readonly geometry: Geometry; readonly properties: unknown; readonly id: unknown;
  readonly custom_properties: unknown; readonly customProperties: unknown; readonly is_empty: boolean;
  readonly isEmpty: boolean; readonly is_valid: boolean; readonly isValid: boolean;
  readonly is_simple: boolean; readonly isSimple: boolean; readonly is_closed: boolean;
  readonly isClosed: boolean; readonly is_ccw: boolean; readonly isCCW: boolean;
  readonly is_ring: boolean; readonly isRing: boolean;
  readonly is_feature: boolean; readonly isFeature: boolean; readonly is_collection: boolean;
  readonly isCollection: boolean; readonly minimum_clearance: number; readonly minimumClearance: number;
  readonly minimum_bounding_radius: number; readonly minimumBoundingRadius: number;
  readonly oriented_envelope: Geometry; readonly orientedEnvelope: Geometry;
  readonly is_valid_reason: string; readonly isValidReason: string; readonly precision: number;
  copy(): Geometry; point(index: number): Geometry; extract_unique_points(): Geometry; extractUniquePoints(): Geometry;
  point_on_surface(): Geometry; pointOnSurface(): Geometry;
  representative_point(): Geometry; representativePoint(): Geometry;
  property(key: string): unknown; setProperty(key: string, value: unknown): this;
  setProperties(value: unknown): this; setId(value: unknown): this;
  setCustomProperty(key: string, value: unknown): this; setCustomProperties(value: unknown): this;
  setCoordinates(values: Coordinate | Coordinate[], dimension?: number): this;
  set_coordinates(values: Coordinate | Coordinate[], dimension?: number): this;
  affine(matrix: Coordinate | number[][]): this; reverse(): Geometry; force_2d(): Geometry; force2D(): Geometry;
  force_3d(z?: number): Geometry; force3D(z?: number): Geometry; normalize(): Geometry;
  set_precision(step: number, mode?: string): Geometry; setPrecision(step: number, mode?: string): Geometry;
  orient_polygons(exteriorCW?: boolean): Geometry; segmentize(maxSegmentLength: number): Geometry;
  simplify(tolerance: number, preserveTopology?: boolean): Geometry; remove_repeated_points(tolerance?: number): Geometry;
  buffer(distance: number, options?: BufferOptions | number): Geometry;
  line_interpolate_point(distance: number, normalized?: boolean): Geometry;
  lineInterpolatePoint(distance: number, normalized?: boolean): Geometry;
  line_locate_point(other: Geometry, normalized?: boolean): number;
  lineLocatePoint(other: Geometry, normalized?: boolean): number;
  minimum_rotated_rectangle(): Geometry; minimumRotatedRectangle(): Geometry;
  minimum_width(): Geometry; minimumWidth(): Geometry; minimum_clearance_line(): Geometry; minimumClearanceLine(): Geometry;
  minimum_bounding_circle(): Geometry; minimumBoundingCircle(): Geometry;
  distance(other: Geometry): number; intersects(other: Geometry): boolean; disjoint(other: Geometry): boolean;
  contains(other: Geometry): boolean; within(other: Geometry): boolean; covers(other: Geometry): boolean;
  covered_by(other: Geometry): boolean; coveredBy(other: Geometry): boolean; equals(other: Geometry): boolean;
  equals_identical(other: Geometry): boolean; equalsIdentical(other: Geometry): boolean;
  equals_exact(other: Geometry, tolerance?: number, normalize?: boolean): boolean;
  equalsExact(other: Geometry, tolerance?: number, normalize?: boolean): boolean;
  dwithin(other: Geometry, distance: number): boolean; touches(other: Geometry): boolean;
  crosses(other: Geometry): boolean; overlaps(other: Geometry): boolean;
  contains_properly(other: Geometry): boolean; containsProperly(other: Geometry): boolean;
  relate(other: Geometry): string; relate_pattern(other: Geometry, mask: string): boolean;
  relatePattern(other: Geometry, mask: string): boolean; hausdorff_distance(other: Geometry): number;
  hausdorffDistance(other: Geometry): number; frechet_distance(other: Geometry): number;
  frechetDistance(other: Geometry): number; intersection(other: Geometry): Geometry; union(other: Geometry): Geometry;
  difference(other: Geometry): Geometry; symmetric_difference(other: Geometry): Geometry;
  symmetricDifference(other: Geometry): Geometry; shortest_line(other: Geometry): Geometry;
  shortestLine(other: Geometry): Geometry; line_merge(directed?: boolean): Geometry; lineMerge(directed?: boolean): Geometry;
  split(cutter: Geometry): Geometry; shared_paths(other: Geometry): Geometry; sharedPaths(other: Geometry): Geometry;
  offset_curve(distance: number, quadSegs?: number, joinStyle?: string, mitreLimit?: number): Geometry;
  offsetCurve(distance: number, quadSegs?: number, joinStyle?: string, mitreLimit?: number): Geometry;
  snap(reference: Geometry, tolerance: number): Geometry; make_valid(): Geometry; makeValid(): Geometry;
  build_area(): Geometry; buildArea(): Geometry; maximum_inscribed_circle(tolerance?: number): Geometry;
  maximumInscribedCircle(tolerance?: number): Geometry; delaunay_triangles(tolerance?: number, onlyEdges?: boolean): Geometry;
  delaunayTriangles(tolerance?: number, onlyEdges?: boolean): Geometry; constrained_delaunay_triangles(): Geometry;
  constrainedDelaunayTriangles(): Geometry; voronoi_polygons(tolerance?: number, options?: VoronoiOptions): Geometry;
  toJSON(): string; toGeoJSON(): unknown; toWKT(precision?: number, trim?: boolean): string;
  toWKB(dimension?: number, byteOrder?: number, includeSRID?: boolean): Uint8Array;
  to_wkb(dimension?: number, byteOrder?: number, includeSRID?: boolean): Uint8Array;
  readWKB(data: Uint8Array): this; toMsgpack(): Uint8Array; to_msgpack(): Uint8Array;
  fromMsgpack(data: Uint8Array): this; toGeobuf(options?: { precision?: number; onlyXY?: boolean; roundZ?: number }): Uint8Array;
  fromGeobuf(data: Uint8Array): this; toPolyline(precision?: number, thirdDimension?: boolean): string;
  to_polyline(precision?: number, thirdDimension?: boolean): string; to_geobuf(options?: object): Uint8Array;
  readonly coordinates: unknown; readonly coords: unknown; asArray(): number[]; as_numpy(): Float64Array; toString(): string;
}

export class Point extends Geometry { constructor(point: Point); constructor(x?: number | Coordinate, y?: number, z?: number); }
export class MultiPoint extends Geometry { constructor(values?: Coordinate[]); }
export class LineString extends Geometry { constructor(values?: Coordinate[]); }
export class LinearRing extends Geometry { constructor(values?: Coordinate[]); }
export class MultiLineString extends Geometry { constructor(values?: Coordinate[][]); }
export class Polygon extends Geometry { constructor(shell?: Coordinate[] | Geometry, holes?: Coordinate[][]); }
export class MultiPolygon extends Geometry { constructor(values?: Coordinate[][][]); }
export class GeometryCollection extends Geometry { constructor(values?: Geometry[]); }
export class Feature extends Geometry { constructor(geometry?: Geometry | null, properties?: object | null, id?: unknown); }
export class FeatureCollection extends Geometry { constructor(features?: Feature[]); }

export class Flatbush {
  delete(): void;
  constructor(numItems: number, nodeSize?: number); static load(boxes: Bounds[], nodeSize?: number): Flatbush;
  static fromBytes(data: Uint8Array, byteOffset?: number): Flatbush;
  readonly size: number; readonly numItems: number; readonly nodeSize: number; readonly finished: boolean;
  readonly bounds: number[]; readonly data: Uint8Array; add(bbox: Bounds): number; toBytes(): Uint8Array;
  addXY(x: number, y: number, maxX?: number, maxY?: number): number; addAll(boxes: Bounds[]): number[];
  finish(): this; trim(): this; search(bbox: Bounds): number[]; collides(bbox: Bounds): boolean;
  neighbors(x: number, y: number, maxResults?: number, maxDistance?: number): number[];
  searchBatch(windows: Bounds[]): { ids: number[]; offsets: number[] };
}
export interface STRtreeQueryOptions {
  maxDistance?: number; returnDistance?: boolean; exclusive?: boolean; allMatches?: boolean;
}
export class STRtree {
  delete(): void;
  constructor(values: Geometry[], nodeCapacity?: number);
  readonly size: number; readonly geometries: Geometry[];
  query(geometry: Geometry, predicate?: string, distance?: number): number[];
  nearest(geometry: Geometry): number | null;
  queryNearest(geometry: Geometry, options?: STRtreeQueryOptions): number[] | { ids: number[]; distances: number[] };
}
export class RBush {
  delete(): void;
  constructor(maxEntries?: number); readonly size: number; readonly maxEntries: number;
  insert(bbox: Bounds): number; load(boxes: Bounds[]): number[]; remove(id: number): boolean; clear(): void;
  search(bbox: Bounds): number[]; collides(bbox: Bounds): boolean;
  neighbors(x: number, y: number, maxResults?: number, maxDistance?: number): number[];
}

export interface Extras {
  Flatbush: typeof Flatbush; RBush: typeof RBush;
  lla2ecef(lon: number, lat: number, alt: number): number[]; ecef2lla(x: number, y: number, z: number): number[];
  lla2ecefRows(rows: Coordinate[]): unknown; ecef2llaRows(rows: Coordinate[]): unknown;
  wgs84ToGcj02(rows: Coordinate[]): unknown; gcj02ToWgs84(rows: Coordinate[]): unknown;
  lla2enuCheap(rows: Coordinate[], anchor?: Coordinate | Geometry | null): unknown;
  enu2llaCheap(rows: Coordinate[], anchor: Coordinate | Geometry): unknown;
  convexHullIndexes(points: Coordinate[], options?: HullOptions): number[];
  concaveHullIndexes(points: Coordinate[], options?: HullOptions): number[];
  densifyPolyline(points: Coordinate[], maxGap: number): unknown;
}
export interface Notshapely {
  module: unknown; RawGeometry: unknown; Geometry: typeof Geometry; Point: typeof Point;
  MultiPoint: typeof MultiPoint; LineString: typeof LineString; LinearRing: typeof LinearRing;
  MultiLineString: typeof MultiLineString; Polygon: typeof Polygon; MultiPolygon: typeof MultiPolygon;
  GeometryCollection: typeof GeometryCollection; Feature: typeof Feature; FeatureCollection: typeof FeatureCollection;
  Flatbush: typeof Flatbush; STRtree: typeof STRtree; RBush: typeof RBush; extras: Extras;
  box(xmin: number, ymin: number, xmax: number, ymax: number, ccw?: boolean): Geometry;
  fromJSON(value: string | object): Geometry; fromWKT(value: string): Geometry;
  fromWKB(value: Uint8Array): Geometry; fromPolyline(value: string, precision?: number, thirdDimension?: boolean): Geometry;
  polygonize(values: Geometry[]): Geometry; area(geometry: Geometry): number; length(geometry: Geometry): number;
  bounds(geometry: Geometry): number[]; centroid(geometry: Geometry): Geometry; convexHull(geometry: Geometry): Geometry;
  envelope(geometry: Geometry): Geometry; distance(a: Geometry, b: Geometry): number;
  intersects(a: Geometry, b: Geometry): boolean; contains(a: Geometry, b: Geometry): boolean;
  within(a: Geometry, b: Geometry): boolean; union(a: Geometry, b: Geometry): Geometry;
  intersection(a: Geometry, b: Geometry): Geometry; difference(a: Geometry, b: Geometry): Geometry;
  symmetricDifference(a: Geometry, b: Geometry): Geometry; buffer(geometry: Geometry, distance: number, options?: BufferOptions | number): Geometry;
  simplify(geometry: Geometry, tolerance: number, preserveTopology?: boolean): Geometry;
  segmentize(geometry: Geometry, maxSegmentLength: number): Geometry;
  lineInterpolatePoint(geometry: Geometry, distance: number, normalized?: boolean): Geometry;
  lineLocatePoint(geometry: Geometry, point: Geometry, normalized?: boolean): number;
  offsetCurve(geometry: Geometry, distance: number, quadSegs?: number, joinStyle?: string, mitreLimit?: number): Geometry;
}
export function create(options?: object): Promise<Notshapely>;
export default create;
