#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace Inferno {

class Scene;
class ResourceManager;
class NativeScriptRegistry;

struct SceneSerializationResult {
  bool Success = false;
  std::string Error;

  explicit operator bool() const { return Success; }
};

class SceneSerializer {
public:
  static constexpr uint32_t FormatVersion = 1;

  static SceneSerializationResult Save(const Scene &scene,
                                       const NativeScriptRegistry &scripts,
                                       const std::filesystem::path &path);

  // The destination must be empty. Callers should deserialize into a newly
  // constructed scene and only activate it after this returns successfully.
  static SceneSerializationResult Load(Scene &destination,
                                       ResourceManager &resources,
                                       const NativeScriptRegistry &scripts,
                                       const std::filesystem::path &path);
};

} // namespace Inferno
