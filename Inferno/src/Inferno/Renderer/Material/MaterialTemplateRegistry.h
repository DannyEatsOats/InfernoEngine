#pragma once

#include "Inferno/Renderer/Material/MaterialTemplate.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Inferno {

enum class MaterialTemplateRegistrationError : uint8_t {
  None,
  InvalidTemplate,
  DuplicateName,
};

struct MaterialTemplateRegistrationResult {
  const MaterialTemplate *Template = nullptr;
  MaterialTemplateRegistrationError Error =
      MaterialTemplateRegistrationError::None;
  std::vector<MaterialTemplateValidationError> ValidationErrors;

  bool IsSuccess() const {
    return Template != nullptr &&
           Error == MaterialTemplateRegistrationError::None;
  }

  explicit operator bool() const { return IsSuccess(); }
};

class MaterialTemplateRegistry {
public:
  MaterialTemplateRegistry();

  MaterialTemplateRegistrationResult
  Register(MaterialTemplateDescription description);

  const MaterialTemplate *Find(std::string_view name) const;
  bool Contains(std::string_view name) const;
  size_t GetTemplateCount() const { return m_Templates.size(); }

private:
  std::unordered_map<std::string, std::unique_ptr<MaterialTemplate>>
      m_Templates;
};

} // namespace Inferno
