#pragma once

#include "ResourceManager.h"

namespace Inferno {
template <typename T> class ResourceHandle {
public:
  ResourceHandle() = default;

  ResourceHandle(std::string id, ResourceManager *resourceManager)
      : m_ResourceID(std::move(id)), m_ResourceManager(resourceManager),
        m_ManagerLifetime(resourceManager
                              ? resourceManager->GetLifetimeToken()
                              : std::weak_ptr<void>{}) {
    Retain();
  }

  ResourceHandle(const ResourceHandle &other)
      : m_ResourceID(other.m_ResourceID),
        m_ResourceManager(other.m_ResourceManager),
        m_ManagerLifetime(other.m_ManagerLifetime) {
    if (other.m_IsRetained) {
      Retain();
    }
  }

  ResourceHandle(ResourceHandle &&other) noexcept
      : m_ResourceID(std::move(other.m_ResourceID)),
        m_ResourceManager(other.m_ResourceManager),
        m_ManagerLifetime(std::move(other.m_ManagerLifetime)),
        m_IsRetained(other.m_IsRetained) {
    other.m_ResourceManager = nullptr;
    other.m_IsRetained = false;
  }

  ResourceHandle &operator=(const ResourceHandle &other) {
    if (this == &other) {
      return *this;
    }

    Reset();
    m_ResourceID = other.m_ResourceID;
    m_ResourceManager = other.m_ResourceManager;
    m_ManagerLifetime = other.m_ManagerLifetime;
    if (other.m_IsRetained) {
      Retain();
    }
    return *this;
  }

  ResourceHandle &operator=(ResourceHandle &&other) noexcept {
    if (this == &other) {
      return *this;
    }

    Reset();
    m_ResourceID = std::move(other.m_ResourceID);
    m_ResourceManager = other.m_ResourceManager;
    m_ManagerLifetime = std::move(other.m_ManagerLifetime);
    m_IsRetained = other.m_IsRetained;
    other.m_ResourceManager = nullptr;
    other.m_IsRetained = false;
    return *this;
  }

  ~ResourceHandle() { Release(); }

  T *Get() const {
    if (!m_IsRetained || !IsManagerAlive())
      return nullptr;

    return m_ResourceManager->GetResource<T>(m_ResourceID);
  }

  bool IsValid() const {
    return m_IsRetained && IsManagerAlive() &&
           m_ResourceManager->HasResource<T>(m_ResourceID);
  }

  const std::string &GetID() const { return m_ResourceID; }

  void Reset() {
    Release();
    m_ResourceID.clear();
    m_ResourceManager = nullptr;
    m_ManagerLifetime.reset();
  }

  // Convenience
  T *operator->() const { return Get(); }

  T &operator*() const { return *Get(); }

  explicit operator bool() const { return IsValid(); }

private:
  void Retain() {
    m_IsRetained = IsManagerAlive() && !m_ResourceID.empty() &&
                   m_ResourceManager->RetainResource<T>(m_ResourceID);
  }

  void Release() {
    if (m_IsRetained && IsManagerAlive()) {
      m_ResourceManager->ReleaseResourceReference<T>(m_ResourceID);
    }
    m_IsRetained = false;
  }

  bool IsManagerAlive() const {
    return m_ResourceManager && !m_ManagerLifetime.expired();
  }

  std::string m_ResourceID;
  ResourceManager *m_ResourceManager = nullptr;
  std::weak_ptr<void> m_ManagerLifetime;
  bool m_IsRetained = false;
};
} // namespace Inferno
