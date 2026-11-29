#include "Inferno/ECS/NativeScriptRegistry.h"

namespace Inferno {

Scope<NativeScript>
NativeScriptRegistry::Create(std::string_view typeName,
                             const NativeScriptState &state) const {
  const auto entry = m_Entries.find(std::string(typeName));
  return entry != m_Entries.end() ? entry->second.Factory(state) : nullptr;
}

bool NativeScriptRegistry::Serialize(const NativeScript &script,
                                     std::string &typeName,
                                     NativeScriptState &state) const {
  const auto typeNameIt = m_TypeNames.find(std::type_index(typeid(script)));
  if (typeNameIt == m_TypeNames.end())
    return false;

  const auto entry = m_Entries.find(typeNameIt->second);
  if (entry == m_Entries.end())
    return false;

  typeName = typeNameIt->second;
  state = entry->second.StateWriter(script);
  return true;
}

} // namespace Inferno
