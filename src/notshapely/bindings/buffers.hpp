#pragma once
#include <cstring>

namespace batch
{
// Hold the NumPy exporter and visit PEP 3118 slots in logical C order.
// Broadcasting, slicing and reversing an input never require a flat copy.
template <class T, bool output = false> class StridedBuffer
{
    Py_buffer view{};
    bool linear = false;
    Py_ssize_t stride = sizeof(T);
    mutable size_t row_start = 0, row_end = 0;
    mutable char *row = nullptr;
    char *row_slot(size_t i) const
    {
        // Only unravel outer indices when crossing a row boundary.
        if (i < row_start || i >= row_end) {
            size_t width = view.shape[view.ndim - 1];
            size_t outer = i / width;
            row_start = outer * width;
            row_end = row_start + width;
            row = static_cast<char *>(view.buf);
            for (int d = view.ndim - 2; d >= 0; --d) {
                row += Py_ssize_t(outer % view.shape[d]) * view.strides[d];
                outer /= view.shape[d];
            }
        }
        return row + Py_ssize_t(i - row_start) * stride;
    }
    char *slot(size_t i) const
    {
        return linear ? static_cast<char *>(view.buf) + Py_ssize_t(i) * stride
                      : row_slot(i);
    }
    static T load(const char *address)
    {
        // Even a contiguous array can start at an unaligned byte offset.
        T value;
        std::memcpy(&value, address, sizeof(T));
        return value;
    }

  public:
    explicit StridedBuffer(nb::handle array)
    {
        constexpr int flags =
            PyBUF_FORMAT |
            (output ? PyBUF_C_CONTIGUOUS | PyBUF_WRITABLE : PyBUF_STRIDES);
        if (PyObject_GetBuffer(array.ptr(), &view, flags) < 0)
            throw nb::python_error();
        constexpr bool objects = std::is_same_v<T, PyObject *>;
        static_assert(objects || std::is_same_v<T, double>);
        std::string_view format(view.format ? view.format : "");
        if (view.itemsize != sizeof(T) ||
            !(objects ? format == "O" : format == "d" || format == "=d")) {
            PyBuffer_Release(&view);
            throw nb::type_error(objects ? "Expected an object array"
                                         : "Expected a float64 array");
        }
        if (output || PyBuffer_IsContiguous(&view, 'C'))
            linear = true;
        else {
            linear = view.ndim == 1;
            stride = view.strides[view.ndim - 1];
        }
    }
    StridedBuffer(const StridedBuffer &) = delete;
    StridedBuffer &operator=(const StridedBuffer &) = delete;
    ~StridedBuffer() { PyBuffer_Release(&view); }
    T get(size_t i) const { return load(slot(i)); }
    template <class F> auto with_reader(F run) const
    {
        // Select the addressing mode once for a whole numeric kernel.
        if (linear)
            return run([p = static_cast<const char *>(view.buf),
                        step = stride](size_t i) {
                return load(p + Py_ssize_t(i) * step);
            });
        return run([this](size_t i) { return load(row_slot(i)); });
    }
    // Only used on a new object array, whose slots initially contain None.
    void set(size_t i, nb::object value)
    {
        static_assert(output && std::is_same_v<T, PyObject *>);
        auto dst = static_cast<char *>(view.buf) + i * sizeof(T);
        auto old = load(dst);
        auto p = value.release().ptr();
        std::memcpy(dst, &p, sizeof(p));
        Py_XDECREF(old);
    }
};
using ObjectBuffer = StridedBuffer<PyObject *>;
using ObjectOutput = StridedBuffer<PyObject *, true>;
using DoubleBuffer = StridedBuffer<double>;
} // namespace batch
