#pragma once

#include <optional>
#include <span>
#include <string_view>

namespace sota {

// Concrete enumerators are generated from the DSL.
enum class TerrainPassId;
enum class TerrainDataId;
enum class TerrainParameterId;
enum class TerrainExecutionId;
enum class TerrainFallbackId;
enum class TerrainExecutionProfileId;
enum class TerrainRuleId;

enum class TerrainPassKind { Analysis, Transform };
enum class TerrainSettingsProfile { Native, Polyhedron, Demo };
enum class TerrainValueKind { Int, Float, Float2, Float3, Bool, Enum, IntList, Noise, AssetReference, AssetMap };
enum class TerrainValueOrder { Unspecified, Nondecreasing, Increasing, IncreasingOrZero };

struct TerrainNumericRange {
  std::optional<double> minimum;
  std::optional<double> maximum;
};

struct TerrainValueDescriptor {
  std::string_view name;
  TerrainValueKind kind;
  std::string_view description;
  std::optional<TerrainNumericRange> range;
  std::optional<TerrainNumericRange> inspector_range;
  std::optional<double> exclusive_min;
  TerrainValueOrder order;
  std::span<const std::string_view> enum_values;
};

struct TerrainParameterDescriptor {
  TerrainParameterId id;
  TerrainValueDescriptor value;
  bool adapter_owned;
};

struct TerrainDataDescriptor {
  TerrainDataId id;
  std::string_view name;
  std::string_view cpp_type;
  std::string_view description;
  bool external;
  std::optional<TerrainPassId> producer;
};

struct TerrainOptionalInput {
  TerrainDataId data;
  TerrainFallbackId fallback;
};

struct TerrainPass {
  TerrainPassId id;
  std::string_view name;
  TerrainPassKind kind;
  std::string_view identifier;
  std::string_view execute;
  std::span<const TerrainDataId> requires_data;
  std::span<const TerrainParameterId> parameters;
  std::span<const TerrainDataId> produces;
  std::span<const TerrainPassId> dependencies;
  TerrainExecutionId execution;
  std::span<const TerrainOptionalInput> optional_requires;
  std::span<const TerrainDataId> optional_produces;
  std::optional<TerrainParameterId> condition;
};

struct TerrainExecutionProfile {
  TerrainExecutionProfileId id;
  std::string_view name;
  std::span<const TerrainPass> passes;
};

enum class TerrainSeverity { Warning, Error };

struct TerrainRuleSchedule {
  TerrainExecutionProfileId profile;
  TerrainPassId after;
  std::span<const TerrainDataId> requires_data;
};

struct TerrainRule {
  TerrainRuleId id;
  std::string_view identifier;
  TerrainSeverity severity;
  std::span<const TerrainRuleSchedule> schedule;
  TerrainNumericRange threshold;
  std::optional<double> relative_tolerance;
};

struct TerrainParameterConstraint {
  TerrainParameterId less_or_equal;
  TerrainParameterId greater_or_equal;
};

// Specializations bind each DSL identifier to its native value type.
template <TerrainDataId Id>
struct TerrainDataTraits;

template <TerrainParameterId Id>
struct TerrainParameterTraits;

}  // namespace sota
