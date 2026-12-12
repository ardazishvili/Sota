#pragma once

#ifdef SOTA_GDEXTENSION
#include <gdextension_interface.h>

#include <utility>

#include "godot_cpp/core/class_db.hpp"
#include "godot_cpp/core/memory.hpp"
#include "godot_cpp/core/property_info.hpp"
#include "godot_cpp/godot.hpp"
#include "godot_cpp/variant/utility_functions.hpp"
#include "godot_cpp/variant/variant.hpp"

using ClassDB = godot::ClassDB;
using UtilityFunctions = godot::UtilityFunctions;
using Variant = godot::Variant;
using PropertyInfo = godot::PropertyInfo;
using MethodInfo = godot::MethodInfo;
using ModuleInitializationLevel = godot::ModuleInitializationLevel;
using GDExtensionBinding = godot::GDExtensionBinding;
constexpr godot::PropertyHint PROPERTY_HINT_RANGE = godot::PROPERTY_HINT_RANGE;
constexpr godot::PropertyHint PROPERTY_HINT_ENUM = godot::PROPERTY_HINT_ENUM;
constexpr godot::PropertyHint PROPERTY_HINT_RESOURCE_TYPE = godot::PropertyHint::PROPERTY_HINT_RESOURCE_TYPE;
constexpr godot::ModuleInitializationLevel MODULE_INITIALIZATION_LEVEL_SCENE =
    godot::ModuleInitializationLevel::MODULE_INITIALIZATION_LEVEL_SCENE;

template <typename... Args>
auto D_METHOD(Args&&... args) -> decltype(godot::D_METHOD(std::forward<Args>(args)...)) {
  return godot::D_METHOD(std::forward<Args>(args)...);
}

template <typename... Args>
auto print(Args&&... args) -> decltype(UtilityFunctions::print(std::forward<Args>(args)...)) {
  return UtilityFunctions::print(std::forward<Args>(args)...);
}

template <typename... Args>
auto printerr(Args&&... args) -> decltype(UtilityFunctions::print(std::forward<Args>(args)...)) {
  return UtilityFunctions::printerr(std::forward<Args>(args)...);
}

#else

#include "core/object/class_db.h"
#include "core/os/memory.h"
#include "core/string/print_string.h"
#include "core/string/ustring.h"
#include "core/variant/typed_array.h"
#include "core/variant/variant_utility.h"
#include "modules/register_module_types.h"

template <typename... Args>
auto print(Args&&... args) -> decltype(print_line(std::forward<Args>(args)...)) {
  return print_line(std::forward<Args>(args)...);
}

template <typename... Args>
auto printerr(Args&&... args) -> decltype(print_line(std::forward<Args>(args)...)) {
  return ERR_PRINT(std::forward<Args>(args)...);
}

#endif
