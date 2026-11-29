#pragma once

#include "Inferno/Renderer/Material/MaterialTemplate.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace Inferno {

enum class MaterialParameterSetError : uint8_t {
  None,
  ParameterNotFound,
  ParameterIndexOutOfRange,
  TypeMismatch,
};

struct MaterialParameterSetResult {
  MaterialParameterSetError Error = MaterialParameterSetError::None;
  size_t ParameterIndex = 0;

  bool IsSuccess() const { return Error == MaterialParameterSetError::None; }
  explicit operator bool() const { return IsSuccess(); }
};

// CPU-side authoring representation. Parameter values are dense and follow
// the template's declared order; name lookup happens only while editing.
// The referenced template registry must outlive its material instances.
class MaterialInstance {
public:
  explicit MaterialInstance(const MaterialTemplate &materialTemplate);

  const MaterialTemplate &GetTemplate() const { return *m_Template; }
  uint64_t GetRevision() const { return m_Revision; }

  std::span<const MaterialParameterValue> GetParameters() const {
    return m_Parameters;
  }

  const MaterialParameterValue *GetParameter(size_t parameterIndex) const;
  const MaterialParameterValue *GetParameter(std::string_view name) const;

  MaterialParameterSetResult SetParameter(size_t parameterIndex,
                                          MaterialParameterValue value);
  MaterialParameterSetResult SetParameter(std::string_view name,
                                          MaterialParameterValue value);

  bool ResetParameter(size_t parameterIndex);
  bool ResetParameter(std::string_view name);
  void ResetAllParameters();

private:
  const MaterialTemplate *m_Template = nullptr;
  std::vector<MaterialParameterValue> m_Parameters;
  uint64_t m_Revision = 1;
};

} // namespace Inferno
