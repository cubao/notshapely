#pragma once

namespace binding
{
// A single geometry and an interleaved array need neither separate column
// copies nor a broadcasted geometry array.
inline nb::object interleaved_xy(nb::handle geom, nb::handle input,
                                 bool inclusive)
{
    auto xy = aligned_doubles(input);
    if (!xy.ndim() || xy.shape(xy.ndim() - 1) != 2)
        throw nb::value_error("Expected (..., 2) coordinates");
    auto data = xy.data();
    if (xy.ndim() == 1)
        return nb::cast(
            ns::XYQuery(batch::node(geom), inclusive)(data[0], data[1]));
    std::vector<size_t> shape(xy.shape_ptr(), xy.shape_ptr() + xy.ndim() - 1);
    return batch::booleans(nb::cast(shape),
                           [&](size_t begin, size_t end, bool *out) {
                               ns::XYQuery test(batch::node(geom), inclusive);
                               for (size_t i = begin; i < end; ++i)
                                   out[i] = test(data[2 * i], data[2 * i + 1]);
                           });
}

inline nb::object xy_predicate(nb::object geom, nb::object x, nb::object y,
                               bool inclusive)
{
    auto fixed = batch::is_geometry_handle(geom);
    if (fixed) {
        if (y.is_none())
            return interleaved_xy(geom, x, inclusive);
        double a, b;
        if (batch::scalar_limit(x, a) && batch::scalar_limit(y, b))
            return nb::cast(ns::XYQuery(batch::node(geom), inclusive)(a, b));
    }

    auto np = batch::numpy();
    if (y.is_none()) {
        auto pts = np.attr("asarray")(x, "float64");
        if (!nb::cast<int>(pts.attr("ndim")) ||
            nb::cast<int>(pts.attr("shape").attr("__getitem__")(-1)) != 2)
            throw nb::value_error("Expected (..., 2) coordinates");
        x = pts[nb::make_tuple(nb::ellipsis(), 0)];
        y = pts[nb::make_tuple(nb::ellipsis(), 1)];
    } else {
        x = np.attr("asarray")(x, "float64");
        y = np.attr("asarray")(y, "float64");
    }
    auto args = fixed ? np.attr("broadcast_arrays")(x, y)
                      : np.attr("broadcast_arrays")(x, y, batch::objects(geom));
    nb::object layout = args[0];
    batch::DoubleBuffer xs(layout), ys(args[1]);
    if (fixed)
        return batch::booleans(
            layout.attr("shape"), [&](size_t begin, size_t end, bool *out) {
                ns::XYQuery test(batch::node(geom), inclusive);
                for (size_t i = begin; i < end; ++i)
                    out[i] = test(xs.get(i), ys.get(i));
            });
    batch::Operand shapes(args[2]);
    return batch::booleans(layout.attr("shape"), [&](size_t begin, size_t end,
                                                     bool *out) {
        shapes.reset();
        for (size_t i = begin; i < end; ++i) {
            auto shape = shapes.get(i);
            out[i] =
                shape && ns::XYQuery(*shape, inclusive)(xs.get(i), ys.get(i));
        }
    });
}
inline void bind_xy_predicates(nb::module_ &m)
{
    for (bool inclusive : {false, true})
        m.def(
            inclusive ? "intersects_xy" : "contains_xy",
            [inclusive](nb::object geom, nb::object x, nb::object y) {
                return xy_predicate(geom, x, y, inclusive);
            },
            "geom"_a.none(), "x"_a, "y"_a = nb::none());
}
} // namespace binding
