// SPDX-License-Identifier: MIT
#pragma once

#include "aiz/sdk/record_fields.h"
#include <pybind11/pybind11.h>

namespace {
template<class Class>
struct PythonFields {
    Class& cls;

    template<class Field>
    void read(const char* key, Field field) {
        if constexpr (std::is_member_object_pointer_v<Field>) cls.def_readonly(key, field);
        else cls.def_property_readonly(key, field);
    }

    template<class Field>
    void write(const char* key, Field field) { cls.def_readwrite(key, field); }
};

template<class T, class... Bases>
void bindFields(pybind11::class_<T, Bases...>& cls) {
    PythonFields<pybind11::class_<T, Bases...>> fields{cls};
    aiz::sdk::describe(fields, std::type_identity<T>{});
}
}  // namespace
