#include "Inferno/Renderer/Material/MaterialTemplateRegistry.h"

#include "Inferno/Renderer/Material/BuiltInMaterialTemplates.h"

#include <stdexcept>
#include <utility>

namespace Inferno {

MaterialTemplateRegistry::MaterialTemplateRegistry() {
  auto standardPBR = Register(BuiltInMaterialTemplates::CreateStandardPBR());
  if (!standardPBR) {
    throw std::logic_error("Failed to register the StandardPBR material template");
  }
}

MaterialTemplateRegistrationResult
MaterialTemplateRegistry::Register(MaterialTemplateDescription description) {
  if (!description.Name.empty() && Contains(description.Name)) {
    return {
        .Template = nullptr,
        .Error = MaterialTemplateRegistrationError::DuplicateName,
    };
  }

  auto materialTemplate =
      std::make_unique<MaterialTemplate>(std::move(description));
  if (!materialTemplate->IsValid()) {
    return {
        .Template = nullptr,
        .Error = MaterialTemplateRegistrationError::InvalidTemplate,
        .ValidationErrors = materialTemplate->GetValidation().Errors,
    };
  }

  const MaterialTemplate *result = materialTemplate.get();
  m_Templates.emplace(std::string(result->GetName()),
                      std::move(materialTemplate));

  return {
      .Template = result,
      .Error = MaterialTemplateRegistrationError::None,
  };
}

const MaterialTemplate *
MaterialTemplateRegistry::Find(std::string_view name) const {
  auto templateIt = m_Templates.find(std::string(name));
  return templateIt != m_Templates.end() ? templateIt->second.get() : nullptr;
}

bool MaterialTemplateRegistry::Contains(std::string_view name) const {
  return Find(name) != nullptr;
}

} // namespace Inferno
