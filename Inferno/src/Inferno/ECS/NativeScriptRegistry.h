#pragma once

#include "Inferno/Core/Memory.h"
#include "Inferno/ECS/NativeScript.h"

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <variant>

#include <glm/glm.hpp>

namespace Inferno {

using NativeScriptStateValue =
    std::variant<float, glm::vec2, glm::vec3, glm::vec4, int32_t, uint32_t,
                 bool, std::string>;

class NativeScriptState {
public:
  template <typename T> void Set(std::string name, T value) {
    m_Values.insert_or_assign(std::move(name),
                              NativeScriptStateValue(std::move(value)));
  }

  template <typename T> const T *Get(std::string_view name) const {
    const auto value = m_Values.find(std::string(name));
    return value != m_Values.end() ? std::get_if<T>(&value->second) : nullptr;
  }

  template <typename T> T GetOr(std::string_view name, T fallback) const {
    const T *value = Get<T>(name);
    return value ? *value : std::move(fallback);
  }

  const std::unordered_map<std::string, NativeScriptStateValue> &GetValues()
      const {
    return m_Values;
  }

  bool SetValue(std::string name, NativeScriptStateValue value) {
    return m_Values.emplace(std::move(name), std::move(value)).second;
  }

private:
  std::unordered_map<std::string, NativeScriptStateValue> m_Values;
};

// The engine owns the registry mechanism, while the Game owns every
// registration. Stable names are serialized instead of compiler-dependent RTTI
// names; RTTI is used only for finding the matching writer while saving.
class NativeScriptRegistry {
public:
  template <typename T, typename Factory, typename StateWriter>
  bool Register(std::string typeName, Factory &&factory,
                StateWriter &&stateWriter) {
    static_assert(std::is_base_of_v<NativeScript, T>);

    const std::type_index type = std::type_index(typeid(T));
    if (typeName.empty() || m_Entries.contains(typeName) ||
        m_TypeNames.contains(type)) {
      return false;
    }

    Entry entry{
        .Type = type,
        .Factory = [factory = std::forward<Factory>(factory)](
                       const NativeScriptState &state) -> Scope<NativeScript> {
          return factory(state);
        },
        .StateWriter =
            [stateWriter = std::forward<StateWriter>(stateWriter)](
                const NativeScript &script) -> NativeScriptState {
          const T *typedScript = dynamic_cast<const T *>(&script);
          if (!typedScript)
            throw std::invalid_argument("Native script registration mismatch");
          return stateWriter(*typedScript);
        },
    };

    m_TypeNames.emplace(type, typeName);
    m_Entries.emplace(std::move(typeName), std::move(entry));
    return true;
  }

  Scope<NativeScript> Create(std::string_view typeName,
                             const NativeScriptState &state) const;

  bool Serialize(const NativeScript &script, std::string &typeName,
                 NativeScriptState &state) const;

private:
  struct Entry {
    std::type_index Type;
    std::function<Scope<NativeScript>(const NativeScriptState &)> Factory;
    std::function<NativeScriptState(const NativeScript &)> StateWriter;
  };

  std::unordered_map<std::string, Entry> m_Entries;
  std::unordered_map<std::type_index, std::string> m_TypeNames;
};

} // namespace Inferno
