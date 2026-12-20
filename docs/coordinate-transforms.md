# Local ENU and GCJ-02 conversion

[Run or refresh the benchmarks](benchmarks.md) · [Measurement environment](benchmarks.md#measurement-environment) · [Historical measurements](history/README.md)

The [tutorial](../src/notshapely/tutorial.md#local-coordinates-and-gcj-02) describes inputs, axis order and mutation. The [benchmark](../benchmarks/coordinate_transforms.py) measures numerical error independently of timing.

**The errors describe numerical agreement with a formula. They cannot establish positioning accuracy on a map or in the field.** The model is undefined at the poles, and inverse solutions can be nonunique at high latitudes.

## Reference calculations

- **Forward, WGS84 to GCJ-02.** mpmath evaluates the approximation at 80 decimal digits on the same float64 inputs as both libraries. The results are rounded to float64. Fixed inputs include a coordinate from the [Amap conversion example](https://lbs.amap.com/api/webservice/guide/api/convert). The script makes no network requests. Maximum component error in degrees covers all samples. Maximum error in units of the last place (ULP) covers samples inside the sampling rectangle.
- **Inverse, GCJ-02 to WGS84.** NumPy uses seed 20261219 for uniform samples from 73.66° to 135.05° longitude and 3.86° to 53.55° latitude. Both implementations invert the same coordinates produced by pybind11-coordtransform. Longitude and latitude residuals are scaled to metres at each original latitude using WGS84. The table reports the median, 95th percentile and maximum Euclidean error, plus maximum absolute component error in degrees.
- **Regional checks.** The [reference implementation](https://github.com/9ightybuilder/pybind11_coordtransform/blob/070051f7027a2c120082417f453f5dbddb328c3a/src/main.cpp) can use the first row to decide whether to transform a whole batch. The benchmark disables this check so both libraries apply the formula to every point.

The reference inverse subtracts a single estimated offset. notshapely uses Newton iteration with an analytic Jacobian and checks the forward residual. Near the square root term at longitude 105°, it can fall back to longitude bisection and solve latitude again. Failure to converge raises `ValueError`.

## Timing inputs

Conversion times include output allocation. The local ENU cases use XYZ with a common anchor at `(121.5, 31.2, 45.25)` and standard deviations of 1,000, 1,000 and 100 metres along east, north and up. fast-crossing uses `tf.lla2enu` and `tf.enu2lla` with `cheap_ruler=True`. GCJ-02 cases use XY and the corresponding `_Nx2` functions in pybind11-coordtransform. The FeatureCollection case applies both local conversions in place to one LineString. Dashes indicate unmeasured combinations. See also the [interoperability tests](../tests/test_coordinate_transform_compat.py).

<!-- benchmark:begin -->

## Numerical error

[Full precision values](coordinate-accuracy.csv)

| Library | Forward N | Forward max (°) | Max ULP | Inverse N | P50 (m) | P95 (m) | Max (m) | Inverse max (°) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| pybind11-coordtransform | 4,108 | 8.88e-16 | 1 | 100,000 | 0.6399 | 2.202 | 4.789 | 5.357e-05 |
| notshapely | 4,108 | 1.42e-14 | 1 | 100,000 | 1.965e-10 | 2.457e-09 | 4.798e-09 | 5.684e-14 |

## Conversion time

Time (µs) · [All 15 cases](coordinate-transforms.csv)

| Operation | Size | notshapely | Baseline | fast-crossing | pybind11-coordtransform | Baseline / current |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `lla2enu_cheap` | 16 | 1.16 | 1.14 | 0.8750 | — | 0.98× |
| `enu2lla_cheap` | 16 | 1.16 | 1.14 | 0.8356 | — | 0.98× |
| `wgs84_to_gcj02` | 16 | 1.06 | 1.05 | — | 1.28 | 0.99× |
| `gcj02_to_wgs84` | 16 | 3.11 | 3.10 | — | 1.27 | 1.00× |
| `FeatureCollection.lla_enu_roundtrip` | 16 | 1.40 | 1.37 | — | — | 0.98× |
| `lla2enu_cheap` | 1,024 | 2.66 | 2.65 | 2.09 | — | 1.00× |
| `enu2lla_cheap` | 1,024 | 2.53 | 2.53 | 2.26 | — | 1.00× |
| `wgs84_to_gcj02` | 1,024 | 32.61 | 32.62 | — | 43.62 | 1.00× |
| `gcj02_to_wgs84` | 1,024 | 163.49 | 163.70 | — | 42.98 | 1.00× |
| `FeatureCollection.lla_enu_roundtrip` | 1,024 | 11.53 | 11.16 | — | — | 0.97× |
| `lla2enu_cheap` | 100,000 | 143.34 | 145.77 | 199.25 | — | 1.02× |
| `enu2lla_cheap` | 100,000 | 141.47 | 141.66 | 199.38 | — | 1.00× |
| `wgs84_to_gcj02` | 100,000 | 3238.71 | 3228.42 | — | 7278.58 | 1.00× |
| `gcj02_to_wgs84` | 100,000 | 16055.38 | 16069.71 | — | 7298.88 | 1.00× |
| `FeatureCollection.lla_enu_roundtrip` | 100,000 | 1088.42 | 1114.82 | — | — | 1.02× |

<!-- benchmark:end -->
