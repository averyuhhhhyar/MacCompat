// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdlib>

namespace logic_compat::cf::detail
{

class Object
{
  public:
    virtual ~Object() = default;
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;

    void retain() const noexcept
    {
        ++references_;
    }
    void release() const noexcept
    {
        if (--references_ == 0)
        {
            delete this;
        }
    }

  protected:
    Object() = default;

  private:
    mutable unsigned references_ = 1;
};

// Both opaque ABI handle types carry the Object subobject address so CFRelease
// can recover it even after the guest erases the handle type.
template <typename Handle> Handle to_handle(Object* object) noexcept
{
    return reinterpret_cast<Handle>(object);
}

template <typename Type, typename Handle> const Type* from_handle(Handle handle) noexcept
{
    return static_cast<const Type*>(reinterpret_cast<const Object*>(handle));
}

} // namespace logic_compat::cf::detail
