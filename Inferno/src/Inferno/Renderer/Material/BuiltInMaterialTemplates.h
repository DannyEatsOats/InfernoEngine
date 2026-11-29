#pragma once

#include "Inferno/Renderer/Material/MaterialTemplate.h"

#include <string_view>

namespace Inferno::BuiltInMaterialTemplates {

inline constexpr std::string_view StandardPBRName = "StandardPBR";

MaterialTemplateDescription CreateStandardPBR();

} // namespace Inferno::BuiltInMaterialTemplates
