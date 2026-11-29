#include "Inferno/Renderer/Material/MaterialInstance.h"

#include <stdexcept>
#include <utility>

namespace Inferno {

MaterialInstance::MaterialInstance(const MaterialTemplate &materialTemplate)
    : m_Template(&materialTemplate) {
  if (!materialTemplate.IsValid()) {
    throw std::invalid_argument(
        "Cannot create a material instance from an invalid template");
  }

  const auto &parameterDefinitions =
      materialTemplate.GetDescription().Parameters;
  m_Parameters.reserve(parameterDefinitions.size());
  for (const auto &parameter : parameterDefinitions) {
    m_Parameters.push_back(parameter.DefaultValue);
  }
}

const MaterialParameterValue *
MaterialInstance::GetParameter(size_t parameterIndex) const {
  return parameterIndex < m_Parameters.size()
             ? &m_Parameters[parameterIndex]
             : nullptr;
}

const MaterialParameterValue *
MaterialInstance::GetParameter(std::string_view name) const {
  auto parameterIndex = m_Template->FindParameterIndex(name);
  return parameterIndex ? GetParameter(*parameterIndex) : nullptr;
}

MaterialParameterSetResult
MaterialInstance::SetParameter(size_t parameterIndex,
                               MaterialParameterValue value) {
  const auto &parameterDefinitions = m_Template->GetDescription().Parameters;
  if (parameterIndex >= parameterDefinitions.size()) {
    return {
        .Error = MaterialParameterSetError::ParameterIndexOutOfRange,
        .ParameterIndex = parameterIndex,
    };
  }

  if (!IsMaterialParameterValueCompatible(
          parameterDefinitions[parameterIndex].Type, value)) {
    return {
        .Error = MaterialParameterSetError::TypeMismatch,
        .ParameterIndex = parameterIndex,
    };
  }

  m_Parameters[parameterIndex] = std::move(value);
  ++m_Revision;
  return {
      .Error = MaterialParameterSetError::None,
      .ParameterIndex = parameterIndex,
  };
}

MaterialParameterSetResult
MaterialInstance::SetParameter(std::string_view name,
                               MaterialParameterValue value) {
  auto parameterIndex = m_Template->FindParameterIndex(name);
  if (!parameterIndex) {
    return {
        .Error = MaterialParameterSetError::ParameterNotFound,
    };
  }

  return SetParameter(*parameterIndex, std::move(value));
}

bool MaterialInstance::ResetParameter(size_t parameterIndex) {
  const auto &parameterDefinitions = m_Template->GetDescription().Parameters;
  if (parameterIndex >= parameterDefinitions.size()) {
    return false;
  }

  m_Parameters[parameterIndex] =
      parameterDefinitions[parameterIndex].DefaultValue;
  ++m_Revision;
  return true;
}

bool MaterialInstance::ResetParameter(std::string_view name) {
  auto parameterIndex = m_Template->FindParameterIndex(name);
  return parameterIndex && ResetParameter(*parameterIndex);
}

void MaterialInstance::ResetAllParameters() {
  const auto &parameterDefinitions = m_Template->GetDescription().Parameters;
  for (size_t parameterIndex = 0;
       parameterIndex < parameterDefinitions.size(); ++parameterIndex) {
    m_Parameters[parameterIndex] =
        parameterDefinitions[parameterIndex].DefaultValue;
  }
  ++m_Revision;
}

} // namespace Inferno
